// Penombre — "Chœur": formant-synthesis choir (soft ooh / aah / mm pads, from a few singers to a full choir).
//
// Each note is sung by N singers (1..8). Per singer:
//   * glottal source: KLGLOTT88 / Rosenberg-like polynomial flow pulse, its derivative (glottal flow
//     derivative incl. lip radiation) bandlimited with PolyBLEP at closure and PolyBLAMP at the slope
//     kinks; open quotient and an extra spectral-tilt low-pass follow velocity (soft = darker, breathier);
//     per-cycle jitter and shimmer; aspiration noise modulated by the glottal flow ("Souffle");
//     whisper crossfades the voicing to unmodulated turbulence noise ("Chuchoté").
//   * pitch: static ensemble detune (centred per note), slow intonation drift, onset scoop, vibrato with
//     per-singer rate / depth / onset delay and slow wander.
//   * vocal tract: 5 parallel all-pole formant resonators (TPT state-variable low-passes normalised to unity
//     peak gain, alternating polarity), frequencies / bandwidths / levels from the classic published
//     soprano / alto / tenor / bass tables for a, é, i, o, ou, plus a nasal murmur "mm"; continuous vowel
//     morph (log-frequency interpolation), voice type by register (Auto by pitch, fixed, or Mixte
//     male + female per note), per-singer vocal-tract length and formant scatter, slow vowel drift
//     ("Mouvement"), formant shift, F1 tuning to f0 for high notes (as trained sopranos do).
//   * per-singer swell envelope (two cascaded one-poles), entry time spread, stereo position.
#pragma once

#include <cstdint>

#include "Instrument.h"

namespace pnb {
namespace choeur {

constexpr int kMaxNotes = 8;
constexpr int kMaxSingers = 8;
constexpr int kFormants = 5;
constexpr int kSub = 32;      // control sub-block, samples at the internal rate
constexpr int kVowels = 6;    // a, é, i, o, ou, mm
constexpr int kTypes = 4;     // basse, ténor, alto, soprano

struct FormantSet {
    float f[kFormants];   // Hz
    float a[kFormants];   // dB re F1
    float bw[kFormants];  // Hz
};

/// Smooth gaussian random signal (two cascaded one-poles), ~unit variance, ticked at control rate.
struct SlowNoise {
    Rng rng;
    float y1 = 0.f, y2 = 0.f, a = 0.01f, norm = 1.f;
    void setup(float hz, float rate, uint32_t seed);
    inline float tick() {
        y1 += a * (rng.gauss() - y1);
        y2 += a * (y1 - y2);
        return y2 * norm;
    }
    void reset() { y1 = y2 = 0.f; }
};

struct Singer {
    // drawn at note-on
    float detune = 0.f;              // cents (ensemble spread, centred per note)
    float vibRate = 5.f, vibDepth = 1.f, vibDelay = 0.5f;
    float tract = 1.f, fJit[kFormants] = {}, bwJit[kFormants] = {};
    float entry = 0.f;               // seconds before this singer enters
    float scoop = 0.f;               // cents, decays after the onset
    float attMul = 1.f, relMul = 1.f;
    float pan = 0.f;                 // base stereo position (-1..1), scaled by Largeur
    float gl = 0.7071f, gr = 0.7071f;
    float aEnv = 0.f;                // envelope coefficient for the current stage
    bool gate = false;
    // running state
    double phase = 0.0;
    float inc = 0.f, cycJit = 1.f, cycAmp = 1.f, lvl = 1.f;
    float vibPh = 0.f;
    float env1 = 0.f, env2 = 0.f;
    float tilt = 0.f, nLp = 0.f, nHp = 0.f;
    Rng rng;
    SlowNoise drift, wander, rateWander;
};

struct Voice {
    float note = 60.f, vel = 0.f, pitch = 60.f;
    bool held = false, active = false;
    float time = 0.f;                // seconds since note-on
    int nSingers = 0;                // singers allocated at note-on (or later)
    float gNorm = 0.5f;
    float oq = 0.6f, tiltA = 0.5f, amp = 0.f;
    float vowelPos = 0.f, panOffset = 0.f;
    SlowNoise vowelDrift;
    Singer s[kMaxSingers];
    // formant bank, SoA [formant][singer]
    alignas(16) float c1[kFormants][kMaxSingers] = {}, c2[kFormants][kMaxSingers] = {}, c3[kFormants][kMaxSingers] = {};
    alignas(16) float gain[kFormants][kMaxSingers] = {};
    alignas(16) float ic1[kFormants][kMaxSingers] = {}, ic2[kFormants][kMaxSingers] = {};  // filter states
};

}  // namespace choeur

class Choir : public Instrument {
public:
    static constexpr const char* kId = "choeur";
    static constexpr const char* kName = "Chœur";

    enum Param : int {
        pVoyelle, pRegistre, pFormant, pMouvement,                // Voix
        pChanteurs, pEnsemble, pDecalage, pLargeur, pPolyphonie,  // Chœur
        pSouffle, pChuchote, pBrillance, pDerive,                 // Source
        pVibrato, pVibVitesse, pVibDelai,                         // Vibrato
        pAttaque, pRelache,                                       // Enveloppe
        kNumParams
    };
    enum Registre : int { kAuto = 0, kSoprano, kAlto, kTenor, kBasse, kMixte };

    static void addParams(ParamBuilder& b);

    Choir();
    void prepare(double sampleRate, int maxBlock) override;
    void reset() override;
    void setParams(const float* p) override;
    void noteOn(float note, float velocity) override;
    void noteOff(float note) override;
    void allNotesOff(bool hard) override;
    void process(float* outL, float* outR, int numSamples) override;
    int oversampling(int quality) const override { return quality >= 2 ? 2 : 1; }
    bool isSilent() const override;

    /// Formant set for a voice-type coordinate (0 basse .. 3 soprano) and vowel position (0 a .. 5 mm).
    static choeur::FormantSet formantsFor(float typeCoord, float vowelPos);

private:
    void startVoice(int v, float note, float vel);
    void controlUpdate(choeur::Voice& v, int n);
    void renderVoice(choeur::Voice& v, float* outL, float* outR, int n);
    float typeCoordFor(float note, bool male) const;

    float sr_ = 48000.f, invSr_ = 1.f / 48000.f;
    float p_[kNumParams] = {};
    choeur::Voice voices_[choeur::kMaxNotes];
    VoiceAllocator<choeur::kMaxNotes> alloc_;
    Rng rng_{0xC0EE5u};
    float aspLpC_ = 0.f, aspHpC_ = 0.f;
    DcBlocker dcL_, dcR_;
    int noteCounter_ = 0;
};

}  // namespace pnb
