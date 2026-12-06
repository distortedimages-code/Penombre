// Penombre — "Feutre" : piano feutré (synthèse modale).
//
// A muted upright in the spirit of a felt-strip piano recorded very close: soft, warm, intimate,
// with an audible action. Each voice is a bank of up to 64 stiff-string partials, each one made of
// 2-3 slightly detuned complex one-pole resonators (unison strings / polarisations) whose different
// decay rates give the beating and the two-stage (prompt + aftersound) decay of a real piano.
// The hammer is a raised-cosine force pulse (contact time depends on velocity, hardness and felt)
// filtered by the strike-position comb. Mechanical noises, a modal soundboard, a short wooden
// cabinet early-reflection network and a sympathetic string bank (sustain pedal) complete it.
#pragma once

#include <vector>

#include "Instrument.h"

namespace pnb {
namespace feutre {

constexpr int kMaxPartials = 64;
constexpr int kMaxStrings = 3;
constexpr int kMaxRes = kMaxPartials * kMaxStrings;  // 192 resonators max per voice
constexpr int kMaxVoices = 16;                       // user polyphony limit
constexpr int kPool = 20;                            // physical voices (extra ones absorb stolen-voice fades)
constexpr int kChunk = 64;                           // internal processing chunk
constexpr int kBodyModes = 16;
constexpr int kSymp = 88;                            // sympathetic bank: A0..C8, one resonator per semitone

/// Short filtered-noise event (key thump, felt contact, release clack, damper thud, pedal).
struct Burst {
    Svf f1, f2;
    float k1 = 1.f;            // bandpass normalisation of f1
    float env = 0.f, att = 0.f, dec = 0.f, gain = 0.f;
    int delay = 0, attLeft = 0;
    int shape = 0;             // 0 = bandpass, 1 = bandpass + lowpass (darker), 2 = lowpass only
    bool active = false;

    void trigger(float sr, float freq, float q, float lpHz, int shp, float attackMs, float decayMs, float g,
                 float delayMs);
    inline float tick(Rng& r) {
        if (delay > 0) { --delay; return 0.f; }
        if (attLeft > 0) { env += att; --attLeft; }
        else {
            env *= dec;
            if (env < 1.0e-4f) { active = false; env = 0.f; return 0.f; }
        }
        const float n = r.bi();
        float y;
        if (shape == 2) y = f1.tick(n).lp;
        else {
            y = k1 * f1.tick(n).bp;
            if (shape == 1) y = f2.tick(y).lp;
        }
        return y * env * gain;
    }
};

/// One piano voice (one key). Resonator data is SoA and padded to multiples of 8 for vectorisation.
struct Voice {
    alignas(32) float re[kMaxRes];
    alignas(32) float im[kMaxRes];
    alignas(32) float cr[kMaxRes];
    alignas(32) float ci[kMaxRes];
    alignas(32) float bin[kMaxRes];   // excitation gain, real part (strike comb x roll-off x weight x norm)
    alignas(32) float binI[kMaxRes];  // imaginary part: input phase e^{i w/2} gives a zero-DC mode response
    alignas(32) float side[kMaxRes];  // stereo decorrelation weight
    float cw[kMaxRes], sw[kMaxRes];   // unit rotation
    float aNat[kMaxRes], aDamp[kMaxRes];
    short rid[kMaxRes];               // partial*3 + string
    int nRes = 0, nPad = 0;

    float note = -1.f, vel = 0.f;
    bool active = false, held = false, fading = false, hasDamper = true;
    float damp = 0.f, dampTarget = 0.f, dampApplied = -1.f, dampStep = 0.f;
    float fadeAlpha = 0.f;

    // hammer drive: smooth unit-area gamma pulse t^2 exp(-t/tau) (3 cascaded one-poles); the exact
    // raised-cosine contact spectrum is imposed per partial through bin[] (no spectral nulls).
    int excPos = 0, excLen = 0;
    float excR = 0.f, excAmp = 0.f, excY1 = 0.f, excY2 = 0.f, excY3 = 0.f;

    float pan = 0.f, level = 0.f;
    unsigned age = 0;
    int cullTick = 0;
    Burst thump, felt, clack, dthud;
};

}  // namespace feutre

class FeltPiano : public Instrument {
public:
    static constexpr const char* kId = "feutre";
    static constexpr const char* kName = "Feutre";

    enum Param {
        kModel = 0,
        kFelt,
        kHardness,
        kVeloTimbre,
        kBright,
        kDetune,
        kStretch,
        kSustain,
        kDamper,
        kPedal,
        kResonance,
        kMech,
        kBody,
        kWidth,
        kProximity,
        kVoices,
        kNumParams
    };
    enum Model { kFeutreDroit = 0, kFeutreEpais, kDroit, kQueue, kNumModels };

