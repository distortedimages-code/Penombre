// Penombre — Piano: the action, keys and pedals as sound sources (docs/piano/README.md §7).
//
// Each mechanical event is a short contact force (a raised-cosine pulse whose length is that of the felt or cloth
// being compressed) that excites the resonances of the key frame / action / case (wooden modes, Q 4..10), plus,
// for the felts sliding on or off the strings, a short band-limited noise:
//   key bottom (the key hits the key bed; louder with velocity), hammer caught by the back check, key returning to
//   its rest rail, damper felt landing, sustain pedal pressed (thump + the damper rail lifting every damper: a soft
//   swish) and released (thump + the dampers landing).
// Every event has its own position in the stereo image (the key) and its own random grain (seeded per note).
#pragma once

#include <cstdint>

#include "../../dsp/Dsp.h"

namespace pnb {
namespace piano {

class Mechanics {
public:
    enum Kind { kKeyBottom = 0, kHammerCheck, kKeyRelease, kDamperFall, kPedalDown, kPedalUp, kNumKinds };
    static constexpr int kMaxEvents = 64;
    static constexpr int kModes = 6;

    void prepare(float sampleRate);
    void setModel(int model);
    void reset();
    /// amp: relative level (velocity-dependent, already scaled by the caller), pan -1..1, delay in samples.
    void trigger(Kind k, float amp, float pan, int delay, uint32_t seed);
    /// Adds stereo output into L, R (n samples).
    void process(int n, float* L, float* R);
    bool silent() const { return silent_; }

private:
    struct Event {
        bool on = false;
        Kind kind = kKeyBottom;
        int delay = 0, pos = 0, len = 1, noiseLen = 0;
        float amp = 0.f, gl = 0.7f, gr = 0.7f, thump = 1.f, knock = 0.f, noise = 0.f;
        Rng rng;
    };
    float fs_ = 48000.f;
    int model_ = 0;
    Event ev_[kMaxEvents];
    Biquad modeL_[kModes], modeR_[kModes];
    Svf noiseL_, noiseR_;
    OnePole noiseLpL_, noiseLpR_;
    float modeGain_[kModes] = {};
    bool silent_ = true;
    int quiet_ = 0;
};

}  // namespace piano
}  // namespace pnb
