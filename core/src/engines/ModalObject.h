// Penombre — "Matière" : objets physiques (excitateur -> résonateur modal).
//
// Struck, plucked, blown and rubbed objects: an exciter (mallet, hammer, pluck, breath, friction,
// click) drives a bank of up to 64 modes whose frequency ratios come from the physics of the chosen
// object (string, free bar, tuned marimba bar, cantilever tine, open / closed tube, circular membrane,
// plate, church bell, glass / bowl with split degenerate pairs). The material sets a frequency-
// dependent loss law (wood <-> metal <-> glass); strike and pickup positions weight each mode through
// its mode shape. The friction exciter is a true stick-slip feedback loop (bowed glass, bowed bars,
// singing bowls). A vibraphone-style motor tremolo and a small "size" body complete it.
#pragma once

#include <vector>

#include "Instrument.h"

namespace pnb {
namespace matiere {

constexpr int kMaxRes = 64;     // resonators per voice
constexpr int kMaxVoices = 12;  // user polyphony limit
constexpr int kPool = 16;       // physical voices (extra ones absorb stolen-voice fades)
constexpr int kChunk = 64;
constexpr int kBodyModes = 8;

struct Voice {
    alignas(32) float re[kMaxRes];
    alignas(32) float im[kMaxRes];
    alignas(32) float cr[kMaxRes];
    alignas(32) float ci[kMaxRes];
    alignas(32) float br[kMaxRes];  // drive gain (real part)
    alignas(32) float bi[kMaxRes];  // drive gain (imag part): phase e^{iw/2} => zero-DC mode response
    alignas(32) float cm[kMaxRes];  // output weight (pickup x mode amplitude x normalisation)
    alignas(32) float cs[kMaxRes];  // stereo side weight
    alignas(32) float ct[kMaxRes];  // tremolo-affected part of the output
    alignas(32) float bw[kMaxRes];  // friction point observation weight
    alignas(32) float nr[kMaxRes];  // contact-noise drive gain (real / imag), coloured per mode
    alignas(32) float ni[kMaxRes];
    float cw[kMaxRes], sw[kMaxRes], aNat[kMaxRes], aRel[kMaxRes];
    short rid[kMaxRes];
    int nRes = 0, nPad = 0;

    float note = -1.f, vel = 0.f;
    int exciter = 0;
    bool active = false, held = false, fading = false;
    float damp = 0.f, dampTarget = 0.f, dampApplied = -1.f, dampStep = 0.f, fadeAlpha = 0.f;

    // impulsive drive: gamma pulse (3 one-poles), optional rebound, noise burst
    int excPos = 0, excLen = 0, rebound = -1;
    float excR = 0.f, excAmp = 0.f, y1 = 0.f, y2 = 0.f, y3 = 0.f, reboundAmp = 0.f;
    float nbEnv = 0.f, nbDec = 0.f, nbAmp = 0.f, nbDirect = 0.f;
    OnePole nbLp, nbHp;

    // sustained drive (breath / friction)
    Adsr env;
    float susGain = 0.f, noiseDirect = 0.f;
    OnePole sLp, sHp, flutLp;
    float flutter = 0.f;
    // friction
    float uPrev = 0.f, vBow = 0.f, fn = 0.f, invVc = 1.f, eps2 = 1e-6f, mus = 1.f, mud = 0.35f;
    // sustained exciters: self-oscillation has no closed-form level, a slow per-voice leveller caps it
    float agc = 1.f, agcCeil = 1.f;
    OnePole bowNoiseLp;

    float pan = 0.f, level = 0.f;
    unsigned age = 0;
    int cullTick = 0;
};

}  // namespace matiere

class ModalObject : public Instrument {
public:
    static constexpr const char* kId = "matiere";
    static constexpr const char* kName = "Matière";

    enum Param {
        kExciter = 0,
        kHardness,
        kNoise,
        kDuration,
        kPressure,
        kAttack,
        kRelease,
        kVeloTimbre,
        kResonator,
        kMaterial,
        kDamping,
        kInharm,
        kPosition,
        kPickup,
        kSize,
        kModes,
        kBright,
        kTremRate,
        kTremDepth,
        kWidth,
        kVoices,
        kNumParams
    };
    enum Exciter { kMaillet = 0, kMarteau, kPince, kSouffle, kFrotte, kImpulsion, kNumExciters };
    enum Resonator {
        kCorde = 0,
        kBarre,
        kBarreAccordee,
        kLame,
        kTubeOuvert,
        kTubeFerme,
        kMembrane,
        kPlaque,
        kCloche,
        kVerre,
        kNumResonators
    };

    static void addParams(ParamBuilder& b);

    ModalObject();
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
    /// Mode frequency ratios (relative to the played pitch) of the current resonator, as synthesised.
    int modeRatios(float note, float* ratios, int maxCount) const;
    /// Material T60 (s) at a frequency with the current material / damping / size.
    float materialT60(float hz) const;
    int activeVoices() const;
    int activeResonators() const;

private:
    struct ModeSet;
    void buildModes(float note, ModeSet& ms) const;
    void setupVoice(matiere::Voice& v, float note, float vel, bool keepState);
    void updateVoiceCoefs(matiere::Voice& v);
    void cullVoice(matiere::Voice& v);
    void renderVoice(matiere::Voice& v, float* M, float* S, float* T, float* D, int n);
    int pickVoice(float note);
    float materialAlpha(float hz) const;
    void processChunk(float* outL, float* outR, int n);
    void rebuildBody();

    mutable int quality_ = 1;
    float sr_ = 48000.f;
    float agcRel_ = 1.f / (0.4f * 48000.f);  // leveller recovery per sample

    int exciter_ = 0, resonator_ = 2, modes_ = 32, numVoices_ = 8;
    float hardness_ = 0.5f, noise_ = 0.2f, duration_ = 0.5f, pressure_ = 0.5f, attack_ = 0.03f, release_ = 3.f;
    float veloTimbre_ = 0.5f, material_ = 0.2f, damping_ = 0.4f, inharm_ = 0.f, position_ = 0.7f, pickup_ = 0.5f;
    float size_ = 0.5f, bright_ = 0.f, tremRate_ = 0.f, tremDepth_ = 0.f, width_ = 0.6f;
    float bodySize_ = -1.f;

    std::vector<matiere::Voice> voices_;
    unsigned ageCounter_ = 0;
    Rng rng_{0x13579BDu};
    Rng noiseRng_{0x2468ACEu};

    float tremPhase_ = 0.f;
    Smoother tremDepthS_, widthS_, bodyS_;

    // small "size" body (box / cavity resonances) + low shelf
    alignas(32) float bRe_[matiere::kBodyModes], bIm_[matiere::kBodyModes], bCr_[matiere::kBodyModes],
        bCi_[matiere::kBodyModes], bIn_[matiere::kBodyModes];
    Biquad lowL_, lowR_;
    DcBlocker dcL_, dcR_;
};

}  // namespace pnb
