// Penombre — "Friction": a research-grade bowed stiff string in modal form (milestone M1).
//
// Each voice is one friction::ModalBowedString (up to 96 modes of a stiff string with frequency-dependent losses,
// bowed through a linearly implicit, energy-stable, non-iterative friction solve with a thermal rosin model).
// This wrapper is the "player": it chooses the string (open strings of the family, stopped length), maps the
// velocity of the note to a bow stroke (speed, force, acceleration, accent), moves the bow (bow changes, lift),
// the left hand (vibrato, glides, a slow intonation correction driven by the measured stick-slip period), and
// sums the bridge forces of all voices into one modal body (one-way coupling in M1).
//
// The string core is kept separate (friction/ModalBowedString.*) so that M2 can add a finger model, sympathetic
// strings and bidirectional bridge coupling without touching this wrapper's interface.
#pragma once

#include <vector>

#include "Instrument.h"
#include "friction/FrictionBody.h"
#include "friction/ModalBowedString.h"

namespace pnb {
namespace friction {

constexpr int kMaxVoices = 8;
constexpr int kSub = 32;      // control sub-block (samples at the internal rate)
constexpr int kStrings = 4;   // open strings per instrument
constexpr int kNumModels = 5;
constexpr int kNumMaterials = 3;

struct OpenString {
    float f;   // open-string frequency (Hz)
    float z0;  // characteristic impedance (kg/s)
    float B;   // inharmonicity (synthetic-core string, open length)
};
struct ModelSpec {
    OpenString str[kStrings];
    float length;  // vibrating length of the open strings (m)
    float t60;     // T60 (s) of a fundamental at 220 Hz with Amorti = 0.4
    float fHi;     // anchor of the high-frequency loss (Hz): the upper partials of larger instruments lose more per period
    float width;   // hair-ribbon width scale (wider bows on larger instruments)
    bool tuned;    // true: one string per note (no stopping), e.g. the bare string
    float torsion; // torsional / transverse fundamental ratio of the strings
    float speak;   // attack-time scale (heavier strings take longer to speak)
    float speed;   // bow-speed scale
    float fcBase, fcSlope, fcKnee;  // measured centre of the Helmholtz band (Force units of the +-26 dB scale):
                                    // fcBase - fcSlope * max(0, log2(fcKnee / f0))
    int body;      // BodyKind
    float gain;    // output calibration (single note, velocity 0.8 -> about -12 dBFS peak)
    float pickGain;
};
const ModelSpec& modelSpec(int m);

struct MaterialSpec {
    float eta;     // loss factor (viscoelastic term eta w / 2 of the decay rate)
    float Bmul;    // stiffness multiplier
    float t60mul;  // sustain multiplier
    float jitter;  // per-mode spread of the losses
    float muMul;   // friction scale (steel strings are slipperier)
};
const MaterialSpec& materialSpec(int m);

/// Relative bow position beta for the Position parameter (0 = sul ponticello .. 1 = sul tasto).
inline float positionToBeta(float pos) { return 0.03f * std::pow(25.f / 3.f, clampf(pos, 0.f, 1.f)); }
/// Sustain bow speed (m/s) for the Vitesse parameter.
inline float speedToVelocity(float s) { return 0.03f * std::pow(30.f, clampf(s, 0.f, 1.f)); }
/// Dimensionless bow-force number  Phi = F Y dmu_ref beta / v  for the Force parameter at bow position beta
/// (Phi ~ 1 is Schelleng's maximum force with the discrete string's bow-point admittance Y; the minimum force
/// scales as 1/beta; the centre of the band measured in the Schelleng diagram moves as F ~ beta^-1.4, Phi_c ~ beta^-0.4).
/// Force 0.5 sits at the centre of the Helmholtz band measured for the model and pitch, 0 / 1 are 18 dB below / above.
float forceNumber(const ModelSpec& md, float force, float beta, float f0);
/// Hair-ribbon width in metres for the Largeur parameter.
inline float widthMetres(float w) { return 0.001f * (0.5f + 11.5f * clampf(w, 0.f, 1.f)); }

/// Slowly varying random signal (two cascaded one-poles on uniform noise), about unit deviation.
struct Wander {
    float y1 = 0.f, y2 = 0.f, a = 0.01f, g = 1.f;
    void setup(float hz, float rate) {
        a = clampf(1.f - std::exp(-kTwoPi * hz / rate), 1e-6f, 0.5f);
        g = 1.7f / std::sqrt(a);
    }
    float tick(Rng& r) {
        y1 += a * (r.bi() - y1);
        y2 += a * (y1 - y2);
        return clampf(y2 * g, -2.5f, 2.5f);
    }
    void reset() { y1 = y2 = 0.f; }
};

}  // namespace friction

// ===========================================================================
class Friction : public Instrument {
public:
    static constexpr const char* kId = "friction";
    static constexpr const char* kName = "Friction";

    enum Param {
        kModel = 0,
        kForce, kSpeed, kPosition, kWidth, kAttack, kRelease,
        kRosin, kThermal, kGrain,
        kMaterial, kStiffness, kDamping, kHfDamping, kModes,
        kBody, kPickup,
        kVibrato, kVibRate, kGlide, kMode, kVoices,
        kNumParams
    };
    enum Model { kViolin = 0, kViola, kCello, kBass, kBare };
    enum Material { kGut = 0, kSynthetic, kSteel };

    static void addParams(ParamBuilder& b);

