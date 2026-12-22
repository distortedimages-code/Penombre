// Penombre — "Resonators": bells, singing bowls (struck and rubbed), gongs and tam-tam, plates, membranes, wood and
// stone, glass harmonica, as modal physical models (docs/MOTEURS_V2.md slot 5, docs/resonators/README.md).
//
// Each note is one object (resonators/ResonatorVoice.h): a bank of modes with published or computed frequency ratios
// (Rossing / Fletcher bell partials, Bessel membrane modes with air loading, Kirchhoff free-plate modes, ...), per-mode
// decay laws, doublets that beat, a strike-position-dependent excitation, two microphones that hear each mode with its
// own angular pattern. Struck by a mallet / clapper / hand through a Hertz contact (contact time and brightness follow
// the velocity), rubbed by a stick / wet finger / bow / rubber ball through a friction law (the singing bowl's build-up,
// its rotating beat and chatter), with a nonlinear plate (energy cascade of the tam-tam) and amplitude-dependent pitch
// (tuned gongs). Neighbouring objects tuned to the current chord ring in sympathy.
// The organic layer (organic/Organic.h) moves the strike point, the hardness, the velocity, the decay, the doublet
// splitting and the onset of every note; every key is a slightly different casting (tuning, decay, brightness, partial
// mistuning, doublet orientation); a re-struck object keeps vibrating. Reverb, chorus and colours are the track's voice
// effects (vfx.*): the presets set them.
#pragma once

#include <cstdint>
#include <vector>

#include "../../organic/Organic.h"
#include "../../presets/Preset.h"
#include "../Instrument.h"
#include "ResonatorModels.h"
#include "ResonatorVoice.h"

namespace pnb {

class Resonators : public Instrument {
public:
    static constexpr const char* kId = "resonators";
    static constexpr const char* kName = "Resonators";

    enum Param {
        kModel = 0, kExcite,
        kBeater, kHardness, kPosition, kDynamics,          // Strike
        kRubSpeed, kPressure, kGrip, kRubAttack,           // Rub
        kDecay, kDamping, kBeating, kProfile, kAir, kAspect, kBloom, kGlide,  // Object
        kDamper, kSympathy,                                // Hands, Sympathy
        kWidth, kDistance, kLevel, kVoices,                // Output
        kLife, kWear,                                      // Organic
        kNumParams
    };
    static constexpr int kMaxVoices = 16;
    static constexpr int kPool = 24;    // physical voices: stolen voices fade while the new note starts
    static constexpr int kSymObjects = 4;
    static constexpr int kSymModes = 6;

    static void addParams(ParamBuilder& b);
    static const std::vector<Preset>& presets();

    Resonators();
    void prepare(double sampleRate, int maxBlock) override;
    void reset() override;
    void setParams(const float* p) override;
    void noteOn(float note, float velocity) override;
    void noteOff(float note) override;
    void allNotesOff(bool hard) override;
    void process(float* outL, float* outR, int numSamples) override;
    /// Modal synthesis has no aliasing: every quality runs at the host rate; quality sets the number of modes.
    int oversampling(int quality) const override {
        quality_ = quality;
        return 1;
    }
    bool isSilent() const override;
    void setInstanceSeed(uint32_t seed) override;
    void setHarmonyPitches(const float* chord, int numChord, const float* scale, int numScale, float period) override;
    void noteExpression(float note, float pressure, float timbre, float bend) override;
    void setLiveGesture(const LiveGesture& g) override;

    // ---- analysis (tests)
    int activeVoices() const;
    int voiceIndexOf(float note) const;
    const resonators::ResonatorVoice& voice(int i) const { return pool_[i]; }
    resonators::DesignParams designParams() const;
    const Organic& organic() const { return organic_; }
    int quality() const { return quality_; }

private:
    struct VState {
        bool held = false, ownRub = false, expr = false;
        float rubSpeed = 0.f, rubForce = 0.f;
        resonators::NoteDesign nd;   // the object's rubbing force law (for the hand on the pad)
        float press = 0.f, timbre = 0.5f, bend = 0.f;
        float relSigma = 0.f, handSigma = 0.f, appliedSigma = -1.f;
        float ringAtNote = 1.f;
        int model = 0;
        unsigned order = 0;
    };
    struct SymBank {
        int n = 0;
        float q[kSymObjects * kSymModes] = {}, p[kSymObjects * kSymModes] = {};
        float a2[kSymObjects * kSymModes] = {}, A[kSymObjects * kSymModes] = {}, g[kSymObjects * kSymModes] = {};
        float oL[kSymObjects * kSymModes] = {}, oR[kSymObjects * kSymModes] = {};
        float in = 0.f, inTarget = 0.f, out = 0.f, outTarget = 0.f;
        float level = 0.f;
        bool active = false;
    };

    void designParamsInto(resonators::DesignParams& d) const;
    void applyModelChange(int m);
    int pickVoice();
    void updateDamping(int i);
    void applyRub(int i);
    void retuneSym();
    void processSym(const float* in, float* L, float* R, int n);
    float ringScale() const;
    void snapOutput();

    float fs_ = 48000.f;
    bool prepared_ = false;
    mutable int quality_ = 1;
    float p_[kNumParams] = {};
    int model_ = 0;
    Organic organic_;
    Drift handV_, handF_;
    uint32_t seed_ = 0x5E50A7u;
    resonators::ResonatorVoice pool_[kPool];
    VState vs_[kPool];
    unsigned order_ = 0;
    // live gesture (pad)
    LiveGesture gest_;
    float gSpeed_ = 0.f, gForce_ = 0.f;
    bool gWas_ = false;
    // sympathy
    SymBank sym_[2];
    int symCur_ = 0;
    float chord_[12] = {};
    int nChord_ = 0;
    bool symDirty_ = false;
    // output
    float level_ = 1.f, levelTarget_ = 1.f;
    float side_ = 1.f, lpA_ = 1.f, lpL_ = 0.f, lpR_ = 0.f, distGain_ = 1.f;
    DcBlocker dcL_, dcR_;
    float mixL_[resonators::kVBlock] = {}, mixR_[resonators::kVBlock] = {}, mono_[resonators::kVBlock] = {};
    float tail_ = 0.f;
};

}  // namespace pnb
