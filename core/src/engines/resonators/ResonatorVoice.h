// Penombre — "Resonators": one sounding object in modal form (docs/resonators/README.md).
//
// Modes (structure of arrays, groups of 8 for the vectoriser). Each mode i obeys
//     M_i (q_i'' + 2 sigma_i q_i' + omega_i^2 q_i) = phiS_i F_strike + phiT_i F_rub - phiR_i F_normal - dV/dq_i
// stepped with the exact two-step recursion in its well-conditioned form (as in lames/ and electric/):
//     p^{n+1} = r^2 p^n + A q^n + b f,   q^{n+1} = q^n + p^{n+1},   A = -(1-r)^2 - 4 r sin^2(w k / 2),
//     b = k^2 (1 + r^2) / (2 M_i),  r = exp(-sigma k)
// so the frequency of every mode is exact (fractional notes, any sample rate). The output is the radiated pressure,
// taken as sum_i o_i p_i (modal velocity times a radiation x microphone weight per mode and per channel): no DC.
//
// Excitations (all can act together, each one only while it is active; otherwise the bank runs its cheap free loop):
//  * Strike: a mallet / clapper / hand of mass m reaches the surface at speed v. Power-law contact with Hunt-Crossley
//    losses, F = K eta^p + lambda K eta^p eta', solved with the linearly implicit energy-quadratised scheme of
//    Ducceschi, Bilbao, Willemsen & Serafin (JASA 149, 2021). Contact time and brightness follow the speed (Hertz).
//    A rough contact (felt fibres, skin) modulates the force by a little band-limited noise.
//  * Rub: a stick (singing bowl), a wet finger (glass harmonica), a rosined bow or a rubber ball pressed with a normal
//    force and moved at a speed along the surface. Friction law mu(u) = mu_d + (mu_s - mu_d) v0 / (v0 + |u|) solved in
//    closed form with stick / slip hysteresis (the solver of strings/Waveguide.cpp), the stick's own compliance in
//    series (leather, finger pulp, bow hair), rubbing grain. On rings (bowl, glass) the contact turns around the rim:
//    the shapes it sees are those of each doublet component at the current angle (the vibration pattern follows the
//    stick: the "singing" and its rotating beat, Inacio, Henrique & Antunes 2006). The radial contact is a spring
//    pressed against the rim: when the rim swings further than the stick's compression, contact is lost and the
//    stick chatters.
//  * Nonlinear plate (gongs, tam-tam, plates): a quartic potential with the structure of the von Karman coupling in
//    modal form (Ducceschi & Touze 2015), V = 1/2 sum_s psi_s^2, psi_s = c (u_s . q)^2 / h^2, with S low-rank
//    "stress" directions u_s. Same energy-quadratised scheme: one S x S linear solve per sample, unconditionally
//    stable; energy flows between modes when the plate is struck hard (the delayed bloom of the tam-tam).
//  * Amplitude-dependent pitch (tuned gongs, Fletcher 1985): the frequencies of the main modes move with their own
//    energy (rising or falling glide), recomputed every 16 samples.
//  * Statistical high band: the modes above the bank (thousands on a tam-tam, a drum head) are rendered as a few
//    bands of noise whose energies follow a statistical-energy balance: the contact puts energy in at the strike,
//    the nonlinear cascade carries energy up band by band, each band loses it with its own decay time.
#pragma once

#include <cstdint>

#include "../../dsp/Dsp.h"

