// Penombre — Piano: one key = up to three unison strings + one horizontal polarisation, as digital waveguides
// (docs/piano/README.md §3).
//
// Each "lane" of the 4-vector is one transverse string polarisation, a loop of two delay lines split at the hammer:
//
//      agraffe (nut, -1) ── [nut segment, round trip Ln] ── HAMMER ── ( [mid segment Lm] ── PREPARATION ── )
//          ── [bridge segment Lb] ── BRIDGE (shared by the lanes) ── dispersion (M first-order all-passes)
//          ── loss filter (one pole) ── fractional delay (first-order Thiran) ── back to the hammer
//
//  * the bridge is a common admittance: the lanes' incoming waves set the bridge velocity, which every lane reflects;
//    the in-phase (symmetric) motion of the unison loses energy into the soundboard fast (prompt sound), the
//    out-of-phase motion of slightly mistuned strings does not (aftersound): Weinreich's coupled strings. Lane 3 is
//    the horizontal polarisation of the first string, weakly coupled to the board and cross-coupled to the vertical
//    motion: double decay even on single-string notes.
//  * the dispersion filter is fitted at note-on to the target partials f_k = k f1 sqrt((1 + B k^2) / (1 + B)) (stiff
//    string, Fletcher 1964) by least squares on the loop phase delay (after Van Duyne & Smith 1994 and Rauhala &
//    Valimaki 2006); the loss filter to the T60 of partial 1 and of a high partial (Valimaki et al. 1996; Bank 2006);
//    the integer + fractional loop length puts partial 1 exactly on the target (bridge and filter phases included).
//  * the hammer is a mass on a nonlinear felt spring with Hunt-Crossley hysteresis, F = K u^p (1 + lambda du/dt),
//    solved implicitly with the string impedance at each sample (each string has its own compression); it can meet
//    a still vibrating string, bounce, strike again.
//  * the damper is a one-sided felt dashpot that descends onto the string: while it only touches the peaks of the
//    vibration it buzzes (string-to-damper noise); half pedal = a felt resting at a height that trims loud
//    vibrations only. The felt moderator strip stays lightly on the strings (a weak dashpot).
//  * preparations (bolt / screw / rubber / paper) are scattering junctions inside the string: a mass shared by two
//    strings (inharmonic, gong-like), the same with a loose part that rattles, a lossy rubber wedge, a light sheet
//    with a one-sided contact that buzzes.
//  * tension modulation: the loop shortens with the vibration amplitude (pitch glide of loud notes), and the squared
//    slope at the bridge drives the longitudinal modes (phantom partials, Bank & Sujbert 2005).
#pragma once

#include <cstdint>
#include <vector>

#include "../../dsp/Dsp.h"
#include "Simd4.h"

