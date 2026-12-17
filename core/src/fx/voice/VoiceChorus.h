// Penombre — the chorus of the per-track voice effects (tN.vfx.chorus, docs/VOICE_FX.md).
//
// Chorus I / II, Ensemble and Dimension are built from a bucket-brigade delay model after Raffel & Smith (2010):
// anti-aliasing and reconstruction filters around the delay, the high-frequency loss of the sample-and-hold
// output, which follows the clock (it moves with the modulation), a 2:1 compander with its signal-dependent hiss,
// and a soft overload. Vibrato is a clean modulated delay, 100 % wet. The LFOs wander slightly (organic).
#pragma once

#include <cstdint>
#include <vector>

#include "VfxCommon.h"

namespace pnb {
namespace vfx {

enum class ChType : int { Off = 0, ChorusI, ChorusII, Ensemble, Dimension, Vibrato, Count };

/// One bucket-brigade line.
class Bbd {
public:
    void prepare(float sr, float maxDelayMs, uint32_t seed);
    void reset();
    /// filterHz: anti-aliasing / reconstruction cut-off; stages: BBD length (clock = stages / (2 delay)).
    void voice(float filterHz, int stages, float noiseDb);
    /// Per control block: delay (samples) at the end of the block.
    void setDelay(float samples, int blockLen) { delay_.set(samples, blockLen); updateClock(samples); }
    inline float tick(float x);

private:
    void updateClock(float delaySamples);
    float sr_ = 48000.f;
    Delay line_;
    Ramp delay_;
    Lp2x aa_, rec_;
    EnvFollower envIn_, envOut_;
    float shLp_ = 0.f, shCoef_ = 1.f;
    int stages_ = 512;
    float noise_ = 0.f;
    Rng rng_;
};

class VoiceChorus {
public:
    void prepare(double sr, int maxBlock);
    void reset();
    /// type: ChType; rate Hz; depth, mix 0..1. Once per block.
    void setParams(int type, float rateHz, float depth, float mix);
    /// In place. Returns false when nothing was done (off).
    bool process(float* L, float* R, int n);
    bool busy() const { return type_ != 0 || fade_ > 0.f; }

private:
    struct Unit {  // one chorus type and its own lines and LFOs (types cross-fade on a change)
        ChType type = ChType::ChorusI;
        Bbd bbd[4];
        Delay vib[2];
        float phase = 0.f, phase2 = 0.f;
        Wander wRate, wDepth;
        Ramp vibD;
        FadeIn fadeIn;
        float sr = 48000.f;
        bool fresh = true;
        void prepare(ChType t, float sr, uint32_t seed);
        void reset();
        /// adds the wet signal of this unit to wl / wr (Vibrato: replaces the dry part, see process)
        void process(const float* L, const float* R, float* wl, float* wr, int n, float rate, float depth, float sr);
    };
    double sr_ = 48000.0;
    Unit units_[(int)ChType::Count];
    int type_ = 0, prev_ = 0;
    float fade_ = 0.f;  // 1 -> 0: the previous type fades out
    Ramp dry_, wet_;
    float rate_ = 0.6f, depth_ = 0.5f, mix_ = 0.5f;
    Glide gRate_, gDepth_;
    bool first_ = true;
    std::vector<float> wl_, wr_, pl_, pr_;
    int quiet_ = 0;
};

}  // namespace vfx
}  // namespace pnb