namespace pnb {
namespace resonators {

constexpr int kMaxModes = 96;
constexpr int kLanes = 8;
constexpr int kMaxStress = 4;
constexpr int kMaxBands = 6;
constexpr int kVBlock = 64;    // samples per render call (the engine splits longer blocks)

enum RubKind { kRubNone = 0, kRubRim, kRubSpin, kRubFixed };

/// Everything a note needs, built by the design (ResonatorModels.cpp) at note-on.
struct VoiceSetup {
    int n = 0;                               // modes
    float f[kMaxModes];                      // Hz
    float t60[kMaxModes];                    // s (free decay)
    float mass[kMaxModes];                   // kg (modal mass, shape normalised to its maximum)
    float phiS[kMaxModes];                   // shape at the strike point
    float oL[kMaxModes], oR[kMaxModes];      // radiation x microphone weights (rubbing on a spinning glass: see rad)
    float rad[kMaxModes];                    // radiation weight alone (spinning glass: microphones turn)
    int order[kMaxModes];                    // angular order m (rings: 0 = axisymmetric)
    float axis[kMaxModes];                   // angle of the component's antinode (rad)
    float rubPhi[kMaxModes];                 // fixed rub contact: shape at the contact point
    float glideW[kMaxModes];                 // share of the amplitude pitch glide (0 = none)
    float dampW[kMaxModes];                  // reach of a hand / damper on this mode (0..1)
    // nonlinear plate
    int nStress = 0;
    float u[kMaxStress][kMaxModes];          // stress directions (dimensionless)
    float nlC = 0.f;                         // sqrt(J): psi = nlC (u.q / h)^2
    float thick = 1e-3f;                     // h (m)
    // strike
    bool strike = true;
    float hMass = 0.05f, K = 1e8f, p = 2.f, lambda = 0.3f, speed = 1.f, roughness = 0.f;
    int delay = 0;                           // samples before the beater arrives
    // rub
    int rubKind = kRubNone;
    float radius = 0.1f;                     // rim radius (m)
    float rubSpeed = 0.3f, rubForce = 2.f;   // m/s, N (targets)
    float muS = 0.45f, muD = 0.25f, v0 = 0.06f;
    float serialK = 0.f, serialR = 1.f;      // series compliance of the stick / finger / hair (N/m, N s/m)
    float chatterK = 0.f;                    // radial contact stiffness (0: no chatter)
    float grain = 0.f;                       // relative friction noise
    float rubAttack = 0.3f;                  // s: time for the hand to come up to speed
    float rubDelay = 0.f;                    // s: strike + rub: the rub starts after the strike
    float rubAngle = 0.f;                    // starting angle of the contact (rad)
    float micL = 0.f, micR = 1.f;            // spinning glass: microphones' aim (rad) and per-mode phase spread (rad)
    float spin = 0.f;                        // rad/s: rotation of the object under a fixed contact (glass)
    // glide
    float glideSemis = 0.f;                  // semitones at the reference energy (negative: flat when loud)
    float glideERef = 1.f;                   // J
    // statistical high band
    int nBands = 0;
    float bandF[kMaxBands], bandQ[kMaxBands], bandT60[kMaxBands], bandE0[kMaxBands], bandGain[kMaxBands];
    float bandFeed = 0.f;                    // nonlinear cascade rate (1/s at full activity)
    // output
    float gain = 1.f;
    uint32_t seed = 1u;       // this note's own noise
    uint32_t seedKey = 1u;    // the key's fixed noise (same every time the key is played)
    float fresh = 0.f;        // how much of the contact noise is this note's own (Life: 0 = the key's, 1 = new)
};

class ResonatorVoice {
public:
    void prepare(float fs);
    void reset();

    /// New note. keepMotion: the same object, still ringing, is struck / rubbed again: its modes keep their motion.
    void start(const VoiceSetup& s, bool keepMotion);
    /// Rubbing by the note (or the hand on the pad): on / off, targets (m/s, N). Off lifts the stick (smoothly).
    void setRub(bool on, float speed, float force);
    bool rubbing() const { return rubOn_ || rubF_ > 1e-4f; }
    /// Damper / hand on the object: extra decay rate at full reach (1/s), smoothed over `time` seconds.
    void setDamper(float sigma, float time);
    /// Live: decay scale (1 = as designed), frequency multiplier (bend, membrane tension).
    void setLive(float decayScale, float freqMul);
    /// Adds n (<= kVBlock) samples.
    void render(int n, float* L, float* R);

    bool active() const { return active_; }
    float note() const { return note_; }
    void setNote(float n) { note_ = n; }
    float level() const { return level_; }
    void startFade(float seconds);
    bool fading() const { return fading_; }
    void kill() { active_ = false; fading_ = false; }
    bool finite() const;

    // ---- analysis (tests)
    float contactTime() const { return cTime_; }
    float peakForce() const { return cPeak_; }
    int numModes() const { return n_; }
    float modeFreq(int i) const { return w_[i] / kTwoPi; }
    float modeT60(int i) const { return sig0_[i] > 0.f ? 6.9078f / sig0_[i] : 0.f; }
    float modeEnergy(int i) const;
    float totalEnergy() const;
    float nlEnergy() const;
    float bandEnergy(int b) const { return b < nBands_ ? bandE_[b] : 0.f; }
    float rubPower() const { return rubPow_; }
    int chatterCount() const { return chatter_; }
    float glideShift() const { return glideNow_; }

private:
    void coefs(bool all);
    void rubGeometry(float theta);
    void micGeometry(float rot);
    void renderFree(int n, float* L, float* R);
    void renderForced(int n, float* L, float* R);
    template <int S>
    void forced(int n, float* L, float* R);
    float strikeForce(const float* pf);
    float rubForce(const float* pf, float& fn);
    void bands(int n, float* L, float* R);
    void glide();

