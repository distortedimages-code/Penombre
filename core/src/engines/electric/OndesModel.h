// Penombre — "Electric": the Ondes, an electronic instrument played with a ribbon and an intensity key, heard through
// its three historical loudspeakers ("diffuseurs").
//
//  * Source: a beat-frequency oscillator, nearly pure, followed by the timbre filters: Sine, Peak (pulses, all
//    harmonics in cosine phase), Square, Creux (hollow: odd harmonics, a clarinet-like chalumeau) and Nasal (a pulse
//    through two nasal formants). Additive and band-limited by construction (complex-phasor recurrence, harmonics
//    faded before Nyquist). "Breath" adds the noise of the "souffle" switch, a band of noise that follows the pitch.
//  * Ribbon: the right hand's ring slides along the wire: glissandi between notes (a finger's mass-spring motion, a
//    longer slide for a larger interval, a slight overshoot), the finger lands a few cents off and corrects (scaled
//    by Life), and the vibrato is the finger's: irregular rate and depth, slightly asymmetric, delayed and faded in,
//    reduced while sliding. "Keyboard" plays the notes as keys (no glide).
//  * Intensity key ("touche"): the left hand presses a key whose resistance falls with pressure: the attack is a
//    gesture (fast for a hard touch, slow swells for a soft one), loudness ~ pressure^1.6; MPE pressure drives it
//    directly, MPE timbre the brightness, bend the ribbon.
//  * Diffuseurs (mixable):
//      Principal  a cone loudspeaker in a cabinet (box resonance, cone break-up, roll-off, soft excursion limit);
//      Palme      a loudspeaker that drives a soundboard carrying 24 metal strings: they resonate in sympathy
//                 (Karplus-Strong loops tuned with a Thiran allpass, uniform resonance gain), tuned chromatically or
//                 to the current harmony (setHarmonyPitches, any tuning): a halo of strings;
//      Metallique a gong driven by a moving-coil transducer: 48 inharmonic modes; the gong's large-amplitude
//                 (membrane-stretching) nonlinearity feeds the low modes' motion squared into the high modes: the
//                 metallic shimmer blooms when the gong is driven hard ("Gong").
#pragma once

#include <cstdint>

#include "../../dsp/Dsp.h"
#include "../../organic/Organic.h"

namespace pnb {
namespace electric {

constexpr int kOHarm = 40;
constexpr int kOSub = 16;          // control sub-block (internal samples)
constexpr int kOVoices = 2;
constexpr int kPalme = 24;
constexpr int kPalmeLen = 4096;    // string delay lines (lowest string 98 Hz at 384 kHz)
constexpr int kGong = 48;
constexpr int kOndesBlock = 64;

struct OndesSettings {
    int wave = 0;            // 0 Sine, 1 Peak, 2 Square, 3 Creux, 4 Nasal
    float bright = 0.5f;     // 0..1
    float breath = 0.1f;     // 0..1
    float touch = 0.4f;      // 0 fast .. 1 slow attack
    float release = 0.4f;    // 0..1
    bool duo = false;
    bool keyboard = false;
    float glide = 0.4f;      // 0..1
    float vibDepth = 0.35f;  // 0..1
    float vibRate = 5.6f;    // Hz
    float vibDelay = 0.35f;  // 0..1
    float principal = 0.8f, palme = 0.3f, metal = 0.f;
    bool palmeHarmony = true;
    float palmeDecay = 0.5f; // 0..1
    float gong = 0.4f;       // 0..1 (drive of the gong: shimmer)
    float drive = 0.2f;      // speaker drive 0..1
    float tone = 0.f;        // -1..1
    float life = 0.5f, wear = 0.3f;
    bool eco = false;
};

class OndesSynth {
public:
    void prepare(float fs);
    void reset();
    void setInstance(uint32_t seed);
    void set(const OndesSettings& s);
    void noteOn(float note, float velocity, const NoteVariation& v);
    void noteOff(float note);
    void allNotesOff(bool hard);
    void expression(float note, float pressure, float timbre, float bend);
    void setHarmony(const float* chord, int nChord, const float* scale, int nScale, float period);
    /// Slow tuning drift of the beat-frequency oscillator (cents), from the instrument's drift.
    void setDrift(float cents) { driftCents_ = cents; }
    /// Adds n (<= kOndesBlock) stereo samples.
    void render(int n, float* L, float* R);
    bool silent() const;

