// Penombre — building blocks of the per-track voice effects (docs/VOICE_FX.md).
// Header-only, no allocation outside init(), no locks.
#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstring>
#include <vector>

#include "../../dsp/Dsp.h"

namespace pnb {
namespace vfx {

/// Delay buffer with "samples ago" reads made BEFORE the current write: read(d) = x[n - d] where n is the index
/// of the sample about to be written (d >= 1). A loop "read(d) -> ... -> write()" therefore has a period of
/// exactly d samples.
class Delay {
public:
    void init(int maxDelay) {
        size_ = 4;
        while (size_ < maxDelay + 8) size_ <<= 1;
        mask_ = size_ - 1;
        buf_.assign((size_t)size_, 0.f);
        w_ = 0;
    }
    void clear() { std::fill(buf_.begin(), buf_.end(), 0.f); }
    int capacity() const { return size_ - 8; }
    inline void write(float x) {
        buf_[(size_t)w_] = x;
        w_ = (w_ + 1) & mask_;
    }
    inline float read(int d) const { return buf_[(size_t)((w_ - d) & mask_)]; }
    /// n consecutive samples of the past, oldest first, from the one `d` samples back: points into the buffer, or
    /// to `tmp` (room for n) when they wrap around its end.
    inline const float* span(int d, int n, float* tmp) const {
        const int s = (w_ - d) & mask_;
        if (s + n <= size_) return buf_.data() + s;
        const int a = size_ - s;
        std::copy_n(buf_.data() + s, a, tmp);
        std::copy_n(buf_.data(), n - a, tmp + a);
        return tmp;
    }
    inline void writeBlock(const float* x, int n) {
        const int a = std::min(n, size_ - w_);
        std::copy_n(x, a, buf_.data() + w_);
        std::copy_n(x + a, n - a, buf_.data());
        w_ = (w_ + n) & mask_;
    }
    /// Cubic Hermite (Catmull-Rom) interpolation, d >= 2 (reads x[n-d+1] .. x[n-d-2]).
    inline float readHermite(float d) const {
        const int i = (int)d;
        const float t = d - (float)i;
        const float ym1 = read(i - 1), y0 = read(i), y1 = read(i + 1), y2 = read(i + 2);
        const float c1 = 0.5f * (y1 - ym1);
        const float c2 = ym1 - 2.5f * y0 + 2.f * y1 - 0.5f * y2;
        const float c3 = 0.5f * (y2 - ym1) + 1.5f * (y0 - y1);
        return ((c3 * t + c2) * t + c1) * t + y0;
    }
    inline float readLinear(float d) const {
        const int i = (int)d;
        const float t = d - (float)i;
        const float a = read(i), b = read(i + 1);
        return a + (b - a) * t;
    }

private:
    std::vector<float> buf_;
    int size_ = 0, mask_ = 0, w_ = 0;
};

/// C delay lines sharing one write position, interleaved in one buffer (cheap multichannel diffusion steps).
template <int C>
class MultiDelay {
public:
    void init(int maxDelay) {
        size_ = 4;
        while (size_ < maxDelay + 4) size_ <<= 1;
        mask_ = size_ - 1;
        buf_.assign((size_t)(size_ * C), 0.f);
        w_ = 0;
    }
    void clear() { std::fill(buf_.begin(), buf_.end(), 0.f); }
    /// out[k] = x_k[n - len[k]] (len >= 1), then x_k[n] = in[k]. in and out may be the same array.
    inline void tick(const float* in, float* out, const int* len) {
        float* b = buf_.data();
        float tmp[C];
        for (int k = 0; k < C; ++k) tmp[k] = b[(size_t)(((w_ - len[k]) & mask_) * C + k)];
        float* dst = b + (size_t)w_ * C;
        for (int k = 0; k < C; ++k) dst[k] = in[k];
        for (int k = 0; k < C; ++k) out[k] = tmp[k];
        w_ = (w_ + 1) & mask_;
    }

private:
    std::vector<float> buf_;
    int size_ = 0, mask_ = 0, w_ = 0;
};

/// First-order shelving section designed by the bilinear transform (prewarped at the crossover).
/// Low shelf: DC gain G, Nyquist gain 1. High shelf: DC gain 1, Nyquist gain G. The transition is centred
/// (geometrically) on the crossover frequency.
struct Shelf1 {
    float b0 = 1.f, b1 = 0.f, a1 = 0.f, x1 = 0.f, y1 = 0.f;
    void setLow(float fc, float G, float sr) {
        G = std::max(G, 1e-4f);
        const double wc = 2.0 * kPiD * fc, K = wc / std::tan(kPiD * fc / sr), sg = std::sqrt((double)G);
        // H(s) = (s + G w0) / (s + w0), w0 = wc / sqrt(G)
        const double w0 = wc / sg;
        set(1.0, G * w0, w0, K);
    }
    void setHigh(float fc, float G, float sr) {
        G = std::max(G, 1e-4f);
        const double wc = 2.0 * kPiD * fc, K = wc / std::tan(kPiD * fc / sr), sg = std::sqrt((double)G);
        // H(s) = (G s + w0) / (s + w0), w0 = wc sqrt(G)
        const double w0 = wc * sg;
        set(G, w0, w0, K);
    }
    /// |H(e^jw)|, w in radians per sample.
    float magnitude(float w) const {
        const std::complex<double> z1 = std::polar(1.0, -(double)w);
        return (float)std::abs(((double)b0 + (double)b1 * z1) / (1.0 + (double)a1 * z1));
    }
    inline float tick(float x) {
        const float y = b0 * x + b1 * x1 - a1 * y1;
        x1 = x;
        y1 = y;
        return y;
    }
    void reset() { x1 = y1 = 0.f; }

private:
    // analog (bs s + b0s) / (s + a0s) -> digital, s = K (1 - z^-1) / (1 + z^-1)
    void set(double bs, double b0s, double a0s, double K) {
        const double d = K + a0s;
        b0 = (float)((bs * K + b0s) / d);
        b1 = (float)((b0s - bs * K) / d);
        a1 = (float)((a0s - K) / d);
    }
};

/// Frequency-dependent loss of one recirculating path (Jot & Chaigne 1991): a low shelf, a high shelf and a gain,
/// fitted so that a signal travelling `len` samples per pass decays with T60 = tLow at DC, tMid in the 1 kHz octave
/// band (mean dB loss over 707..1414 Hz, as an octave-band measurement sees it), tHigh at Nyquist.
/// Never exceeds unity gain (checked on a grid).
struct DecayFilter {
    Shelf1 lo, hi;
    float g = 0.f;
    inline float tick(float x) { return g * hi.tick(lo.tick(x)); }
    void reset() { lo.reset(); hi.reset(); }
    /// len: path length in samples; t*: T60 in seconds; fLow / fHigh: crossovers (Hz).
    void design(float len, float tLow, float tMid, float tHigh, float fLow, float fHigh, float sr) {
        auto gainFor = [&](float t) { return std::pow(10.f, -3.f * len / (sr * std::max(t, 0.01f))); };
        const float gL = gainFor(tLow), gM = gainFor(tMid), gH = gainFor(tHigh);
        static const float kBand[5] = {707.1f, 840.9f, 1000.f, 1189.2f, 1414.2f};
        float k = gM;
        for (int it = 0; it < 4; ++it) {  // k * geometric mean over the band of |LS(gL/k)| |HS(gH/k)| = gM
            lo.setLow(fLow, gL / k, sr);
            hi.setHigh(fHigh, gH / k, sr);
            float lm = 0.f;
            for (float f : kBand) {
                const float w = kTwoPi * f / sr;
                lm += std::log(std::max(lo.magnitude(w) * hi.magnitude(w), 1e-6f));
            }
            k = gM / std::exp(lm / 5.f);
        }
        lo.setLow(fLow, gL / k, sr);
        hi.setHigh(fHigh, gH / k, sr);
        g = k;
        // safety: a passive path (max gain < 1)
        float mx = 0.f;
        for (float f : {20.f, 60.f, 120.f, 250.f, 500.f, 1000.f, 2000.f, 4000.f, 8000.f, 16000.f}) {
            if (f >= 0.49f * sr) break;
            const float w = kTwoPi * f / sr;
            mx = std::max(mx, g * lo.magnitude(w) * hi.magnitude(w));
        }
        mx = std::max(mx, std::max(gL, gH));
        if (mx > 0.99995f) g *= 0.99995f / mx;
    }
};

/// Normalised fast Walsh-Hadamard transforms (orthogonal, lossless).
inline void hadamard4(float* x) {
    const float a = x[0] + x[1], b = x[0] - x[1], c = x[2] + x[3], d = x[2] - x[3];
    x[0] = 0.5f * (a + c); x[1] = 0.5f * (b + d); x[2] = 0.5f * (a - c); x[3] = 0.5f * (b - d);
}
inline void hadamard8(float* x) {
    for (int h = 1; h < 8; h <<= 1)
        for (int i = 0; i < 8; i += h << 1)
            for (int j = i; j < i + h; ++j) {
                const float a = x[j], b = x[j + h];
                x[j] = a + b;
                x[j + h] = a - b;
            }
    for (int i = 0; i < 8; ++i) x[i] *= 0.35355339f;
}
inline void hadamard16(float* x) {
    for (int h = 1; h < 16; h <<= 1)
        for (int i = 0; i < 16; i += h << 1)
            for (int j = i; j < i + h; ++j) {
                const float a = x[j], b = x[j + h];
                x[j] = a + b;
                x[j + h] = a - b;
            }
    for (int i = 0; i < 16; ++i) x[i] *= 0.25f;
}
/// Sign (+1/-1) of entry (r, c) of the Sylvester Hadamard matrix.
inline float hadamardSign(int r, int c) {
    int v = r & c, p = 0;
    while (v) { p ^= v & 1; v >>= 1; }
    return p ? -1.f : 1.f;
}

/// Linear per-sample ramp towards a value given once per block.
struct Ramp {
    float v = 0.f, step = 0.f;
    void set(float target, int n) { step = n > 0 ? (target - v) / (float)n : 0.f; if (n <= 0) v = target; }
    void jump(float x) { v = x; step = 0.f; }
    inline float tick() { v += step; return v; }
};

/// One-pole smoother of a control value (per block), snaps when close (no denormal tail).
struct Glide {
    float y = 0.f, a = 1.f;
    void setTime(float seconds, float updatesPerSecond) {
        a = seconds <= 0.f ? 1.f : 1.f - std::exp(-1.f / (seconds * updatesPerSecond));
    }
    float tick(float target) {
        y += a * (target - y);
        if (std::fabs(target - y) < 1e-7f * (1.f + std::fabs(target))) y = target;
        return y;
    }
};

/// Peak-ish envelope follower (attack / release one-poles on |x|).
struct EnvFollower {
    float e = 0.f, aa = 0.f, ar = 0.f;
    void set(float attackS, float releaseS, float sr) {
        aa = 1.f - std::exp(-1.f / (std::max(attackS, 1e-5f) * sr));
        ar = 1.f - std::exp(-1.f / (std::max(releaseS, 1e-5f) * sr));
    }
    inline float tick(float x) {
        const float a = std::fabs(x);
        e += (a > e ? aa : ar) * (a - e);
        return e;
    }
    void reset() { e = 0.f; }
};

/// Second-order Butterworth-type sections (RBJ) chained, for band limits.
struct Lp2x {
    Biquad s[2];
    int n = 1;
    void set(float fc, float sr, int sections) {
        n = std::clamp(sections, 1, 2);
        for (int k = 0; k < n; ++k) s[k].set(Biquad::LowPass, fc, k == 0 && n == 2 ? 0.5412f : (n == 2 ? 1.3066f : 0.7071f), 0.f, sr);
    }
    inline float tick(float x) { for (int k = 0; k < n; ++k) x = s[k].tick(x); return x; }
    void reset() { for (auto& b : s) b.reset(); }
};

/// Cheap smooth random generator for LFO wander: a slowly re-targeted, twice smoothed value in -1..1.
struct Wander {
    Rng rng{0x1234567u};
    float a = 0.f, b = 0.f, target = 0.f, coef = 0.f, p = 0.f;
    void init(uint32_t seed, float rateHz, float updatesPerSecond) {
        rng.seed(seed * 2654435761u + 0x9e3779b9u);
        coef = 1.f - std::exp(-kTwoPi * rateHz / updatesPerSecond);
        p = rateHz / updatesPerSecond;
        target = rng.bi();
        a = b = target * 0.5f;
    }
    float tick() {
        if (rng.uni() < p) target = rng.bi();
        a += coef * (target - a);
        b += coef * (a - b);
        return b;
    }
};

/// First-order antiderivative anti-aliased tanh (Parker, Zavalishin & Le Bivic 2016).
struct AdaaTanh {
    float x1 = 0.f, f1 = 0.f;
    bool known = true;  // f1 == F(x1)
    static inline float F(float x) {  // log(cosh(x)), overflow-safe
        const float a = std::fabs(x);
        return a > 9.f ? a - 0.6931472f : std::log(std::cosh(x));
    }
    /// Mean of tanh over [x1, x]. The difference quotient of F loses its digits when x is close to x1 (a gritty
    /// noise near -64 dBFS with single precision at |d| = 1e-4): below 0.1 a Taylor expansion about the middle is
    /// used instead (error under 3e-7).
    inline float tick(float x) {
        const float d = x - x1;
        float y;
        if (std::fabs(d) < 0.1f) {
            const float t = std::tanh(0.5f * (x + x1));
            y = t - d * d * (1.f / 12.f) * t * (1.f - t * t);
            known = false;
        } else {
            if (!known) f1 = F(x1);
            const float f = F(x);
            y = (f - f1) / d;
            f1 = f;
            known = true;
        }
        x1 = x;
        return y;
    }
    void reset() { x1 = f1 = 0.f; known = true; }
};

inline float equalPowerDry(float m) { return m >= 1.f ? 0.f : std::cos(0.5f * kPi * clampf(m, 0.f, 1.f)); }
inline float equalPowerWet(float m) { return m <= 0.f ? 0.f : (m >= 1.f ? 1.f : std::sin(0.5f * kPi * m)); }

/// Input fade-in after a reset: a delay line starts empty, so its signal would otherwise start with a step.
struct FadeIn {
    float g = 1.f, step = 0.f;
    void start(float seconds, float sr) { g = 0.f; step = 1.f / std::max(1.f, seconds * sr); }
    inline float tick() { if (g < 1.f) { g += step; if (g > 1.f) g = 1.f; } return g; }
};

}  // namespace vfx
}  // namespace pnb
