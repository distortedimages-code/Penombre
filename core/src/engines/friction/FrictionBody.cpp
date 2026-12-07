// Penombre — "Friction" engine: instrument body (see FrictionBody.h).
#include "FrictionBody.h"

namespace pnb {
namespace friction {

namespace {
struct Family {
    float a0, cbr, b1m, b1p;   // signature modes (Hz): cavity A0, centre bout rotation, corpus bending B1-/B1+
    float qa0, qb;             // their Q
    float denseLo, denseHi;    // dense modal region (Hz)
    int nDense;
    float hill, hillW;         // bridge-hill centre (Hz) and log2 half-width (octaves)
    float roll;                // radiation roll-off corner (Hz)
    float gain;                // normalisation
};
// Orders of magnitude from published measurements (Jansson, Bissinger, Askenfelt), scaled with the body size.
const Family kFam[kBodyNone] = {
    {275.f, 410.f, 475.f, 545.f, 16.f, 34.f, 620.f, 7000.f, 22, 2600.f, 1.3f, 6500.f, 1.00f},  // violin
    {228.f, 343.f, 392.f, 466.f, 15.f, 32.f, 520.f, 6000.f, 22, 2150.f, 1.3f, 5400.f, 1.00f},  // viola
    {101.f, 148.f, 177.f, 214.f, 13.f, 30.f, 255.f, 4600.f, 22, 1300.f, 1.4f, 3800.f, 1.00f},  // cello
    {58.f, 86.f, 104.f, 129.f, 11.f, 26.f, 150.f, 3300.f, 22, 760.f, 1.4f, 2600.f, 1.00f},    // double bass
};

inline uint32_t mix(uint32_t x) {
    x ^= x >> 15; x *= 0x2C1B3C6Du; x ^= x >> 12; x *= 0x297A2D39u; x ^= x >> 15;
    return x;
}
constexpr float kLowShelf = 0.5f;   // low-shelf mix (force vs its derivative), relative
constexpr float kRollTop = 2.2f;    // last radiation pole, relative to the family roll-off
constexpr float kRollMid = 1.25f;   // 2nd-order radiation corner, relative to the family roll-off
inline float uni(uint32_t seed, uint32_t i) { return (float)(mix(seed * 0x9E3779B1u + i * 0x7F4A7C15u) >> 8) * (1.f / 16777216.f); }
}  // namespace

BridgeCoupling bridgeCouplingFor(int kind, float amount) {
    BridgeCoupling b;
    if (kind < 0 || kind >= kBodyNone) return b;
    const Family& F = kFam[kind];
    // effective masses at the bridge (kg) of A0, CBR, B1-, B1+ and the bridge rocking resonance, violin scale;
    // larger bodies are heavier at the bridge
    static const float kMass[5] = {1.0f, 0.45f, 0.30f, 0.22f, 0.012f};
    static const float kScale[kBodyNone] = {1.f, 1.6f, 4.f, 10.f};
    const float lighten = 1.6f - clampf(amount, 0.f, 1.f);  // Corps 0.6 -> x1, Corps 1 -> x0.6 (wolf-prone)
    const float fq[5] = {F.a0, F.cbr, F.b1m, F.b1p, F.hill};
    const float qq[5] = {F.qa0, F.qb, F.qb, F.qb * 1.1f, 1.6f};
    b.n = 5;
    for (int i = 0; i < 5; ++i) {
        b.f[i] = fq[i];
        b.q[i] = qq[i] * (0.6f + 0.7f * clampf(amount, 0.f, 1.f));
        b.m[i] = kMass[i] * kScale[kind] * lighten;
    }
    b.x = 0.02f;
    return b;
}

void FrictionBody::prepare(float fs) {
    fs_ = std::max(fs, 1000.f);
    kind_ = -1;
    amount_ = -1.f;
    reset();
}

void FrictionBody::reset() {
    for (int i = 0; i < kBodyModes; ++i) zr_[i] = zi_[i] = 0.f;
    hpS_ = lpL_ = lpR_ = 0.f;
    level_ = 0.f;
    x1_ = xs_ = 0.f;
    svfL_.reset();
    svfR_.reset();
}

void FrictionBody::design(int kind, float amount) {
    kind = std::max(0, std::min(kind, (int)kBodyNone));
    amount = clampf(amount, 0.f, 1.f);
    if (kind == kind_ && std::fabs(amount - amount_) < 0.003f) return;
    const bool retune = kind == kind_;
    kind_ = kind;
    amount_ = amount;
    const float nyq = 0.45f * fs_;
    if (kind == kBodyNone) {
        n_ = 0;
        for (int i = 0; i < kBodyModes; ++i) zr_[i] = zi_[i] = cr_[i] = ci_[i] = b_[i] = gl_[i] = gr_[i] = 0.f;
        dirG_ = 1.f;
        resG_ = 0.f;
        hpA_ = std::exp(-kTwoPi * 25.f / fs_);
        lpA_ = 1.f - std::exp(-kTwoPi * std::min(9000.f, nyq) / fs_);
        aLow_ = 1.f - std::exp(-kTwoPi * 20.f / fs_);
        lowMix_ = 1.f;
        svfL_.set(std::min(12000.f, nyq), 0.6f, fs_);
        svfR_.set(std::min(12000.f, nyq), 0.6f, fs_);
        return;
    }
    const Family& F = kFam[kind];
    const uint32_t seed = 0x51u + 977u * (uint32_t)kind;
    float f[kBodyModes], q[kBodyModes], g[kBodyModes], sp[kBodyModes];
    int n = 0;
    auto add = [&](float fr, float qq, float gg, float spread) {
        if (n >= kBodyModes) return;
        f[n] = fr; q[n] = qq; g[n] = gg; sp[n] = spread; ++n;
    };
    const float qs = 0.45f + 1.0f * amount;  // Corps: livelier body
    add(F.a0, F.qa0 * qs, 0.55f, 0.f);
    add(F.cbr, F.qb * qs, -0.14f, 0.1f);
    add(F.b1m, F.qb * qs, 0.85f, 0.1f);
    add(F.b1p, F.qb * 1.1f * qs, 1.0f, 0.15f);
    for (int i = 0; i < F.nDense; ++i) {
        const float x = ((float)i + 0.2f + 0.6f * uni(seed, (uint32_t)i)) / (float)F.nDense;
        const float fr = F.denseLo * std::pow(F.denseHi / F.denseLo, x);
        const float oct = std::log2(fr / F.hill) / F.hillW;
        const float hill = 0.35f + 0.65f * std::exp(-0.5f * oct * oct);
        const float roll = 1.f / (1.f + (fr / F.roll) * (fr / F.roll));
        float gg = (0.35f + 0.65f * uni(seed, (uint32_t)(i + 64))) * hill * roll;
        if (uni(seed, (uint32_t)(i + 128)) < 0.4f) gg = -gg;
        const float qq = (38.f - 22.f * x) * (0.75f + 0.5f * uni(seed, (uint32_t)(i + 192))) * qs;
        add(fr, qq, gg, std::min(0.7f, 0.15f + 0.6f * x));
    }
    add(F.hill, 1.6f, 0.55f, 0.f);  // broad bridge hill (bridge rocking resonance)
    const int oldN = n_;
    n_ = n;
    for (int i = 0; i < n; ++i) {
        const float fr = std::min(f[i], nyq);
        const float rho = std::exp(-kPi * fr / (std::max(q[i], 0.5f) * fs_));
        const float th = kTwoPi * fr / fs_;
        if (!(retune && i < oldN)) { zr_[i] = zi_[i] = 0.f; }
        cr_[i] = rho * std::cos(th);
        ci_[i] = rho * std::sin(th);
        b_[i] = 2.f * (1.f - rho);  // unit peak gain of Im(z) for a real sinusoid at the mode frequency
        const float s = (uni(seed, (uint32_t)(i + 256)) * 2.f - 1.f) * sp[i];
        gl_[i] = g[i] * F.gain * (1.f + s);
        gr_[i] = g[i] * F.gain * (1.f - s);
    }
    for (int i = n; i < kBodyModes; ++i) zr_[i] = zi_[i] = cr_[i] = ci_[i] = b_[i] = gl_[i] = gr_[i] = 0.f;
    resG_ = 0.55f + 0.45f * amount;
    dirG_ = 0.22f * (1.15f - amount);
    hpA_ = std::exp(-kTwoPi * 1.6f * F.b1p / fs_);
    lpA_ = 1.f - std::exp(-kTwoPi * std::min(kRollTop * F.roll, nyq) / fs_);
    aLow_ = 1.f - std::exp(-kTwoPi * 0.4f * F.a0 / fs_);
    lowMix_ = kLowShelf * 1000.f / F.hill;  // shelf corner ~ kLowShelf x bridge hill... scaled with the body size
    svfL_.set(std::min(kRollMid * F.roll, nyq), 0.62f, fs_);
    svfR_.set(std::min(kRollMid * F.roll, nyq), 0.62f, fs_);
}

void FrictionBody::process(const float* in, float* L, float* R, int n) {
    const int nm = (n_ + 7) & ~7;
    float* __restrict zr = zr_;
    float* __restrict zi = zi_;
    const float* __restrict cr = cr_;
    const float* __restrict ci = ci_;
    const float* __restrict b = b_;
    const float* __restrict gl = gl_;
    const float* __restrict gr = gr_;
    // radiation ~ body acceleration (derivative of the force, unit gain at 1 kHz) above the low shelf, ~ force below
    // (the cavity / corpus modes radiate as a monopole whose efficiency flattens the low end)
    const float dg = fs_ / (kTwoPi * 1000.f);
    const bool bare = kind_ == kBodyNone;
    const float lowMix = lowMix_, aLow = aLow_;
    float peak = 0.f;
    float x1 = x1_, xs = xs_;
    for (int j = 0; j < n; ++j) {
        const float x = in[j];
        xs += aLow * (x - xs);
        const float xd = bare ? x - xs : (x - x1) * dg + lowMix * (x - xs);
        x1 = x;
        float sl = 0.f, sr = 0.f;
        float accL[8] = {0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f}, accR[8] = {0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f};
        for (int i = 0; i < nm; i += 8) {
            for (int l = 0; l < 8; ++l) {
                const int m = i + l;
                const float r = cr[m] * zr[m] - ci[m] * zi[m] + b[m] * xd;
                const float im = ci[m] * zr[m] + cr[m] * zi[m];
                zr[m] = r;
                zi[m] = im;
                accL[l] += gl[m] * im;
                accR[l] += gr[m] * im;
            }
        }
        for (int l = 0; l < 8; ++l) { sl += accL[l]; sr += accR[l]; }
        // non-resonant radiation: high-passed force
        hpS_ += (1.f - hpA_) * (xd - hpS_);
        const float d = dirG_ * (xd - hpS_);
        sl = resG_ * sl + d;
        sr = resG_ * sr + d;
        // radiation roll-off above the bridge hill: 2nd-order + 1st-order low-pass (the bridge is mass-controlled
        // above its rocking resonance and the plates radiate less and less efficiently)
        sl = svfL_.tick(sl).lp;
        sr = svfR_.tick(sr).lp;
        lpL_ += lpA_ * (sl - lpL_);
        lpR_ += lpA_ * (sr - lpR_);
        L[j] += lpL_;
        R[j] += lpR_;
        peak = std::max(peak, std::fabs(lpL_) + std::fabs(lpR_));
    }
    x1_ = x1;
    xs_ = flushDenorm(xs);
    // denormal hygiene (no FTZ in WebAssembly)
    for (int i = 0; i < nm; ++i) {
        if (std::fabs(zr[i]) < 1e-25f) zr[i] = 0.f;
        if (std::fabs(zi[i]) < 1e-25f) zi[i] = 0.f;
    }
    hpS_ = flushDenorm(hpS_);
    svfL_.ic1 = flushDenorm(svfL_.ic1);
    svfL_.ic2 = flushDenorm(svfL_.ic2);
    svfR_.ic1 = flushDenorm(svfR_.ic1);
    svfR_.ic2 = flushDenorm(svfR_.ic2);
    lpL_ = flushDenorm(lpL_);
    lpR_ = flushDenorm(lpR_);
    level_ = std::max(peak, level_ * 0.9f);
}

}  // namespace friction
}  // namespace pnb
