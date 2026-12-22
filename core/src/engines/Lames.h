// Penombre — "Lames" (UI: Mallets): physical models of tuned percussion (docs/lames/README.md).
//
// Twelve instruments, each a real object in modal form (lames/LamesModels.h) struck or plucked through a nonlinear,
// energy-consistent contact (lames/LamesVoice.h), with the parts every note shares (lames/LamesShared.h):
//   Toy Piano     round steel rods clamped at one end (cantilever, 1 : 6.3 : 17.5, two polarisations), small
//                 wooden hammers, a wooden case that resonates and rattles, the key action
//   Glockenspiel  free-free steel bars (Timoshenko: 1 : 2.7 : 5.2 at the top), torsional modes, mallets
//   Celesta       thin steel plates, felt hammers, a tuned wooden box under each plate, dampers
//   Music Box     comb teeth (lead-weighted in the bass: higher overtone ratios), steel pins, twin teeth,
//                 the damper buzz of a re-plucked tooth, the box, the governor
//   Kalimba       tines over a bridge (f2/f1 5.3 .. 6.8, Chapman), the thumb rolling off, box + sound hole, buzzers
//   Handpan       note fields tuned 1 : 2 : 3, the fundamental feeding the octave (shell nonlinearity), the shell,
//                 the Gu cavity (~85 Hz), fingers, hand mutes, the other fields ringing in sympathy
//   Tongue Drum   tongues of a steel tank (tapered, elastic root, torsion), rubber mallets, tank cavity
//   Gendèr        crowned bronze keys, padded disc mallet, bamboo tubes, the paired keys beating (ombak)
//   Crotales      bronze discs, (3,0) ~ 2 x (2,0), split degenerate pairs, brass mallets
//   Glasses       wine glasses tuned with water, split pairs, a light stick
//   Marimba       rosewood bars undercut to 1 : 4 : 10 (finite elements), torsion, quarter-wave tubes, yarn mallets
//   Vibraphone    aluminium bars undercut to 1 : 4, tubes with motor-driven discs (tremolo and a slight change of
//                 colour), cord mallets, damper bar and pedal
// "Blends": a second model (Model B) shares the exciter: either in parallel (two objects under one contact: the
// striker feels both, each rings with its own modes) or morphed (one object whose modes move from A's to B's).
// Every note goes through the shared organic layer (organic/Organic.h): the player's touch (velocity, mallet hardness,
// strike point, micro-timing), the instrument's own key-by-key flaws (tuning of the bar and of its overtones, tube
// tuning, decay, voicing), slow drift (motor speed, temperature) and the memory of a hammer action played fast; a bar
// struck again while it rings keeps its motion (the mallet meets a moving bar).
#pragma once

#include <cstdint>
#include <vector>

#include "../organic/Organic.h"
#include "../presets/Preset.h"
#include "Instrument.h"
#include "lames/LamesShared.h"
#include "lames/LamesVoice.h"

namespace pnb {

class Lames : public Instrument {
public:
    static constexpr const char* kId = "lames";
    static constexpr const char* kName = "Lames";  // shown as "Mallets" by the interface

    enum Param {
        kModel = 0, kModelB, kBlend, kBlendMode, kOctave,             // Model
        kExciter, kHardness, kPosition, kDynamics, kRoll,             // Mallet
        kShape, kDecay, kHfDamp, kDetune, kBeat, kNonlin, kModes,     // Bar
        kDamper, kPedal,                                              // Damper
        kBody, kResonator, kResoTune, kBuzz, kMech, kSympathy,        // Body
        kMotor, kMotorSpeed,                                          // Motor
        kWidth, kProximity, kLevel,                                   // Space
        kVoices,                                                      // Play
        kLife, kWear,                                                 // Organic
        kNumParams
    };
    enum BlendMode { kParallel = 0, kMorph };
    static constexpr int kMaxVoices = 12;
    static constexpr int kPool = 16;  // physical voices: stolen voices fade out while the new note starts

    static void addParams(ParamBuilder& b);
    static const std::vector<Preset>& presets();

    Lames();
    void prepare(double sampleRate, int maxBlock) override;
    void reset() override;
    void setParams(const float* p) override;
    void noteOn(float note, float velocity) override;
    void noteOff(float note) override;
    void allNotesOff(bool hard) override;
    void process(float* outL, float* outR, int numSamples) override;
    /// Eco: host rate; High / Ultra: 2x (the hardest contacts last a few samples at 48 kHz: see the contact test).
    int oversampling(int quality) const override { return quality <= 0 ? 1 : 2; }
    bool isSilent() const override;
    void setInstanceSeed(uint32_t seed) override;
    void setHarmony(const int* chordPcs, int numChordPcs, const int* scalePcs, int numScalePcs) override;
    void setHarmonyPitches(const float* chord, int numChord, const float* scale, int numScale, float period) override;
    void noteExpression(float note, float pressure, float timbre, float bend) override;
    void setLiveGesture(const LiveGesture& g) override;

