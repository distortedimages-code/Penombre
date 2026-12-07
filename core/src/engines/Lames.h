// Penombre — "Lames": physical models of uncommon tuned percussion and toys.
//
// Ten instruments, each a real object in modal form (lames/LamesModels.h) struck or plucked through a nonlinear,
// energy-consistent contact (lames/LamesVoice.h), with the parts every note shares (lames/LamesShared.h):
//   Piano jouet      round steel rods clamped at one end (cantilever, 1 : 6.3 : 17.5, two polarisations), small
//                    wooden hammers, a wooden case that resonates and rattles, the key action
//   Glockenspiel     free-free steel bars (Timoshenko: 1 : 2.7 : 5.2 at the top), torsional modes, mallets
//   Célesta          thin steel plates, felt hammers, a tuned wooden box under each plate, dampers
//   Boîte à musique  comb teeth (lead-weighted in the bass: higher overtone ratios), steel pins, twin teeth,
//                    the damper buzz of a re-plucked tooth, the box, the governor
//   Kalimba          tines over a bridge (f2/f1 5.3 .. 6.8, Chapman), the thumb rolling off, box + sound hole, buzzers
//   Handpan          note fields tuned 1 : 2 : 3, the fundamental feeding the octave (shell nonlinearity), the shell,
//                    the Gu cavity (~85 Hz), fingers, hand mutes, the other fields ringing in sympathy
//   Tambour à langues  tongues of a steel tank (tapered, elastic root, torsion), rubber mallets, tank cavity
//   Gendèr           crowned bronze keys, padded disc mallet, bamboo tubes, the paired keys beating (ombak)
//   Crotales         bronze discs, (3,0) ~ 2 x (2,0), split degenerate pairs, brass mallets
//   Verres           wine glasses tuned with water, split pairs, a light stick
// "Mélanges": a second model (Modèle B) shares the exciter: either in parallel (two objects under one contact: the
// striker feels both, each rings with its own modes) or morphed (one object whose modes move from A's to B's).
#pragma once

#include <vector>

#include "Instrument.h"
#include "lames/LamesShared.h"
#include "lames/LamesVoice.h"

namespace pnb {

class Lames : public Instrument {
public:
    static constexpr const char* kId = "lames";
    static constexpr const char* kName = "Lames";

    enum Param {
        kModel = 0, kModelB, kBlend, kBlendMode,
        kExciter, kHardness, kPosition, kDynamics, kVariation, kDamper,
        kShape, kDecay, kHfDamp, kDetune, kBeat, kNonlin, kModes,
        kBody, kResonator, kResoTune, kBuzz, kMech, kSympathy,
        kWidth, kProximity, kVoices,
        kNumParams
    };
    enum BlendMode { kParallel = 0, kMorph };
    static constexpr int kMaxVoices = 8;
    static constexpr int kPool = 12;  // physical voices: stolen voices fade out while the new note starts

    static void addParams(ParamBuilder& b);

    Lames();
    void prepare(double sampleRate, int maxBlock) override;
    void reset() override;
    void setParams(const float* p) override;
    void noteOn(float note, float velocity) override;
    void noteOff(float note) override;
    void allNotesOff(bool hard) override;
    void process(float* outL, float* outR, int numSamples) override;
    /// Eco: host rate; Haute / Ultra: 2x (the hardest contacts last a few samples at 48 kHz: see the contact test).
    int oversampling(int quality) const override { return quality <= 0 ? 1 : 2; }
    bool isSilent() const override;
    void setHarmony(const int* chordPcs, int numChordPcs, const int* scalePcs, int numScalePcs) override;
    void noteExpression(float note, float pressure, float timbre, float bend) override;
    void setLiveGesture(const LiveGesture& g) override;

    // ---- analysis (tests)
    int activeVoices() const;
    const lames::LamesVoice& poolVoice(int i) const { return pool_[i]; }
    int poolIndexOf(float note) const;
    int resolvedModelB() const;
    const lames::SharedPart& shared(int i) const { return shared_[i]; }
    /// Strike / pluck design actually used for a note of model m (exciter override, hardness, velocity scale).
    lames::ContactDesign contactFor(int m, float f1, float velocity, float& scale) const;
    /// Output calibration of model m at pitch f1 (linear gain).
    static float modelGain(int m, float f1);
    /// Test hook: gain applied to the whole output before the safety limiter (level calibration). 1 in normal use.
    static float measureTrim;

private:
    struct Slot {
        int phys = 0;
        float note = 60.f, vel = 0.8f;
        bool held = false;
        bool expr = false;
        float xP = 0.f, xT = 0.5f, xB = 0.f;
        float roll = 0.f;
    };
    void design(lames::LamesVoice& v, float note, float vel, bool keep, float posOffset, Rng& r);
    void excite(lames::LamesVoice& v, float note, float vel, float posOffset, bool ringing, Rng& r);
    int freePhys() const;
    void applyLive(int slot);
    float beatFor(int m) const;
    lames::SharedSettings sharedSettings(float weight) const;

    float fs_ = 96000.f;
    bool prepared_ = false;
    float p_[kNumParams] = {};
    int model_ = 1, modelB_ = 0, maxVoices_ = kMaxVoices, modes_ = 28;
    lames::LamesVoice pool_[kPool];
    Slot slot_[kMaxVoices];
    VoiceAllocator<kMaxVoices> alloc_;
    lames::SharedPart shared_[2];
    LiveGesture gest_;
    float cover_ = 0.f;
    // smoothed live settings
    float sDecay_ = 0.5f, sHf_ = 0.5f, sWidth_ = 0.6f, sReso_ = 0.5f, sTune_ = 0.f;
    std::vector<float> mixL_, mixR_, force_, vol_;
    DcBlocker dcL_, dcR_;
    float limEnv_ = 0.f, limRel_ = 0.9999f;
    Rng rng_{0x1A3E5u};
    Rng nzRng_{0x7F4A7C15u};
};

}  // namespace pnb
