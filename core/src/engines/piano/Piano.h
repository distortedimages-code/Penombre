// Penombre — "Piano": physical models of struck-string pianos (docs/piano/README.md).
//
// Six instruments: Concert Grand, Parlour Grand, Upright, Felt Upright (a felt moderator strip between hammers and
// strings, heard close), Old Upright (aged, uneven, slightly out of tune) and Prepared (objects between the strings).
// Every note is a nonlinear felt hammer striking one to three stiff, detuned strings (digital waveguides with
// dispersion and frequency-dependent losses fitted to the instrument's inharmonicity and decay, two polarisations,
// Weinreich coupling at the bridge, tension modulation and longitudinal modes); the strings drive a soundboard
// (modes + high-frequency response, case, lid, microphones); dampers, sustain and half pedal, una corda, the
// other strings ringing in sympathy, the action's noises. The organic layer (organic/Organic.h) makes every note a
// slightly different strike of the same instrument and every instance a different instrument.
#pragma once

#include <cstdint>
#include <vector>

#include "../../organic/Organic.h"
#include "../../presets/Preset.h"
#include "../Instrument.h"
#include "PianoBody.h"
#include "PianoMechanics.h"
#include "PianoModels.h"
#include "PianoSympathetic.h"
#include "PianoVoice.h"

namespace pnb {

class Piano : public Instrument {
public:
    static constexpr const char* kId = "piano";
    static constexpr const char* kName = "Piano";

    enum Param {
        kModel = 0,
        // Hammer
        kHardness, kDynamics, kStrike, kModerator, kUnaCorda,
        // Strings
        kUnison, kStiffness, kSustain, kBrightness, kStretch, kPhantom,
        // Body
        kSoundboard, kLid, kDistance, kWidth,
        // Pedal & dampers
        kPedal, kAutoPedal, kSympathy, kDamper,
        // Mechanics
        kMechanics, kPedalNoise, kReleaseNoise,
        // Prepared
        kPrep, kPrepAmount, kPrepPos,
        // Organic
        kLife, kWear,
        // Play
        kVoices,
        kNumParams
    };
    static constexpr int kMaxVoices = 32;
    static constexpr int kPool = 40;  ///< physical voices: stolen voices fade while the new note starts

    static void addParams(ParamBuilder& b);
    static const std::vector<Preset>& presets();

    Piano();
    void prepare(double sampleRate, int maxBlock) override;
    void reset() override;
    void setParams(const float* p) override;
    void noteOn(float note, float velocity) override;
    void noteOff(float note) override;
    void allNotesOff(bool hard) override;
    void process(float* outL, float* outR, int numSamples) override;
    /// Eco and High run at the host rate (the shortest hammer contacts last > 20 samples at 44.1 kHz); Eco uses
    /// fewer dispersion stages, soundboard modes and sympathetic strings.
    int oversampling(int quality) const override { quality_ = quality; return 1; }
    bool isSilent() const override;
    void setInstanceSeed(uint32_t seed) override;
    void setHarmony(const int* chordPcs, int numChordPcs, const int* scalePcs, int numScalePcs) override;
    void setHarmonyPitches(const float* chord, int numChord, const float* scale, int numScale, float period) override;

    // ---- analysis (tests)
    int activeVoices() const;
    const piano::Voice& poolVoice(int i) const { return pool_[i]; }
    /// Physical voice playing `note`, or -1.
    int voiceOf(float note) const;
    /// The setup a note would get now (no organic variation drawn).
    piano::NoteSetup previewSetup(float note, float velocity) const;
    /// Target pitch (fractional MIDI) of partial 1 of a key, as the engine tunes it (stretch + key error).
    float tunedPitch(float note) const;
    const Organic& organic() const { return organic_; }
    const piano::Sympathetic& sympathetic() const { return symp_; }
    const piano::Body& body() const { return body_; }
    const piano::Mechanics& mechanics() const { return mech_; }
    int quality() const { return quality_; }
    /// Test hooks: output calibration multiplier and tension-modulation scale (1 in normal use).
    static float measureTrim, glideScale;

private:
    struct Slot {
        int phys = 0;
        float note = 60.f, vel = 0.8f;
        bool held = false;
    };
    piano::NoteSetup makeSetup(float note, float vel, const NoteVariation& nv, float memory, bool draw) const;
    int freePhys() const;
    float pedalLift(float pedal, float keyPos) const;
    void updateSympathetic(bool force);
    float effWear() const;
    float effModerator() const;

    float fs_ = 48000.f;
    int maxBlock_ = 64;
    bool prepared_ = false;
    mutable int quality_ = 1;
    int preparedQuality_ = -1;
    float p_[kNumParams] = {};
    int model_ = 0, maxVoices_ = kMaxVoices;
    Organic organic_;
    uint32_t seed_ = 0x50454E4Fu;
    piano::Voice pool_[kPool];
    Slot slot_[kMaxVoices];
    VoiceAllocator<kMaxVoices> alloc_;
    piano::Body body_;
    piano::Mechanics mech_;
    piano::Sympathetic symp_;
    // pedal
    float pedal_ = 0.f;          // smoothed pedal position (0..1)
    float autoDip_ = 0.f;        // seconds left of an automatic re-pedal (pedal up)
    bool pedalDown_ = false;
    int lastChord_[12] = {};
    int lastChordN_ = -1;
    float scalePitch_[16] = {};
    int numScale_ = 0;
    float period_ = 12.f;
    bool tuningDirty_ = true;
    int sympModel_ = -1;
    float sympKey_[4] = {-1.f, -1.f, -1.f, -1.f};
    // buses
    std::vector<float> zone_[piano::kZones], thock_, mechL_, mechR_, drive_, outL_, outR_;
    DcBlocker dcL_, dcR_;
    float limEnv_ = 0.f, limRel_ = 0.9999f;
};

}  // namespace pnb