    // analysis (tests)
    float voicePitch(int v) const { return vo_[v].pitch; }
    float stringPitch(int s) const { return str_[s].pitch; }
    float gongHz(int i) const { return gongF_[i]; }

private:
    struct Voice {
        bool active = false, gate = false, expr = false;
        float key = -1.f;
        float target = 60.f, pitch = 60.f, pvel = 0.f, glideW = 30.f;
        float land = 0.f, landK = 0.99f;
        float press = 0.f, press2 = 0.f, pressTarget = 0.f, velPress = 0.7f, exprPress = 0.f;
        float attackT = 0.05f, amp = 0.f;
        float bend = 0.f, timbre = 0.5f;
        float age = 0.f, vibPh = 0.f, vibFade = 0.f, rateVar = 1.f, depthVar = 1.f;
        float n1 = 0.f, n2 = 0.f, n3 = 0.f;      // slow noises (rate / depth wander, tremor)
        float pc = 1.f, ps = 0.f;                // phasor
        float bright = 0.f;
        int delay = 0;
        float bpS1 = 0.f, bpS2 = 0.f, bpT1 = 0.f, bpT2 = 0.f;  // breath band-pass states (two in series)
        Rng rng{1u};
        float hA[kOHarm] = {}, hB[kOHarm] = {};  // harmonic amplitudes of the last sub-block (interpolated)
        int hN = 0;
        int stack[8] = {};
        float stackKey[8] = {};
        int nStack = 0;
    };
    struct PString {
        float buf[kPalmeLen];
        int w = 0, di = 1;
        float apC = 0.f, apX = 0.f, apY = 0.f, lp = 0.f, lpA = 0.1f, g = 0.99f, drive = 0.f;
        float pitch = 60.f, target = 60.f, gm = 1.f, panL = 0.7f, panR = 0.7f;
        bool retune = false;
    };
    void voiceOn(Voice& vo, float note, float velocity, const NoteVariation& v, bool legato);
    void renderVoice(Voice& vo, int n, float* out);
    void tuneString(PString& s, float pitch);
    void palmeTargets();
    float waveAmp(int wave, int h, float f0) const;

    float fs_ = 96000.f, k_ = 1.f / 96000.f;
    OndesSettings set_;
    Voice vo_[kOVoices];
    unsigned order_ = 0;
    unsigned voAge_[kOVoices] = {};
    // timbre tables (sine / cosine coefficients), per wave
    float tabS_[5][kOHarm] = {}, tabC_[5][kOHarm] = {}, norm_[5] = {};
    float log2n_[kOHarm + 1] = {};
    // speakers
    Biquad prHp_, prPk_, prLp_, paHp_, paLp_, paPk_, meHp_, mePk_;
    float toneApplied_ = 99.f;
    PString str_[kPalme];
    float chord_[12] = {}, scale_[16] = {}, period_ = 12.f;
    int nChord_ = 0, nScale_ = 0;
    bool harmDirty_ = true, palmeInit_ = false;
    float palmeDecayApplied_ = -1.f;
    // gong
    int nGong_ = kGong;
    float gongF_[kGong] = {}, gq_[kGong] = {}, gp_[kGong] = {}, ga2_[kGong] = {}, gA_[kGong] = {}, gb_[kGong] = {},
          gL_[kGong] = {}, gR_[kGong] = {}, gnl_[kGong] = {}, gw_[kGong] = {}, gRr_[kGong] = {};
    float stretch_ = 0.f, riseApplied_ = 1.f, vLp_ = 0.f, vA_ = 0.1f;
    float quiet_ = 0.f, driftCents_ = 0.f;
    float dispLp_ = 0.f, dispA_ = 0.01f;   // the plate's displacement under the transducer (Metallique)
    float sP_ = 0.f, sPa_ = 0.f, sM_ = 0.f, sTone_ = 0.f, sDrive_ = 0.f, sGong_ = 0.f;  // smoothed mix settings
    uint32_t seed_ = 1u;
    float buf_[kOndesBlock] = {};
};

}  // namespace electric
}  // namespace pnb
