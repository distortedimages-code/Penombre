// Penombre — "Voices": physical model of the singing voice, from an intimate solo to a choir of sixteen different
// singers (docs/voices/README.md).
//
// One voice = an LF glottal source (Rd shape, jitter, shimmer, aspiration noise modulated by the flow) feeding a
// Kelly-Lochbaum vocal tract (MRI-like area functions fitted to Hillenbrand 1995 / Peterson & Barney 1952 formants,
// morphed in the area domain) with a nasal branch at the velum, lip and nostril radiation. Around it, what a singer
// does: onset scoop and overshoot, legato portamento, vibrato that starts late and wanders, vocal effort (spectral
// tilt), F1 tuning of high voices (jaw), the singer's formant of trained voices (epilarynx), humming, soft consonant
// onsets, and the khöömei shaping of an overtone singer.
// A choir: every singer is a different person (organic/Organic.h: the instrument's individuality = the choir members,
// fixed for a track; the per-note variation = this note's performance): vocal-tract length, glottal parameters,
// vibrato, intonation, timing, breath, place in the choir. Singers of a choir share a tract by groups of four at most
// (each group is a voice section standing together), which keeps a 16-singer chord affordable.
#pragma once

#include <vector>

#include "../../organic/Organic.h"
#include "../../presets/Preset.h"
#include "../Instrument.h"
#include "VoicesModel.h"

namespace pnb {

namespace voices {

constexpr int kMaxSingers = 16;
constexpr int kMaxGroups = 4;
constexpr int kMaxNotes = 8;
constexpr int kPool = 12;  // physical voices: a stolen note fades out while the new one starts

enum Model { kAuto = 0, kSoprano, kAlto, kTenor, kBass, kChild, kNumModels };
enum Style { kChoral = 0, kClassical, kIntimate, kOvertoneStyle, kBreathStyle, kNumStyles };
enum Onset { kOnSoft = 0, kOnH, kOnM, kOnN, kOnL };

struct Singer {
    // the person (fixed for the instrument, scaled by Wear / Ensemble)
    float lenF = 1.f, rdMul = 1.f, breathAdd = 0.f, vibRateMul = 1.f, vibDepthMul = 1.f, pitchBias = 0.f;
    float onsetBias = 0.f, pos = 0.f, vowelBias = 0.f, scoopMul = 1.f;
    // this note
    float dev = 0.f, delay = 0.f, effortDev = 0.f, attMul = 1.f, relMul = 1.f;
    float omega = 28.f, zeta = 0.6f;
    // running state
    float c = 0.f, cv = 0.f;            // pitch offset (cents) and its speed: second-order dynamics (Saitou 2005)
    float vibPh = 0.f, vibAmt = 0.f, vibRate = 5.5f, vibDelay = 0.4f, flutter = 0.f;
    float d1 = 0.f, d2 = 0.f;           // phonation drive (subglottal pressure), two cascaded one-poles
    float f0 = 220.f, rd = 1.f, ee = 0.f, eeAm = 1.f, noise = 0.f, leak = 0.2f, rgOpen = 0.7f;
    float time = 0.f;
    int group = 0;
    bool active = false;
    Glottis glot;
    OrganicRng rng;
    Drift drift;
};

struct Group {
    Tract tract;
    int n = 0;
    int idx[kMaxSingers] = {};
    float pan = 0.f, gL = 0.7071f, gR = 0.7071f, gLs = 0.7071f, gRs = 0.7071f;
    float lenF = 1.f;
    float vowelBias = 0.f;
    float micro[3] = {0.f, 0.f, 0.f};
    float otM = 0.5f;          // khöömei shaping position (the singer's tongue)
    float otF = 0.f;           // last heard frequency of the focused resonance (Hz), 0 = not yet
    float otTarget = 0.f;      // frequency the singer aims at (Hz)
    float countdown = 0.f;     // seconds until the next area update
    float sig[6] = {-1.f, -1.f, -1.f, -1.f, -1.f, -1.f};  // articulation of the last update (skip when unchanged)
    float nzLp = 0.f, nzHp = 0.f, nzA = 0.5f, nzB = 0.5f;
    Rng noise;
    // spaced-pair image: the section's sound reaches the two channels at slightly different times (<= 0.5 ms)
    static constexpr int kItd = 64;
    float itd[kItd] = {};
    int itdW = 0, dL = 0, dR = 0;
};

struct NoteVoice {
    bool active = false, held = false;
    float note = 60.f, pitch = 60.f, vel = 0.8f;
    int cls = 0, type = kTenor;
    int nSingers = 1, nGroups = 1;
    bool fine = true;
    int owner = -1;                    // allocator slot that plays this voice (-1: stolen, fading out)
    float fade = 1.f, fadePrev = 1.f, fadeStep = 0.f;  // stolen voices fade out
    float time = 0.f;
    NoteVariation var;
    float memory = 0.f;
    bool expr = false;
    float xP = 0.f, xT = 0.5f, xB = 0.f, xBs = 0.f;
    float vowel = 0.f;         // smoothed vowel position
    float jaw = 0.f, closure = 0.f, velum = 0.f, ring = 0.f, otAmt = 0.f;  // articulators (smoothed)
    float otH = 8.f, otTimer = 0.f, otTarget = 8.f;
    float onsetT = 0.f;        // time since the last onset (consonant)
    int onset = kOnSoft;
    float effort = 0.5f;
    float sigJ = 0.f, sigS = 0.f;  // jitter / shimmer (relative standard deviations per period)
    float fsT = 96000.f;           // rate of this voice's tracts
    Drift vowelDrift;
    Singer s[kMaxSingers];
    Group g[kMaxGroups];
};

}  // namespace voices

class Voices : public Instrument {
public:
    static constexpr const char* kId = "voices";
    static constexpr const char* kName = "Voices";