    Friction();
    void prepare(double sampleRate, int maxBlock) override;
    void reset() override;
    void setParams(const float* p) override;
    void noteOn(float note, float velocity) override;
    void noteOff(float note) override;
    void allNotesOff(bool hard) override;
    void process(float* outL, float* outR, int numSamples) override;
    /// 2x internal rate at quality >= 1: measured to keep Helmholtz motion and intonation at high pitches
    /// (see tests/engines/test_friction.cpp); eco runs at the host rate.
    int oversampling(int quality) const override { return quality <= 0 ? 1 : 2; }
    bool isSilent() const override;

    // ---- the player's choices, shared with the tests
    /// Open string a player of `model` uses for pitch f0 (first position: the highest open string at or below).
    static int stringFor(int model, float f0);
    /// String played by `model` at pitch f0 on open string `str`, with the Corde parameters, at internal rate fs.
    static friction::StringDesign stringDesignFor(int model, int material, int str, float f0, float stiffness,
                                                  float damping, float hfDamping, int modes, float fs);
    /// Friction law for the Colophane / Thermique parameters on a string of impedance Z0.
    static friction::FrictionDesign frictionDesignFor(int material, float rosin, float thermal, float Z0);
    /// Bow-hair width relative to the vibrating length for the Largeur parameter.
    static float widthFor(int model, int str, float f0, float width);

    // ---- analysis helpers (tests)
    int activeVoices() const;
    const friction::ModalBowedString& voiceString(int v) const { return voices_[v].s; }
    float intonationCents(int v) const { return voices_[v].ear; }
    float bowForce(int v) const { return voices_[v].curF; }
    float bowVelocity(int v) const { return voices_[v].curV; }

private:
    struct Voice {
        friction::ModalBowedString s;
        Rng rng;
        bool active = false, gate = false;
        int stage = 0;  // 0 idle, 1 bowing, 2 lifting the bow, 3 ringing
        float note = 60.f, vel = 0.8f;
        float t = 0.f, tRel = 0.f;
        // bow stroke
        int dir = 1;
        float speed = 0.f, prevSpeed = 0.f, bcDur = 0.f, relSpeed0 = 0.f;
        float fm = 0.f, bite = 0.f, biteTau = 0.1f;
        bool pendStroke = false, pendBowChange = false;
        float pendDelay = 0.f, pendVel = 0.f;
        // left hand
        float pitchFrom = 60.f, pitchTo = 60.f, pitchCur = 60.f, glideT = 1.f, glideDur = 0.f;
        float vibPhase = 0.f, vibT = 0.f, vibRateVar = 1.f;
        float ear = 0.f;      // intonation correction (cents)
        unsigned earSeen = 0;
        int str = 0;          // open string in use
        friction::Wander nF, nV, nP, nVib;
        // ramps (per-sample interpolation inside a sub-block)
        float curV = 0.f, curF = 0.f, curG = 0.f, curPG = 0.f;
        bool rampInit = false;
        float compG = -1.f, compPG = 0.f;
        // rosin noise filter
        float nzLp = 0.f, nzHp = 0.f;
        float level = 0.f, quiet = 0.f;
        bool dying = false;                  // fading out over one sub-block before deactivation
        uint32_t designKey = 0, frictionKey = 0;
        float velSpeed = 0.8f;               // bow-speed factor of the stroke velocity
        float calF0 = -1.f, calPhi = 0.11f;  // cached pitch-dependent force calibration
        // voice stealing (fade-out then restart)
        int stealState = 0;
        float stealGain = 1.f, pendNote = 0.f, pendNoteVel = 0.f;
    };

    void startNote(int vi, float note, float vel, bool fresh);
    void restrike(Voice& v, float note, float vel, bool legato);
    void startStroke(Voice& v, float vel, bool bowChange);
    void releaseVoice(Voice& v);
    void designString(Voice& v, float f0, bool keepState);
    void renderVoice(Voice& v, int n, bool usePick);
    void control(Voice& v, float dt, float& targV, float& targF, float& targG, float& targPG);
    void earUpdate(Voice& v, float fTarget);
    float voiceLevel(int i) const;
    uint32_t designKey() const;
    friction::FrictionDesign frictionDesign(const Voice& v) const;

    double fs_ = 48000.0;
    float fsf_ = 48000.f;
    int maxBlock_ = 0;
    bool prepared_ = false;

    float p_[kNumParams] = {};
    // smoothed continuous parameters
    float sForce_ = 0.5f, sSpeed_ = 0.5f, sPos_ = 0.5f, sWidth_ = 0.4f, sRosin_ = 0.5f, sThermal_ = 0.5f;
    float sGrain_ = 0.3f, sStiff_ = 0.3f, sDamp_ = 0.4f, sHf_ = 0.4f, sBody_ = 0.6f, sPick_ = 0.f;
    int model_ = 0, material_ = 1, maxVoices_ = 6, modes_ = 64;
    bool mono_ = false;

    Voice voices_[friction::kMaxVoices];
    VoiceAllocator<friction::kMaxVoices> alloc_;
    float stack_[16] = {};
    int stackN_ = 0;
    float learned_[128] = {};   // intonation corrections remembered per semitone (the player's hand)

    friction::FrictionBody body_;
    std::vector<float> bodyIn_, pickIn_, mixL_, mixR_;
    float pkLp1_ = 0.f, pkLp2_ = 0.f, pkA_ = 0.f;
    float limEnv_ = 0.f, limRel_ = 0.9999f;
    // per-block caches
    uint32_t designKey_ = 1u, frictionKey_ = 1u;
    float vParam_ = 0.164f, forceScale_ = 1.f, forceComp_ = 1.f;
    DcBlocker dcL_, dcR_;
    float tail_ = 100.f, outLevel_ = 0.f;
    Rng rng_{0x6A09E667u};
};

}  // namespace pnb
