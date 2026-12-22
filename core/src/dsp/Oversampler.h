// Penombre — linear-phase half-band FIR oversampling (2x / 4x).
// Kaiser-windowed half-band designs computed at prepare() time.
//   stage A (base <-> 2x): 107 taps, passband ~0.44*fs_base/2.. stopband ~0.56, >100 dB
//   stage B (2x <-> 4x):    31 taps, wide transition, >100 dB
#pragma once

#include "Dsp.h"
#include "Simd4.h"

namespace pnb {

class HalfbandFir {
public:
    /// numTaps must be 4k+3. transition = (stop - pass) as a fraction of the filter's sample rate.
    void design(int numTaps, double attenuationDb) {
        n_ = numTaps;
        center_ = (n_ - 1) / 2;
        // Kaiser beta from attenuation
        const double A = attenuationDb;
        const double beta = A > 50.0 ? 0.1102 * (A - 8.7) : (A >= 21.0 ? 0.5842 * std::pow(A - 21.0, 0.4) + 0.07886 * (A - 21.0) : 0.0);
        auto bessel0 = [](double x) {
            double sum = 1.0, term = 1.0, k = 1.0;
            while (term > 1e-12 * sum) { term *= (x / (2.0 * k)) * (x / (2.0 * k)); sum += term; k += 1.0; }
            return sum;
        };
        const double i0b = bessel0(beta);
        double sum = 0.0;
        std::vector<double> h((size_t)n_);
        for (int i = 0; i < n_; ++i) {
            const int m = i - center_;
            double sinc = (m == 0) ? 0.5 : std::sin(kPiD * 0.5 * m) / (kPiD * m);
            const double r = (double)m / (double)center_;
            const double w = bessel0(beta * std::sqrt(std::max(0.0, 1.0 - r * r))) / i0b;
            h[(size_t)i] = sinc * w;
            sum += h[(size_t)i];
        }
        for (int i = 0; i < n_; ++i) h[(size_t)i] /= sum;  // unity DC gain
        // Half band: besides the centre, only the taps at an odd distance from it are not zero. They all fall on
        // samples of one parity, the centre on the other: two polyphase branches, a FIR and a plain delay.
        nt_ = 0;
        std::fill(taps_, taps_ + kMaxTaps, 0.f);
        for (int i = 0; i < n_; i += 2) taps_[nt_++] = (float)h[(size_t)i];
        centerTap_ = (float)h[(size_t)center_];
        mid_ = (center_ - 1) / 2;
        reset();
    }
    void reset() {
        std::fill(fir_, fir_ + 2 * kLen, 0.f);
        std::fill(dly_, dly_ + kLen, 0.f);
        pos_ = 0;
    }

    /// Decimate: consumes 2 input samples, produces 1.
    inline float decimate(float x0, float x1) {
        step();
        dly_[pos_] = x0;
        fir_[pos_] = fir_[pos_ + kLen] = x1;
        return centerTap_ * dly_[(pos_ + mid_) & (kLen - 1)] + fir();
    }
    /// Interpolate: consumes 1 input sample, produces 2 (y0 then y1).
    inline void interpolate(float x, float& y0, float& y1) {
        // zero-stuffed input: x, 0 ; gain 2 compensation. One branch per output sample.
        step();
        fir_[pos_] = fir_[pos_ + kLen] = x;
        y0 = 2.f * fir();
        y1 = 2.f * centerTap_ * fir_[pos_ + mid_];
    }
    int latency() const { return center_; }  // in samples at the high rate

private:
    static constexpr int kLen = 64;      // history of each branch (power of two, >= number of FIR taps)
    static constexpr int kMaxTaps = 56;  // 107 taps: 54 in the FIR branch, padded to a multiple of 4
    inline void step() { pos_ = (pos_ - 1) & (kLen - 1); }
    /// FIR branch: fir_[pos_] is the newest sample, the mirrored copy makes the window contiguous.
    inline float fir() const {
        const float* w = fir_ + pos_;
        simd::F4 a = simd::splat(0.f), b = a;
        for (int k = 0; k < nt_; k += 8) {
            a += simd::load4(taps_ + k) * simd::load4(w + k);
            b += simd::load4(taps_ + k + 4) * simd::load4(w + k + 4);
        }
        return simd::hsum(a + b);
    }
    int n_ = 0, center_ = 0, pos_ = 0, nt_ = 0, mid_ = 0;
    float centerTap_ = 0.5f;
    alignas(16) float taps_[kMaxTaps] = {};
    alignas(16) float fir_[2 * kLen] = {};
    float dly_[kLen] = {};
};

/// Multi-stage oversampler for one channel. factor 1, 2 or 4.
class Oversampler {
public:
    void prepare(int factor, int maxBaseBlock) {
        factor_ = (factor >= 4) ? 4 : (factor >= 2 ? 2 : 1);
        a_.design(107, 110.0);
        b_.design(31, 110.0);
        tmp_.assign((size_t)(maxBaseBlock * 2 + 8), 0.f);
    }
    int factor() const { return factor_; }
    void reset() { a_.reset(); b_.reset(); }

    /// in: nBase*factor samples at high rate -> out: nBase samples.
    void downsample(const float* in, float* out, int nBase) {
        if (factor_ == 1) { if (in != out) std::memcpy(out, in, sizeof(float) * (size_t)nBase); return; }
        if (factor_ == 2) {
            for (int i = 0; i < nBase; ++i) out[i] = a_.decimate(in[2 * i], in[2 * i + 1]);
            return;
        }
        float* t = tmp_.data();
        for (int i = 0; i < 2 * nBase; ++i) t[i] = b_.decimate(in[2 * i], in[2 * i + 1]);
        for (int i = 0; i < nBase; ++i) out[i] = a_.decimate(t[2 * i], t[2 * i + 1]);
    }
    /// in: nBase samples -> out: nBase*factor samples.
    void upsample(const float* in, float* out, int nBase) {
        if (factor_ == 1) { if (in != out) std::memcpy(out, in, sizeof(float) * (size_t)nBase); return; }
        if (factor_ == 2) {
            for (int i = 0; i < nBase; ++i) a_.interpolate(in[i], out[2 * i], out[2 * i + 1]);
            return;
        }
        float* t = tmp_.data();
        for (int i = 0; i < nBase; ++i) a_.interpolate(in[i], t[2 * i], t[2 * i + 1]);
        for (int i = 0; i < 2 * nBase; ++i) b_.interpolate(t[i], out[2 * i], out[2 * i + 1]);
    }

private:
    int factor_ = 1;
    HalfbandFir a_, b_;
    std::vector<float> tmp_;
};

}  // namespace pnb
