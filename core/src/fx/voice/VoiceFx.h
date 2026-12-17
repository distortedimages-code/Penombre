// Penombre — per-track voice effects (tN.vfx.*, docs/MOTEURS_V2.md, docs/VOICE_FX.md):
// colour -> chorus -> reverberation, at the host rate, after the engine and the instrument body, before the
// track's level, pan and sends. Part of each sound and of its presets.
//
// Stereo in place, no latency on the dry path (the modulated delays of Tape, Dust, Rotary and the chorus wet
// path are a few milliseconds by nature; the reverberation has its pre-delay). Every parameter is smoothed and
// type changes cross-fade (the reverberation lets the old room ring out). The chain rests when it is off, or
// when its input has been silent for a while and no tail is left.
#pragma once

#include "../../Params.h"
#include "VoiceChorus.h"
#include "VoiceColour.h"
#include "VoiceReverb.h"

namespace pnb {

/// Local indices of the voice-effect parameters (order of the table in docs/MOTEURS_V2.md).
struct VfxP {
    enum : int {
        Chorus, ChRate, ChDepth, ChMix,
        Color, ColorAmt, ColorRate,
        Reverb, RvSize, RvDecay, RvPredelay, RvDamp, RvLow, RvMod, RvWidth, RvMix,
        Count
    };
};

class VoiceFx {
public:
    /// Registers the 16 parameters (ids, names, ranges, defaults and choices of docs/MOTEURS_V2.md).
    /// The choices are not LFO targets (a change cross-fades units); everything else is.
    static void addParams(ParamBuilder& b);

    void prepare(double sampleRate, int maxBlock);
    void reset();
    /// Plain values, VfxP order. Once per block.
    void setParams(const float* p);
    /// Chord tones of the current harmony (fractional MIDI pitches around the 4th register) for Halo.
    void setHarmony(const float* pitches, int count, float period) { colour_.setHarmony(pitches, count, period); }
    /// In place, n <= maxBlock.
    void process(float* L, float* R, int n);
    /// True when every effect is off and nothing is left to ring.
    bool idle() const { return !colour_.busy() && !chorus_.busy() && !reverb_.busy(); }
    const vfx::VoiceColour& colour() const { return colour_; }
    const vfx::VoiceReverb& reverb() const { return reverb_; }

private:
    double sr_ = 48000.0;
    vfx::VoiceColour colour_;
    vfx::VoiceChorus chorus_;
    vfx::VoiceReverb reverb_;
    long quiet_ = 0;  // samples of silent input
};

}  // namespace pnb
