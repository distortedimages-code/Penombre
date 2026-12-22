// Penombre — "Lames" (Mallets): one sounding object (or two, blended) in modal form, struck or plucked through a nonlinear contact.
//
// Modes (structure of arrays, groups of 8 for the vectoriser). Each mode i obeys
//     M_i (q_i'' + 2 sigma_i q_i' + omega_i^2 q_i) = phi_i F          (F: contact force at the excitation point)
// stepped with the exact (impulse-invariant) two-step recursion written as the centred scheme
//     q^{n+1} = 2 r cos(w k) q^n - r^2 q^{n-1} + b_i F^n,   r = e^{-sigma k},  b_i = k^2 phi_i (1 + r^2) / (2 M_i)
// in the well-conditioned form  p^{n+1} = r^2 p^n + A q^n + b F,  q^{n+1} = q^n + p^{n+1}  (p = q^n - q^{n-1},
// A = -(1-r)^2 - 4 r sin^2(w k / 2)): the frequency is exact in single precision even for low notes at 192 kHz.
//
// Contact (striker / plucker / stop), after Ducceschi, Bilbao, Willemsen & Serafin, "Linearly-implicit schemes for
// collisions in musical acoustics based on energy quadratisation", JASA 149 (2021):
//     F = d/d(eta) V(eta) + R(eta) eta',   V = K [eta]_+^(p+1) / (p+1)   (power law: Hertz p = 3/2, felt 2.5 .. 3.5),
//     R = lambda K [eta]_+^p                                          (Hunt & Crossley 1975 hysteresis)
//     eta = y - u: compression (y: striker, u = sum phi_i q_i: object at the contact point)
// With psi = sqrt(2 V) and g = dpsi/deta taken at eta^n, the half-step update
//     psi^{n+1/2} = psi^{n-1/2} + g/2 (eta^{n+1} - eta^{n-1}),   F = g (psi^{n+1/2} + psi^{n-1/2}) / 2 + R (eta^{n+1} - eta^{n-1}) / 2k
// is LINEAR in the unknown force: F = (g psi + Z (eta_free - eta^{n-1})) / (1 + Z A), Z = g^2/4 + R/2k >= 0,
// A = k^2 / m_striker + sum b_i phi_i > 0. No iteration, and the discrete energy
//     H = sum_i modal energy + m (y^{n+1} - y^n)^2 / 2k^2 + (psi^{n+1/2})^2 / 2
// can only decrease through the contact (dH = -R (delta eta)^2 / 4k^2 - mode losses <= 0); psi is clipped at 0 and
// dropped when the striker leaves (never adds energy). Pluckers move with a prescribed speed (finger, pin) and slip off
// once the tine at the contact has been deflected by `lift` (the contact stiffness then vanishes over `slip` seconds);
// the slow lifting itself (tens of ms, inaudible) is replaced by the static deflection it leaves, so a pluck sounds
// at the note-on time. A stop (the music-box damper wire) is a fixed one-sided contact.
// Dampers, hands and mutes are linear dashpots at a point, applied as the extra modal damping
// R phi_d,i^2 / 2 M_i they bring (first-order: no mode mixing).
// Air resonators (tubes, boxes) under the object are driven by its volume velocity and radiate; the energy they take is
// an extra damping of the modes they resonate with (one-way coupling). Rotating discs in the tubes (vibraphone motor)
// narrow the tube's mouth: the coupling (drive and radiation through the same opening, by reciprocity), the load on
// the bar and the tube's tuning (added end correction) follow the opening, interpolated over the block.
#pragma once

#include "LamesModels.h"

namespace pnb {
namespace lames {

constexpr int kMaxVoiceModes = 128;
constexpr int kLanes = 8;
constexpr int kMaxBlock = 64;   // samples per render call (the engine splits longer blocks)
constexpr int kMaxTubes = 4;

struct ContactDesign {
    int kind = kStrike;
    float mass = 0.01f, K = 1e8f, p = 1.5f, lambda = 0.1f;
    float v = 1.f;         // striking speed / plucker speed (m/s)
    float lift = 0.f;      // pluckers: release deflection (m)
    float slip = 1e-4f;    // pluckers: slip time (s)
    float noise = 0.f, noiseHz = 3000.f;
};

/// Per-block outputs of a voice, accumulated by the engine.
struct VoiceBus {
    float* L;
    float* R;
    float* force;   // support force sent to the body (N)
    float* vol;     // volume velocity sent to the cavity (m^3/s)
};

class LamesVoice {
public:
    void prepare(float fs);
    void reset();

