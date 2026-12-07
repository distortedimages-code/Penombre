// Penombre — turns a stored impulse response into the one the convolver will use, in small steps
// (no allocation after prepare(); the work can be spread over audio blocks).
//
// 1. Size (time scale) and sample rate: band-limited resampling (Kaiser-windowed sinc, 16 zero crossings
//    each side, cut-off lowered when shrinking). Stretching the IR by s scales every delay of the room by s
//    and its modes by 1/s: the "scale model" law of room acoustics (a room s times larger, same materials).
// 2. Decay and damping (spaces only): the IR is split into three complementary bands (one-pole crossovers
//    at 300 Hz and 3 kHz; low + mid + high = IR exactly) and each band gets a gain envelope
//        g_b(t) = exp(-kappa_b (t - t0)),  t > t0 = 40 ms (the direct sound and early reflections are kept),
//        kappa_b = 6.91 (1 / T'_b - 1 / T_b),
//    where T_b is the measured T30 of the band (ImpulseBank::analyse), times the size, and
//    T'_b = T_b * decay * damp_b with damp_low = 1, damp_mid = 1 - 0.35 d, damp_high = 1 - 0.75 d.
//    Shortening is exact; lengthening amplifies the existing tail (capped at +24 dB) up to the end of the IR.
// 3. Level: half of the energy change (in dB) is compensated, like CloudsReverb: a longer room still sounds
//    a little louder, but turning "Déclin" does not jump in level.
#pragma once

#include <vector>

#include "ImpulseBank.h"

namespace pnb {

struct ShapeParams {
    double size = 1.0;      // time scale (0.5 .. 1.6)
    float decay = 1.f;      // decay-time ratio (0.25 .. 2)
    float damping = 0.f;    // 0..1: extra decay of the highs
    bool envelope = false;  // apply decay / damping (spaces)
    bool operator==(const ShapeParams& o) const {
        return size == o.size && decay == o.decay && damping == o.damping && envelope == o.envelope;
    }
    bool operator!=(const ShapeParams& o) const { return !(*this == o); }
};

class ImpulseShaper {
public:
    /// maxTaps: longest output (at the engine rate). Allocates.
    void prepare(int maxTaps);
    /// Starts shaping `src` for `engineRate`. src must stay valid until done (ImpulseBank never frees it).
    void begin(const ImpulseData* src, double engineRate, const ShapeParams& p);
    /// Work worth about `budget` flops; true when done.
    bool step(double budget);
    void runToEnd() { while (!step(1e30)) {} }
    bool busy() const { return src_ != nullptr; }
    void cancel() { src_ = nullptr; }

    const float* const* channels() const { return out_; }
    int taps() const { return taps_; }
    /// Level compensation to apply when building the kernel.
    float gain() const { return gain_; }

private:
    float sincAt(float x) const;  // windowed sinc, |x| <= kZeros

    static constexpr int kZeros = 16, kRes = 512;
    std::vector<float> table_;
    std::vector<float> buf_[2];
    float* out_[2] = {nullptr, nullptr};
    int maxTaps_ = 0;

    const ImpulseData* src_ = nullptr;
    ShapeParams p_;
    double rate_ = 48000.0, q_ = 1.0;  // output samples per source sample
    float fc_ = 1.f;                   // cut-off relative to the source Nyquist
    int taps_ = 0, pos_ = 0, phase_ = 0;
    bool truncated_ = false;
    double e0_ = 0.0, e1_ = 0.0;
    float gain_ = 1.f;
    // envelope state
    float kappa_[3] = {0.f, 0.f, 0.f};
    float lp1s_[2] = {0.f, 0.f}, lp2s_[2] = {0.f, 0.f}, g1_ = 0.f, g2_ = 0.f;
    float env_[3] = {1.f, 1.f, 1.f}, envMul_[3] = {1.f, 1.f, 1.f};
    int t0_ = 0;
};

}  // namespace pnb
