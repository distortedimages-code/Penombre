// Penombre — "Friction" engine: sympathetic strings (viola d'amore / sitar-like halo).
//
// A bank of unbowed strings (up to 12, each up to 16 partials of a slightly stiff string) under the bridge. The
// bridge force of the bowed strings drives them (a string whose end moves with the bridge: forcing of partial n
// ~ n, radiated bridge force ~ n), and their own bridge force is added to what the body radiates. They resonate on
// the partials of the played notes that match their tuning and keep ringing after the bow leaves.
// The coupling is one-way (bowed strings -> sympathetic strings -> body): no feedback loop, unconditionally stable.
//
// Each partial is a complex one-pole (rotation) resonator, so a string can be retuned while it rings: setTuning()
// glides the strings to new pitches (chord tones / scale tones from the harmony) without clicks.
// The bank runs at half the internal rate when that rate is >= 80 kHz (all partials stay below 0.4 of its Nyquist).
#pragma once

#include "../../dsp/Dsp.h"

namespace pnb {
namespace friction {

class SympatheticBank {
public:
    static constexpr int kMaxStrings = 12;
    static constexpr int kPartials = 16;
    static constexpr int kSize = kMaxStrings * kPartials;  // multiple of 4

    void prepare(float fs);
    void reset();
    /// New tunings (Hz) for the first n strings (the others fall silent); glides there in ~60 ms.
    void setTuning(const float* hz, int n);
    /// T60 (s) of the fundamental at 220 Hz; higher partials decay faster.
    void setDecay(float t60);
    /// in: bridge force of the bowed strings; adds the sympathetic strings' bridge force (x level) into out.
    void process(const float* in, float* out, int n, float level);
    bool silent() const { return energy_ < 1e-6f; }
    int strings() const { return nStr_; }
    float tuning(int i) const { return cur_[i]; }

private:
    void updateCoefs();

    float fs_ = 48000.f, fsInt_ = 48000.f;
    int div_ = 1;
    int nStr_ = 0;
    float t60_ = 3.f;
    bool gliding_ = false, dirty_ = true;
    float target_[kMaxStrings] = {}, cur_[kMaxStrings] = {};
    alignas(32) float zr_[kSize] = {}, zi_[kSize] = {};
    alignas(32) float cr_[kSize] = {}, ci_[kSize] = {};
    alignas(32) float b_[kSize] = {}, g_[kSize] = {};
    float inAcc_ = 0.f, prevOut_ = 0.f, lastOut_ = 0.f;
    int phase_ = 0;
    float energy_ = 0.f;
    float glideA_ = 0.f;
};

}  // namespace friction
}  // namespace pnb