    float fs_ = 48000.f, k_ = 1.f / 48000.f;
    int n_ = 0, nPad_ = 0;
    // modal state & coefficients (padded with zero modes)
    alignas(32) float q_[kMaxModes] = {};
    alignas(32) float p_[kMaxModes] = {};
    alignas(32) float a2_[kMaxModes] = {};
    alignas(32) float A_[kMaxModes] = {};
    alignas(32) float b_[kMaxModes] = {};
    alignas(32) float bS_[kMaxModes] = {};
    alignas(32) float phiS_[kMaxModes] = {};
    alignas(32) float oL_[kMaxModes] = {};
    alignas(32) float oR_[kMaxModes] = {};
    alignas(32) float pc_[kMaxModes] = {};   // rub contact, tangential shape
    alignas(32) float pr_[kMaxModes] = {};   // rub contact, radial shape
    alignas(32) float bc_[kMaxModes] = {};   // b * pc
    alignas(32) float br_[kMaxModes] = {};   // b * pr
    alignas(32) float pf_[kMaxModes] = {};   // scratch: predicted step
    alignas(32) float u_[kMaxStress][kMaxModes] = {};
    alignas(32) float bu_[kMaxStress][kMaxModes] = {};
    float w0_[kMaxModes] = {}, w_[kMaxModes] = {}, sig0_[kMaxModes] = {}, mass_[kMaxModes] = {};
    float rad_[kMaxModes] = {}, axis_[kMaxModes] = {}, rubPhi_[kMaxModes] = {}, glideW_[kMaxModes] = {}, dampW_[kMaxModes] = {};
    float axC_[kMaxModes] = {}, axS_[kMaxModes] = {};
    int order_[kMaxModes] = {};
    float decayScale_ = 1.f, freqMul_ = 1.f, damp_ = 0.f, dampTarget_ = 0.f, dampRate_ = 0.f;
    float decayApplied_ = -1.f, freqApplied_ = -1.f, dampApplied_ = -1.f, glideApplied_ = 0.f;
    bool glideOn_ = false;
    float glideSemis_ = 0.f, glideInvE_ = 0.f, glideNow_ = 0.f;
    int glideCount_ = 0;
    // strike
    bool contact_ = false, arrived_ = false;
    int wait_ = 0, cCount_ = 0, sepCount_ = 0;
    float hm_ = 0.05f, K_ = 1e8f, pw_ = 2.f, lam_ = 0.3f, rough_ = 0.f, vStrike_ = 1.f;
    float y0_ = 0.f, y1_ = 0.f, psiC_ = 0.f, etaPrev_ = 0.f, Ac_ = 0.f;
    float cTime_ = 0.f, cPeak_ = 0.f, roughLp_ = 0.f;
    // rub
    int rubKind_ = kRubNone;
    bool rubOn_ = false, stuck_ = false;
    float rubV_ = 0.f, rubF_ = 0.f, rubVT_ = 0.f, rubFT_ = 0.f, rubAtt_ = 0.3f, rubDelay_ = 0.f;
    float radius_ = 0.1f, theta_ = 0.f, rot_ = 0.f, spin_ = 0.f, micL_ = -0.8f, micR_ = 0.8f;
    float muS_ = 0.45f, muD_ = 0.25f, v0_ = 0.06f, sK_ = 0.f, sR_ = 1.f, chK_ = 0.f, grain_ = 0.f;
    float hy_ = 0.f, grainLp_ = 0.f, Yc_ = 0.f, rubPow_ = 0.f;
    int geoCount_ = 0, chatter_ = 0;
    bool inContactR_ = true;
    // nonlinear
    int nS_ = 0;
    float nlC_ = 0.f, invH2_ = 1.f;
    float psi_[kMaxStress] = {};
    float U_[kMaxStress][kMaxStress] = {};
    float uBS_[kMaxStress] = {}, uBC_[kMaxStress] = {}, uBR_[kMaxStress] = {};   // u . (b phi) for the contact forces
    bool nlOn_ = false;
    float nlPeak_ = 0.f;
    // statistical bands
    int nBands_ = 0;
    float bandE_[kMaxBands] = {}, bandT60_[kMaxBands] = {}, bandGain_[kMaxBands] = {}, bandAmp_[kMaxBands] = {};
    float bandFeed_ = 0.f;
    // the band filters (TPT state-variable bandpasses), interleaved left / right: filter 2b + channel
    alignas(16) float bIc1_[2 * kMaxBands + 4] = {}, bIc2_[2 * kMaxBands + 4] = {}, bA1_[2 * kMaxBands + 4] = {},
        bA2_[2 * kMaxBands + 4] = {}, bA3_[2 * kMaxBands + 4] = {}, bK_[2 * kMaxBands + 4] = {}, bAmp_[2 * kMaxBands + 4] = {};
    alignas(16) uint32_t bRng_[2 * kMaxBands + 4] = {};
    float pendingE_[kMaxBands] = {};
    // output / state
    Rng rng_{1u}, rngKey_{1u};
    float freshA_ = 0.f, freshB_ = 1.f;   // contact noise = A x this note's + B x the key's
    float gain_ = 1.f;
    bool active_ = false, fading_ = false;
    float fadeGain_ = 1.f, fadeStep_ = 0.f;
    float note_ = -1.f, level_ = 0.f, levelDec_ = 0.999f, silentFor_ = 0.f;
    float energyRef_ = 1e-9f;
};

}  // namespace resonators
}  // namespace pnb
