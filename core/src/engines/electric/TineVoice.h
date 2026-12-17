// Penombre — "Electric": one struck tine (or reed) of an electric piano, read by its pickup.
//
// The vibrating part is a set of modes (structure of arrays). Each mode i obeys
//     M_i (q_i'' + 2 sigma_i q_i' + omega_i^2 q_i) = phi_i F
// stepped with the exact two-step recursion in the well-conditioned form of Lames (lames/LamesVoice.h):
//     p^{n+1} = r^2 p^n + A q^n + b F,   q^{n+1} = q^n + p^{n+1},   A = -(1-r)^2 - 4 r sin^2(omega k / 2)
// q is the displacement of the mode at the free end of the tine / reed (shapes normalised there, metres).
//
// Tine piano (after Shear 2011, Gabrielli et al. JASA 2020, Pfeifle & Bader 2017, Falaize & Helie JSV 2016):
//  * the tine's first mode is welded to a tuned tone bar: two coupled oscillators. Their normal modes are written
//    directly: A (the tine's, at the pitch) and B (the bar's, a few tenths of a percent away), the tine taking part
//    in B with sin(theta): a slow beat and the long, singing sustain; the damper only touches the tine;
//  * the tine's higher cantilever modes (1 : ~7.5 : ~20 : ~40 with the tuning spring, ElectricTables.h) and one
//    overtone of the tone bar: the "bell" of the attack, gone in a few hundred milliseconds;
//  * a second polarisation (the tine also swings sideways a little: the hammer never strikes perfectly square);
//  * the hammer: a mass with a neoprene (tine) or felt (reed) tip, power-law contact with Hunt-Crossley losses,
//    solved with the linearly implicit energy-quadratised scheme of Ducceschi, Bilbao, Willemsen & Serafin
//    (JASA 149, 2021): contact time and brightness follow the velocity as on the real action;
//  * the electromagnetic pickup: the tine's tip moves in front of the pole piece of a magnet; the flux through the
//    coil depends on the tip's distance rho to the pole axis as Phi = 1 / (1 + rho^2 / d^2)^2 (pole tip as a magnetic
//    charge, induced field ~ 1 / r^2, flux perturbation ~ B^2); the voltage is dPhi/dt. Voicing = the pole's offset
//    from the tine's rest line (centred: octave-rich, offset: fundamental), distance d = bark.
// Reed piano (after Pfeifle, DAFx 2017; Pfeifle & Muenster 2017):
//  * flat reed with a solder blob at the tip (cantilever modes of ElectricTables.h) and its first torsional mode;
//  * electrostatic pickup: the reed swings through a slot of a charged plate; the capacitance is a smoothed
//    plateau of the overlap C(x) = (tanh((x - x0 + h)/s) - tanh((x - x0 - h)/s)) / 2 and the signal is V dC/dt:
//    a sweet fundamental when the reed stays on the slope, the bite (odd and even harmonics) when it crosses the
//    plateau's edges.
#pragma once

#include <cstdint>

#include "../../dsp/Dsp.h"

namespace pnb {
namespace electric {

constexpr int kTMax = 8;        // modes per voice
constexpr int kTBlock = 64;     // samples per render call (the engine splits longer blocks)

enum PickupKind { kMagnetic = 0, kElectrostatic };

/// Everything a strike needs (built by the engine at note-on from the tables, the parameters and the variation).
struct TineSetup {
    int n = 0;
    float f[kTMax];        // Hz
    float sigma[kTMax];    // 1/s (free decay)
    float mass[kTMax];     // kg (modal mass, shape normalised at the tip)
    float phiS[kTMax];     // shape at the strike point (vertical contact)
    float side[kTMax];     // drive by the sideways component of the blow (second polarisation / torsion)
    float cx[kTMax];       // contribution to the tip displacement across the pole (pickup x)
    float cy[kTMax];       // contribution to the sideways tip displacement (pickup y)
    float tine[kTMax];     // share of the mode's motion carried by the tine (the damper's reach)
    // hammer
    float hMass = 0.01f, K = 1e9f, p = 2.5f, lambda = 0.3f, speed = 1.f;
    int delay = 0;         // samples before the hammer reaches the tine
    // pickup (lengths in metres)
    int pickup = kMagnetic;
    float d = 2e-3f;       // magnetic: effective distance; electrostatic: plateau half-width
    float x0 = 1e-3f;      // offset of the pickup from the tip's rest position
    float soft = 0.5e-3f;  // electrostatic: edge softness
    float gain = 1.f;      // output gain (volts -> output)
    float pan = 0.f;
    // mechanics
    float thump = 0.f;     // key / hammer thump level
    uint32_t seed = 1u;
};

class TineVoice {
public:
    void prepare(float fs);
    void reset();

