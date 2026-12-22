// Penombre — "Winds": wind instruments as physical models (docs/winds/README.md).
//
// Four mechanisms, all coupled to a simulated player (breath, tongue, embouchure, vibrato, ear):
//   * reed + air column (clarinets: cylinder; oboe, cor anglais, bassoon: truncated cone with the spherical-wave
//     junction and the reed cavity). Reed = mass-spring valve driven by the pressure difference, quasi-static
//     Bernoulli flow (McIntyre, Schumacher & Woodhouse 1983; Guillemain, Kergomard & Voinier 2005), head losses
//     in the double-reed channel (Vergez et al. 2003), beating, tongue, register vent (Benade).
//   * air jet + air column (flutes, recorder, shakuhachi, bansuri, pan pipes, organ flue pipes): jet delay, jet
//     deflection by the acoustic flow, nonlinear jet-edge interaction (tanh of the jet profile), jet-drive
//     dipole source (Verge 1997; Fabre, Hirschberg & Wijnands 1996; de la Cuadra 2005), turbulence in the jet.
//   * air jet + Helmholtz resonator (ocarina).
//   * free reeds (harmonium, accordion): tongue oscillating through its slot, flow through the slot geometry,
//     reed cell fed by the wind supply (Millot & Baumann 2007; Ricot, Caussé & Misdariis 2005).
// The air columns are digital waveguides tuned exactly at every note (loop filters, register vent and the lumped
// elements of the excitation end are compensated); the pitch pulling of the nonlinear excitation is removed by a
// calibration and by the player's ear. Organ pipes, harmonium and accordion reeds share one wind supply (the
// pressure sags when many pipes speak, sways, carries the tremulant / bellows shake; the accordion's bellows turn).
// Organic layer (organic/Organic.h): per note breath, tongue, embouchure, onset and intonation; per key the
// voicing of holes, pipes and reeds; slow drift of the breath; memory of a warmed reed.
#pragma once

#include <vector>

#include "../../organic/Organic.h"
#include "../../presets/Preset.h"
#include "../Instrument.h"
#include "WindsDsp.h"
#include "WindsModels.h"

