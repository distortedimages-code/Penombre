// Penombre — Voices: glottis, articulation and Kelly-Lochbaum tract. See VoicesModel.h and docs/voices/README.md.
#include "VoicesModel.h"

#include <algorithm>
#include <cmath>
#include <complex>

namespace pnb {
namespace voices {

namespace {

// 64-point natural-log area tables, [class * 6 + vowel], fitted by tests/engines/voices/fit_areas.py
const float kAreas[kNumClasses * kNumVowels][kDense] = {
#include "VoicesAreas.inc"
};

constexpr float kLength[kNumClasses] = {17.8f, 15.1f, 13.9f};   // must match fit_areas.py
constexpr float kNasalLen[kNumClasses] = {11.0f, 9.6f, 8.4f};    // velum to nostrils (Dang, Honda & Suzuki 1994)
constexpr float kAreaScale[kNumClasses] = {1.f, 0.78f, 0.62f};   // cross-section scale (fit_areas.py prototypes)
constexpr float kVelumMax[kNumClasses] = {1.1f, 0.85f, 0.65f};   // velopharyngeal port fully open (cm^2)
constexpr float kOralB0 = 22.f;      // wall + viscous bandwidth (Hz) of a 3 cm^2 duct (as fit_areas.py)
constexpr float kNasalB0 = 140.f;    // the nasal cavities: large, convoluted surface (turbinates) -> heavy losses
constexpr float kMinArea = 0.0025f;  // a "closed" constriction still leaks a little
constexpr float kVelumU = 0.52f;     // coupling of the nasal tract, fraction of the oral tube from the glottis

// circular vowel line of the engine: A O Ou U I E (A)
constexpr int kOrder[7] = {kTA, kTO, kTOu, kTU, kTI, kTE, kTA};

// nasal tract (velum -> nostrils), normalised position / area (cm^2, men), after the MRI study of Dang, Honda &
// Suzuki (1994): narrow nasopharynx, wide nasal cavity proper (both passages), narrower nostrils
constexpr float kNasalU[7] = {0.f, 0.12f, 0.3f, 0.5f, 0.7f, 0.88f, 1.f};
constexpr float kNasalA[7] = {1.2f, 1.9f, 3.2f, 3.8f, 3.0f, 1.3f, 0.6f};

inline float smoothstep(float a, float b, float x) {
    const float t = clampf((x - a) / (b - a), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}
/// Smooth window: 1 inside [c - h, c + h], raised-cosine shoulders of width h.
inline float window(float u, float c, float h) {
    const float d = std::fabs(u - c);
    if (d <= h) return 1.f;
    if (d >= 2.f * h) return 0.f;
    return 0.5f + 0.5f * std::cos(kPi * (d - h) / h);
}

inline float sectionMu(float A, float fs, float b0, float scale) {
    float b = b0 * std::sqrt(3.f / std::max(A, 1e-4f));
    b = clampf(b, 0.6f * b0, 3.f * b0) * scale;
    const float x = kPi * b / fs;  // < 0.03: exp(-x) to third order (relative error < 1e-7)
    return 1.f - x * (1.f - x * (0.5f - x * (1.f / 6.f)));
}
/// cos(k pi u) on the 64 table points (per-note articulatory variation)
struct CosBasis {
    float c[3][kDense];
    CosBasis() {
        for (int k = 0; k < 3; ++k)
            for (int j = 0; j < kDense; ++j) c[k][j] = std::cos((float)(k + 1) * kPi * (float)j / (float)(kDense - 1));
    }
};
const CosBasis kCos;
inline float lipPole(float A, float fs) {
    const float radius = std::sqrt(std::max(A, 0.05f) / kPi);
    const float fc = std::min(kSoundSpeed / (kTwoPi * radius), 0.45f * fs);
    return std::exp(-kTwoPi * fc / fs);
}

// ---------------------------------------------------------------------------------------------------------------
// Static tables: LF shapes, nominal F1, overtone resonances. Built once (first call, from prepare()).
constexpr int kLfN = 121;
constexpr float kRdMin = 0.3f, kRdMax = 2.7f;
constexpr int kOtN = 33;

struct Tables {
    LfShape lf[kLfN];
    float f1[kNumClasses][kNumVowels];
    float ot[kNumClasses][kOtN];
    Tables();
};

LfShape solveLf(double rd) {
    // Fant (1995): Rd -> Ra, Rk, Rg  (Rd = (1/0.11)(0.5 + 1.2 Rk)(Rk / (4 Rg) + Ra))
    const double rap = (-1.0 + 4.8 * rd) / 100.0;
    const double rkp = (22.4 + 11.8 * rd) / 100.0;
    const double rgp = rkp / (4.0 * (0.11 * rd / (0.5 + 1.2 * rkp) - rap));
    double tp = 1.0 / (2.0 * rgp), te = tp * (1.0 + rkp), ta = std::max(rap, 0.003);
    te = std::min(te, 0.97);
    ta = std::min(ta, 0.6 * (1.0 - te));
    // return phase: eps * ta = 1 - exp(-eps (1 - te))
    double eps = 1.0 / ta;
    for (int it = 0; it < 60; ++it) {
        const double ex = std::exp(-eps * (1.0 - te));
        const double f = eps * ta - 1.0 + ex, d = ta - (1.0 - te) * ex;
        const double step = f / d;
        eps -= step;
        if (std::fabs(step) < 1e-12 * eps) break;
    }
    const double ex = std::exp(-eps * (1.0 - te));
    const double i2 = -(1.0 / (eps * ta)) * ((1.0 - ex) / eps - (1.0 - te) * ex);
    const double wg = kPiD / tp, s = std::sin(wg * te), c = std::cos(wg * te);
    auto net = [&](double a) {  // net flow over the period for growth a (zero for the LF pulse)
        const double e0 = -1.0 / (std::exp(a * te) * s);
        const double i1 = e0 * (std::exp(a * te) * (a * s - wg * c) + wg) / (a * a + wg * wg);
        return i1 + i2;
    };
    double lo = -60.0, hi = 400.0;
    while (net(lo) < 0.0 && lo > -2000.0) lo *= 2.0;
    for (int it = 0; it < 200; ++it) {
        const double m = 0.5 * (lo + hi);
        if (net(m) > 0.0) lo = m;
        else hi = m;
    }
    const double a = 0.5 * (lo + hi);
    const double e0 = -1.0 / (std::exp(a * te) * s);
    LfShape r;
    r.tp = (float)tp;
    r.te = (float)te;
    r.ta = (float)ta;
    r.alpha = (float)a;
    r.eps = (float)eps;
    r.e0 = (float)e0;
    r.up = (float)(e0 * wg * (std::exp(a * tp) + 1.0) / (a * a + wg * wg));
    return r;
}

const Tables& tables() {
    static const Tables t;
    return t;
}

}  // namespace

// ---------------------------------------------------------------------------------------------------------------
float classLength(int cls) { return kLength[std::max(0, std::min(cls, kNumClasses - 1))]; }
float nasalLength(int cls) { return kNasalLen[std::max(0, std::min(cls, kNumClasses - 1))]; }
const float* areaTable(int cls, int vowel) {
    cls = std::max(0, std::min(cls, kNumClasses - 1));
    vowel = std::max(0, std::min(vowel, kNumVowels - 1));
    return kAreas[cls * kNumVowels + vowel];
}

void vowelPair(float pos, int& v0, int& v1, float& t) {
    pos = std::fmod(pos, 6.f);
    if (pos < 0.f) pos += 6.f;
    int i = (int)pos;
    if (i > 5) i = 5;
    t = pos - (float)i;
    v0 = kOrder[i];
    v1 = kOrder[i + 1];
}

LfShape lfShape(float rd) {
    const Tables& T = tables();
    const float x = (clampf(rd, kRdMin, kRdMax) - kRdMin) / (kRdMax - kRdMin) * (float)(kLfN - 1);
    const int i = std::min((int)x, kLfN - 2);
    const float f = x - (float)i;
    const LfShape& a = T.lf[i];
    const LfShape& b = T.lf[i + 1];
    LfShape r;
    r.tp = a.tp + f * (b.tp - a.tp);
    r.te = a.te + f * (b.te - a.te);
    r.ta = a.ta + f * (b.ta - a.ta);
    r.alpha = a.alpha + f * (b.alpha - a.alpha);
    r.eps = a.eps + f * (b.eps - a.eps);
    r.e0 = a.e0 + f * (b.e0 - a.e0);
    r.up = a.up + f * (b.up - a.up);
    return r;
}

void initTables() { (void)tables(); }

// ---------------------------------------------------------------------------------------------------------------
void Glottis::startPeriod(float periodSamples, float rd, float eeAmp, float t0) {
    const LfShape s = lfShape(rd);
    T = std::max(periodSamples, 4.f);
    tp = s.tp * T;
    te = s.te * T;
    ta = s.ta * T;
    const float a = s.alpha / T, w = kPi / tp;
    const float g = std::exp(a);
    rotRe = g * std::cos(w);
    rotIm = g * std::sin(w);
    t0 = clampf(t0, 0.f, 1.f);
    // the recursion multiplies before reading: z = e^{(a + jw)(t0 - 1)}, so that the first sample is e^{(a + jw) t0}
    const float gm = std::exp(a * (t0 - 1.f));
    zRe = gm * std::cos(w * (t0 - 1.f));
    zIm = gm * std::sin(w * (t0 - 1.f));
    ee = eeAmp;
    e0 = s.e0 * eeAmp;
    retEps = s.eps / T;
    q = std::exp(-retEps);
    yEnd = std::exp(-retEps * (T - te));
    retK = eeAmp / (retEps * ta);
    open = true;
    t = t0;
    flow = 0.f;
    flowScale = 1.f;
    upInv = 1.f / std::max(s.up * std::max(eeAmp, 1e-6f) * T, 1e-9f);
}

// ---------------------------------------------------------------------------------------------------------------
int velumIndex(int N) { return std::max(2, std::min(N - 2, (int)std::lround(kVelumU * (float)N))); }

float buildAreas(int cls, const Articulation& a, int N, float* areas) {
    cls = std::max(0, std::min(cls, kNumClasses - 1));
    N = std::max(4, std::min(N, kMaxN));
    int v0, v1;
    float t;
    vowelPair(a.vowel, v0, v1, t);
    const float* T0 = areaTable(cls, v0);
    const float* T1 = areaTable(cls, v1);
    const float* TA = areaTable(cls, kTA);
    float d[kDense + 1];
    // jaw 0..1: the tract moves towards the open A (fully in the mouth, partly in the pharynx); 1..1.5: the mouth
    // opens wider than for A (high sopranos keep F1 above f0 up to about C6, Joliveau, Smith & Wolfe 2004)
    const float jaw = clampf(a.jaw, 0.f, 1.f), jawOpen = clampf(a.jaw - 1.f, 0.f, 0.5f);
    const bool micro = a.micro[0] != 0.f || a.micro[1] != 0.f || a.micro[2] != 0.f;
    for (int j = 0; j < kDense; ++j) {
        const float u = (float)j / (float)(kDense - 1);
        float x = T0[j] + t * (T1[j] - T0[j]);
        if (jaw > 0.f) x += jaw * (0.35f + 0.65f * smoothstep(0.3f, 0.6f, u)) * (TA[j] - x);
        if (jawOpen > 0.f) x += 2.4f * jawOpen * smoothstep(0.55f, 0.8f, u);
        if (micro) x += a.micro[0] * kCos.c[0][j] + a.micro[1] * kCos.c[1][j] + a.micro[2] * kCos.c[2][j];
        d[j] = x;
    }
    d[kDense] = d[kDense - 1];
    // sample into N sections: geometric mean of 4 sub-points (as fit_areas.py)
    const float invN = 1.f / (float)N;
    for (int i = 0; i < N; ++i) {
        float acc = 0.f;
        for (int s = 0; s < 4; ++s) {
            const float pos = ((float)i + ((float)s + 0.5f) * 0.25f) * invN * (float)(kDense - 1);
            const int j = std::min((int)pos, kDense - 1);
            const float f = pos - (float)j;
            acc += d[j] + f * (d[j + 1] - d[j]);
        }
        areas[i] = std::exp(0.25f * acc);
    }
    // articulators, in the section domain
    const float sc = kAreaScale[cls];
    const float ring = clampf(a.ring, 0.f, 1.f);
    const float ot = clampf(a.overtone, 0.f, 1.f);
    const float lips = clampf(a.lips, 0.f, 1.f), tip = clampf(a.tip, 0.f, 1.f), dor = clampf(a.dorsum, 0.f, 1.f);
    for (int i = 0; i < N; ++i) {
        const float u = ((float)i + 0.5f) * invN;
        float A = areas[i];
        if (ring > 0.f) {
            // Sundberg (1974): an epilarynx tube narrower than 1/6 of the pharynx above it resonates on its own near
            // 3 kHz and clusters F3-F5 (singer's formant); the lowered larynx widens the lower pharynx
            if (u < 0.13f) {
                const float epi = 0.26f * sc;
                const float w = 1.f - smoothstep(0.1f, 0.13f, u);
                A = std::exp(std::log(A) + ring * w * (std::log(std::min(A, epi)) - std::log(A)));
            } else if (u < 0.45f) {
                const float wide = 2.2f * sc;
                const float w = window(u, 0.26f, 0.08f);
                A = std::exp(std::log(A) + ring * w * (std::log(std::max(A, wide)) - std::log(A)));
            }
        }
        if (ot > 0.f) {
            // khöömei (Bloothooft et al. 1992; Adachi & Yamada 1999): a narrow tongue constriction decouples a front
            // cavity closed by a small lip opening; its Helmholtz resonance is sharp and the singer tunes it to one
            // harmonic by moving the constriction (otPos 0 = back: large cavity, low resonance .. 1 = front)
            const float m = clampf(a.otPos, 0.f, 1.f);
            const float uc = 0.58f + 0.24f * m;
            float target = 0.f, w = 0.f;
            if (u >= 0.935f) {
                target = (0.065f + 0.235f * m) * sc;  // the lips close further for the low overtones (f ~ sqrt(A))
                w = 1.f;
            } else if (u > uc + 0.03f) {
                target = 2.6f * sc;
                w = smoothstep(uc + 0.03f, uc + 0.05f, u);
            }
            const float wc = window(u, uc, 0.025f);
            if (wc > w) {
                target = 0.16f * sc;
                w = wc;
            }
            if (w > 0.f) A = std::exp(std::log(A) + ot * w * (std::log(target) - std::log(A)));
        }
        if (lips > 0.f) {
            const float w = window(u, 0.952f, 0.014f);
            const float c = 1.f - lips * w;
            A *= c * c;
        }
        if (tip > 0.f) {
            const float w = window(u, 0.86f, 0.022f);
            const float c = 1.f - tip * w;
            A *= c * c;
        }
        if (dor > 0.f) {
            const float w = window(u, 0.66f, 0.035f);
            const float c = 1.f - dor * w;
            A *= c * c;
        }
        areas[i] = clampf(A, kMinArea, 14.f);
    }
    return clampf(a.velum, 0.f, 1.f) * kVelumMax[cls];
}

void buildNasal(int cls, int M, float* areas) {
    cls = std::max(0, std::min(cls, kNumClasses - 1));
    for (int i = 0; i < M; ++i) {
        const float u = ((float)i + 0.5f) / (float)M;
        int j = 0;
        while (j < 5 && kNasalU[j + 1] < u) ++j;
        const float f = (u - kNasalU[j]) / (kNasalU[j + 1] - kNasalU[j]);
        areas[i] = (kNasalA[j] + f * (kNasalA[j + 1] - kNasalA[j])) * kAreaScale[cls];
    }
}

// ---------------------------------------------------------------------------------------------------------------
void Tract::init(float fsTract, int N, int nasalN, int cls) {
    fs_ = fsTract;
    N_ = std::max(4, std::min(N, kMaxN));
    M_ = std::max(4, std::min(nasalN, kMaxNasal));
    cls_ = std::max(0, std::min(cls, kNumClasses - 1));
    v_ = velumIndex(N_);
    buildNasal(cls_, M_, An_);
    for (int j = 1; j < M_; ++j) kn_[j] = (An_[j - 1] - An_[j]) / (An_[j - 1] + An_[j]);
    for (int j = 0; j < M_; ++j) mun_[j] = sectionMu(An_[j], fs_, kNasalB0, 1.f);
    nosA_ = lipPole(An_[M_ - 1], fs_);
    clear();
    for (int i = 0; i < kMaxN + 4; ++i) {
        k_[i] = kT_[i] = 0.f;
        dk_[i] = 0.f;
        mu_[i] = 0.999f;
        A_[i] = Aprev_[i] = 3.f;
    }
    rampLeft_ = 0;
    rampLen_ = 1;
    vel_ = velT_ = velStart_ = 0.f;
    aIn_ = aInT_ = 1.f / 3.f;
    aOut_ = aOutT_ = 3.f;
    lipA_ = lipPole(3.f, fs_);
    noseOn_ = false;
    noseIdle_ = 0;
    fresh_ = true;
}

void Tract::clear() {
    for (int b = 0; b < 2; ++b) {
        for (int i = 0; i < kMaxN + 4; ++i) R_[b][i] = L_[b][i] = 0.f;
        for (int i = 0; i < kMaxNasal + 4; ++i) NR_[b][i] = NL_[b][i] = 0.f;
    }
    lipLp_ = nosLp_ = 0.f;
}

void Tract::computeMu(const float* areas, float* mu, int n, float bandwidth, float lossScale, bool frontScale) {
    for (int i = 0; i < n; ++i) {
        const float u = ((float)i + 0.5f) / (float)n;
        const float s = (frontScale && u > 0.5f) ? lossScale : 1.f;
        mu[i] = sectionMu(areas[i], fs_, bandwidth, s);
    }
}

void Tract::setAreas(const float* oral, float velumArea, float lossScale, int ramp) {
    ramp = std::max(1, ramp);
    // the losses vary slowly with the areas: they are simply replaced (a step of ~1e-4 per section is inaudible)
    computeMu(oral, mu_, N_, kOralB0, lossScale, true);
    // finish the previous ramp where it stands (its current values are the new start)
    for (int i = 0; i < N_; ++i) Aprev_[i] = rampLeft_ > 0 ? Aprev_[i] + (A_[i] - Aprev_[i]) * (1.f - (float)rampLeft_ / (float)rampLen_) : A_[i];
    velStart_ = vel_;
    const float inv = 1.f / (float)ramp;
    for (int j = 1; j < N_; ++j) {
        const float kt = (oral[j - 1] - oral[j]) / (oral[j - 1] + oral[j]);
        kT_[j] = kt;
        dk_[j] = (kt - k_[j]) * inv;
    }
    for (int i = 0; i < N_; ++i) A_[i] = oral[i];
    velT_ = std::max(0.f, velumArea);
    aInT_ = 1.f / oral[0];
    aOutT_ = oral[N_ - 1];
    lipA_ = lipPole(oral[N_ - 1], fs_);
    rampLeft_ = ramp;
    rampLen_ = ramp;
    if (fresh_) {  // a new voice: no glide from the defaults
        fresh_ = false;
        for (int j = 1; j < N_; ++j) {
            k_[j] = kT_[j];
            dk_[j] = 0.f;
        }
        for (int i = 0; i < N_; ++i) Aprev_[i] = oral[i];
        vel_ = velStart_ = velT_;
        aIn_ = aInT_;
        aOut_ = aOutT_;
        rampLeft_ = 0;
    }
    if (velT_ > 1e-4f) {
        noseOn_ = true;
        noseIdle_ = 0;
    }
}

float Tract::energy() const {
    float e = 0.f;
    const float* R = R_[cur_];
    const float* L = L_[cur_];
    for (int i = 0; i < N_; ++i) e += R[i] * R[i] + L[i] * L[i];
    if (noseOn_)
        for (int i = 0; i < M_; ++i) e += NR_[cur_][i] * NR_[cur_][i] + NL_[cur_][i] * NL_[cur_][i];
    return e;
}

bool Tract::finite() const {
    const float e = energy();
    return std::isfinite(e) && e < 1e12f;
}

namespace {
/// The Kelly-Lochbaum junctions of one sample: all pointers distinct (restrict), so that the loop vectorises.
inline void junctions(const float* __restrict R, const float* __restrict L, float* __restrict R2, float* __restrict L2,
                      float* __restrict k, const float* __restrict dk, const float* __restrict mu, int N) {
    for (int j = 1; j < N; ++j) {
        const float kj = k[j];
        const float w = kj * (R[j - 1] - L[j]);
        R2[j] = mu[j] * (R[j - 1] + w);
        L2[j - 1] = mu[j - 1] * (L[j] + w);
        k[j] = kj + dk[j];
    }
}
}  // namespace

void Tract::render(const float* src, const float* rg, float rgConst, float* out, int n) {
    const int N = N_, M = M_, v = v_;
    float* __restrict k = k_;
    const float* __restrict dk = dk_;
    const float* __restrict mu = mu_;
    const float invRamp = 1.f / (float)rampLen_;
    // the end areas (injection, radiation) glide towards their targets (time constant ~20 samples), linearly
    // within the block
    const float sm = 1.f - std::pow(0.95f, (float)n);
    const float dIn = (aInT_ - aIn_) * sm / (float)n, dOut = (aOutT_ - aOut_) * sm / (float)n;
    for (int s = 0; s < n; ++s) {
        aIn_ += dIn;
        aOut_ += dOut;
        float* __restrict R = R_[cur_];
        float* __restrict L = L_[cur_];
        float* __restrict R2 = R_[cur_ ^ 1];
        float* __restrict L2 = L_[cur_ ^ 1];
        float frac = 1.f;  // progress of the area ramp (for the 3-port junction)
        bool endRamp = false;
        if (rampLeft_ > 0) {
            endRamp = --rampLeft_ == 0;
            frac = 1.f - (float)rampLeft_ * invRamp;
            vel_ = velStart_ + (velT_ - velStart_) * frac;
        }
        // glottis: p+ = rg p- + Z0 (1 + rg) / 2 Us
        const float g = rg ? rg[s] : rgConst;
        const float gl = g * L[0] + 0.5f * (1.f + g) * aIn_ * src[s];
        // lips: reflection -LP(z) (open pipe end, radiation grows with frequency); output = volume velocity
        lipLp_ = lipLp_ + (1.f - lipA_) * (R[N - 1] - lipLp_);
        float y = (R[N - 1] + lipLp_) * aOut_;
        const float lipRefl = -lipLp_;
        // junctions (one multiply each), propagation with losses; the reflection coefficients glide to their targets
        junctions(R, L, R2, L2, k, dk, mu, N);
        if (endRamp) {  // the ramp ends exactly on its targets
            for (int j = 1; j < N; ++j) {
                dk_[j] = 0.f;
                k[j] = kT_[j];
            }
            vel_ = velT_;
        }
        R2[0] = mu[0] * gl;
        L2[N - 1] = mu[N - 1] * lipRefl;
        if (noseOn_) {
            float* __restrict NR = NR_[cur_];
            float* __restrict NL = NL_[cur_];
            float* __restrict NR2 = NR_[cur_ ^ 1];
            float* __restrict NL2 = NL_[cur_ ^ 1];
            const float A1 = Aprev_[v - 1] + (A_[v - 1] - Aprev_[v - 1]) * frac;
            const float A2 = Aprev_[v] + (A_[v] - Aprev_[v]) * frac;
            const float An = vel_;
            // three-port (parallel) junction of pressure waves: pJ = 2 sum(A p_in) / sum(A)
            const float pJ = 2.f * (A1 * R[v - 1] + A2 * L[v] + An * NL[0]) / (A1 + A2 + An);
            R2[v] = mu[v] * (pJ - L[v]);
            L2[v - 1] = mu[v - 1] * (pJ - R[v - 1]);
            NR2[0] = mun_[0] * (pJ - NL[0]);
            // the port (nasal section 0) has the area of the velopharyngeal opening
            const float k1 = (An - An_[1]) / (An + An_[1] + 1e-9f);
            {
                const float w = k1 * (NR[0] - NL[1]);
                NR2[1] = mun_[1] * (NR[0] + w);
                NL2[0] = mun_[0] * (NL[1] + w);
            }
            for (int j = 2; j < M; ++j) {
                const float w = kn_[j] * (NR[j - 1] - NL[j]);
                NR2[j] = mun_[j] * (NR[j - 1] + w);
                NL2[j - 1] = mun_[j - 1] * (NL[j] + w);
            }
            nosLp_ = nosLp_ + (1.f - nosA_) * (NR[M - 1] - nosLp_);
            y += (NR[M - 1] + nosLp_) * An_[M - 1];
            NL2[M - 1] = mun_[M - 1] * (-nosLp_);
        }
        out[s] += y;
        cur_ ^= 1;
    }
    // the nose stops once the port is closed and its waves have died away
    if (noseOn_ && velT_ <= 1e-4f && vel_ <= 1e-4f) {
        float e = 0.f;
        for (int i = 0; i < M; ++i) e += NR_[cur_][i] * NR_[cur_][i] + NL_[cur_][i] * NL_[cur_][i];
        if (e < 1e-14f && ++noseIdle_ > 4) {
            noseOn_ = false;
            for (int b = 0; b < 2; ++b)
                for (int i = 0; i < kMaxNasal + 4; ++i) NR_[b][i] = NL_[b][i] = 0.f;
            nosLp_ = 0.f;
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------
float tubeGain(const float* areas, int N, float fsTract, float f, float lossScale) {
    using cd = std::complex<double>;
    const double w = 2.0 * kPiD * f / fsTract;
    const double a = lipPole(areas[N - 1], fsTract);
    const cd z1 = std::polar(1.0, -w);
    const cd lp = (1.0 - a) / (1.0 - a * z1);
    const cd r = -lp;
    const double ZN = 1.0 / areas[N - 1];
    cd p = ZN * (1.0 + r) / (1.0 - r), U = 1.0;
    // cosh / sinh of (a + jw), with the same w for every section: cos w, sin w once, the (tiny) loss a per section
    const double cw = std::cos(w), sw = std::sin(w);
    for (int i = N - 1; i >= 0; --i) {
        const double u = ((double)i + 0.5) / (double)N;
        const double a = -std::log((double)sectionMu(areas[i], fsTract, kOralB0, u > 0.5 ? lossScale : 1.f));
        const double ca = 1.0 + 0.5 * a * a, sa = a * (1.0 + a * a / 6.0);  // a < 0.03: cosh, sinh to 1e-9
        const cd ch(ca * cw, sa * sw), sh(sa * cw, ca * sw);
        const double Z = 1.0 / areas[i];
        const cd p2 = ch * p + Z * sh * U;
        U = sh * p / Z + ch * U;
        p = p2;
    }
    return (float)(1.0 / std::abs(U));
}

int branchZeros(const float* areas, int N, float fsTract, float* out, int maxOut, float fLo, float fHi) {
    using cd = std::complex<double>;
    const int v = velumIndex(N);
    auto zin = [&](double f) {
        const double w = 2.0 * kPiD * f / fsTract;
        const double a = lipPole(areas[N - 1], fsTract);
        const cd lp = (1.0 - a) / (1.0 - a * std::polar(1.0, -w));
        const cd r = -lp;
        cd p = (1.0 / areas[N - 1]) * (1.0 + r) / (1.0 - r), U = 1.0;
        const double cw = std::cos(w), sw = std::sin(w);
        for (int i = N - 1; i >= v; --i) {
            const double a = -std::log((double)sectionMu(areas[i], fsTract, kOralB0, 1.f));
            const double ca = 1.0 + 0.5 * a * a, sa = a * (1.0 + a * a / 6.0);
            const cd ch(ca * cw, sa * sw), sh(sa * cw, ca * sw);
            const double Z = 1.0 / areas[i];
            const cd p2 = ch * p + Z * sh * U;
            U = sh * p / Z + ch * U;
            p = p2;
        }
        return std::abs(p / U) * areas[v];  // normalised to the branch's own impedance
    };
    int count = 0;
    const double df = 5.0;
    double z0 = zin(fLo), z1 = zin(fLo + df);
    for (double f = fLo + df; f < fHi && count < maxOut; f += df) {
        const double z2 = zin(f + df);
        if (z1 < z0 && z1 <= z2) out[count++] = (float)f;
        z0 = z1;
        z1 = z2;
    }
    return count;
}

int tubeFormants(const float* areas, int N, float fsTract, float* out, int maxOut, float fLo, float fHi, float df,
                 float lossScale) {
    int count = 0;
    float m0 = std::log(tubeGain(areas, N, fsTract, fLo, lossScale));
    float m1 = std::log(tubeGain(areas, N, fsTract, fLo + df, lossScale));
    for (float f = fLo + df; f < fHi && count < maxOut; f += df) {
        const float m2 = std::log(tubeGain(areas, N, fsTract, f + df, lossScale));
        if (m1 > m0 && m1 >= m2) {
            const float den = m0 - 2.f * m1 + m2;
            const float d = den != 0.f ? 0.5f * (m0 - m2) / den : 0.f;
            out[count++] = f + d * df;
        }
        m0 = m1;
        m1 = m2;
    }
    return count;
}

namespace {
int nominalN(int cls) { return (int)std::lround(kLength[cls] * 96000.f / kSoundSpeed); }
}  // namespace

Tables::Tables() {
    for (int i = 0; i < kLfN; ++i) lf[i] = solveLf(kRdMin + (kRdMax - kRdMin) * (double)i / (double)(kLfN - 1));
    float A[kMaxN];
    for (int c = 0; c < kNumClasses; ++c) {
        const int N = nominalN(c);
        for (int v = 0; v < kNumVowels; ++v) {
            Articulation a;
            // the engine's vowel position of each table vowel
            const float pos[kNumVowels] = {0.f, 5.f, 4.f, 1.f, 2.f, 3.f};
            a.vowel = pos[v];
            buildAreas(c, a, N, A);
            float F[4];
            const int n = tubeFormants(A, N, 96000.f, F, 1, 80.f, 1600.f, 4.f);
            f1[c][v] = n > 0 ? F[0] : 500.f;
        }
        float prev = 0.f;
        for (int k = 0; k < kOtN; ++k) {
            Articulation a;
            const float m = (float)k / (float)(kOtN - 1);
            a.vowel = kOvertoneVowel;
            a.overtone = 1.f;
            a.otPos = m;
            a.ring = 0.6f;  // the overtone style's own ring
            buildAreas(c, a, N, A);
            // the focused resonance: the strongest peak between 450 and 2800 Hz
            float F[8];
            const int n = tubeFormants(A, N, 96000.f, F, 8, 450.f, 2800.f, 5.f, 0.35f);
            float best = 1000.f, bl = -1e9f;
            for (int j = 0; j < n; ++j) {
                const float g = tubeGain(A, N, 96000.f, F[j], 0.35f);
                if (g > bl) { bl = g; best = F[j]; }
            }
            best = std::max(best, prev + 1.f);  // keep it monotonic
            ot[c][k] = best;
            prev = best;
        }
    }
}

float nominalF1(int cls, int vowel) {
    return tables().f1[std::max(0, std::min(cls, kNumClasses - 1))][std::max(0, std::min(vowel, kNumVowels - 1))];
}

float overtoneResonance(int cls, float m) {
    const float* t = tables().ot[std::max(0, std::min(cls, kNumClasses - 1))];
    const float x = clampf(m, 0.f, 1.f) * (float)(kOtN - 1);
    const int i = std::min((int)x, kOtN - 2);
    return t[i] + (x - (float)i) * (t[i + 1] - t[i]);
}

float overtoneSlope(int cls, float m) {
    const float d = 0.04f;
    const float a = clampf(m - d, 0.f, 1.f), b = clampf(m + d, 0.f, 1.f);
    return std::max(50.f, (overtoneResonance(cls, b) - overtoneResonance(cls, a)) / std::max(b - a, 1e-3f));
}

float resonanceNear(const float* areas, int N, float fsTract, float f, float span, float lossScale) {
    // coarse scan (9 points), then parabolic refinement of log|H| on a finer step around the best point
    const int K = 9;
    float best = f, bg = -1e30f;
    const float step = 2.f * span * f / (float)(K - 1);
    for (int k = 0; k < K; ++k) {
        const float x = f * (1.f - span) + step * (float)k;
        const float g = tubeGain(areas, N, fsTract, x, lossScale);
        if (g > bg) { bg = g; best = x; }
    }
    float h = 0.5f * step;
    for (int it = 0; it < 3; ++it) {
        const float g0 = std::log(tubeGain(areas, N, fsTract, best - h, lossScale));
        const float g1 = std::log(tubeGain(areas, N, fsTract, best, lossScale));
        const float g2 = std::log(tubeGain(areas, N, fsTract, best + h, lossScale));
        const float den = g0 - 2.f * g1 + g2;
        if (den < 0.f) best += clampf(0.5f * (g0 - g2) / den, -1.f, 1.f) * h;
        h *= 0.35f;
    }
    return best;
}

float overtonePosition(int cls, float f) {
    const float* t = tables().ot[std::max(0, std::min(cls, kNumClasses - 1))];
    if (f <= t[0]) return 0.f;
    if (f >= t[kOtN - 1]) return 1.f;
    int i = 0;
    while (i < kOtN - 2 && t[i + 1] < f) ++i;
    return ((float)i + (f - t[i]) / std::max(t[i + 1] - t[i], 1e-3f)) / (float)(kOtN - 1);
}

}  // namespace voices
}  // namespace pnb