    // ---- analysis (tests)
    int activeVoices() const;
    const lames::LamesVoice& poolVoice(int i) const { return pool_[i]; }
    int poolIndexOf(float note) const;
    int resolvedModelB() const;
    const lames::SharedPart& shared(int i) const { return shared_[i]; }
    /// Strike / pluck design actually used for a note of model m (exciter override, hardness, velocity scale).
    lames::ContactDesign contactFor(int m, float f1, float velocity, float& scale, float hardOffset = 0.f) const;
    /// Output calibration of model m at pitch f1 (linear gain).
    static float modelGain(int m, float f1);
    /// Opening of the vibraphone discs (0..1) of a bar with the given disc phase offset, now.
    float discOpening(float phaseOffset) const;
    const Organic& organic() const { return organic_; }
    /// The sounding pitch of a key as designed now (octave, the key's own tuning error; Life 0: no per-note drift).
    float designedPitch(float key) const { return key + 12.f * std::round(clampf(p_[kOctave], -2.f, 3.f)) + organic_.keyCents(key) * 0.01f; }
    /// Test hook: gain applied to the whole output before the safety limiter (level calibration). 1 in normal use.
    static float measureTrim;

private:
    struct Slot {
        int phys = 0;
        float note = 60.f;    // the key, as received (note-off and expression find it by this)
        float pitch = 60.f;   // the sounding pitch: octave, the key's own tuning error, the note's drift
        float vel = 0.8f;
        bool held = false;
        bool expr = false;
        float xP = 0.f, xT = 0.5f, xB = 0.f;
        float roll = 0.f;     // roll / gesture phase (strokes)
        int hand = 0;         // which mallet strikes next in a roll
        float decayOff = 0.f, hfOff = 0.f;  // organic offsets of the losses (this note, this key)
        float disc = 0.f;     // phase offset of this bar's disc on the motor shaft (rad)
    };
    /// The organic and physical design of one strike.
    struct NoteDesign {
        float pitch = 60.f;
        float posJitter = 0.f, lateral = 0.f;
        float partialCents[2] = {0.f, 0.f};
        float tubeRatio = 1.f, beatMul = 1.f;
    };
    void design(lames::LamesVoice& v, const NoteDesign& nd, bool keep, float posOffset);
    void excite(lames::LamesVoice& v, float pitch, float vel, bool ringing, float hardOff, float noiseMul, int delay);
    NoteDesign noteDesign(float key, float pitch, const NoteVariation& nv) const;
    void restrike(int slot, float vel, float posOffset, float hardOff, int delay);
    int freePhys() const;
    void applyLive(int slot);
    float beatFor(int m) const;
    float releaseDamping() const;
    lames::SharedSettings sharedSettings(float weight) const;

    float fs_ = 96000.f;
    bool prepared_ = false;
    float p_[kNumParams] = {};
    int model_ = lames::kMarimba, maxVoices_ = 10, modes_ = 28;
    lames::LamesVoice pool_[kPool];
    Slot slot_[kMaxVoices];
    VoiceAllocator<kMaxVoices> alloc_;
    lames::SharedPart shared_[2];
    LiveGesture gest_;
    Organic organic_;
    Drift motorDrift_, tempDrift_;
    uint32_t seed_ = 0x1A3E5u;
    float cover_ = 0.f;
    // smoothed live settings
    float sDecay_ = 0.5f, sHf_ = 0.5f, sWidth_ = 0.6f, sReso_ = 0.5f, sTune_ = 0.f;
    float pedalApplied_ = -1.f, damperApplied_ = -1.f;
    float level_ = 1.f;
    // vibraphone motor: shaft angle (rad; two openings per turn), speed (Hz of the tremolo), the rows' phase
    float shaft_ = 1.5707963f, motorHz_ = 0.f, rowPhase_ = 0.7f;
    std::vector<float> mixL_, mixR_, force_, vol_;
    DcBlocker dcL_, dcR_;
    float limEnv_ = 0.f, limRel_ = 0.9999f;
    Rng rng_{0x1A3E5u};
    Rng nzRng_{0x7F4A7C15u};
};

}  // namespace pnb