namespace pnb {

namespace winds {

constexpr int kMaxNotes = 12;   // allocator slots ("Voices" up to 12)
constexpr int kPool = 16;       // physical voices: a stolen voice fades out while the new note starts
constexpr int kRanks = 6;       // organ pipes / free reeds per note

/// One air column driven by a jet (also the bore of the reed models: then only `bore` and the tuning are used).
struct Pipe {
    Bore bore;
    Line jet;
    bool on = false;
    int rank = 0;
    float level = 1.f;
    // tuning of the loop: D(w) = (w0 D0 + slope (w - w0)) / w  (w in rad/sample)
    float w0 = 0.1f, D0 = 64.f, slope = 0.f;
    float fNom = 440.f;      // sounding frequency the loop was solved for
    // jet
    float tau = 20.f, tau0 = 20.f;  // current jet delay (samples) and its value at the nominal pressure
    float tauNom = 20.f;            // tau0 without bend
    float K = 2.f, Ag = 0.1f, y0 = 0.4f, dGain = 1.f, ajl = 0.1f, cv = 0.f;
    float s1 = 0.f, v1 = 0.f, lp1 = 0.f, lp2 = 0.f, u1 = 0.f, outc = 0.f;
    float out1 = 0.f;
    bool mouthOut = false;   // stopped pipe: the sound comes from the mouth
    float gL = 0.7071f, gR = 0.7071f;
    float nz1 = 0.f, nz2 = 0.f;
};

struct FreeReedState {
    bool on = false;
    int rank = 0;
    float level = 1.f;
    float w = 1.f, ws2 = 1.f, damp = 0.f;  // rad/s, pre-warped stiffness, mechanical damping
    float X = 0.f, V = 0.f, Pi = 0.f, q1 = 0.f, ch = 0.f;
    bool half = false;                  // half-rate tongue (engine at 88.2 kHz and above)
    float out1 = 0.f, outL = 0.f, outR = 0.f;
    float X0 = -0.3f, nu = 0.06f;
    float gL = 0.7071f, gR = 0.7071f;
    float cents = 0.f;       // this reed's tuning offset (rank detune + individuality)
};

struct Voice {
    bool active = false, held = false;
    int owner = -1;
    int model = 0, family = 0, reg = 0, mult = 1;
    float note = 60.f;       // note-on number (for noteOff / expression)
    float pitch = 60.f;      // played note (after folding into the range), fractional
    float vel = 0.8f;
    float f0 = 440.f;        // sounding target (Hz), without bends
    NoteVariation var;
    float memory = 0.f;
    float time = 0.f, relTime = 0.f;
    float fade = 1.f, fadePrev = 1.f, fadeStep = 0.f;
    // player
    float env1 = 0.f, env2 = 0.f;      // breath envelope (two cascaded one-poles)
    float blow = 0.f, blowPrev = 0.f;  // breath level 0..~1.6 (end of chunk / start of chunk)
    float tongue = 0.f;                // reed: tongue force; jet: articulation burst
    float tongueT = 0.f;               // time the tongue leaves the reed
    float attackK = 1.f, releaseK = 1.f;
    float vibPh = 0.f, vibAmt = 0.f, vibRate = 5.f, vibDelay = 0.5f;
    float scoop = 0.f;                 // pitch offset at onset (cents), decays
    float chiffAmt = 0.f;
    bool expr = false;
    float xP = 0.f, xT = 0.5f, xB = 0.f, xBs = 0.f, bendApplied = 0.f;
    Drift drift, drift2;
    OrganicRng rng;
    Rng noise;
    // ear (pitch tracking of the main air column)
    Bq earBp;
    float earX1 = 0.f, earLast = -1.f, earSum = 0.f, earT = 0.f;
    int earCount = 0;
    float earAge = 0.f;
    float earH = 1.f;                 // harmonic of the fingering the ear listens to (overblowing)
    float earCorr = 1.f;              // tuning factor applied to the loop
    float tuneF = 440.f, tuneFPrev = 440.f;
    // per-sample ramps
    float D = 64.f, Dprev = 64.f;
    float tauPrev = 20.f, tauNow = 20.f;
    float gam = 0.f, gamPrev = 0.f;   // reed blowing pressure / jet pressure
    float nzAmt = 0.f, nzPrev = 0.f;
    float aperture = 1.f;             // jets: lip aperture (flow of the jet)
    float airAmt = 0.f, airPrev = 0.f;
    // excitation states
    // reed
    float ry1 = 0.f, ry2 = 0.f, rF1 = 0.f, rhC = 0.f, rhM = 0.f;
    float rkC = 0.f, rkM = 0.f, rInv1k = 1.f, rc0 = 0.f, rc1 = 0.f, rc2 = 0.f;
    float zeta = 0.3f, zetaT = 0.3f, psi = 0.f;
    float absGain = 1.f;              // reeds: absolute pressure scale of the dynamic
    // vessel
    Bq vessel;
    float vesselG = 1.f;
    // output
    float gain = 1.f, gL = 0.7071f, gR = 0.7071f;
    float lpOut = 0.f, aOut = 1.f;
    float nzLp = 0.f, nzHp = 0.f;
    float energy = 0.f;
    float level = 0.f;                // running output level (stealing)
    Pipe pipe[kRanks];
    FreeReedState fr[kRanks];
    int nPipes = 0, nReeds = 0;
    bool halfPh = false;              // organ pipes at half rate: phase of the interpolation
};

/// Shared wind supply of the organ, the harmonium and the accordion (control rate).
struct Wind {
    float p = 1.f;          // pressure relative to nominal
    float x = 0.f, xv = 0.f;   // deviation and its speed (reservoir + trunk: damped oscillator)
    float trPh = 0.f;       // tremulant / fan / bellows shake phase
    float pumpPh = 0.f;     // harmonium pedals
    float travel = 0.f;     // accordion bellows travel (0..1)
    float dir = 1.f;        // accordion bellows direction (+1 push, -1 pull)
    float reversal = 0.f;   // > 0 while the bellows turn
    Drift drift;
};

}  // namespace winds

class Winds : public Instrument {
public:
    static constexpr const char* kId = "winds";
    static constexpr const char* kName = "Winds";