namespace pnb {
namespace piano {

constexpr int kMaxStages = 32;  ///< dispersion all-passes per voice (High quality; Eco: 12)
constexpr int kZones = 4;       ///< soundboard input zones (bass .. treble along the bridge)

/// Everything a voice needs to start a note (the engine maps parameters, model data and organic variation to it).
struct NoteSetup {
    float f1[4] = {261.6f, 261.6f, 261.6f, 261.6f};  ///< partial-1 frequency of each lane (Hz)
    int strings = 3;                ///< vertical strings (1..3); lane 3 is always the horizontal polarisation
    float B = 4e-4f;                ///< inharmonicity
    float Z = 2.3f;                 ///< string impedance (kg/s)
    float length = 0.62f;           ///< speaking length (m)
    float t60After = 15.f;          ///< s, partial 1, intrinsic (aftersound)
    float t60Prompt = 4.f;          ///< s, partial 1, symmetric mode
    float hfCorner = 1800.f;        ///< Hz: upper partials decay faster above this
    float t60Mul = 1.f, hfMul = 1.f;  ///< live multipliers (Sustain, Brightness) at the start
    float strike = 0.122f;          ///< striking ratio
    int maxStages = kMaxStages;     ///< dispersion stages allowed (quality)
    float polCouple = 0.5f;         ///< vertical / horizontal coupling at the bridge (0..1)
    float polRadiation = 0.35f;     ///< radiated share of the horizontal bridge force
    // hammer
    float hamMass = 0.0085f, hamK = 1e9f, hamP = 2.6f, hamLambda = 0.25f;
    float hamSpeed = 2.f;           ///< m/s
    float laneFelt[3] = {1.f, 1.f, 1.f};  ///< felt share per vertical string (una corda: 0 = not struck)
    float laneLevel[3] = {0.f, 0.f, 0.f}; ///< height of each string under the hammer (m): strings never perfectly level
    float hKappa = 0.08f;           ///< share of the hammer force that excites the horizontal polarisation
    float moderator = 0.f;          ///< felt strip thickness 0..1
    float modRest = 0.f;            ///< dashpot of the strip resting on the strings (fraction of the string impedance)
    int delay = 0;                  ///< samples before the hammer reaches the string
    // nonlinear string
    float glide = 1.f;              ///< tension-modulation strength (1 = physical)
    float longRatio = 14.f;         ///< first longitudinal mode / f0
    float longLevel = 0.f;          ///< level of the longitudinal (phantom) components
    // dampers
    bool hasDamper = true;
    float damperTime = 0.03f;       ///< descent time of the felt (s)
    float damperT60 = 0.3f;         ///< T60 under the damper (s)
    // preparation
    int prep = -1;                  ///< -1 = none, else Prep (Mixed is resolved by the engine)
    float prepAmount = 0.5f, prepPos = 0.3f;
    uint32_t seed = 1u;
    // output
    float gain = 1.f;               ///< output calibration (linear)
    float zone[kZones] = {0.f, 1.f, 0.f, 0.f};  ///< soundboard input weights
    float thock = 0.f;              ///< direct radiation of the hammer impact (relative)
};

/// Where a voice adds its output (all buses: n samples).
struct VoiceBus {
    float* zone[kZones];  ///< bridge force into the soundboard zones
    float* thock;         ///< hammer impact (force derivative), radiated directly
};

class Voice {
public:
    /// Allocates the delay lines for notes down to minHz at sampleRate (not real-time).
    void allocate(float sampleRate, float minHz);
    void reset();

    /// Starts a note. keep = the same strings struck again while they ring (no redesign, no clearing).
    void start(const NoteSetup& s, bool keep);
    /// Damper target: 0 = lifted (key held or pedal down), 1 = resting on the strings. Ramped in render().
    void setDamper(float target) { damperTarget_ = target < 0.f ? 0.f : (target > 1.f ? 1.f : target); }
    /// Stolen voice: fade out over `seconds` then stop.
    void startFade(float seconds);
    /// Live controls (per block): loss multipliers (Sustain, Brightness).
    void setLive(float t60Mul, float hfMul);

    void render(int n, const VoiceBus& bus);

    bool active() const { return active_; }
    bool fading() const { return fading_; }
    float level() const { return level_; }
    float note() const { return noteNum_; }
    void setNote(float n) { noteNum_ = n; }
    bool hammerActive() const { return hamState_ != kHamIdle; }

    // ---- analysis (tests)
    float dispersionCoef() const { return apA_; }
    int dispersionStages() const { return stages_; }
    /// Predicted partial k frequency of lane 0 from the loop phase (Hz), and the design target.
    double partialModel(int k) const;
    double partialTarget(int k) const;
    float lastContactTime() const { return contactTime_; }  ///< s, duration of the last hammer contact
    float lastPeakForce() const { return peakForce_; }      ///< N, total
    int loopNut() const { return Ln_; }
    int loopBridge(int lane) const { return Lb_[lane]; }
    float bridgeCoupling() const { return cV_; }
    float damperState() const { return damper_; }
    float t60Multiplier() const { return t60Mul_; }
    /// Test hook: when set, the total hammer force (N) of every voice is written here, sample by sample from the
    /// start of the strike (up to debugForceLen samples).
    static float* debugForce;
    static int debugForceLen;

private:
    enum HamState { kHamIdle = 0, kHamWait, kHamContact, kHamFree };
    void design(const NoteSetup& s);
    void designLoss(float t60Mul, float hfMul);
    void clearLines();
    F4 junction(F4 w, int i);
    float prepJunction(F4& vPlus, F4& vMinus);  // returns nothing useful (scattering in place)

