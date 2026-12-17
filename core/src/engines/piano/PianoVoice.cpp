// Penombre — Piano: string voice (waveguides, hammer, damper, preparation). See PianoVoice.h.
#include "PianoVoice.h"

#include "PianoModels.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace pnb {
namespace piano {

namespace {

/// Phase delay (samples) of the first-order all-pass (a + z^-1) / (1 + a z^-1) at w (rad / sample).
inline double apDelay(double a, double w, double sw, double cw) {
    const double num = std::atan2(-sw, a + cw);
    const double den = std::atan2(-a * sw, 1.0 + a * cw);
    return -(num - den) / w;
}
/// Phase delay of the one-pole loss filter b0 / (1 + a1 z^-1).
inline double lossDelay(double a1, double w, double sw, double cw) { return std::atan2(-a1 * sw, 1.0 + a1 * cw) / w; }
/// Phase delay of the bridge reflection of the symmetric mode: -(1 - kappa L(z)), L(z) = k / (1 - (1 - k) z^-1)
/// (the sign is the rigid reflection, counted with the agraffe's).
inline double bridgeDelay(double kappa, double lpk, double w, double sw, double cw) {
    // L = lpk / (1 - (1 - lpk) (cw - j sw))
    const double dr = 1.0 - (1.0 - lpk) * cw, di = (1.0 - lpk) * sw;
    const double den = dr * dr + di * di;
    const double lr = lpk * dr / den, li = -lpk * di / den;
    const double re = 1.0 - kappa * lr, im = -kappa * li;
    return -std::atan2(im, re) / w;
}
/// Thiran first-order coefficient whose phase delay at w is d (iterated from the DC design).
inline double thiranFor(double d, double w) {
    double dd = d;
    double c = (1.0 - dd) / (1.0 + dd);
    for (int it = 0; it < 4; ++it) {
        const double tau = apDelay(c, w, std::sin(w), std::cos(w));
        dd += d - tau;
        if (dd < 0.05) dd = 0.05;
        c = (1.0 - dd) / (1.0 + dd);
    }
    return c;
}

/// Contact of the felt with one string: find the compression u in (0, c] such that u + a F(u) = c with
/// F(u) = K u^p (1 + lambda (u - uPrev) / T), F >= 0 (Hunt-Crossley). Returns F, writes u.
inline double solveContact(double c, double a, double K, double p, double lamT, double uPrev, double& uOut) {
    if (c <= 0.0) { uOut = c; return 0.0; }
    double lo = 0.0, hi = c;
    double u = std::min(std::max(uPrev, 0.25 * c), c);
    double F = 0.0;
    for (int it = 0; it < 40; ++it) {
        const double up = std::pow(u, p);
        const double hc = 1.0 + lamT * (u - uPrev);
        double dF;
        if (hc > 0.0) {
            F = K * up * hc;
            dF = K * (p * up / u * hc + up * lamT);
        } else {
            F = 0.0;
            dF = 0.0;
        }
        const double h = u + a * F - c;
        if (h > 0.0) hi = u;
        else lo = u;
        double un = u - h / (1.0 + a * dF);
        if (!(un > lo && un < hi)) un = 0.5 * (lo + hi);
        if (std::fabs(un - u) <= 1e-13 + 1e-10 * u) { u = un; break; }
        u = un;
    }
    const double hc = 1.0 + lamT * (u - uPrev);
    F = hc > 0.0 ? K * std::pow(u, p) * hc : 0.0;
    uOut = u;
    return F;
}

inline uint32_t mix32(uint32_t h) {
    h ^= h >> 16; h *= 0x7feb352du; h ^= h >> 15; h *= 0x846ca68bu; h ^= h >> 16;
    return h;
}

}  // namespace

float* Voice::debugForce = nullptr;
int Voice::debugForceLen = 0;

// ---------------------------------------------------------------------------------------------------------------
void Voice::allocate(float sampleRate, float minHz) {
    fs_ = sampleRate;
    T_ = 1.f / sampleRate;
    const int maxP = (int)(sampleRate / std::max(minHz, 5.f)) + 8;
    // bridge segment: up to a period; agraffe segment: strike <= 0.3 of the period; preparation segment (one way):
    // (0.48 - strike) / 2 of the period at most
    const int nB = nextPow2(maxP + 4), nN = nextPow2((int)(0.32f * (float)maxP) + 8), nM = nextPow2((int)(0.25f * (float)maxP) + 8);
    if ((int)ringB_.size() != nB * 4) ringB_.assign((size_t)nB * 4, 0.f);
    if ((int)ringN_.size() != nN * 4) ringN_.assign((size_t)nN * 4, 0.f);
    if ((int)ringMf_.size() != nM * 4) ringMf_.assign((size_t)nM * 4, 0.f);
    if ((int)ringMb_.size() != nM * 4) ringMb_.assign((size_t)nM * 4, 0.f);
    usedB_ = nB; usedN_ = nN; usedM_ = nM;  // clear everything once
    reset();
}

void Voice::reset() {
    clearLines();
    active_ = fading_ = false;
    noteNum_ = -1.f;
    hamState_ = kHamIdle;
    for (int s = 0; s < kMaxStages; ++s) { apX_[s] = splat(0.f); apY_[s] = splat(0.f); }
    lossY_ = thX_ = thY_ = ys_ = splat(0.f);
    lpV_ = 0.f;
    damper_ = damperTarget_ = 0.f;
    dampMul_ = 1.f;
    level_ = levelAcc_ = 0.f;
    dcOut_ = 0.f;
    dcK_ = 1.f - std::exp(-kTwoPi * 4.f / fs_);
    quiet_ = faint_ = 0;
    fade_ = 1.f; fadeStep_ = 0.f;
    vm_ = xm_ = xr_ = vr_ = Fr_ = xp_ = vp_ = yj_ = Fc_ = 0.0;
    longR1_.reset(); longR2_.reset(); longHp_.reset();
    prevF_ = 0.f;
    ysPeak_ = 0.f;
}

void Voice::clearLines() {
    auto clr = [](std::vector<float>& v, int used) {
        const size_t n = std::min(v.size(), (size_t)used * 4);
        if (n) std::memset(v.data(), 0, n * sizeof(float));
    };
    clr(ringB_, usedB_);
    clr(ringN_, usedN_);
    clr(ringMf_, usedM_);
    clr(ringMb_, usedM_);
    usedB_ = usedN_ = usedM_ = 0;
    t_ = 0;
}

// ---------------------------------------------------------------------------------------------------------------
void Voice::designLoss(float t60Mul, float hfMul) {
    // one-pole loss filter per lane: T60 of partial 1 and of a high partial (Valimaki et al. 1996)
    for (int k = 0; k < 4; ++k) {
        const double f0 = s_.f1[k];
        const double fc = std::max(50.0, (double)(s_.hfCorner * hfMul));
        double t1 = (double)(s_.t60After * t60Mul);
        if (k == 3) t1 *= 1.15;  // the horizontal polarisation: slightly lower internal losses (no felt contact)
        t1 = std::max(t1, 0.05);
        const double fh = std::min(std::max(6.0 * f0, 2.0 * f0), 0.3 * fs_);
        const double th = fh > f0 * 1.01 ? t1 * (1.0 + (f0 / fc) * (f0 / fc)) / (1.0 + (fh / fc) * (fh / fc)) : t1;
        const double w1 = 2.0 * kPiD * f0 / fs_, wh = 2.0 * kPiD * std::max(fh, f0 * 1.01) / fs_;
        const double G1 = std::exp(-6.9078 / (t1 * f0)), Gh = std::exp(-6.9078 / (std::max(th, 0.01) * f0));
        const double ratio = Gh / G1;
        auto rat = [&](double a1) {
            return std::sqrt(1.0 + 2.0 * a1 * std::cos(w1) + a1 * a1) / std::sqrt(1.0 + 2.0 * a1 * std::cos(wh) + a1 * a1);
        };
        double a1 = 0.0;
        if (ratio < 0.999999) {
            double lo = -0.995, hi = 0.0;
            if (rat(lo) > ratio) a1 = lo;
            else {
                for (int it = 0; it < 50; ++it) {
                    const double m = 0.5 * (lo + hi);
                    if (rat(m) > ratio) hi = m;
                    else lo = m;
                }
                a1 = 0.5 * (lo + hi);
            }
        }
        double g = G1 * std::sqrt(1.0 + 2.0 * a1 * std::cos(w1) + a1 * a1) / (1.0 + a1);
        if (g > 0.999995) g = 0.999995;
        lossG_[k] = g;
        lossA_[k] = a1;
        lossB0_[k] = (float)(g * (1.0 + a1));
        lossA1_[k] = (float)a1;
    }
    t60Mul_ = t60Mul;
    hfMul_ = hfMul;
}

void Voice::design(const NoteSetup& s) {
    const double fs = fs_;
    const double f1 = s.f1[0];
    const double P1 = fs / f1;
    const int N = std::max(1, std::min(3, s.strings));
    for (int k = 0; k < 4; ++k) laneOn_[k] = (k < N || k == 3) ? 1.f : 0.f;
    maskV_ = F4{laneOn_[0], laneOn_[1], laneOn_[2], 0.f};
    maskH_ = F4{0.f, 0.f, 0.f, 1.f};

    // bridge coupling (Weinreich): the symmetric mode loses kappa per round trip into the soundboard
    const double sA = 6.9078 / std::max(0.05, (double)s.t60After * t60Mul_);
    const double sP = 6.9078 / std::max(0.03, (double)s.t60Prompt * t60Mul_);
    const double dS = std::max(sP - sA, 0.05 * sA);
    const double kappa = std::min(0.45, 1.0 - std::exp(-dS / f1));
    cV_ = (float)(kappa / N);
    cH_ = (float)(0.12 * kappa);
    cX_ = (float)(0.5 * std::max(0.f, std::min(1.f, s.polCouple)) * std::sqrt((double)cV_ * cH_));
    lpK_ = (float)(1.0 - std::exp(-2.0 * kPiD * 5000.0 / fs));
    hRad_ = s.polRadiation;

    designLoss(t60Mul_, hfMul_);

    // segments (P1 = the period = round trip 2 L / c): hammer at strike x L from the agraffe -> nut round trip
    // strike x P1; preparation at pos x L -> one-way hammer-to-object segment (pos - strike) x P1 / 2
    Ln_ = std::max(1, (int)std::lround(s.strike * P1));
    Lm_ = 0;
    if (s.prep >= 0) {
        const double pos = std::max((double)s.strike + 0.02, std::min(0.48, (double)s.prepPos));
        Lm_ = std::max(1, (int)std::lround(0.5 * (pos - s.strike) * P1));
    }
    const double fixedInt = (double)Ln_ + 2.0 * Lm_;

    // partial targets: the fit covers the partials that carry the timbre (the first 24, below 6 kHz)
    const double B = std::max(0.0, (double)s.B);
    int K = 0;
    double wk[32], swk[32], cwk[32], tauk[32], wt[32];
    for (int k = 1; k <= 24; ++k) {
        const double fk = k * f1 * std::sqrt((1.0 + B * k * k) / (1.0 + B));
        if (k > 1 && (fk > 0.45 * fs || (k > 3 && fk > 6000.0))) break;  // the treble: its first partials anyway
        wk[K] = 2.0 * kPiD * fk / fs;
        swk[K] = std::sin(wk[K]);
        cwk[K] = std::cos(wk[K]);
        tauk[K] = 2.0 * kPiD * k / wk[K];
        wt[K] = 1.0 / (double)k;  // the low partials carry the pitch and most of the energy
        ++K;
    }
    // stages: as many as the amount of dispersion to fit needs (deviation of the last partial from harmonic, in
    // cents, ~ 866 B K^2; about 6 cents of it per stage keeps the error of the strong partials within a few cents)
    int M = 0;
    if (B > 1e-7 && K > 1) {
        const double X = 866.0 * B * (double)K * (double)K;
        M = std::max(1, std::min(std::max(0, s.maxStages), (int)std::ceil(X / 6.0)));
    }
    const double lpk = lpK_;
    int Mst = 0;  // stages of the candidate being evaluated
    auto fixedTau = [&](double a, int i, int lane) {
        // phase delay of every filter of the loop at partial i (lane: loss filter of that lane)
        double t = lossDelay(lossA_[lane], wk[i], swk[i], cwk[i]) + bridgeDelay(kappa, lpk, wk[i], swk[i], cwk[i]);
        if (Mst > 0) t += Mst * apDelay(a, wk[i], swk[i], cwk[i]);
        return t;
    };
    const double budget = tauk[0] - fixedInt - 1.0 - 0.4;  // room for the all-passes: Lb >= 1, fractional >= 0.4
    // each stage costs at least about one sample of delay at partial 1 (a <= 0): short treble loops take fewer
    const int cap = std::max(0, std::min(std::max(0, s.maxStages), (int)std::floor(0.75 * budget)));
    double wsum = 0.0;
    for (int i = 1; i < K; ++i) wsum += wt[i];
    auto cost = [&](double x) {
        const double D = tauk[0] - fixedTau(x, 0, 0);
        double c = 0.0, mx = 0.0;
        for (int i = 1; i < K; ++i) {
            const double e = 1731.234 * (D + fixedTau(x, i, 0) - tauk[i]) / tauk[i];  // cents (approx.)
            c += wt[i] * e * e;
            mx = std::max(mx, std::fabs(e));
        }
        return c / std::max(wsum, 1e-9) + 0.25 * mx * mx;
    };
    // best coefficient for Mst stages (golden section within the delay budget); returns the cost
    auto fitStages = [&](double& aOut) {
        double aMin = -0.995;
        auto delay1 = [&](double x) { return Mst * apDelay(x, wk[0], swk[0], cwk[0]) + lossDelay(lossA_[0], wk[0], swk[0], cwk[0]); };
        if (delay1(aMin) > budget) {
            double lo = aMin, hi = 0.0;
            for (int it = 0; it < 40; ++it) {
                const double m = 0.5 * (lo + hi);
                if (delay1(m) > budget) lo = m;
                else hi = m;
            }
            aMin = hi;
        }
        double lo = aMin, hi = 0.0;
        const double g = 0.6180339887;
        double x1 = hi - g * (hi - lo), x2 = lo + g * (hi - lo);
        double c1 = cost(x1), c2 = cost(x2);
        for (int it = 0; it < 32; ++it) {
            if (c1 < c2) { hi = x2; x2 = x1; c2 = c1; x1 = hi - g * (hi - lo); c1 = cost(x1); }
            else { lo = x1; x1 = x2; c1 = c2; x2 = lo + g * (hi - lo); c2 = cost(x2); }
        }
        aOut = 0.5 * (lo + hi);
        return cost(aOut);
    };
    double a = 0.0;
    M = std::min(M, cap);
    if (M > 0 && budget > 0.5) {
        if (K <= 6) {
            // treble: few partials, a cheap search over the number of stages too (the budget is what limits)
            static const int kCand[9] = {1, 2, 3, 4, 6, 8, 12, 16, 24};
            double best = 1e300;
            int bestM = 0;
            for (int c : kCand) {
                if (c > cap) break;
                Mst = c;
                double ac;
                const double cc = fitStages(ac);
                if (cc < best) { best = cc; bestM = c; a = ac; }
            }
            M = bestM;
        } else {
            Mst = M;
            fitStages(a);
        }
    } else {
        M = 0;
    }
    Mst = M;
    stages_ = M;
    apA_ = (float)a;

    // per lane: integer bridge segment + Thiran so that partial 1 of the lane is exact
    for (int k = 0; k < 4; ++k) {
        const double fk = s.f1[k];
        const double w = 2.0 * kPiD * fk / fs, sw = std::sin(w), cw = std::cos(w);
        double tf = lossDelay(lossA_[k], w, sw, cw) + bridgeDelay(k == 3 ? (double)cH_ : kappa, lpk, w, sw, cw);
        if (M > 0) tf += M * apDelay(a, w, sw, cw);
        double D = fs / fk - tf - fixedInt;
        int Lb = (int)std::floor(D - 0.4);
        if (Lb < 1) Lb = 1;
        double d = D - Lb;
        if (d < 0.1) d = 0.1;  // only when the note is above what the loop can reach (pitch then sharp)
        Lb_[k] = Lb;
        fracD_[k] = (float)d;
        thC_[k] = (float)thiranFor(d, w);
    }
    thBase_ = thC_;
    // ring sizes used by this note (power of two masks)
    int maxLb = 1;
    for (int k = 0; k < 4; ++k) maxLb = std::max(maxLb, Lb_[k]);
    maskB_ = (uint32_t)std::min((int)ringB_.size() / 4, nextPow2(maxLb + 4)) - 1u;
    maskN_ = (uint32_t)std::min((int)ringN_.size() / 4, nextPow2(Ln_ + 4)) - 1u;
    maskM_ = (uint32_t)std::min((int)ringMf_.size() / 4, nextPow2(Lm_ + 4)) - 1u;
    usedB_ = (int)maskB_ + 1;
    usedN_ = (int)maskN_ + 1;
    usedM_ = Lm_ > 0 ? (int)maskM_ + 1 : 0;
    if (Lb_[0] > (int)maskB_ || Ln_ > (int)maskN_) {  // cannot happen with allocate(minHz) below the note
        for (int k = 0; k < 4; ++k) Lb_[k] = std::min(Lb_[k], (int)maskB_ - 1);
        Ln_ = std::min(Ln_, (int)maskN_ - 1);
    }
}

double Voice::partialTarget(int k) const {
    const double B = std::max(0.0, (double)s_.B);
    return k * (double)s_.f1[0] * std::sqrt((1.0 + B * k * k) / (1.0 + B));
}

double Voice::partialModel(int k) const {
    // solve w tau(w) = 2 pi k for lane 0 (Newton on the loop phase)
    const double fs = fs_;
    const double kappa = (double)cV_ * std::max(1, std::min(3, s_.strings));
    const double lpk = lpK_;
    auto tau = [&](double w) {
        const double sw = std::sin(w), cw = std::cos(w);
        double t = (double)Ln_ + 2.0 * Lm_ + Lb_[0] + apDelay(thC_[0], w, sw, cw) + lossDelay(lossA_[0], w, sw, cw) +
                   bridgeDelay(kappa, lpk, w, sw, cw);
        if (stages_ > 0) t += stages_ * apDelay(apA_, w, sw, cw);
        return t;
    };
    double w = 2.0 * kPiD * partialTarget(k) / fs;
    for (int it = 0; it < 30; ++it) {
        const double f = w * tau(w) - 2.0 * kPiD * k;
        const double h = 1e-6;
        const double df = ((w + h) * tau(w + h) - (w - h) * tau(w - h)) / (2.0 * h);
        w -= f / df;
    }
    return w * fs / (2.0 * kPiD);
}

// ---------------------------------------------------------------------------------------------------------------
void Voice::start(const NoteSetup& s, bool keep) {
    if (!keep || !active_) {
        clearLines();
        s_ = s;
        for (int st = 0; st < kMaxStages; ++st) { apX_[st] = splat(0.f); apY_[st] = splat(0.f); }
        lossY_ = thX_ = thY_ = ys_ = splat(0.f);
        lpV_ = 0.f;
        damper_ = 0.f;
        dampMul_ = 1.f;
        vm_ = xm_ = xr_ = vr_ = Fr_ = xp_ = vp_ = yj_ = Fc_ = 0.0;
        longR1_.reset(); longR2_.reset(); longHp_.reset();
        ysPeak_ = 0.f;
        level_ = 0.f;
        t60Mul_ = s.t60Mul;
        hfMul_ = s.hfMul;
        design(s);
        // preparation
        prep_ = s.prep;
        prepLanes_ = 0;
        if (prep_ >= 0) {
            const float amt = clampf(s.prepAmount, 0.f, 1.f);
            const int N = std::max(1, std::min(3, s.strings));
            switch (prep_) {
                case kPrepBolts:
                    prepLanes_ = N >= 2 ? 0x3u : 0x1u;
                    prepM_ = 0.006f + 0.034f * amt;
                    break;
                case kPrepScrews:
                    prepLanes_ = N >= 2 ? 0x3u : 0x1u;
                    prepM_ = 0.002f + 0.008f * amt;
                    rattleM_ = 0.0003f + 0.001f * amt;
                    rattleGap_ = 4e-5f;
                    rattleK_ = 2e6f;
                    break;
                case kPrepRubber:
                    prepLanes_ = (N >= 3 ? 0x7u : (N == 2 ? 0x3u : 0x1u)) | 0x8u;
                    prepR_ = s.Z * (0.5f + 6.f * amt);
                    prepK_ = 2000.f * (1.f + 3.f * amt);
                    break;
                case kPrepPaper:
                default:
                    prepLanes_ = (N >= 3 ? 0x7u : (N == 2 ? 0x3u : 0x1u)) | 0x8u;
                    prepM_ = 0.0002f + 0.0008f * amt;
                    prepK_ = 30.f;
                    break;
            }
        }
        // damper: felt dashpot strength and loop loss from the damped T60 of the register
        const float f0 = s.f1[0];
        kdMax_ = clampf(60.f / (17.4f * std::max(0.02f, s.damperT60) * f0), 0.004f, 0.35f);
        dampLoopMin_ = std::exp(-6.9078f / (2.f * std::max(0.02f, s.damperT60) * f0));
        damperRateDown_ = 1.f / (std::max(0.002f, s.damperTime) * fs_);
        damperRateUp_ = 1.f / (0.012f * fs_);
        modKd_ = clampf(s.modRest, 0.f, 0.3f);
        // tension modulation: the mean strain of the string is <v^2> / c^2 (mean square of the travelling velocity
        // waves over the loop), dT / T = (E / sigma) strain = (c_L / c_T)^2 strain, df / f = dT / (2 T)
        const float c = 2.f * std::max(0.03f, s.length) * f0;
        glideK_ = s.glide * 0.5f * s.longRatio * s.longRatio / (c * c);
        waveMs_ = 0.f;
        // longitudinal modes (phantom partials)
        const float fl = s.longRatio * f0;
        longGain_ = 0.f;
        if (s.longLevel > 0.f && fl < 0.4f * fs_) {
            longR1_.set(Biquad::BandPass, fl, 40.f, 0.f, fs_);
            longR2_.set(Biquad::BandPass, std::min(2.f * fl, 0.45f * fs_), 40.f, 0.f, fs_);
            longHp_.setCutoff(std::min(1.5f * f0, 0.4f * fs_), fs_);
            // scale: square of the bridge force (N^2) -> N, relative to the note's own force level
            longGain_ = s.longLevel * 0.02f / (s.Z * (float)std::max(1, s.strings));
        }
        gain_ = gainTarget_ = s.gain;
        zA_ = kZones - 2;  // the pair of zones holding the (triangular) weights; the top key lies on the last zone
        for (int z = 0; z < kZones - 1; ++z)
            if (s.zone[z] > 0.f) { zA_ = z; break; }
        fade_ = 1.f;
        fadeStep_ = 0.f;
        fading_ = false;
        rng_.seed(s.seed | 1u);
    } else {
        // the same strings struck again: hammer and organic hammer parameters only
        s_.hamMass = s.hamMass; s_.hamK = s.hamK; s_.hamP = s.hamP; s_.hamLambda = s.hamLambda;
        s_.hamSpeed = s.hamSpeed; s_.hKappa = s.hKappa; s_.delay = s.delay; s_.thock = s.thock;
        for (int k = 0; k < 3; ++k) { s_.laneFelt[k] = s.laneFelt[k]; s_.laneLevel[k] = s.laneLevel[k]; }
        gainTarget_ = s.gain;
        fading_ = false;
        fade_ = 1.f;
        fadeStep_ = 0.f;
    }
    // hammer
    for (int k = 0; k < 3; ++k) hamK_[k] = (k < s_.strings ? s_.laneFelt[k] : 0.f) * s_.hamK / (float)std::max(1, s_.strings);
    hamState_ = kHamWait;
    hamWait_ = std::max(0, s_.delay);
    hamSamples_ = 0;
    contactStart_ = contactEnd_ = -1;
    Ftot_ = FtotPrev_ = 0.0;
    uPrev_[0] = uPrev_[1] = uPrev_[2] = 0.0;
    peakForce_ = 0.f;
    damperTarget_ = 0.f;
    active_ = true;
    quiet_ = faint_ = 0;
}

void Voice::startFade(float seconds) {
    if (!active_) return;
    fading_ = true;
    fadeStep_ = 1.f / std::max(1.f, seconds * fs_);
}

void Voice::setLive(float t60Mul, float hfMul) {
    if (!active_) return;
    if (std::fabs(t60Mul - t60Mul_) > 1e-3f * t60Mul_ || std::fabs(hfMul - hfMul_) > 1e-3f * hfMul_) designLoss(t60Mul, hfMul);
}

// ---------------------------------------------------------------------------------------------------------------
F4 Voice::junction(F4 w, int i) {
    (void)i;
    F4 df = splat(0.f);
    // hammer
    if (hamState_ == kHamWait) {
        if (hamWait_ > 0) --hamWait_;
        else {
            float ymin = ys_[0];
            for (int k = 1; k < s_.strings; ++k) ymin = std::min(ymin, ys_[k]);
            yH_ = (double)ymin - 2e-6;
            vH_ = (double)s_.hamSpeed;
            hamState_ = kHamContact;
            hamSamples_ = 0;
        }
    }
    if (hamState_ == kHamContact || hamState_ == kHamFree) {
        const double T = T_;
        const double yHn = yH_ + T * vH_;
        const double a = T / (2.0 * (double)s_.Z);
        const double lamT = (double)s_.hamLambda / T;
        double F = 0.0;
        int struck = 0;
        double ymin = 1e9;
        for (int k = 0; k < s_.strings; ++k) {
            const double ysk = (double)ys_[k];
            ymin = std::min(ymin, ysk);
            if (hamK_[k] <= 0.f) continue;
            ++struck;
            const double c = yHn - (ysk + T * (double)w[k]) - (double)s_.laneLevel[k];
            double u;
            const double Fk = solveContact(c, a, (double)hamK_[k], (double)s_.hamP, lamT, uPrev_[k], u);
            uPrev_[k] = u > 0.0 ? u : 0.0;
            df[k] = (float)(Fk / (2.0 * (double)s_.Z));
            F += Fk;
        }
        // the horizontal polarisation receives a small share (hammer not exactly perpendicular, felt grooves)
        if (struck > 0) df[3] = (float)((double)s_.hKappa * F / (double)struck / (2.0 * (double)s_.Z));
        vH_ -= T * F / (double)s_.hamMass;
        yH_ = yHn;
        Ftot_ = F;
        if (debugForce && hamSamples_ < debugForceLen) debugForce[hamSamples_] = (float)F;
        if (F > 0.0) {
            if (contactStart_ < 0) contactStart_ = hamSamples_;
            if (contactEnd_ < 0) contactTime_ = (float)(hamSamples_ - contactStart_ + 1) * T_;  // first contact
            peakForce_ = std::max(peakForce_, (float)F);
            hamState_ = kHamContact;
        } else if (hamState_ == kHamContact && contactStart_ >= 0) {
            if (contactEnd_ < 0) contactEnd_ = hamSamples_;
            hamState_ = kHamFree;
        }
        ++hamSamples_;
        if (hamState_ == kHamFree && (yH_ < ymin - 2e-3 || hamSamples_ > (int)(0.08f * fs_))) {
            hamState_ = kHamIdle;
            Ftot_ = 0.0;
        }
        if (hamSamples_ > (int)(0.2f * fs_)) { hamState_ = kHamIdle; Ftot_ = 0.0; }
    }
    // damper: one-sided felt dashpot descending onto the string
    if (damper_ > 0.f) {
        const float e = damper_;
        const float hD = hMax_ * (1.f - e) * (1.f - e) - 2e-5f * e;
        const float kd = kdMax_ * std::sqrt(e);
        // progressive felt: the damping grows over the first 0.05 mm of compression (no hard switching)
        for (int k = 0; k < 4; ++k) {
            const float pen = ys_[k] - hD;
            if (laneOn_[k] > 0.f && pen > 0.f) df[k] -= kd * std::min(1.f, pen * 2e4f) * (w[k] + df[k]);
        }
    }
    // felt moderator resting on the strings
    if (modKd_ > 0.f) df -= splat(modKd_) * (w + df);
    return df;
}

// ---------------------------------------------------------------------------------------------------------------
void Voice::render(int n, const VoiceBus& bus) {
    if (!active_) return;
    float* rb = ringB_.data();
    float* rn = ringN_.data();
    float* rmf = ringMf_.data();
    float* rmb = ringMb_.data();
    const F4 A = splat(apA_);
    const int M = stages_;
    const float Z = s_.Z;
    const float zV = Z, zH = Z * hRad_;
    const F4 leak = splat(ysLeak_);
    const F4 modK = splat(-modKd_ / (1.f + modKd_));  // df = -kd (w + df)
    const F4 Tv = splat(T_);

    // tension modulation (per block): the loop shortens with the mean strain of the string
    if (glideK_ > 0.f) {
        const float rel = glideK_ * waveMs_;  // d(f)/f
        for (int k = 0; k < 4; ++k) {
            // shorten the loop by rel x period around the exact design (Thiran coefficient c = (1 - d) / (1 + d))
            const float dd = std::min(rel * fs_ / std::max(1.f, s_.f1[k]), 0.9f * fracD_[k]);
            const float d = fracD_[k];
            thC_[k] = thBase_[k] + 2.f * dd / ((1.f + d) * (1.f + d));
        }
    }
    // smooth gain
    const float gStep = (gainTarget_ - gain_) / (float)n;
    float* zoneA = bus.zone[zA_];
    float* zoneB = bus.zone[std::min(zA_ + 1, kZones - 1)];
    const float wA = s_.zone[zA_], wB = zA_ + 1 < kZones ? s_.zone[zA_ + 1] : 0.f;
    float acc = 0.f;
    float peak = 0.f;
    float waveSq = 0.f;
    const bool prep = prep_ >= 0 && Lm_ > 0;
    for (int i = 0; i < n; ++i) {
        const uint32_t t = t_;
        // ---- arrivals at the bridge, bridge junction
        F4 a;
        a[0] = rb[((t - (uint32_t)Lb_[0]) & maskB_) * 4u + 0u];
        a[1] = rb[((t - (uint32_t)Lb_[1]) & maskB_) * 4u + 1u];
        a[2] = rb[((t - (uint32_t)Lb_[2]) & maskB_) * 4u + 2u];
        a[3] = rb[((t - (uint32_t)Lb_[3]) & maskB_) * 4u + 3u];
        const float sV = a[0] + a[1] + a[2];
        waveSq += a[0] * a[0];
        lpV_ += lpK_ * (sV - lpV_);
        const float vbV = cV_ * lpV_ + cX_ * a[3];
        const float vbH = cH_ * a[3] + cX_ * sV;
        const F4 vb = maskV_ * splat(vbV) + maskH_ * splat(vbH);
        const F4 fb = a + a - vb;  // force on the bridge / Z, per lane
        float out = zV * (fb[0] + fb[1] + fb[2]) + zH * fb[3];
        if (longGain_ > 0.f) {
            const float FV = zV * (fb[0] + fb[1] + fb[2]);
            const float d = longHp_.hp(FV * FV * longGain_);
            out += longR1_.tick(d) + 0.15f * d;
        }
        F4 x = (vb - a) * splat(dampMul_);
        // ---- dispersion, losses, fractional delay
        for (int st = 0; st < M; ++st) {
            const F4 y = A * (x - apY_[st]) + apX_[st];
            apX_[st] = x;
            apY_[st] = y;
            x = y;
        }
        lossY_ = lossB0_ * x - lossA1_ * lossY_;
        const F4 th = thC_ * (lossY_ - thY_) + thX_;
        thX_ = lossY_;
        thY_ = th;
        F4 vMin = th;
        // ---- preparation inside the string
        if (prep) {
            F4 vPp = load4(rmf + ((t - (uint32_t)Lm_) & maskM_) * 4u);
            F4 toBridge = vPp, toHammer = vMin;
            const double T = T_;
            const double Z2 = 2.0 * (double)Z;
            double sum = 0.0;
            int cnt = 0;
            for (int k = 0; k < 4; ++k)
                if (prepLanes_ & (1u << k)) { sum += (double)vPp[k] + (double)vMin[k]; ++cnt; }
            if (prep_ == kPrepBolts || prep_ == kPrepScrews) {
                const double mT = (double)prepM_ / T;
                vm_ = (mT * vm_ + Z2 * sum - Fr_) / (mT + Z2 * cnt);
                xm_ += T * vm_;
                for (int k = 0; k < 4; ++k)
                    if (prepLanes_ & (1u << k)) { toBridge[k] = (float)vm_ - vMin[k]; toHammer[k] = (float)vm_ - vPp[k]; }
                if (prep_ == kPrepScrews) {
                    // a loose part (nut, washer) rattling on the screw: one-sided Hertz contacts across a gap
                    const double d = xr_ - xm_;
                    double Fc = 0.0;
                    if (d > rattleGap_) Fc = -(double)rattleK_ * std::pow(d - rattleGap_, 1.5);
                    else if (d < -rattleGap_) Fc = (double)rattleK_ * std::pow(-d - rattleGap_, 1.5);
                    vr_ += T * (Fc - 0.02 * vr_) / (double)rattleM_;
                    xr_ += T * vr_;
                    Fr_ = Fc;  // reaction on the screw (applied next sample)
                    xr_ *= 0.99995;
                }
                vm_ = flushDenorm((float)vm_);
                xm_ *= 0.99995;
            } else if (prep_ == kPrepRubber) {
                const double v = (Z2 * sum - (double)prepK_ * xm_) / (Z2 * cnt + (double)prepR_);
                xm_ += T * v;
                xm_ *= 0.9999;
                for (int k = 0; k < 4; ++k)
                    if (prepLanes_ & (1u << k)) { toBridge[k] = (float)v - vMin[k]; toHammer[k] = (float)v - vPp[k]; }
            } else {
                // paper / foil: a light sheet resting on the strings, one-sided contact (buzz)
                const double vJ = cnt ? sum / cnt : 0.0;
                const double dF = -Fc_ / (Z2 * cnt);  // force of the sheet on the string (explicit)
                yj_ += T * (vJ + dF);
                yj_ *= 0.9999;
                const double pen = yj_ - xp_;
                const double Fc = pen > 0.0 ? 5e5 * pen * std::sqrt(pen) : 0.0;
                vp_ += T * (Fc - (double)prepK_ * xp_ - 0.02 * vp_) / (double)prepM_;
                xp_ += T * vp_;
                Fc_ = Fc;
                for (int k = 0; k < 4; ++k)
                    if (prepLanes_ & (1u << k)) { toBridge[k] = vPp[k] + (float)dF; toHammer[k] = vMin[k] + (float)dF; }
            }
            store4(rb + (t & maskB_) * 4u, toBridge);
            store4(rmb + (t & maskM_) * 4u, toHammer);
            vMin = load4(rmb + ((t - (uint32_t)Lm_) & maskM_) * 4u);
        }
        // ---- the hammer side
        const F4 vPlus = -load4(rn + ((t - (uint32_t)Ln_) & maskN_) * 4u);
        const F4 w = vPlus + vMin;
        F4 df = splat(0.f);
        if (hamState_ != kHamIdle || damper_ > 0.f) df = junction(w, i);
        else if (modKd_ > 0.f) df = modK * w;  // the felt strip resting on the strings (linear dashpot)
        if (prep) store4(rmf + (t & maskM_) * 4u, vPlus + df);
        else store4(rb + (t & maskB_) * 4u, vPlus + df);
        store4(rn + (t & maskN_) * 4u, vMin + df);
        ys_ = leak * ys_ + Tv * (w + df);
        t_ = t + 1u;

        // ---- damper ramp (felt descending / lifting) and its loop loss
        if (damperTarget_ != damper_) {
            if (damperTarget_ > damper_) damper_ = std::min(damperTarget_, damper_ + damperRateDown_);
            else damper_ = std::max(damperTarget_, damper_ - damperRateUp_);
            dampMul_ = 1.f - damper_ * damper_ * (1.f - dampLoopMin_);
        }
        // ---- output
        gain_ += gStep;
        float g = gain_;
        if (fading_) {
            fade_ -= fadeStep_;
            if (fade_ <= 0.f) { fade_ = 0.f; }
            g *= fade_ * fade_;
        }
        const float o = out * g;
        zoneA[i] += o * wA;
        zoneB[i] += o * wB;
        if (hamState_ != kHamIdle || Ftot_ != 0.0) {
            const float F = (float)Ftot_;
            bus.thock[i] += (F - prevF_) * s_.thock * g;
            prevF_ = F;
        } else if (prevF_ != 0.f) {
            bus.thock[i] -= prevF_ * s_.thock * g;
            prevF_ = 0.f;
        }
        dcOut_ += dcK_ * (o - dcOut_);  // the loop's (inaudible) DC mode must not keep the voice alive
        acc += (o - dcOut_) * (o - dcOut_);
        const float ay = std::fabs(ys_[0]);
        peak = std::max(peak, ay);
    }
    gain_ = gainTarget_;
    // mean square of the waves over about a period (strain, for the glide), displacement envelope, level
    {
        const float per = std::max((float)n, fs_ / std::max(1.f, s_.f1[0]));
        const float k = 1.f - std::exp(-(float)n / per);
        waveMs_ += k * (waveSq / (float)n - waveMs_);
    }
    ysPeak_ = std::max(peak, ysPeak_ * std::exp(-(float)n / (0.05f * fs_)));
    const float rms = std::sqrt(acc / (float)n);
    level_ = std::max(rms, level_ * 0.9f);
    if (fading_ && fade_ <= 0.f) { reset(); return; }
    // flush denormals in the filter states once per block
    if (rms < 1e-7f && hamState_ == kHamIdle) {
        if (++quiet_ > (int)(0.05f * fs_ / (float)n)) {
            reset();
            return;
        }
    } else {
        quiet_ = 0;
    }
    // below -120 dBFS for 4 s: nothing audible is left
    if (rms < 1e-6f && hamState_ == kHamIdle) {
        if (++faint_ > (int)(4.f * fs_ / (float)n)) {
            reset();
            return;
        }
    } else {
        faint_ = 0;
    }
    if (!std::isfinite(rms)) reset();
}

}  // namespace piano
}  // namespace pnb
