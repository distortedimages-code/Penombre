// Penombre — "Analog": circuit-level building blocks shared by the voice cards and the string machine
// (docs/analog/README.md).
//
//   * fast math used per sample (2^x, tan, tanh(x)/x), all finite for any input;
//   * BlepTable / BlepRing: band-limited step (BLEP) and ramp (BLAMP) corrections from a Kaiser-windowed sinc,
//     linear phase, pass band 19 kHz at every internal rate, so oscillators never alias and the nonlinear filter
//     stages keep their headroom at 2x / 4x;
//   * RcEnvelope: the ADSR of an analog contour generator (capacitor charged through a resistor toward a target
//     above the comparator threshold, exponential decay and release, a new gate restarts the attack from the
//     current voltage);
//   * the three filter cores of the cards, solved without delay-free loops (zero-delay feedback, each
//     nonlinearity linearised around the previous sample's operating point, the loop then solved exactly).
#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include "../../dsp/Dsp.h"

namespace pnb {
namespace analog {

/// 2^x for |x| < 40, relative error < 2e-7.
inline float exp2Fast(float x) {
    x = clampf(x, -40.f, 40.f);
    const int ir = (int)(x + 40.5f) - 40;
    const float f = x - (float)ir;
    const float p = 1.f + f * (0.693147181f + f * (0.240226507f + f * (0.0555041087f + f * (0.00961812911f +
                                                                                               f * (0.00133335581f + f * 0.000154035304f)))));
    const uint32_t bits = (uint32_t)(ir + 127) << 23;
    float s;
    std::memcpy(&s, &bits, sizeof s);
    return p * s;
}
/// tan(w) for w in [0, 1.5] (Pade 5/4; relative error < 2e-4 at 1.5, < 1e-6 below 1).
inline float tanPade(float w) {
    w = clampf(w, 0.f, 1.5f);
    const float w2 = w * w;
    return w * (945.f + w2 * (-105.f + w2)) / (945.f + w2 * (-420.f + w2 * 15.f));
}
/// tanh(x) / x (Pade 7/6), smooth, finite, 1 at 0.
inline float tanhDivX(float x) {
    const float a = std::fabs(x);
    if (a > 4.97f) return 1.f / a;
    const float x2 = x * x;
    return (135135.f + x2 * (17325.f + x2 * (378.f + x2))) / (135135.f + x2 * (62370.f + x2 * (3150.f + x2 * 28.f)));
}

/// tanh(x) / x from the Pade 3/2 approximant x (27 + x^2) / (27 + 9 x^2), which reaches 1 with zero slope at
/// |x| = 3 (then 1/|x|): a smooth odd saturation within 2 % of tanh. Branch-free (vectorises over voice cards).
inline float satT(float x) {
    const float x2 = x * x;
    const float c2 = 0.5f * (x2 + 9.f - std::fabs(x2 - 9.f));      // min(x^2, 9), written without a branch
    const float ax = std::fabs(x);
    const float m3 = 0.5f * (ax + 3.f + std::fabs(ax - 3.f));      // max(|x|, 3)
    return (27.f + c2) / (27.f + 9.f * c2) * (3.f / m3);
}
inline float softSat(float x) { return x * satT(x); }

inline uint32_t hash32(uint32_t x) {
    x ^= x >> 16; x *= 0x7feb352du;
    x ^= x >> 15; x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}
inline float hash01(uint32_t x) { return (float)(hash32(x) >> 8) * (1.f / 16777216.f); }

// ---------------------------------------------------------------------------------------------------------------
constexpr int kBlepPhases = 128;   // fractional resolution of the tables
constexpr int kBlepMaxHalf = 120;  // look-ahead limit (samples)

/// Band-limited step (BLEP) and ramp (BLAMP) residuals, linear phase, look-ahead D samples.
class BlepTable {
public:
    void design(double sampleRate);
    int half() const { return D_; }
    int width() const { return 2 * D_; }
    const float* step() const { return step_.data(); }
    const float* ramp() const { return ramp_.data(); }

private:
    int D_ = 4;
    std::vector<float> step_, ramp_;  // [(kBlepPhases + 1) * 2D]
};

/// Per-signal look-ahead accumulator: naive samples plus corrections, output delayed by D samples.
struct BlepRing {
    static constexpr int kSize = 256, kMask = kSize - 1;
    float buf[kSize];
    int pos = 0;
    void clear() { std::memset(buf, 0, sizeof buf); pos = 0; }
    /// d = time elapsed since the event, in samples, [0, 1). Step: amp = jump. Ramp: amp = change of slope per sample.
    inline void add(const BlepTable& t, const float* tab, float amp, float d) {
        const int W = t.width();
        const float jf = clampf(d, 0.f, 0.99999f) * (float)kBlepPhases;
        int j0 = (int)jf;
        if (j0 > kBlepPhases - 1) j0 = kBlepPhases - 1;
        const float fr = jf - (float)j0;
        const float* r0 = tab + j0 * W;
        const float* r1 = r0 + W;
        const int idx = (pos - t.half() + kSize) & kMask;
        const int n1 = W < kSize - idx ? W : kSize - idx;
        float* b = buf + idx;
        for (int i = 0; i < n1; ++i) b[i] += amp * (r0[i] + fr * (r1[i] - r0[i]));
        for (int i = n1; i < W; ++i) buf[i - n1] += amp * (r0[i] + fr * (r1[i] - r0[i]));
    }
    inline float tick(float naive, int D) {
        buf[pos] += naive;
        const int o = (pos - D + kSize) & kMask;
        const float y = buf[o];
        buf[o] = 0.f;
        pos = (pos + 1) & kMask;
        return y;
    }
};

// ---------------------------------------------------------------------------------------------------------------
/// Analog contour generator (ADSR). The attack charges a capacitor toward kTarget (above the comparator's 1.0
/// threshold: a slightly convex, almost linear rise); decay and release discharge it exponentially (time = fall by
/// 60 dB, i.e. 6.9 time constants, as in the other engines). gateOn() restarts the attack from the current
/// voltage, as the circuit does: retriggering a releasing note never jumps.
struct RcEnvelope {
    enum Stage { Idle, Attack, Decay, Sustain, Release };
    Stage stage = Idle;
    float level = 0.f, sus = 1.f;
    float aC = 0.f, dC = 0.f, rC = 0.f, susC = 0.f;
    float sr = 48000.f;
    static constexpr float kTarget = 1.35f;
    void prepare(float sampleRate) { sr = sampleRate; susC = 1.f - std::exp(-1.f / (0.005f * sr)); }
    void set(float a, float d, float s, float r) {
        sus = clampf(s, 0.f, 1.f);
        aC = 1.f - std::exp(-std::log(kTarget / (kTarget - 1.f)) / (std::max(a, 0.0003f) * sr));
        dC = std::exp(-6.9078f / (std::max(d, 0.0005f) * sr));
        rC = std::exp(-6.9078f / (std::max(r, 0.0005f) * sr));
    }
    void gateOn() { stage = Attack; }
    void gateOff() { if (stage != Idle) stage = Release; }
    void kill() { stage = Idle; level = 0.f; }
    bool active() const { return stage != Idle; }
    /// n samples at once (each stage in its own loop).
    inline void render(float* out, int n) {
        int i = 0;
        while (i < n) {
            switch (stage) {
                case Attack:
                    for (; i < n && stage == Attack; ++i) {
                        level += (kTarget - level) * aC;
                        if (level >= 1.f) { level = 1.f; stage = Decay; }
                        out[i] = level;
                    }
                    break;
                case Decay:
                    for (; i < n && stage == Decay; ++i) {
                        level = sus + (level - sus) * dC;
                        if (std::fabs(level - sus) < 2e-5f) stage = Sustain;
                        out[i] = level;
                    }
                    break;
                case Sustain:
                    for (; i < n; ++i) { level += (sus - level) * susC; out[i] = level; }
                    break;
                case Release:
                    for (; i < n && stage == Release; ++i) {
                        level *= rC;
                        if (level < 1e-5f) { level = 0.f; stage = Idle; }
                        out[i] = level;
                    }
                    break;
                case Idle: default:
                    level = 0.f;
                    for (; i < n; ++i) out[i] = 0.f;
                    break;
            }
        }
    }
    inline float tick() {
        switch (stage) {
            case Attack:
                level += (kTarget - level) * aC;
                if (level >= 1.f) { level = 1.f; stage = Decay; }
                break;
            case Decay:
                level = sus + (level - sus) * dC;
                if (std::fabs(level - sus) < 2e-5f) stage = Sustain;
                break;
            case Sustain: level += (sus - level) * susC; break;
            case Release:
                level *= rC;
                if (level < 1e-5f) { level = 0.f; stage = Idle; }
                break;
            case Idle: default: level = 0.f; break;
        }
        return level;
    }
};

// ---------------------------------------------------------------------------------------------------------------
// Filter cores (no denormal guard: their input always carries the cards' noise floor, about -96 dBFS, and the
// native build flushes denormals to zero). Signals are in units of the stages' saturation knee (2 V_T for a transistor pair, the linear range
// of an OTA). g = tan(pi fc / fs) (bilinear pre-warp: the linearised filters are exact at fc).

/// OTA cascade (4-pole, poly-synth type: four OTA integrators y' = wc tanh(in - y) with buffered outputs, a
/// resonance VCA from the 4th output back to the input with its own soft limit).
struct OtaCascade {
    float s[4] = {0.f, 0.f, 0.f, 0.f};
    float T[4] = {1.f, 1.f, 1.f, 1.f};
    float Tf = 1.f;
    static constexpr float kFbLim = 0.1f;  // resonance path limiter (self-oscillation amplitude)
    void reset() { for (int i = 0; i < 4; ++i) { s[i] = 0.f; T[i] = 1.f; } Tf = 1.f; }
    /// x: input, g: tan(pi fc/fs), k: feedback (4 = edge of self-oscillation), comp: share of the pass-band loss given back
    inline float tick(float x, float g, float k, float comp) {
        const float G0 = g * T[0], G1 = g * T[1], G2 = g * T[2], G3 = g * T[3];
        const float d0 = 1.f / (1.f + G0), d1 = 1.f / (1.f + G1), d2 = 1.f / (1.f + G2), d3 = 1.f / (1.f + G3);
        const float a0 = G0 * d0, a1 = G1 * d1, a2 = G2 * d2, a3 = G3 * d3;
        const float b0 = s[0] * d0, b1 = s[1] * d1, b2 = s[2] * d2, b3 = s[3] * d3;
        const float A = a0 * a1 * a2 * a3;
        const float B = ((b0 * a1 + b1) * a2 + b2) * a3 + b3;
        const float kf = k * Tf;
        const float u = (x * (1.f + comp * k) - kf * B) / (1.f + kf * A);
        const float y0 = a0 * u + b0;
        const float y1 = a1 * y0 + b1;
        const float y2 = a2 * y1 + b2;
        const float y3 = a3 * y2 + b3;
        s[0] = 2.f * y0 - s[0];
        s[1] = 2.f * y1 - s[1];
        s[2] = 2.f * y2 - s[2];
        s[3] = 2.f * y3 - s[3];
        T[0] = satT(u - y0);
        T[1] = satT(y0 - y1);
        T[2] = satT(y1 - y2);
        T[3] = satT(y2 - y3);
        Tf = satT(y3 * (1.f / kFbLim));
        return y3;
    }
};

/// Transistor ladder (Huovilainen 2004; D'Angelo & Valimaki 2013/2014): each stage
/// y_n' = wc (tanh y_(n-1) - tanh y_n), input stage tanh(x - k y4); the emphasis feedback has a soft limit that
/// keeps self-oscillation clean and in tune.
struct Ladder {
    float s[4] = {0.f, 0.f, 0.f, 0.f};
    float T[5] = {1.f, 1.f, 1.f, 1.f, 1.f};  // T[0] input pair, T[1..4] the four stages
    float Tf = 1.f;
    static constexpr float kFbLim = 0.15f;
    void reset() { for (int i = 0; i < 4; ++i) s[i] = 0.f; for (int i = 0; i < 5; ++i) T[i] = 1.f; Tf = 1.f; }
    inline float tick(float x, float g, float k, float comp) {
        // stage n: y_n = s_n + g (T_(n-1) y_(n-1) - T_n y_n)  ->  y_n = a_n y_(n-1) + b_n
        const float e1 = 1.f / (1.f + g * T[1]), e2 = 1.f / (1.f + g * T[2]), e3 = 1.f / (1.f + g * T[3]),
                    e4 = 1.f / (1.f + g * T[4]);
        const float a1 = g * T[0] * e1, a2 = g * T[1] * e2, a3 = g * T[2] * e3, a4 = g * T[3] * e4;
        const float b1 = s[0] * e1, b2 = s[1] * e2, b3 = s[2] * e3, b4 = s[3] * e4;
        const float A = a1 * a2 * a3 * a4;
        const float B = ((b1 * a2 + b2) * a3 + b3) * a4 + b4;
        const float kf = k * Tf;
        const float u = (x * (1.f + comp * k) - kf * B) / (1.f + kf * A);
        const float y1 = a1 * u + b1;
        const float y2 = a2 * y1 + b2;
        const float y3 = a3 * y2 + b3;
        const float y4 = a4 * y3 + b4;
        s[0] = 2.f * y1 - s[0];
        s[1] = 2.f * y2 - s[1];
        s[2] = 2.f * y3 - s[2];
        s[3] = 2.f * y4 - s[3];
        T[0] = satT(u);
        T[1] = satT(y1);
        T[2] = satT(y2);
        T[3] = satT(y3);
        T[4] = satT(y4);
        Tf = satT(y4 * (1.f / kFbLim));
        return y4;
    }
};

/// State-variable 2-pole (12 dB/oct, the warm brass / pad filter): TPT SVF (Zavalishin) whose damping grows with
/// the band-pass amplitude (the integrators' OTAs saturate), so resonance is soft and self-oscillation settles at
/// a moderate level; input stage saturates. mode: 0 low-pass, 0.5 notch, 1 high-pass.
struct TwoPole {
    float s1 = 0.f, s2 = 0.f, bpPrev = 0.f;
    static constexpr float kKappa = 0.12f;
    void reset() { s1 = s2 = bpPrev = 0.f; }
    /// R: damping (1/(2Q)), may be slightly negative at full resonance
    inline float tick(float x, float g, float R, float mode, float comp) {
        const float Re = R + kKappa * bpPrev * bpPrev;
        (void)comp;
        const float in = x * satT(x * 0.5f);
        const float hp = (in - (2.f * Re + g) * s1 - s2) / (1.f + 2.f * Re * g + g * g);
        const float v1 = g * hp;
        const float bp = v1 + s1;
        s1 = bp + v1;
        const float v2 = g * bp;
        const float lp = v2 + s2;
        s2 = lp + v2;
        bpPrev = clampf(bp, -8.f, 8.f);
        return lp + mode * (hp - lp);
    }
};


// ---------------------------------------------------------------------------------------------------------------
// Four cards' cores computed together (structure of arrays: the loops over the lanes vectorise, SSE / NEON /
// wasm-simd128). Exactly the arithmetic of the scalar cores above, so a card can move between the two.

struct CascadeLanes {
    float s0[4], s1[4], s2[4], s3[4], T0[4], T1[4], T2[4], T3[4], Tf[4];
    void load(int l, const OtaCascade& f) {
        s0[l] = f.s[0]; s1[l] = f.s[1]; s2[l] = f.s[2]; s3[l] = f.s[3];
        T0[l] = f.T[0]; T1[l] = f.T[1]; T2[l] = f.T[2]; T3[l] = f.T[3]; Tf[l] = f.Tf;
    }
    void store(int l, OtaCascade& f) const {
        f.s[0] = s0[l]; f.s[1] = s1[l]; f.s[2] = s2[l]; f.s[3] = s3[l];
        f.T[0] = T0[l]; f.T[1] = T1[l]; f.T[2] = T2[l]; f.T[3] = T3[l]; f.Tf = Tf[l];
    }
    inline void tick(const float (&x)[4], const float (&g)[4], const float (&k)[4], float comp, float (&y)[4]) {
        for (int l = 0; l < 4; ++l) {
            const float G0 = g[l] * T0[l], G1 = g[l] * T1[l], G2 = g[l] * T2[l], G3 = g[l] * T3[l];
            const float d0 = 1.f / (1.f + G0), d1 = 1.f / (1.f + G1), d2 = 1.f / (1.f + G2), d3 = 1.f / (1.f + G3);
            const float a0 = G0 * d0, a1 = G1 * d1, a2 = G2 * d2, a3 = G3 * d3;
            const float b0 = s0[l] * d0, b1 = s1[l] * d1, b2 = s2[l] * d2, b3 = s3[l] * d3;
            const float A = a0 * a1 * a2 * a3;
            const float B = ((b0 * a1 + b1) * a2 + b2) * a3 + b3;
            const float kf = k[l] * Tf[l];
            const float u = (x[l] * (1.f + comp * k[l]) - kf * B) / (1.f + kf * A);
            const float y0 = a0 * u + b0;
            const float y1 = a1 * y0 + b1;
            const float y2 = a2 * y1 + b2;
            const float y3 = a3 * y2 + b3;
            s0[l] = 2.f * y0 - s0[l];
            s1[l] = 2.f * y1 - s1[l];
            s2[l] = 2.f * y2 - s2[l];
            s3[l] = 2.f * y3 - s3[l];
            T0[l] = satT(u - y0);
            T1[l] = satT(y0 - y1);
            T2[l] = satT(y1 - y2);
            T3[l] = satT(y2 - y3);
            Tf[l] = satT(y3 * (1.f / OtaCascade::kFbLim));
            y[l] = y3;
        }
    }
};

struct LadderLanes {
    float s0[4], s1[4], s2[4], s3[4], T0[4], T1[4], T2[4], T3[4], T4[4], Tf[4];
    void load(int l, const Ladder& f) {
        s0[l] = f.s[0]; s1[l] = f.s[1]; s2[l] = f.s[2]; s3[l] = f.s[3];
        T0[l] = f.T[0]; T1[l] = f.T[1]; T2[l] = f.T[2]; T3[l] = f.T[3]; T4[l] = f.T[4]; Tf[l] = f.Tf;
    }
    void store(int l, Ladder& f) const {
        f.s[0] = s0[l]; f.s[1] = s1[l]; f.s[2] = s2[l]; f.s[3] = s3[l];
        f.T[0] = T0[l]; f.T[1] = T1[l]; f.T[2] = T2[l]; f.T[3] = T3[l]; f.T[4] = T4[l]; f.Tf = Tf[l];
    }
    inline void tick(const float (&x)[4], const float (&g)[4], const float (&k)[4], float comp, float (&y)[4]) {
        for (int l = 0; l < 4; ++l) {
            const float gl = g[l];
            const float e1 = 1.f / (1.f + gl * T1[l]), e2 = 1.f / (1.f + gl * T2[l]), e3 = 1.f / (1.f + gl * T3[l]),
                        e4 = 1.f / (1.f + gl * T4[l]);
            const float a1 = gl * T0[l] * e1, a2 = gl * T1[l] * e2, a3 = gl * T2[l] * e3, a4 = gl * T3[l] * e4;
            const float b1 = s0[l] * e1, b2 = s1[l] * e2, b3 = s2[l] * e3, b4 = s3[l] * e4;
            const float A = a1 * a2 * a3 * a4;
            const float B = ((b1 * a2 + b2) * a3 + b3) * a4 + b4;
            const float kf = k[l] * Tf[l];
            const float u = (x[l] * (1.f + comp * k[l]) - kf * B) / (1.f + kf * A);
            const float y1 = a1 * u + b1;
            const float y2 = a2 * y1 + b2;
            const float y3 = a3 * y2 + b3;
            const float y4 = a4 * y3 + b4;
            s0[l] = 2.f * y1 - s0[l];
            s1[l] = 2.f * y2 - s1[l];
            s2[l] = 2.f * y3 - s2[l];
            s3[l] = 2.f * y4 - s3[l];
            T0[l] = satT(u);
            T1[l] = satT(y1);
            T2[l] = satT(y2);
            T3[l] = satT(y3);
            T4[l] = satT(y4);
            Tf[l] = satT(y4 * (1.f / Ladder::kFbLim));
            y[l] = y4;
        }
    }
};

struct TwoPoleLanes {
    float s1[4], s2[4], bp[4];
    void load(int l, const TwoPole& f) { s1[l] = f.s1; s2[l] = f.s2; bp[l] = f.bpPrev; }
    void store(int l, TwoPole& f) const { f.s1 = s1[l]; f.s2 = s2[l]; f.bpPrev = bp[l]; }
    inline void tick(const float (&x)[4], const float (&g)[4], const float (&R)[4], const float (&mode)[4], float (&y)[4]) {
        for (int l = 0; l < 4; ++l) {
            const float gl = g[l];
            const float Re = R[l] + TwoPole::kKappa * bp[l] * bp[l];
            const float in = x[l] * satT(x[l] * 0.5f);
            const float hp = (in - (2.f * Re + gl) * s1[l] - s2[l]) / (1.f + 2.f * Re * gl + gl * gl);
            const float v1 = gl * hp;
            const float b = v1 + s1[l];
            s1[l] = b + v1;
            const float v2 = gl * b;
            const float lp = v2 + s2[l];
            s2[l] = lp + v2;
            bp[l] = 0.5f * (std::fabs(b + 8.f) - std::fabs(b - 8.f));  // clamp to +-8 without a branch
            y[l] = lp + mode[l] * (hp - lp);
        }
    }
};

}  // namespace analog
}  // namespace pnb
