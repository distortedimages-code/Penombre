// Penombre — "Strings" engine: digital waveguide strings (see Waveguide.h).
#include "Waveguide.h"

#include <algorithm>

namespace pnb {
namespace strings {

Loss designLoss(float G0, float w0, float G1, float w1) {
    Loss l;
    G0 = clampf(G0, 0.f, 0.99999f);
    G1 = clampf(G1, 0.f, G0);
    const float c0 = std::cos(w0), c1 = std::cos(w1);
    const float r = G0 > 0.f ? (G1 / G0) * (G1 / G0) : 1.f;
    float p = 0.f;
    if (r < 0.99999f && c0 > c1) {
        const float A = (c0 - r * c1) / (1.f - r);
        p = A > 1.f ? A - std::sqrt(A * A - 1.f) : 0.f;
    }
    p = clampf(p, 0.f, 0.92f);
    l.p = p;
    l.g = G0 * std::sqrt(std::max(1e-9f, 1.f - 2.f * p * c0 + p * p)) / (1.f - p);
    l.g = std::min(l.g, 0.99995f);
    return l;
}

// ===========================================================================
void BowedWG::attach(float* mem, int lineSize) {
    lineSize_ = lineSize;
    lb_.attach(mem, lineSize);
    ln_.attach(mem + lineSize, lineSize);
    tb_.attach(mem + 2 * lineSize, lineSize);
    tn_.attach(mem + 3 * lineSize, lineSize);
}

void BowedWG::prepare(float fs) {
    fs_ = fs;
    kT_ = 1.f - std::exp(-1.f / (s_.thermTau * fs_));
    kN_ = 1.f - std::exp(-kTwoPi * s_.noiseHz / fs_);
    clear();
}

void BowedWG::clear() {
    lb_.clear(); ln_.clear(); tb_.clear(); tn_.clear();
    ya_ = yn_ = 0.f;
    vb_ = F_ = nzA_ = 0.f;
    T_ = 0.f; nl_ = 0.f;
    hairY_ = 0.f;
    stuck_ = true;
    clock_ = 0.0;
    slips_ = 0;
    for (double& o : onset_) o = -1e9;
}

void BowedWG::setup(const BowedSetup& s) {
    s_ = s;
    Y_ = 0.5f / std::max(s.Z, 1e-4f);
    Ytot_ = Y_ * (1.f + (s.torsion ? s.torsRho : 0.f));
    Zt_ = 1.f / Ytot_;
    lossT_ = s.loss;
    kT_ = 1.f - std::exp(-1.f / (std::max(s.thermTau, 1e-5f) * fs_));
    kN_ = 1.f - std::exp(-kTwoPi * clampf(s.noiseHz, 50.f, 0.45f * fs_) / fs_);
}

void BowedWG::computeDelays(float period, float beta, float& dA, float& dN, float& tA, float& tN) {
    const float P = clampf(period, 8.f, (float)lineSize_ - 8.f);
    // phase delay of the reflection at f0 (cached: it changes slowly with the pitch)
    if (loss_.p != pdP_ || std::fabs(P - pdPeriod_) > 0.002f * P) {
        pdP_ = loss_.p;
        pdPeriod_ = P;
        pd_ = onePoleDelay(loss_.p, kTwoPi / P);
    }
    const float pd = pd_;
    beta = clampf(beta, 0.005f, 0.5f);
    dA = std::max(2.05f, beta * P - pd);
    dN = P - 2.f * pd - dA;
    if (dN < 2.05f) { dN = 2.05f; dA = std::max(2.05f, P - 2.f * pd - dN); }
    const float r = std::max(s_.torsRatio, 1.f);
    tA = std::max(1.05f, (dA + pd) / r);
    tN = std::max(1.05f, (dN + pd) / r);
}

void BowedWG::setGeometry(float period, float beta, bool jump) {
    period_ = period;
    beta_ = beta;
    if (jump) {
        loss_ = lossT_;
        computeDelays(period, beta, dA_, dN_, tA_, tN_);
    }
}

float BowedWG::energy() const {
    double e = 0.0;
    const int nA = std::min(lineSize_, (int)dA_ + 3), nN = std::min(lineSize_, (int)dN_ + 3);
    for (int k = 1; k <= nA; ++k) e += (double)lb_.tap(k) * lb_.tap(k);
    for (int k = 1; k <= nN; ++k) e += (double)ln_.tap(k) * ln_.tap(k);
    return (float)e;
}

float BowedWG::slipPeriod(int k, float expected) const {
    k = std::max(1, std::min(k, 8));
    if (slips_ < (unsigned)k + 1u) return 0.f;
    const unsigned last = slips_ - 1u;
    for (int i = 0; i < k; ++i) {
        const double a = onset_[(last - (unsigned)i) % 9u], b = onset_[(last - (unsigned)i - 1u) % 9u];
        const double iv = a - b;
        if (iv < 0.8 * expected || iv > 1.2 * expected) return 0.f;
    }
    if (clock_ - onset_[last % 9u] > 1.5 * expected) return 0.f;  // stale
    return (float)((onset_[last % 9u] - onset_[(last - (unsigned)k) % 9u]) / (double)k);
}

void BowedWG::process(int n, float vb1, float F1, float nz1, const float* ext, float* out) {
    if (n <= 0) return;
    run(n, vb1, F1, nz1, ext, out);
}

namespace {
/// Friction at one contact (closed form, hysteresis). Returns the force on the string; updates stuck and the
/// frictional power.
inline float frictionSolve(float vh, float vb, float Fe, float Zt, float Ytot, float muS, float muD, float v0, bool& stuck,
                           bool& onset, float& power) {
    onset = false;
    power = 0.f;
    if (Fe <= 1e-7f) { stuck = false; return 0.f; }
    const float dvh = vh - vb;
    const float fs = -dvh * Zt;
    if (stuck && std::fabs(fs) <= Fe * muS) return fs;
    const float a = std::fabs(dvh);
    const float c = Ytot * Fe;
    const float B = a - v0 - c * muD;
    const float C = v0 * (a - c * muS);
    const float disc = B * B + 4.f * C;
    if (disc >= 0.f && (C > 0.f || B > 0.f)) {
        const float u = 0.5f * (B + std::sqrt(disc));
        if (u > 0.f) {
            const float mag = Fe * (muD + (muS - muD) * v0 / (v0 + u));
            onset = stuck;
            stuck = false;
            power = mag * u;
            return dvh > 0.f ? -mag : mag;
        }
    }
    stuck = true;
    return fs;
}
}  // namespace

void BowedWG::run(int n, float vb1, float F1, float nz1, const float* ext, float* out) {
    // ramps
    const Loss l0 = loss_;
    loss_ = lossT_;
    float dA1, dN1, tA1, tN1;
    computeDelays(period_, beta_, dA1, dN1, tA1, tN1);
    const float inv = 1.f / (float)n;
    const float ddA = (dA1 - dA_) * inv, ddN = (dN1 - dN_) * inv;
    const float dtA = (tA1 - tA_) * inv, dtN = (tN1 - tN_) * inv;
    const float dvb = (vb1 - vb_) * inv, dF = (std::max(0.f, F1) - F_) * inv, dnz = (nz1 - nzA_) * inv;
    const float dg = (loss_.g - l0.g) * inv, dp = (loss_.p - l0.p) * inv;
    float g = l0.g, p = l0.p;
    float dA = dA_, dN = dN_, tA = tA_, tN = tN_, vb = vb_, F = F_, nzA = nzA_;
    float ya = ya_, yn = yn_, T = T_, nl = nl_;
    bool stuck = stuck_;
    const float Y = Y_, Z = s_.Z;
    const bool tors = s_.torsion;
    const bool cubic = s_.cubic;
    // bow hair in series with the contact (massless tip): the friction sees the bow moving at vb + K y / R through
    // the extra admittance 1 / R; the hair deflection y relaxes as dy/dt = (f - K y) / R
    const bool hair = s_.hairK > 0.f;
    const float Ytot = Ytot_ + (hair ? 1.f / s_.hairR : 0.f), Zt = 1.f / Ytot;
    const float hK = s_.hairK, hInvR = 1.f / s_.hairR;
    const float hE = hair ? std::exp(-hK * hInvR / fs_) : 0.f;
    const float hC = hair ? (1.f - hE) / hK : 0.f;
    float hy = hairY_;
    const float rho = s_.torsRho, gt = s_.torsG;
    const float muS = s_.muS, muD = s_.muD, v0 = s_.v0;
    const float th = s_.thermal, kT = kT_, invPref = 1.f / std::max(s_.pRef, 1e-6f);
    const float kN = kN_, nzNorm = std::sqrt(6.f / std::max(kN_, 1e-4f));
    float soft = 1.f - th * T / (1.f + T);
    for (int i = 0; i < n; ++i) {
        dA += ddA; dN += ddN; vb += dvb; F += dF; nzA += dnz; g += dg; p += dp;
        const float xa = cubic ? lb_.readCubic(dA) : lb_.readLinear(dA);
        const float xn = cubic ? ln_.readCubic(dN) : ln_.readLinear(dN);
        ya = p * ya + (1.f - p) * xa;
        yn = p * yn + (1.f - p) * xn;
        const float ra = -g * ya, rn = -g * yn;
        // rosin noise (band-limited), thermal softening
        nl += kN * (nz_.next() - nl);
        if ((i & 7) == 0) soft = 1.f - th * T / (1.f + T);  // the contact temperature moves slowly (~1 ms)
        const float m = (1.f + nzA * nzNorm * nl) * soft;
        bool onset;
        float pw;
        {
            float vh = ra + rn;
            float rta = 0.f, rtn = 0.f;
            if (tors) {
                tA += dtA; tN += dtN;
                rta = -gt * tb_.readLinear(tA);
                rtn = -gt * tn_.readLinear(tN);
                vh += rta + rtn;
            }
            const float vbe = hair ? vb + hK * hy * hInvR : vb;
            float f = frictionSolve(vh, vbe, F * m, Zt, Ytot, muS, muD, v0, stuck, onset, pw);
            if (hair) hy = hy * hE + f * hC;
            if (onset) { onset_[slips_ % 9u] = clock_ + (double)i; ++slips_; }
            T += kT * (pw * invPref - T);
            if (ext) f += ext[i];
            const float inj = f * Y;
            lb_.write(rn + inj);
            ln_.write(ra + inj);
            if (tors) {
                const float it = inj * rho;
                tb_.write(rtn + it);
                tn_.write(rta + it);
            }
        }
        out[i] += Z * (xa - ra);
    }
    dA_ = dA1; dN_ = dN1; tA_ = tA1; tN_ = tN1;
    vb_ = vb1; F_ = std::max(0.f, F1); nzA_ = nz1;
    ya_ = flushDenorm(ya); yn_ = flushDenorm(yn);
    T_ = T; nl_ = nl;
    hairY_ = flushDenorm(hy);
    stuck_ = stuck;
    clock_ += (double)n;
    minP_ = std::min(minP_, period_);
}

// ===========================================================================
void PluckedSDL::attach(float* mem, int lineSize) {
    lineSize_ = lineSize;
    lv_.attach(mem, lineSize);
    lh_.attach(mem + lineSize, lineSize);
}

void PluckedSDL::prepare(float fs) {
    fs_ = fs;
    clear();
}

void PluckedSDL::clear() {
    lv_.clear(); lh_.clear();
    yv_ = yh_ = 0.f;
    exT_ = 1e9f;
    exAmp_ = 0.f;
    nzAmp_ = 0.f;
    nzLp_ = nzHp_ = 0.f;
    env_ = 0.f;
    glideNow_ = 0.f;
    damp_ = dampT_ = 1.f;
}

void PluckedSDL::setup(const PluckSetup& s) { s_ = s; }

void PluckedSDL::setPeriod(float period, bool jump) {
    period_ = clampf(period, 6.f, (float)lineSize_ - 8.f);
    if (jump) {
        // the two polarisations straddle the played pitch (their beat is centred on it)
        const float P = period_ / std::sqrt(s_.detune);
        dV_ = std::max(2.05f, P - onePoleDelay(s_.lossV.p, kTwoPi / P));
        const float Ph = std::min(P * s_.detune, (float)lineSize_ - 8.f);
        dH_ = std::max(2.05f, Ph - onePoleDelay(s_.lossH.p, kTwoPi / Ph));
    }
}

void PluckedSDL::pluck(float amp, float beta, float release, float angle, float noise, uint32_t seed, float keep) {
    if (keep < 0.999f) {
        lv_.scale(keep);
        lh_.scale(keep);
        yv_ *= keep;
        yh_ *= keep;
    }
    nz_.s = seed * 2654435761u + 777u;
    exT_ = 0.f;
    exW_ = std::max(1.f, release * fs_);
    exComb_ = clampf(beta, 0.01f, 0.5f) * period_;
    exAmp_ = amp;
    exV_ = std::sin(angle);
    exH_ = std::cos(angle);
    nzAmp_ = noise * amp * 0.6f / std::sqrt(std::max(exW_, 1.f));
    nzDec_ = std::exp(-1.f / (0.0012f * fs_));
    amp0_ = 0.f;  // the envelope's peak after this pluck becomes the reference of the tension modulation
}

float PluckedSDL::energy() const {
    double e = 0.0;
    const int nn = std::min(lineSize_, (int)dV_ + 3);
    for (int k = 1; k <= nn; ++k) e += (double)lv_.tap(k) * lv_.tap(k) + (double)lh_.tap(k) * lh_.tap(k);
    return (float)e;
}

void PluckedSDL::process(int n, float* out) {
    if (n <= 0) return;
    // tension modulation: louder = sharper (relative to the energy at the pluck)
    const float rel = amp0_ > 1e-20f ? clampf(env_ / amp0_, 0.f, 1.f) : 0.f;
    glideNow_ = s_.glide * rel;
    const float P = period_ / (1.f + glideNow_) / std::sqrt(s_.detune);
    const float dV1 = std::max(2.05f, P - onePoleDelay(s_.lossV.p, kTwoPi / P));
    const float Ph = std::min(P * s_.detune, (float)lineSize_ - 8.f);
    const float dH1 = std::max(2.05f, Ph - onePoleDelay(s_.lossH.p, kTwoPi / Ph));
    const float inv = 1.f / (float)n;
    const float ddV = (dV1 - dV_) * inv, ddH = (dH1 - dH_) * inv, ddmp = (dampT_ - damp_) * inv;
    float dV = dV_, dH = dH_, dmp = damp_;
    float yv = yv_, yh = yh_;
    const float gv = s_.lossV.g, pv = s_.lossV.p, gh = s_.lossH.g, ph = s_.lossH.p, oh = s_.outH;
    float e2 = 0.f;
    const bool exciting = exT_ < exComb_ + exW_ + 2.f || nzAmp_ > 1e-7f;
    for (int i = 0; i < n; ++i) {
        dV += ddV; dH += ddH; dmp += ddmp;
        float e = 0.f;
        if (exciting) {
            const float t = exT_;
            const float w = exW_;
            if (t < w) e += (1.f - std::cos(kTwoPi * t / w)) / w;
            const float t2 = t - exComb_;
            if (t2 >= 0.f && t2 < w) e -= (1.f - std::cos(kTwoPi * t2 / w)) / w;
            e *= exAmp_;
            if (nzAmp_ > 1e-7f) {
                const float wn = nz_.next() * nzAmp_;
                nzLp_ += 0.35f * (wn - nzLp_);
                e += wn - nzLp_;
                nzAmp_ *= nzDec_;
            }
            exT_ += 1.f;
        }
        const float xv = lv_.readCubic(dV);
        const float xh = lh_.readCubic(dH);
        yv = pv * yv + (1.f - pv) * xv;
        yh = ph * yh + (1.f - ph) * xh;
        const float v = gv * dmp * yv + e * exV_;
        const float h = gh * dmp * yh + e * exH_;
        lv_.write(v);
        lh_.write(h);
        out[i] += v + oh * h;
        e2 += v * v + h * h;
    }
    dV_ = dV1; dH_ = dH1; damp_ = dampT_;
    yv_ = flushDenorm(yv); yh_ = flushDenorm(yh);
    if (exT_ > exComb_ + exW_ + 2.f && nzAmp_ < 1e-7f) nzAmp_ = 0.f;
    // envelope (mean square over about a period) for the tension modulation
    const float ms = e2 * inv;
    const float a = std::min(1.f, (float)n / std::max(period_, 1.f));
    env_ += a * (ms - env_);
    amp0_ = std::max(amp0_, env_);
}

}  // namespace strings
}  // namespace pnb