    /// New strike. keepMotion: the same tine still ringing (re-strike): its modes keep their motion.
    void strike(const TineSetup& s, bool keepMotion);
    /// Damper on (key released) or off. sigmaD: decay rate it adds to the tine's own motion (1/s); ramped.
    void setDamper(bool on, float sigmaD);
    /// Live changes: decay scale of every mode (1 = as designed), pitch bend (ratio), pickup geometry (ramped).
    void setLive(float decayScale, float bendRatio);
    void setPickup(float d, float x0, float soft);
    /// Adds n (<= kTBlock) samples. Output before the coil / amplifier (volts, scaled by setup.gain).
    void render(int n, float* L, float* R);

    bool active() const { return active_; }
    float note() const { return note_; }
    void setNote(float n) { note_ = n; }
    float level() const { return level_; }
    bool finite() const;
    void startFade(float seconds);
    bool fading() const { return fading_; }
    void kill() { active_ = false; fading_ = false; }

    // analysis (tests)
    float contactTime() const { return cTime_; }
    float peakForce() const { return cPeak_; }
    float tipAmplitude() const { return tipPeak_; }
    int numModes() const { return n_; }
    float modeFreq(int i) const { return w_[i] / kTwoPi; }

private:
    void coefs();
    void contactSample(float& xTip, float& yTip);

    float fs_ = 96000.f, k_ = 1.f / 96000.f;
    int n_ = 0;
    // mode state & coefficients
    float q_[kTMax] = {}, p_[kTMax] = {}, a2_[kTMax] = {}, A_[kTMax] = {}, b_[kTMax] = {}, bs_[kTMax] = {};
    float w0_[kTMax] = {}, w_[kTMax] = {}, sig0_[kTMax] = {}, mass_[kTMax] = {}, phiS_[kTMax] = {}, side_[kTMax] = {};
    float cx_[kTMax] = {}, cy_[kTMax] = {}, tine_[kTMax] = {};
    float decayScale_ = 1.f, bend_ = 1.f, damp_ = 0.f, dampTarget_ = 0.f, dampApplied_ = -1.f;
    float decayApplied_ = -1.f, bendApplied_ = -1.f;
    // hammer
    bool contact_ = false, arrived_ = false;
    int wait_ = 0, cCount_ = 0, sepCount_ = 0;
    float hm_ = 0.01f, K_ = 1e9f, pw_ = 2.5f, lam_ = 0.3f, sideAmt_ = 0.f;
    float y0_ = 0.f, y1_ = 0.f, psi_ = 0.f, etaPrev_ = 0.f, Ac_ = 0.f, startSpeed_ = 0.f;
    float cTime_ = 0.f, cPeak_ = 0.f, tipPeak_ = 0.f;
    // pickup
    int pickup_ = kMagnetic;
    float gain_ = 1.f, gL_ = 0.7f, gR_ = 0.7f;
    float invD_ = 500.f, x0_ = 0.f, soft_ = 1.f, h_ = 0.f;   // ramped per block
    float tInvD_ = 500.f, tX0_ = 0.f, tInvSoft_ = 1.f, tH_ = 0.f;
    float invSoft_ = 1.f;
    float phiPrev_ = 0.f;
    bool primed_ = false;
    // thump (mechanical noise of the key and hammer reaching the tine)
    float thumpAmp_ = 0.f, thumpEnv_ = 0.f, thumpDec_ = 0.f, thLp_ = 0.f, thA_ = 0.f;
    Rng rng_{1u};   // this note's own noise (seeded by the note's variation)
    // state
    bool active_ = false, fading_ = false;
    float fadeGain_ = 1.f, fadeStep_ = 0.f;
    float note_ = -1.f, level_ = 0.f, levelDec_ = 0.999f, silentFor_ = 0.f;
};

}  // namespace electric
}  // namespace pnb
