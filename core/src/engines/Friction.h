// Penombre — "Friction": a research-grade bowed stiff string in modal form (milestones M1, M2, M4).
//
// Each voice is one friction::ModalBowedString: up to 96 modes of a stiff string with frequency-dependent losses,
// torsional modes and the low body modes seen at the bridge (two-way coupling: wolf notes), bowed through
// a linearly implicit, energy-stable, non-iterative friction solve (thermal rosin model, compliant bow hair, one or
// three contact points across the ribbon), with an optional finger contact (light touch: natural harmonics).
// This wrapper is the "player": it chooses the string (open strings of the family, stopped length), maps the
// velocity of the note to a bow stroke (speed, force, acceleration, accent), moves the bow (bow changes, lift),
// the left hand (vibrato, glides, bends, a slow intonation correction driven by the measured stick-slip period,
// harmonics, the finger relaxing after the note), follows per-note expression (pressure -> bow dynamics, timbre ->
// contact point, bend) and a live bowing gesture, and sums the bridge forces of all voices into a bank of
// sympathetic strings (retuned with the harmony) and one radiating modal body.
// Other exciters share the same strings, finger, bridge, body and sympathetic strings (Excitateur): a finger or a
// plectrum plucking (Dureté: fingertip .. plectrum), a felt .. hard hammer striking, breath (a noise force) and an
// audio input (setExternalInput) driving the strings at the excitation point.
#pragma once

#include <vector>