    // ---- design (note-on, re-strike, blend). Layers start on a group boundary; `weight` is the blend weight.
    /// keepState: modes of the same object keep their motion (re-strike of a ringing bar).
    void beginDesign();
    /// gain: output calibration; drive: the part of it that is a level trim across the range, also applied to the
    /// force and volume velocity sent to the shared body / cavity (so that a note's whole sound scales with it);
    /// beatHz > 0: a twin object detuned by the beat (paired gamelan keys, double comb teeth), struck with the same
    /// force; damperR: damper / hand resistance (N s/m) at full damping; tube: 0 none, 1 closed tube, 2 box, tuned to
    /// the fundamental.
    /// tubeLoad: radiation load of the air column on the fundamental, as a fraction of its own decay rate (0: 0.4 / s);
    /// tubeRatio: tuning of the tube relative to the fundamental (the maker's / temperature's error, 1 = exact).
    void addLayer(const ModalSet& s, float weight, float gain, float drive, float beatHz, float damperR, int tube, float tubeQ,
                  float tubeGain, float tubeLoad = 0.f, float tubeRatio = 1.f);
    void endDesign(bool keepState);
    /// Live settings: losses (Résonance / Amorti aigu), stereo width (the modes' two virtual microphones and the spread of
    /// the keys across the instrument).
    void setLosses(float decay, float hfDamp);
    void setStereo(float width);
    void setTubeLevel(float level, float tune);
    /// Rotating discs in the tubes: opening 0..1 at the start and at the end of the next block (1 = open, as without a
    /// motor), and the detuning they cause (semitones, <= 0).
    void setDisc(float open0, float open1, float detuneSemis);
    /// Stereo offset of this note (organic layer), -1..1 scale.
    void setPanOffset(float p) { if (p != panOff_) { panOff_ = p; stereoDirty_ = true; } }
    bool hasTubes() const { return nTube_ > 0; }
    void setDamping(float amount, float timeConstant);   // damper / hand: 0 .. 1 (x damperR), smoothed
    void setBend(float semitones);
    /// Output level of the contact noise per newton of contact force.
    void setNoiseScale(float s) { noiseScale_ = s; }
    /// Seed of this note's own noise (contact noise): a new one per note, a fixed one at Life 0 (identical notes).
    void setNoiseSeed(uint32_t s) { rng_.seed(s); }

    // ---- excitation
    /// delay: samples to wait (the player's micro-timing); the object keeps ringing meanwhile.
    void strike(const ContactDesign& c, float velocity, int delay = 0);
    /// Music-box damper: a stop against the ringing tine for `seconds`, then `next` plucks.
    void damperThenPluck(const ContactDesign& stop, const ContactDesign& next, float velocity, float seconds, int delay = 0);
    bool contactActive() const { return c_.active || pendingPluck_ || waitN_ > 0; }

    // ---- rendering: adds n (<= kMaxBlock) samples into the bus (the voice draws its noise from its own generator)
    void render(int n, const VoiceBus& bus);

    // ---- state
    bool active() const { return active_; }
    void setActive(bool a) { active_ = a; }
    float level() const { return level_; }
    double energy() const;  // discrete modal energy (J): sum M_i/2 ((p/k)^2 + w~^2 q^n q^{n-1})
    bool finite() const;
    int numModes() const { return n_; }
    float modeFrequency(int i) const { return w_[i] / kTwoPi; }
    float modeDecay(int i) const;
    // contact measurements (tests)
    float lastContactTime() const { return cTime_; }
    float lastPeakForce() const { return cPeak_; }
    int contactCount() const { return cCount_; }
    float strikerEnergyIn() const { return eIn_; }
    float contactEnergyBalance() const { return eBal_; }   // energy created by the contact solve (should be <= 0)

    // fade-out (stolen voice)
    void startFade(float seconds);
    bool fading() const { return fading_; }

private:
    void computeCoefs(int from, int to);
    void refreshTubeLoad();
    void startStrike(const ContactDesign& c, float velocity);
    void renderContact(int from, int n, float* lanes, Rng& rng, int& done);
    template <bool kB, bool kV>
    void renderFree(int from, int n, float* lanes);
    void contactStep(float un, float uf, float& F);

