// Penombre — Piano: the other strings of the instrument, resonating through the bridge (docs/piano/README.md §6).
//
// One waveguide per key (A0..C8, 88 strings; Eco: every other key), each tuned like the voices (stretch, the
// instrument's key errors, the current microtonal scale), driven by the bridge motion that the sounding notes
// create (bridge velocity = force / bridge impedance), and pushing back on the bridge (its force goes into the
// soundboard zone of its key). A string rings only while its damper is off it: sustain pedal (half pedal: partly,
// the bass more than the treble), the top keys that have no dampers, and silently held keys. Keys that a voice is
// playing are muted here (their own voice is that string). Strings asleep cost nothing.
// Grands also have their "duplex scale": the short rear segments of the treble strings, between the bridge and the
// hitch pin, never damped and tuned high (here an octave and a fifth above the key, +-15 cents): a faint shimmer.
#pragma once

#include <cstdint>
#include <vector>

#include "PianoVoice.h"

namespace pnb {
namespace piano {

class Sympathetic {
public:
    static constexpr int kKeys = 88;     ///< the speaking strings of keys 21..108
    static constexpr int kDuplex = 22;   ///< grands: the rear (duplex) segments of keys 64..106 (every other key)
    static constexpr int kStrings = kKeys + kDuplex;
    /// Nominal key (MIDI) of string i: its key for i < kKeys, the duplex segment's own pitch (octave + fifth above
    /// its key) beyond.
    static float nominalKey(int i) { return i < kKeys ? (float)(21 + i) : (float)(64 + 2 * (i - kKeys)) + 19.f; }
    static float baseKey(int i) { return i < kKeys ? (float)(21 + i) : (float)(64 + 2 * (i - kKeys)); }
    void prepare(float sampleRate);
    void reset();
    /// Tuning (MIDI pitch of partial 1) and physics of each string. glideSec: retuning time.
    void setString(int i, float pitch, float t60, float t60Damped, float hfCorner, float Z, float glideSec);
    void setQuality(int quality) { step_ = quality <= 0 ? 2 : 1; }
    /// Damper state of string i: 0 = free .. 1 = damped. Ramped.
    void setDamper(int i, float e) { target_[i] = e; }
    /// Mute string i (its key is sounding in a voice).
    void setBusy(int i, bool busy) { busy_[i] = busy; }
    /// in: bridge drive (sum of the voices' bridge forces); level: coupling (0 = off). Adds into the zones.
    void process(const float* in, float level, int n, float* const* zones);
    bool silent() const { return awake_ == 0; }
    int awake() const { return awake_; }
    float pitch(int i) const { return pitch_[i]; }
    /// Analysis: block peak of the string's wave, damper state, loop gain at DC.
    float energy(int i) const { return energy_[i]; }
    float damper(int i) const { return damp_[i]; }
    float loopGain(int i) const { return b0_[i] / (1.f + a1_[i]); }
    bool asleep(int i) const { return asleep_[i]; }

private:
    void coefs(int i);
    float fs_ = 48000.f;
    int step_ = 1;
    std::vector<float> buf_;
    int off_[kStrings] = {}, mask_[kStrings] = {};
    uint32_t w_ = 0;
    float pitch_[kStrings] = {}, delay_[kStrings] = {}, delayTarget_[kStrings] = {}, delayStep_[kStrings] = {};
    int glideLeft_[kStrings] = {};
    float t60_[kStrings] = {}, t60d_[kStrings] = {}, hf_[kStrings] = {}, z_[kStrings] = {};
    float gF_[kStrings] = {}, aF_[kStrings] = {}, gD_[kStrings] = {}, aD_[kStrings] = {};
    float b0_[kStrings] = {}, a1_[kStrings] = {}, y1_[kStrings] = {};
    float damp_[kStrings] = {}, target_[kStrings] = {};
    bool busy_[kStrings] = {};
    float out_[kStrings] = {};  // muting gain (ramped)
    float zw_[kStrings][kZones] = {};
    int z0_[kStrings] = {};  // the two zones a string feeds (triangular weights): z0_, z0_ + 1
    float energy_[kStrings] = {};
    float dc_[kStrings] = {};  // slow mean of the wave: the loop's DC mode is inaudible and must not keep it awake
    bool asleep_[kStrings] = {};
    int dampedFor_[kStrings] = {};  // blocks spent fully damped (after ~1 s only the loop's DC mode is left)
    int awake_ = 0;
    float hpX_ = 0.f, hpY_ = 0.f, hpR_ = 0.998f;  // drive high-pass (no DC into the loops: their DC mode barely decays)
    std::vector<float> in_;
};

}  // namespace piano
}  // namespace pnb