    float fs_ = 48000.f, T_ = 1.f / 48000.f;
    std::vector<float> ringB_, ringN_, ringMf_, ringMb_;
    uint32_t maskB_ = 0, maskN_ = 0, maskM_ = 0, t_ = 0;
    int usedB_ = 0, usedN_ = 0, usedM_ = 0;  // extent written since the last clear (samples)

    bool active_ = false, fading_ = false;
    float noteNum_ = -1.f;
    NoteSetup s_;

    // loop design
    int Ln_ = 2, Lm_ = 0, Lb_[4] = {2, 2, 2, 2};
    int stages_ = 0;
    float apA_ = 0.f;
    F4 apX_[kMaxStages], apY_[kMaxStages];
    F4 lossB0_, lossA1_, lossY_;
    F4 thC_, thX_, thY_, thBase_;  // Thiran coefficient, state, nominal fractional delay
    float fracD_[4] = {1.f, 1.f, 1.f, 1.f};
    float laneOn_[4] = {1.f, 1.f, 1.f, 1.f};
    F4 maskV_, maskH_;
    float cV_ = 0.f, cH_ = 0.f, cX_ = 0.f, lpK_ = 1.f, lpV_ = 0.f;
    float t60Mul_ = 1.f, hfMul_ = 1.f;
    double lossG_[4] = {}, lossA_[4] = {};

    // hammer
    HamState hamState_ = kHamIdle;
    int hamWait_ = 0, hamSamples_ = 0, contactStart_ = -1, contactEnd_ = -1;
    double yH_ = 0.0, vH_ = 0.0, Ftot_ = 0.0, FtotPrev_ = 0.0;
    double uPrev_[3] = {0.0, 0.0, 0.0};
    float contactTime_ = 0.f, peakForce_ = 0.f;
    float hamK_[3] = {0.f, 0.f, 0.f};
    F4 ys_;           // string displacement at the hammer (m)
    float ysPeak_ = 0.f;
    float ysLeak_ = 0.9999f;

    // damper
    float damperTarget_ = 0.f, damper_ = 0.f, damperRateDown_ = 0.f, damperRateUp_ = 0.f;
    float kdMax_ = 0.05f, dampLoopMin_ = 0.99f, hMax_ = 1.5e-3f;
    float modKd_ = 0.f;
    float dampMul_ = 1.f;

    // preparation
    int prep_ = -1;
    uint32_t prepLanes_ = 0;  // bit mask of the lanes under the object
    float prepM_ = 0.f, prepR_ = 0.f, prepK_ = 0.f;
    double vm_ = 0.0, xm_ = 0.0, xr_ = 0.0, vr_ = 0.0, Fr_ = 0.0, xp_ = 0.0, vp_ = 0.0, yj_ = 0.0, Fc_ = 0.0;
    float rattleM_ = 0.f, rattleGap_ = 0.f, rattleK_ = 0.f;

    // nonlinear string: glide and longitudinal modes
    float glideK_ = 0.f, waveMs_ = 0.f;
    Biquad longR1_, longR2_;
    OnePole longHp_;
    float longGain_ = 0.f;
    float hRad_ = 0.35f;
    int zA_ = 0;  // the two soundboard zones the voice feeds (triangular weights): zA_, zA_ + 1

    // output
    float gain_ = 1.f, gainTarget_ = 1.f, fade_ = 1.f, fadeStep_ = 0.f;
    float level_ = 0.f, levelAcc_ = 0.f, dcOut_ = 0.f, dcK_ = 0.001f;
    int quiet_ = 0, faint_ = 0;
    float prevF_ = 0.f;  // hammer force, for the thock (derivative)
    Rng rng_;
};

}  // namespace piano
}  // namespace pnb
