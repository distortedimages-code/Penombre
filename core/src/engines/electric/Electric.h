// Penombre — "Electric": electric and electronic keyboards as physical models (docs/electric/README.md).
//
// Models (choice "model"):
//   Tine Piano       neoprene-tipped hammer, steel tine welded to a tuned tone bar, electromagnetic pickup (bark when
//                    played hard), damper felt, mechanical thump (TineVoice.h)
//   Reed Piano       felt hammer, flat steel reed with its solder tip, electrostatic pickup (the bite), small
//                    amplifier and speakers (TineVoice.h)
//   Tonewheel Organ  91 wheels on the published gear ratios, 9 drawbars with foldback, key contacts that click and
//                    bounce, leakage, single-trigger percussion, scanner vibrato / chorus, tube preamp (Tonewheel.h);
//                    the rotating speaker is the track's "Rotary" colour (vfx.color)
//   Ondes            ribbon and intensity key, timbre filters, the Principal, Palme (sympathetic strings tuned to the
//                    harmony) and Metallique (gong) loudspeakers (OndesModel.h)
//   Bell Tines       a soft tine piano voiced for bells: bare tines struck nearer their middle, a tone bar whose
//                    overtone is tuned two octaves up, pickups nearly centred (octave sparkle)
// Every note goes through the shared organic layer (organic/Organic.h): per-note variation of the touch, the
// instrument's own uneven voicing (pickup distance and offset, tone-bar tuning, decay per key), slow drift (tube
// warmth, motor speed), the vibrating state of a re-struck tine.
#pragma once

#include <cstdint>
#include <vector>

#include "../../organic/Organic.h"
#include "../../presets/Preset.h"
#include "../Instrument.h"
#include "ElectricDsp.h"
#include "OndesModel.h"
#include "TineVoice.h"
#include "Tonewheel.h"

namespace pnb {

class Electric : public Instrument {
public:
    static constexpr const char* kId = "electric";
    static constexpr const char* kName = "Electric";

    enum Model { kTinePiano = 0, kReedPiano, kOrgan, kOndes, kBellTines, kNumModels };
    enum Param {
        kModel = 0,
        kHardness, kStrike, kDynamics, kMech,                         // Hammer
        kDecay, kBell, kBar, kDamper,                                 // Tine / Reed
        kPickup, kVoicing, kCoil,                                     // Pickup
        kDrive, kTone, kSpeaker, kLevel,                              // Amp
        kDb16, kDb513, kDb8, kDb4, kDb223, kDb2, kDb135, kDb113, kDb1,// Drawbars
        kClick, kLeakage, kTuning,                                    // Organ
        kPerc, kPercHarm, kPercDecay, kPercVol,                       // Percussion
        kScanner,                                                     // Vibrato
        kWave, kBright, kBreath, kTouch, kRelease, kHands,            // Ondes
        kPlay, kGlide, kVibDepth, kVibRate, kVibDelay,                // Ribbon
        kPrincipal, kPalme, kMetal, kPalmeTuning, kPalmeRing, kGong,  // Speakers
        kVoices,                                                      // Voices
        kLife, kWear,                                                 // Organic
        kNumParams
    };
    static constexpr int kMaxVoices = 16;
    static constexpr int kPool = 24;   // physical tine voices: stolen voices fade while the new note starts

    static void addParams(ParamBuilder& b);
    static const std::vector<Preset>& presets();

    Electric();
    void prepare(double sampleRate, int maxBlock) override;
    void reset() override;
    void setParams(const float* p) override;
    void noteOn(float note, float velocity) override;
    void noteOff(float note) override;
    void allNotesOff(bool hard) override;
    void process(float* outL, float* outR, int numSamples) override;
    /// Eco: host rate. Haute / Ultra: 2x (the pickups and the tube stages are nonlinear; key clicks are wide-band).
    int oversampling(int quality) const override { return quality <= 0 ? 1 : 2; }
    bool isSilent() const override;
    void setInstanceSeed(uint32_t seed) override;
    void setHarmonyPitches(const float* chord, int numChord, const float* scale, int numScale, float period) override;
    void noteExpression(float note, float pressure, float timbre, float bend) override;

    // ---- analysis (tests)
    int model() const { return model_; }
    const electric::TineVoice& poolVoice(int i) const { return pool_[i]; }
    int activeVoices() const;
    int poolIndexOf(float note) const;
    const electric::TonewheelOrgan& organ() const { return organ_; }
    const electric::OndesSynth& ondes() const { return ondes_; }
    /// The strike that a note would get (for the tests: modes, hammer, pickup).
    void designStrike(electric::TineSetup& s, int model, float note, float velocity, const NoteVariation& v) const;
    /// Output calibration of the struck models across the range (linear gain).
    static float tineTrim(int model, float pitch);
    /// Test hook: gain applied before the safety limiter. 1 in normal use.
    static float measureTrim;

private:
    struct Slot {
        int phys = -1;
        float note = -1.f;
        bool held = false;
        float d = 1e-3f, x0 = 0.f, soft = 1e-3f;  // pickup geometry as designed (MPE timbre moves it)
    };
    int freePhys() const;
    void applyModelChange(int m);
    float decayScale() const;
    float damperSigma() const;

    float fs_ = 96000.f;
    bool prepared_ = false;
    bool eco_ = false;
    float p_[kNumParams] = {};
    int model_ = 0;
    Organic organic_;
    Drift tube_, motor_, osc_;   // tube warmth, tonewheel motor, the Ondes' oscillator
    // struck models
    electric::TineVoice pool_[kPool];
    Slot slot_[kMaxVoices];
    VoiceAllocator<kMaxVoices> alloc_;
    // organ, ondes
    electric::TonewheelOrgan organ_;
    electric::Scanner scanner_;
    electric::OndesSynth ondes_;
    // post: pickup coil / input stage, amplifier. Two chains: a change of model crossfades from one voicing to the
    // other (no coefficient jump under a sounding note)
    struct Post {
        int model = -1;
        Svf coilLp[2];      // the pickup's own resonance (TPT: its cutoff can move under a sound)
        Biquad coilHp[2];
        electric::AmpChannel amp[2];
        float coil = -1.f;
        void prepare(float fs) { amp[0].prepare(fs); amp[1].prepare(fs); reset(); }
        void reset() {
            for (int c = 0; c < 2; ++c) { coilLp[c].reset(); coilHp[c].reset(); amp[c].reset(); }
        }
        void setModel(int m, float fs);
        void setCoil(float c, float fs);
    };
    Post post_[2];
    int postCur_ = 0;
    float postX_ = 1.f;   // weight of the current chain (crossfade 0 -> 1)
    float sCoil_ = 0.5f;
    float level_ = 1.f, levelTarget_ = 1.f;
    float sDrive_ = 0.15f, sTone_ = 0.f, sSpeaker_ = 0.5f;
    DcBlocker dcL_, dcR_;
    float mixL_[64] = {}, mixR_[64] = {}, orgBuf_[64] = {};
    float tailL_ = 0.f;
    uint32_t seed_ = 0x51ED2701u;
};

}  // namespace pnb