    enum Param {
        kModel = 0, kMode, kVoices, kGlide,
        kBreath, kDynamics, kAir, kAttack, kRelease, kTongue, kOverblow,
        kTone, kEdge, kHoles, kChiff, kBendIn,
        kVibrato, kVibRate, kVibDelay, kWander,
        kR16, kR8, kR8b, kR8c, kR4, kR2, kDetune,
        kWindP, kTremolo, kTremRate,
        kWidth, kLevel,
        kLife, kWear,
        kNumParams
    };

    static void addParams(ParamBuilder& b);
    static const std::vector<Preset>& presets();

    Winds();
    void prepare(double sampleRate, int maxBlock) override;
    void reset() override;
    void setParams(const float* p) override;
    void noteOn(float note, float velocity) override;
    void noteOff(float note) override;
    void allNotesOff(bool hard) override;
    void process(float* outL, float* outR, int numSamples) override;
    /// Eco: host rate. High / Ultra: 2x (reed beating, jet saturation and the derivative of the jet-drive are
    /// wide-band; the tuning resolution of short air columns doubles).
    int oversampling(int quality) const override { return quality <= 0 ? 1 : 2; }
    bool isSilent() const override;
    void setInstanceSeed(uint32_t seed) override;
    void noteExpression(float note, float pressure, float timbre, float bend) override;

    // ---- analysis (tests)
    int activeVoices() const;
    const winds::Voice& poolVoice(int i) const { return pool_[i]; }
    int poolIndexOf(float note) const;
    const winds::Wind& wind() const { return wind_; }
    float sampleRate() const { return fs_; }
    /// Output calibration of a model at a pitch (dB).
    static float levelCal(int model, float pitch);
    /// Test hooks: disable the ear (pitch-pulling measurements), bypass the safety limiter.
    static bool measureNoEar, bypassLimiter, debugNan;
    /// Test hook: gain applied before the limiter (level calibration).
    static float measureTrim;

private:
    struct Slot { int phys = 0; };
    int freePhys() const;
    float foldNote(float note, int model) const;
    void startNote(int phys, float note, float vel, bool fresh);
    void setupColumn(winds::Voice& v, winds::Pipe& p, int model, float fSound, int mult, int reg, bool reedEnd,
                     bool stopped, float radius, float openRad, float cutoff, bool vent);
    void setupJet(winds::Voice& v, winds::Pipe& p, float f, float xi, float y0, float gainT);
    void setupReed(winds::Voice& v);
    void setupVessel(winds::Voice& v);
    void setupRanks(winds::Voice& v);
    void control(winds::Voice& v, float dt, int n);
    void renderVoice(winds::Voice& v, float* L, float* R, int n);
    void renderReed(winds::Voice& v, float* buf, int n);
    void renderJet(winds::Voice& v, winds::Pipe& p, float* buf, int n, bool solo);
    void renderVessel(winds::Voice& v, float* buf, int n);
    void renderFree(winds::Voice& v, float* L, float* R, int n);
    void earUpdate(winds::Voice& v, float dt);
    void windUpdate(float dt);
    float rankLevel(int r) const;

    float fs_ = 96000.f;
    float rate_ = 96000.f;   // rate of the air column being set up (organ pipes: <= 48 kHz)
    int maxChunk_ = 64;
    bool prepared_ = false;
    float p_[kNumParams] = {};
    winds::Voice pool_[winds::kPool];
    Slot slot_[winds::kMaxNotes];
    VoiceAllocator<winds::kMaxNotes> alloc_;
    int maxVoices_ = 8;
    bool legato_ = false;
    float held_[16] = {};
    int numHeld_ = 0;
    Organic organic_;
    winds::Wind wind_;
    float demand_ = 0.f;
    std::vector<float> buf_, bufL_, bufR_;
    float levelS_ = 1.f;
    DcBlocker dcL_, dcR_;
    float limEnv_ = 0.f, limRel_ = 0.9999f;
    // instrument body of the free reeds (reed block / case): two resonances per side
    winds::Bq bodyL_[2], bodyR_[2];
    int bodyModel_ = -1;
    uint32_t seed_ = 0x57494E44u;
};

}  // namespace pnb