    float fs_ = 48000.f, k_ = 1.f / 48000.f;
    int n_ = 0, np_ = 0;
    int layerStart_[2] = {0, 0}, layerEnd_[2] = {0, 0}, layers_ = 0;
    // state
    alignas(32) float q_[kMaxVoiceModes] = {};
    alignas(32) float p_[kMaxVoiceModes] = {};
    alignas(32) float a2_[kMaxVoiceModes] = {};
    alignas(32) float A_[kMaxVoiceModes] = {};
    alignas(32) float b_[kMaxVoiceModes] = {};     // drive per unit contact force
    alignas(32) float obs_[kMaxVoiceModes] = {};   // contribution to the contact displacement
    alignas(32) float cL_[kMaxVoiceModes] = {};
    alignas(32) float cR_[kMaxVoiceModes] = {};
    alignas(32) float cB_[kMaxVoiceModes] = {};
    alignas(32) float cV_[kMaxVoiceModes] = {};
    alignas(32) float pf_[kMaxVoiceModes] = {};    // scratch: free prediction
    // design data
    float w_[kMaxVoiceModes] = {}, w0_[kMaxVoiceModes] = {};   // rad/s (with bend), without bend
    float sSup_[kMaxVoiceModes] = {}, sEta_[kMaxVoiceModes] = {}, sHf_[kMaxVoiceModes] = {}, sExtra_[kMaxVoiceModes] = {};
    float sD_[kMaxVoiceModes] = {};      // damper decay at full damping
    // (sExtra_: the air column's load at tube level 1 with the discs open, 1/s)
    float mass_[kMaxVoiceModes] = {}, phi_[kMaxVoiceModes] = {}, rad_[kMaxVoiceModes] = {}, side_[kMaxVoiceModes] = {};
    float bodyW_[kMaxVoiceModes] = {}, volW_[kMaxVoiceModes] = {};
    bool driven_[kMaxVoiceModes] = {};   // twin modes: driven by the force, not observed
    float sig_[kMaxVoiceModes] = {};     // current total decay rate
    float Y_ = 0.f;                      // contact admittance sum b_i obs_i
    // nonlinear (quadratic) coupling pairs, one per layer
    int nlLo_[2] = {-1, -1}, nlHi_[2] = {-1, -1};
    float nlAlpha_[2] = {0.f, 0.f}, nlBL_[2] = {0.f, 0.f}, nlBH_[2] = {0.f, 0.f};
    int prevN_ = 0, prevTubes_ = 0;
    float noiseScale_ = 0.f;
    bool useB_ = false, useV_ = false;
    // settings
    float decay_ = 0.5f, hfDamp_ = 0.5f, width_ = 0.6f, bend_ = 1.f;
    float layerPan_[2] = {0.f, 0.f};  // position of the key across the instrument (-1..1), per layer
    bool stereoDirty_ = true;
    float damp_ = 0.f, dampTarget_ = 0.f, dampApplied_ = -1.f, dampCoef_ = 1.f;
    float tubeLevel_ = 1.f, tubeTune_ = 0.f, panOff_ = 0.f;
    float disc0_ = 1.f, disc1_ = 1.f, discApplied_ = 1.f, discDetune_ = 0.f;
    // per-voice air resonators (tubes / boxes)
    int nTube_ = 0;
    float tubeF0_[kMaxTubes] = {}, tubeQ_[kMaxTubes] = {}, tubeG_[kMaxTubes] = {};
    float tq_[kMaxTubes] = {}, tp_[kMaxTubes] = {}, ta2_[kMaxTubes] = {}, tA_[kMaxTubes] = {}, tb_[kMaxTubes] = {};
    float tubeAppliedTune_ = -99.f;

    // contact
    struct Contact {
        bool active = false;
        int kind = kStrike;
        float m = 0.01f, K = 0.f, K0 = 0.f, p = 1.5f, lam = 0.f;
        float y0 = 0.f, y1 = 0.f, v = 0.f;
        float psi = 0.f, etaPrev = 0.f, lift = 0.f, relLen = 1.f, relPos = 0.f;
        bool releasing = false, separated = false;
        int sepCount = 0, count = 0, maxCount = 0;
        float noise = 0.f, nLp = 0.f, nA = 0.f;
    } c_;
    bool pendingPluck_ = false;
    ContactDesign pend_;
    float pendVel_ = 0.f;
    // a strike waiting for the player's micro-delay
    int waitN_ = 0, waitKind_ = 0;  // 1 strike, 2 damper then pluck
    ContactDesign waitC_, waitNext_;
    float waitVel_ = 0.f, waitSecs_ = 0.f;
    float cTime_ = 0.f, cPeak_ = 0.f, eIn_ = 0.f, eBal_ = 0.f;
    int cCount_ = 0;

    Rng rng_{0x2545F491u};
    bool active_ = false, fading_ = false;
    float fadeGain_ = 1.f, fadeStep_ = 0.f;
    float level_ = 0.f, peakLevel_ = 0.f;
    alignas(32) float lanes_[4 * kMaxBlock * kLanes];
};

}  // namespace lames
}  // namespace pnb