    static void addParams(ParamBuilder& b);

    FeltPiano();
    void prepare(double sampleRate, int maxBlock) override;
    void reset() override;
    void setParams(const float* p) override;
    void noteOn(float note, float velocity) override;
    void noteOff(float note) override;
    void allNotesOff(bool hard) override;
    void process(float* outL, float* outR, int numSamples) override;
    int oversampling(int quality) const override { quality_ = quality; return 1; }
    bool isSilent() const override;

    // --- introspection for tests ---
    /// Expected fundamental (Hz) of a note with the current tuning parameters (stretch included).
    float expectedFundamental(float note) const;
    /// Inharmonicity coefficient used for a note with the current model.
    float inharmonicity(float note) const;
    /// Hammer contact time (ms) for a note / velocity with the current parameters.
    float contactTimeMs(float note, float vel) const;
    int activeVoices() const;
    int activeResonators() const;

private:
    void processChunk(float* outL, float* outR, int n);
    void renderVoice(feutre::Voice& v, float* M, float* S, float* N, int n);
    void setupVoice(feutre::Voice& v, float note, float vel, bool keepState);
    void updateVoiceCoefs(feutre::Voice& v);
    void cullVoice(feutre::Voice& v);
    void releaseVoice(feutre::Voice& v, bool withNoise);
    int pickVoice(float note);
    float stretchCents(float note) const;
    float t60Fund(float note) const;
    void pulseShape(float note, float vel, float& tcMs, float& h) const;
    void rebuildBody();
    void rebuildSymp();
    void updateSympCoefs();
    void updateTone();
    void triggerPedalNoise(bool down);

    mutable int quality_ = 1;
    float sr_ = 48000.f;
    int maxPartials_ = 64;

    // parameters (plain)
    int model_ = 0;
    float felt_ = 0.6f, hardness_ = 0.45f, veloTimbre_ = 0.6f, bright_ = 0.f, detune_ = 1.2f, stretch_ = 0.5f;
    float sustain_ = 1.f, damper_ = 0.6f, resonance_ = 0.4f, mech_ = 0.5f, body_ = 0.5f, width_ = 0.6f;
    float proximity_ = 0.7f;
    bool pedal_ = false;
    int numVoices_ = 10;
    bool paramsSeen_ = false;
    int bodyModel_ = -1;
    float toneProx_ = -1.f;

    std::vector<feutre::Voice> voices_;
    unsigned ageCounter_ = 0;
    Rng rng_{0x5EED1234u};
    Rng noiseRng_{0xC0FFEEu};
    Rng jitRng_{0x0BADF00Du};

    // soundboard modal body (complex one-poles)
    alignas(32) float bRe_[feutre::kBodyModes], bIm_[feutre::kBodyModes], bCr_[feutre::kBodyModes],
        bCi_[feutre::kBodyModes], bIn_[feutre::kBodyModes], bOut_[feutre::kBodyModes];

    // sympathetic string bank (ordered high -> low so the always-undamped treble comes first)
    alignas(32) float sRe_[feutre::kSymp], sIm_[feutre::kSymp], sCr_[feutre::kSymp], sCi_[feutre::kSymp];
    alignas(32) float sIn_[feutre::kSymp], sPl_[feutre::kSymp], sPr_[feutre::kSymp];
    float sCw_[feutre::kSymp], sSw_[feutre::kSymp], sANat_[feutre::kSymp], sADamp_[feutre::kSymp];
    float sNote_[feutre::kSymp];
    float pedalAmt_ = 0.f, pedalApplied_ = -1.f;
    float sympEnergy_ = 0.f;
    int numUndampedSymp_ = 0;
    float sympStretchKey_ = -1.f;

    // cabinet early reflections
    DelayLine erLine_;
    DelayLine apL1_, apL2_, apR1_, apR2_;
    int apLen_[4] = {1, 1, 1, 1};
    float erTapL_[6], erTapR_[6], erGainL_[6], erGainR_[6];
    OnePole erLpL_, erLpR_;
    int erModel_ = -1;

    // output tone (mic distance)
    Biquad shelfL_, shelfR_, lowL_, lowR_;
    DcBlocker dcL_, dcR_;

    // smoothed mix gains
    Smoother gBody_, gEr_, gSymp_, gWidth_;

    // pedal noises
    feutre::Burst pedThump_, pedSwish_;
};

}  // namespace pnb
