// Penombre — "Electric": small DSP parts shared by the models (tube stage, amplifier and speaker voicings).
#pragma once

#include <cmath>
#include <cstdint>

#include "../../dsp/Dsp.h"

namespace pnb {
namespace electric {

inline float hash01(uint32_t x) {
    x ^= x >> 16; x *= 0x7feb352du;
    x ^= x >> 15; x *= 0x846ca68bu;
    x ^= x >> 16;
    return (float)(x >> 8) * (1.f / 16777216.f);
}
inline float hashGauss(uint32_t x) {
    const float u1 = 1.f - hash01(x), u2 = hash01(x * 0x9e3779b1u + 0x632be5abu);
    float g = std::sqrt(-2.f * std::log(u1)) * std::cos(kTwoPi * u2);
    return g > 2.5f ? 2.5f : (g < -2.5f ? -2.5f : g);
}

/// One triode-like gain stage: asymmetric soft saturation (grid conduction on one side, cut-off on the other),
/// unity small-signal slope. The bias moves the operating point: more bias = more even harmonics.
struct TubeStage {
    float bias = 0.2f, tb = 0.f, norm = 1.f;
    void setBias(float b) {
        bias = b;
        tb = std::tanh(b);
        norm = 1.f / (1.f - tb * tb);
    }
    inline float tick(float x) const { return (fastTanh(x + bias) - tb) * norm; }
};

/// Amplifier + loudspeaker of one model (one channel): input stage, tube / transistor stage driven by "Drive",
/// tone tilt, then the cabinet (loudspeaker resonance, cone break-up peak, roll-off) blended with the direct signal.
struct AmpVoicing {
    float preHp;                 // coupling-capacitor high-pass (Hz)
    float bias;                  // tube stage asymmetry
    float maxDriveDb;            // input gain at Drive 100 %
    float tiltLo, tiltHi;        // tone shelves (Hz)
    float cabHp, cabHpQ;         // speaker + box resonance (high-pass)
    float cabPk, cabPkQ, cabPkDb;// cone break-up
    float cabLp, cabLpQ;         // roll-off
    float headroom;              // > 1: the stage saturates at a lower level (small signals unchanged)
};

class AmpChannel {
public:
    void prepare(float fs) { fs_ = fs; dc_.prepare(fs, 12.f); dirty_ = true; reset(); }
    void reset() {
        pre_.reset(); dc_.reset(); lo_.reset(); hi_.reset(); hp_.reset(); pk_.reset(); lp_.reset();
    }
    void setVoicing(const AmpVoicing& v) {
        v_ = v;
        invHr_ = 1.f / std::max(v.headroom, 0.1f);
        dirty_ = true;
    }
    /// drive 0..1, tone -1..1 (dark .. bright), speaker 0..1 (direct .. cabinet), bias offset (drift)
    void set(float drive, float tone, float speaker, float biasOffset) {
        if (dirty_ || std::fabs(tone - tone_) > 1e-3f) {
            tone_ = tone;
            lo_.set(Biquad::LowShelf, v_.tiltLo, 0.7f, -5.f * tone, fs_);
            hi_.set(Biquad::HighShelf, v_.tiltHi, 0.7f, 6.f * tone, fs_);
        }
        if (dirty_) {
            pre_.set(Biquad::HighPass, v_.preHp, 0.6f, 0.f, fs_);
            hp_.set(Biquad::HighPass, v_.cabHp, v_.cabHpQ, 0.f, fs_);
            pk_.set(Biquad::Peak, v_.cabPk, v_.cabPkQ, v_.cabPkDb, fs_);
            lp_.set(Biquad::LowPass, v_.cabLp, v_.cabLpQ, 0.f, fs_);
            dirty_ = false;
        }
        tube_.setBias(v_.bias + biasOffset);
        gIn_ = std::pow(10.f, v_.maxDriveDb * drive * drive * 0.05f);
        gOut_ = 1.f / std::pow(gIn_, 0.82f);  // most of the gain comes back as saturation
        spk_ = speaker;
    }
    inline float tick(float x) {
        float y = pre_.tick(x);
        y = tube_.tick(y * gIn_ * v_.headroom) * gOut_ * invHr_;
        y = dc_.tick(y);
        y = hi_.tick(lo_.tick(y));
        const float c = lp_.tick(pk_.tick(hp_.tick(y)));
        return y + spk_ * (c - y);
    }

private:
    float fs_ = 48000.f, tone_ = 99.f, gIn_ = 1.f, gOut_ = 1.f, spk_ = 0.f, invHr_ = 1.f;
    bool dirty_ = true;
    AmpVoicing v_{20.f, 0.2f, 24.f, 200.f, 3000.f, 70.f, 0.8f, 2000.f, 1.f, 2.f, 6000.f, 0.7f, 1.f};
    Biquad pre_, lo_, hi_, hp_, pk_, lp_;
    DcBlocker dc_;
    TubeStage tube_;
};

/// Linear ramp of a control value across a block (no zipper noise on per-sample paths).
struct Ramp {
    float v = 0.f, step = 0.f;
    void begin(float target, int n) { step = n > 0 ? (target - v) / (float)n : 0.f; }
    void snap(float x) { v = x; step = 0.f; }
    inline float next() { v += step; return v; }
};

}  // namespace electric
}  // namespace pnb
