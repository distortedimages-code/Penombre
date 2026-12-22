// Penombre — shared DSP building blocks.
// Header-only, allocation-free at audio time, C++17, no dependencies.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#if defined(__SSE__) || defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__)
#include <xmmintrin.h>
#define PNB_HAS_SSE 1
#endif

namespace pnb {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;
constexpr double kPiD = 3.14159265358979323846;

inline float clampf(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }
inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
inline float dbToGain(float db) { return std::pow(10.f, db * 0.05f); }
inline float gainToDb(float g) { return 20.f * std::log10(std::max(g, 1e-12f)); }
inline float midiToHz(float note) { return 440.f * std::exp2((note - 69.f) * (1.f / 12.f)); }
inline float semitonesToRatio(float st) { return std::exp2(st * (1.f / 12.f)); }
/// Flush values that are about to become denormal (use in long feedback paths).
inline float flushDenorm(float x) { return (std::fabs(x) < 1.0e-18f) ? 0.f : x; }

/// RAII: enable flush-to-zero / denormals-are-zero on x86 for the current scope.
struct ScopedNoDenormals {
#if PNB_HAS_SSE
    unsigned int old;
    ScopedNoDenormals() : old(_mm_getcsr()) { _mm_setcsr(old | 0x8040); }
    ~ScopedNoDenormals() { _mm_setcsr(old); }
#else
    ScopedNoDenormals() {}
#endif
};

/// Rational (Pade 7/6) tanh approximation, error < 2e-4, saturates cleanly.
inline float fastTanh(float x) {
    x = clampf(x, -4.97f, 4.97f);
    const float x2 = x * x;
    const float a = x * (135135.f + x2 * (17325.f + x2 * (378.f + x2)));
    const float b = 135135.f + x2 * (62370.f + x2 * (3150.f + x2 * 28.f));
    return a / b;
}
/// Smooth cubic soft-clipper, unity slope at 0, saturates at +-1 for |x| >= 1.5.
inline float softClip(float x) {
    x = clampf(x, -1.5f, 1.5f);
    return x - (4.f / 27.f) * x * x * x;
}
/// Cheap fast exp2 for control-rate use (accurate ~1e-4 relative).
inline float fastExp2(float x) { return std::exp2(x); }

// ---------------------------------------------------------------------------
// Random numbers (xorshift32) — deterministic, cheap, audio-thread safe.
struct Rng {
    uint32_t s;
    explicit Rng(uint32_t seed = 0x9E3779B9u) : s(seed ? seed : 1u) {}
    void seed(uint32_t v) { s = v ? v : 1u; }
    inline uint32_t next() {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return s;
    }
    /// uniform [0,1)
    inline float uni() { return (float)(next() >> 8) * (1.f / 16777216.f); }
    /// uniform [-1,1)
    inline float bi() { return uni() * 2.f - 1.f; }
    /// integer in [0, n)
    inline int range(int n) { return n <= 1 ? 0 : (int)(uni() * (float)n) % n; }
    /// approx gaussian, unit variance
    inline float gauss() { return (uni() + uni() + uni() + uni() - 2.f) * 1.7320508f; }
    inline bool chance(float p) { return uni() < p; }
};

// ---------------------------------------------------------------------------
// Topology-preserving one-pole (Zavalishin).
struct OnePole {
    float g = 0.f, s = 0.f;
    void setCutoff(float hz, float sr) {
        const float w = std::tan(kPi * clampf(hz, 1.f, sr * 0.49f) / sr);
        g = w / (1.f + w);
    }
    inline float lp(float x) {
        const float v = (x - s) * g;
        const float y = v + s;
        s = y + v;
        return y;
    }
    inline float hp(float x) { return x - lp(x); }
    void reset(float v = 0.f) { s = v; }
};

/// Simple smoothing one-pole (for control signals), coefficient from time constant.
struct Smoother {
    float y = 0.f, a = 1.f;
    void setTime(float seconds, float sr) { a = seconds <= 0.f ? 1.f : 1.f - std::exp(-1.f / (seconds * sr)); }
    void reset(float v) { y = v; }
    inline float tick(float target) { y += a * (target - y); return y; }
};

// ---------------------------------------------------------------------------
// State variable filter (Simper / Cytomic TPT). Stable under fast modulation.
struct Svf {
    float g = 0.f, k = 1.f, a1 = 1.f, a2 = 0.f, a3 = 0.f;
    float ic1 = 0.f, ic2 = 0.f;
    struct Out { float lp, bp, hp; };
    void set(float hz, float q, float sr) {
        g = std::tan(kPi * clampf(hz, 5.f, sr * 0.49f) / sr);
        k = 1.f / std::max(q, 0.025f);
        a1 = 1.f / (1.f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }
    inline Out tick(float v0) {
        const float v3 = v0 - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.f * v1 - ic1;
        ic2 = 2.f * v2 - ic2;
        return {v2, v1, v0 - k * v1 - v2};
    }
    void reset() { ic1 = ic2 = 0.f; }
};

// ---------------------------------------------------------------------------
// RBJ biquad, transposed direct form II.
struct Biquad {
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    enum Type { LowPass, HighPass, BandPass, Peak, LowShelf, HighShelf, Notch, AllPass };
    void set(Type t, float hz, float q, float gainDb, float sr) {
        const float w0 = kTwoPi * clampf(hz, 5.f, sr * 0.49f) / sr;
        const float cw = std::cos(w0), sw = std::sin(w0);
        const float alpha = sw / (2.f * std::max(q, 0.01f));
        const float A = std::pow(10.f, gainDb / 40.f);
        float B0, B1, B2, A0, A1, A2;
        switch (t) {
            case LowPass: B0 = (1 - cw) / 2; B1 = 1 - cw; B2 = (1 - cw) / 2; A0 = 1 + alpha; A1 = -2 * cw; A2 = 1 - alpha; break;
            case HighPass: B0 = (1 + cw) / 2; B1 = -(1 + cw); B2 = (1 + cw) / 2; A0 = 1 + alpha; A1 = -2 * cw; A2 = 1 - alpha; break;
            case BandPass: B0 = alpha; B1 = 0; B2 = -alpha; A0 = 1 + alpha; A1 = -2 * cw; A2 = 1 - alpha; break;
            case Notch: B0 = 1; B1 = -2 * cw; B2 = 1; A0 = 1 + alpha; A1 = -2 * cw; A2 = 1 - alpha; break;
            case AllPass: B0 = 1 - alpha; B1 = -2 * cw; B2 = 1 + alpha; A0 = 1 + alpha; A1 = -2 * cw; A2 = 1 - alpha; break;
            case Peak: B0 = 1 + alpha * A; B1 = -2 * cw; B2 = 1 - alpha * A; A0 = 1 + alpha / A; A1 = -2 * cw; A2 = 1 - alpha / A; break;
            case LowShelf: {
                const float sa = 2.f * std::sqrt(A) * alpha;
                B0 = A * ((A + 1) - (A - 1) * cw + sa); B1 = 2 * A * ((A - 1) - (A + 1) * cw); B2 = A * ((A + 1) - (A - 1) * cw - sa);
                A0 = (A + 1) + (A - 1) * cw + sa; A1 = -2 * ((A - 1) + (A + 1) * cw); A2 = (A + 1) + (A - 1) * cw - sa;
            } break;
            case HighShelf:
            default: {
                const float sa = 2.f * std::sqrt(A) * alpha;
                B0 = A * ((A + 1) + (A - 1) * cw + sa); B1 = -2 * A * ((A - 1) + (A + 1) * cw); B2 = A * ((A + 1) + (A - 1) * cw - sa);
                A0 = (A + 1) - (A - 1) * cw + sa; A1 = 2 * ((A - 1) - (A + 1) * cw); A2 = (A + 1) - (A - 1) * cw - sa;
            } break;
        }
        const float inv = 1.f / A0;
        b0 = B0 * inv; b1 = B1 * inv; b2 = B2 * inv; a1 = A1 * inv; a2 = A2 * inv;
    }
    inline float tick(float x) {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    /// Once per block on a filter whose input can stop: its memory must not die away through denormals
    /// (WebAssembly has no flush-to-zero mode).
    void flush() { z1 = flushDenorm(z1); z2 = flushDenorm(z2); }
    void reset() { z1 = z2 = 0.f; }
};

/// DC blocker (leaky differentiator), ~10 Hz corner.
struct DcBlocker {
    float x1 = 0.f, y1 = 0.f, R = 0.999f;
    void prepare(float sr, float hz = 10.f) { R = 1.f - kTwoPi * hz / sr; }
    inline float tick(float x) { const float y = x - x1 + R * y1; x1 = x; y1 = flushDenorm(y); return y; }
    void reset() { x1 = y1 = 0.f; }
};

// ---------------------------------------------------------------------------
/// Analog-style ADSR: RC-curve attack (overshoot target), exponential decay/release.
/// Times are in seconds, sustain 0..1.
struct Adsr {
    enum Stage { Idle, Attack, Decay, Sustain, Release };
    Stage stage = Idle;
    float level = 0.f, sr = 48000.f;
    float att = 0.005f, dec = 0.2f, sus = 0.7f, rel = 0.3f;
    float aCoef = 0.f, dCoef = 0.f, rCoef = 0.f;
    static constexpr float kAttackTarget = 1.25f;
    void prepare(float sampleRate) { sr = sampleRate; set(att, dec, sus, rel); }
    void set(float a, float d, float s, float r) {
        att = std::max(a, 0.0005f); dec = std::max(d, 0.001f); sus = clampf(s, 0.f, 1.f); rel = std::max(r, 0.001f);
        // attack: time to go 0 -> 1 with target 1.25 : t = tau*ln(1.25/0.25)
        aCoef = 1.f - std::exp(-std::log(5.f) / (att * sr));
        // decay/release: time to -60 dB ~ 6.9 tau
        dCoef = std::exp(-6.9f / (dec * sr));
        rCoef = std::exp(-6.9f / (rel * sr));
    }
    void gateOn(bool retriggerFromZero = false) { if (retriggerFromZero) level = 0.f; stage = Attack; }
    void gateOff() { if (stage != Idle) stage = Release; }
    void kill() { stage = Idle; level = 0.f; }
    inline float tick() {
        switch (stage) {
            case Attack:
                level += (kAttackTarget - level) * aCoef;
                if (level >= 1.f) { level = 1.f; stage = Decay; }
                break;
            case Decay:
                level = sus + (level - sus) * dCoef;
                if (std::fabs(level - sus) < 1e-5f) { level = sus; stage = Sustain; }
                break;
            case Sustain: level = sus; break;
            case Release:
                level *= rCoef;
                if (level < 1e-5f) { level = 0.f; stage = Idle; }
                break;
            case Idle: default: level = 0.f; break;
        }
        return level;
    }
    bool active() const { return stage != Idle; }
};

// ---------------------------------------------------------------------------
inline int nextPow2(int v) { int p = 1; while (p < v) p <<= 1; return p; }

/// Power-of-two circular delay line with integer / linear / Hermite reads.
/// read*(d): d = 0 returns the most recently written sample.
class DelayLine {
public:
    void init(int maxDelaySamples) {
        size_ = nextPow2(std::max(4, maxDelaySamples + 4));
        mask_ = size_ - 1;
        buf_.assign((size_t)size_, 0.f);
        w_ = 0;
    }
    void clear() { std::fill(buf_.begin(), buf_.end(), 0.f); }
    inline void write(float x) { w_ = (w_ + 1) & mask_; buf_[(size_t)w_] = x; }
    inline float readInt(int d) const { return buf_[(size_t)((w_ - d) & mask_)]; }
    inline float readLinear(float d) const {
        const int i = (int)d;
        const float f = d - (float)i;
        const float a = readInt(i), b = readInt(i + 1);
        return a + (b - a) * f;
    }
    inline float readHermite(float d) const {
        const int i = (int)d;
        const float f = d - (float)i;
        const float xm1 = readInt(i - 1), x0 = readInt(i), x1 = readInt(i + 1), x2 = readInt(i + 2);
        const float c = (x1 - xm1) * 0.5f;
        const float v = x0 - x1;
        const float w = c + v;
        const float a = w + v + (x2 - x0) * 0.5f;
        const float bNeg = w + a;
        return ((((a * f) - bNeg) * f + c) * f + x0);
    }
    int size() const { return size_; }

private:
    std::vector<float> buf_;
    int size_ = 0, mask_ = 0, w_ = 0;
};

/// First-order allpass (for dispersion / phasing): y = a*x + x1 - a*y1
struct Allpass1 {
    float a = 0.f, x1 = 0.f, y1 = 0.f;
    inline float tick(float x) { const float y = a * x + x1 - a * y1; x1 = x; y1 = flushDenorm(y); return y; }
    void reset() { x1 = y1 = 0.f; }
};

// ---------------------------------------------------------------------------
/// PolyBLEP residual. t = phase in [0,1), dt = phase increment per sample.
inline float polyBlep(float t, float dt) {
    if (t < dt) { t /= dt; return t + t - t * t - 1.f; }
    if (t > 1.f - dt) { t = (t - 1.f) / dt; return t * t + t + t + 1.f; }
    return 0.f;
}
/// Integrated PolyBLEP (BLAMP) for triangle corners.
inline float polyBlamp(float t, float dt) {
    if (t < dt) { t = t / dt - 1.f; return -(1.f / 3.f) * t * t * t; }
    if (t > 1.f - dt) { t = (t - 1.f) / dt + 1.f; return (1.f / 3.f) * t * t * t; }
    return 0.f;
}

/// Equal-power pan, p in [-1, 1].
inline void panGains(float p, float& gl, float& gr) {
    const float a = (clampf(p, -1.f, 1.f) + 1.f) * (kPi * 0.25f);
    gl = std::cos(a); gr = std::sin(a);
}

}  // namespace pnb