#include "Instrument.h"
#include "friction/FrictionBody.h"
#include "friction/ModalBowedString.h"
#include "friction/Sympathetic.h"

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
    float phiC, phiKnee, phiSlope;  // measured centre of the cold-start Helmholtz band (force number at beta_ref):
                                    // phiC * min(1, f0 / phiKnee)^phiSlope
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
/// Dimensionless bow-force number  Phi = F Y dmu_ref beta / v  (Y: the discrete string's bow-point admittance).
/// attackNumber: centre of the band of forces from which a stroke starting from rest reaches Helmholtz motion
/// (the "cold-start" band, measured for the model and pitch; its centre moves as Phi ~ beta^-0.75 up to beta = 0.13,
/// betaLaw()).
/// Once Helmholtz motion is established it survives over a much wider band (x10..x40, mostly below), so the
/// player attacks inside the cold-start band and then settles on the Force setting: forceNumber is that sustain
/// force (Force 0.5 = kSustain x the attack centre, 0 / 1 are 18 dB below / above), both for a velocity-0.8 stroke.
float betaLaw(float beta);
float attackNumber(const ModelSpec& md, float beta, float f0);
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
        kExciter, kForce, kSpeed, kPosition, kWidth, kAttack, kRelease,
        kRosin, kThermal, kGrain, kHardness,
        kMaterial, kStiffness, kDamping, kHfDamping, kModes,
        kBody, kPickup, kSympathy, kHalo,
        kVibrato, kGlide, kHarmonic, kMode, kVoices,
        kNumParams
    };
    enum Model { kViolin = 0, kViola, kCello, kBass, kBare };
    enum Material { kGut = 0, kSynthetic, kSteel };
    /// Exciters (M4): the bow; a finger / plectrum plucking (the bow contact gripping the string through the
    /// fingertip's compliance, released at its first slip); a hammer (felt .. hard) striking; breath (a noise force);
    /// an audio input driving the strings (setExternalInput).
    enum Exciter { kBow = 0, kPluck, kStrike, kBreath, kInput, kNumExciters };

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
    /// (see tests/engines/test_friction.cpp); eco runs at the host rate. Ultra also splits the bow into three
    /// contact points across the ribbon (differential slipping).
    int oversampling(int quality) const override {
        quality_ = quality;
        return quality <= 0 ? 1 : 2;
    }
    bool isSilent() const override;
    void setHarmony(const int* chordPcs, int numChordPcs, const int* scalePcs, int numScalePcs) override;
    void setHarmonyPitches(const float* chord, int numChord, const float* scale, int numScale, float period) override;
    void noteExpression(float note, float pressure, float timbre, float bend) override;
    void setLiveGesture(const LiveGesture& g) override;
    void setExternalInput(const float* in, int numSamples) override;

    // ---- the player's choices, shared with the tests
    /// Open string a player of `model` uses for pitch f0 (first position: the highest open string at or below).
    static int stringFor(int model, float f0);
    /// String played by `model` at pitch f0 on open string `str`, with the Corde parameters, at internal rate fs.
    static friction::StringDesign stringDesignFor(int model, int material, int str, float f0, float stiffness,
                                                  float damping, float hfDamping, int modes, float fs);
    /// Friction law and bow hair for the Colophane / Thermique parameters on a string of impedance Z0, bow split
    /// into `points` contact points.
    static friction::FrictionDesign frictionDesignFor(int material, float rosin, float thermal, float Z0, int points = 1);
    /// Bow-hair width relative to the vibrating length for the Largeur parameter.
    static float widthFor(int model, int str, float f0, float width);
    /// Light finger for a natural harmonic on a string of impedance Z0: stiffness (N/m) and damping (N s/m).
    static void harmonicFinger(float Z0, float f0, float& K, float& R);
    /// Fingertip (Dureté 0) .. plectrum (1) for the pluck exciter: the contact law in series with its compliance.
    static friction::FrictionDesign pluckDesignFor(float hardness, int points = 1);
    /// Felt (Dureté 0) .. hard (1) hammer for a string of mass Z0 / (2 f0), striking at x (relative), width w.
    static friction::HammerDesign hammerDesignFor(float hardness, float Z0, float f0, float x, float w);
    /// Excitation point (relative to the bridge) of the pluck, strike, breath and input exciters for Position.
    static float exciterBeta(float pos) { return 0.04f * std::pow(10.f, clampf(pos, 0.f, 1.f)); }
    /// Sympathetic-string tunings (Hz) for `model` and a harmony (chord / scale pitch classes): the open strings of
    /// the instrument, then chord tones over two octaves and scale tones. Returns the number of strings (<= 12).
    static int sympatheticTunings(int model, const int* chord, int nChord, const int* scale, int nScale, float* hz);
    /// Microtonal version: chord / scale as tuned pitches (fractional MIDI notes) and the tuning's period (semitones).
    static int sympatheticTunings(int model, const float* chord, int nChord, const float* scale, int nScale, float period,
                                  float* hz);

    // ---- analysis helpers (tests)
    int activeVoices() const;
    const friction::ModalBowedString& voiceString(int v) const { return voices_[v].s; }
    float intonationCents(int v) const { return voices_[v].ear; }
    float bowForce(int v) const { return voices_[v].curF; }
    float bowVelocity(int v) const { return voices_[v].curV; }
    float gestureWeight(int v) const { return voices_[v].gw; }
    int voiceExciter(int v) const { return voices_[v].exc; }
    int voiceStage(int v) const { return voices_[v].stage; }
    bool voiceActive(int v) const { return voices_[v].active; }
    float voiceOutLevel(int v) const { return voices_[v].level; }
    const friction::SympatheticBank& sympathetic() const { return sym_; }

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
        float fset = 1.f;  // force setting reached by the stroke (attack -> sustain), relative to the attack centre
        bool pendStroke = false, pendBowChange = false;
        float pendDelay = 0.f, pendVel = 0.f;
        // left hand
        float pitchFrom = 60.f, pitchTo = 60.f, pitchCur = 60.f, glideT = 1.f, glideDur = 0.f;
        float vibPhase = 0.f, vibT = 0.f, vibRateVar = 1.f;
        float ear = 0.f;      // intonation correction (cents)
        unsigned earSeen = 0;
        int str = 0;          // open string in use
        int harm = 1;         // natural harmonic (1 = stopped / open note)
        int exc = 0;          // exciter of the note
        float pluckF = 0.f, pluckV = 0.f;  // pluck: grip force (N) and finger speed (m/s)
        float bLp1 = 0.f, bLp2 = 0.f, bHp = 0.f;  // breath noise filter
        bool open = false;    // sounding an open string (no vibrato, no finger)
        bool finger = false;  // finger contact on the string (harmonics)
        float lift = 0.f;     // time since the bow left the string (s): the finger relaxes
        float damp = 1.f;     // extra damping applied (finger relaxing)
        friction::Wander nF, nV, nP, nVib;
        // per-note expression (after the first call for the note)
        bool expr = false;
        float exprNote = 60.f;
        float xP = 0.f, xT = 0.5f, xB = 0.f;      // targets
        float sP = 0.f, sT = 0.5f, sB = 0.f;      // smoothed
        // live gesture weight (0: the player's own stroke, 1: the gesture)
        float gw = 0.f;
        // ramps (per-sample interpolation inside a sub-block)
        float curV = 0.f, curF = 0.f, curG = 0.f, curPG = 0.f, curE = 0.f;
        bool rampInit = false;
        float compG = -1.f, compPG = 0.f;
        // rosin noise filter
        float nzLp = 0.f, nzHp = 0.f;
        float level = 0.f, quiet = 0.f;
        bool dying = false;                  // fading out over one sub-block before deactivation
        uint32_t designKey = 0, frictionKey = 0, bridgeKey = 0;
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
    void chooseString(Voice& v, float note);
    void renderVoice(Voice& v, int n, bool usePick);
    void control(Voice& v, float dt, float& targV, float& targF, float& targG, float& targPG, float& targE);
    void earUpdate(Voice& v, float fTarget);
    float voiceLevel(int i) const;
    uint32_t designKey() const;
    friction::FrictionDesign frictionDesign(const Voice& v) const;
    void updateGesture(float dt);
    void retuneSympathetic();
    int bowPoints() const { return quality_ >= 2 ? 3 : 1; }

    double fs_ = 48000.0;
    float fsf_ = 48000.f;
    int maxBlock_ = 0;
    bool prepared_ = false;
    mutable int quality_ = 1;  // last quality asked through oversampling() (the host prepares right after)

    float p_[kNumParams] = {};
    int exciter_ = 0, os_ = 1;
    const float* extIn_ = nullptr;  // audio input (host rate) and its read position (host samples)
    int extN_ = 0;
    double extPos_ = 0.0;
    // smoothed continuous parameters
    float sForce_ = 0.5f, sSpeed_ = 0.5f, sPos_ = 0.5f, sWidth_ = 0.4f, sRosin_ = 0.5f, sThermal_ = 0.5f;
    float sGrain_ = 0.3f, sStiff_ = 0.3f, sDamp_ = 0.4f, sHf_ = 0.4f, sBody_ = 0.6f, sPick_ = 0.f;
    float sSym_ = 0.35f, sHalo_ = 0.6f, sHard_ = 0.5f;
    int model_ = 0, material_ = 1, maxVoices_ = 6, modes_ = 64, harmonic_ = 1;
    bool mono_ = false;

    Voice voices_[friction::kMaxVoices];
    VoiceAllocator<friction::kMaxVoices> alloc_;
    float stack_[16] = {};
    int stackN_ = 0;
    float learned_[128] = {};   // intonation corrections remembered per semitone (the player's hand)

    // live gesture (one bow arm for every voice)
    LiveGesture gest_;
    float gSpeed_ = 0.f, gPos_ = 0.5f, gPress_ = 0.5f;  // smoothed
    int gDir_ = 1;
    bool gArmed_ = false;
    float gStrokeT_ = 0.f;  // time since the hand's stroke started

    // harmony -> sympathetic strings
    float harmChord_[12] = {}, harmScale_[12] = {}, harmPeriod_ = 12.f;
    int nChord_ = 0, nScale_ = 0;
    int symModel_ = -1;
    bool symDirty_ = true;
    friction::SympatheticBank sym_;

    friction::FrictionBody body_;
    friction::BridgeCoupling bridge_;
    std::vector<float> bodyIn_, pickIn_, mixL_, mixR_, inBuf_;
    float pkLp1_ = 0.f, pkLp2_ = 0.f, pkA_ = 0.f;
    float limEnv_ = 0.f, limRel_ = 0.9999f;
    // per-block caches
    uint32_t designKey_ = 1u, frictionKey_ = 1u, bridgeKey_ = 1u;
    float vParam_ = 0.164f, forceScale_ = 1.f, forceComp_ = 1.f;
    DcBlocker dcL_, dcR_;
    float tail_ = 100.f, outLevel_ = 0.f;
    Rng rng_{0x6A09E667u};
};

}  // namespace pnb