    enum Param {
        kModel = 0, kStyle,
        kEffort, kBreath, kDynamics,
        kVowel, kVowelDrift, kHum, kHumType, kNasal, kSize, kRing,
        kOnset, kAttack, kRelease, kScoop, kGlide, kMode, kVoices,
        kVibrato, kVibRate, kVibDelay,
        kSingers, kEnsemble, kWidth,
        kOvertone, kOtMotion, kOtFollow, kOtFocus,
        kDistance, kLevel,
        kLife, kWear,
        kNumParams
    };

    static void addParams(ParamBuilder& b);
    static const std::vector<Preset>& presets();

    Voices();
    void prepare(double sampleRate, int maxBlock) override;
    void reset() override;
    void setParams(const float* p) override;
    void noteOn(float note, float velocity) override;
    void noteOff(float note) override;
    void allNotesOff(bool hard) override;
    void process(float* outL, float* outR, int numSamples) override;
    /// Eco: host rate (tracts at 44.1 / 48 kHz); High / Ultra: 2x (solo tracts at 88.2 / 96 kHz: 3.6 mm sections).
    int oversampling(int quality) const override { return quality <= 0 ? 1 : 2; }
    bool isSilent() const override;
    void setInstanceSeed(uint32_t seed) override;
    void setHarmonyPitches(const float* chord, int numChord, const float* scale, int numScale, float period) override;
    void noteExpression(float note, float pressure, float timbre, float bend) override;

    // ---- analysis (tests)
    int activeVoices() const;
    const voices::NoteVoice& poolVoice(int i) const { return pool_[i]; }
    int poolIndexOf(float note) const;
    float fineRate() const { return fs_ / (float)d1_; }
    float coarseRate() const { return fs_ / (float)d2_; }
    /// Test hooks: gain before the safety limiter (level calibration), and a log of the glottal periods of the first
    /// singer of the most recent note (period in samples, Ee) for jitter / shimmer measurements.
    static float measureTrim;
    /// Test hooks: noise-only excitation (whisper: the tract's transfer function in the output) and no limiter.
    static bool measureWhisper, bypassLimiter;
    struct PeriodLog { float T = 0.f, ee = 0.f; };
    std::vector<PeriodLog>* periodLog = nullptr;

private:
    struct Slot { int phys = 0; };
    void startNote(int phys, float note, float vel, bool fresh);
    void legatoTo(voices::NoteVoice& v, float note);
    void control(voices::NoteVoice& v, float dt, int n);
    void renderVoice(voices::NoteVoice& v, int fineN, int coarseN);
    void updateAreas(voices::NoteVoice& v, voices::Group& g, int ramp);
    void newPeriod(voices::NoteVoice& v, voices::Singer& s);
    void processChunk(float* outL, float* outR, int n);
    int freePhys() const;
    int typeFor(float note) const;
    float effortBase() const;
    void computePersons();
    /// Integer-factor upsampler of a low-rate bus (cubic Hermite, 3 low-rate samples of latency), any block size.
    struct Upsampler {
        int D = 1, phase = 0;
        float h[2][4] = {};
        void reset() { phase = 0; for (auto& c : h) c[0] = c[1] = c[2] = c[3] = 0.f; }
        /// Low-rate samples to render before producing n output samples.
        int need(int n) const { return n <= 0 ? 0 : (phase + n - 1) / D + (phase == 0 ? 1 : 0); }
        /// Adds n output samples into out from the m new low-rate samples in.
        void run(const float* inL, const float* inR, int m, float* outL, float* outR, int n);
    };

    float fs_ = 96000.f;
    int d1_ = 1, d2_ = 2, maxChunk_ = 64;
    bool prepared_ = false;
    float p_[kNumParams] = {};
    voices::NoteVoice pool_[voices::kPool];
    Slot slot_[voices::kMaxNotes];
    VoiceAllocator<voices::kMaxNotes> alloc_;
    int maxVoices_ = 6;
    bool legato_ = false;
    float held_[16] = {};
    int numHeld_ = 0;
    Organic organic_;
    float personG_[voices::kMaxSingers][12] = {};
    // harmony (overtone follow)
    float chord_[12] = {};
    int numChord_ = 0;
    float period_ = 12.f;
    // buses and scratch (sized in prepare)
    std::vector<float> fineL_, fineR_, coarseL_, coarseR_, mixL_, mixR_;
    std::vector<float> src_, rg_, nmod_, tout_;
    Upsampler up1_, up2_;
    // output stage
    float levelS_ = 1.f, distS_ = 0.f, lpA_ = 0.f, lpL_ = 0.f, lpR_ = 0.f;
    DcBlocker dcL_, dcR_;
    float limEnv_ = 0.f, limRel_ = 0.9999f;
    uint32_t seed_ = 0x5EEDu;
    uint32_t noteCount_ = 0;
};

}  // namespace pnb
