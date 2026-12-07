// Penombre — "Friction" engine core: a stiff string in modal form with closed-form, energy-stable contacts.
//
// Modal state (structure of arrays):
//   transverse partials  q_n, n = 1..N:  w_n = 2 pi f0 n sqrt(1 + B n^2),
//       sigma_n = (sigma0 + sigma1 w_n^2 + eta w_n / 2)(1 + jitter_n), shape sin(n pi x / L), modal mass M/2,
//       M = Z0 / (2 f0)   (Z0 = sqrt(T rho A))
//   torsional modes (optional): frequencies m kt f0, constant Q, mass M / (rho kt) (contact impedance Z0 / rho);
//       the bow grips the surface, so they share the bow contacts but not the bridge force
//   body modes (optional, two-way bridge coupling): a few low modes of the instrument body (A0, CBR, B1-, B1+,
//       bridge hill) with their modal masses at the bridge
//   hammer (optional, strike exciter): a free mass (no stiffness, no loss) striking the string
//
// Contacts (all rank-1 couplings over that state, solved together every sample):
//   * up to 5 BOW POINTS across the hair ribbon (each with its own friction state: differential slipping), each in
//     series with the bow-hair compliance (massless spring K_h + damper R_h between the contact and the bow stick)
//   * an optional FINGER: spring-damper (K_f, R_f) to the fingerboard at x_f (light touch = harmonics)
//   * an optional BRIDGE: spring (K_c, R_c) between the string near the bridge (x_c) and the body's bridge point
//   * an optional HAMMER: power-law contact V(eta) = K eta^(p+1) / (p+1) (eta: compression) with Hunt-Crossley
//     damping, made linear in the contact velocity by energy quadratisation: psi = sqrt(2 V), stepped as
//     psi^{n+1} = psi^{n-1} + g (eta^{n+1} - eta^{n-1}),  g = dpsi/deta at eta^n,  force = -g (psi^{n+1} + psi^{n-1}) / 2
//     i.e. Z = k g^2 (+ the damping) >= 0 and f0 = -g psi^{n-1}: the same closed form, the same energy proof
//     (stored energy (psi^{n+1}^2 + psi^n^2) / 4 >= 0); psi is reset to 0 once the hammer has left the string
//   Every contact law is linear once its slope is chosen explicitly: f_c = Z_c v_c + f0_c with Z_c >= 0, where v_c is
//   the centred contact velocity. Friction: Z = F psi^ / (1 + F psi^ a_h) (friction in series with the hair, a_h =
//   1 / (K_h k + R_h)); springs: Z = K k + R, f0 = K u^{n-1} (trapezoidal average (u^{n+1} + u^{n-1}) / 2).
//   With v = v_free - Y f (Y_cd = sum_i Phi_ci Phi_di k^2 (1 + r_i^2) / (2 k M_i)), the forces solve
//       (Y + diag(1 / Z)) f = v_free + f0 / Z           (symmetric positive definite, LDL^T, C <= 7)
//   in closed form: no iteration. Contacts with Z = 0 (bow lifted) drop out.
//
// Time stepping: each mode uses the exact (impulse-invariant) two-step recursion = the centred scheme with
// s~ k = tanh(sigma k), w~^2 k^2 = 2 - 2 cos(w k) / cosh(sigma k) < 4, written in the well-conditioned (q, q^n - q^{n-1})
// form. Discrete energy (modes + hair + finger + bridge springs) obeys
//   dH/dt = -mode losses - sum_bow F psi^ v_rel^2 - R_h w^2 - R_f v_f^2 - R_c v_c^2 - hammer damping - sum_bow f v_B
// for ANY psi^ >= 0: with the bow at rest or lifted the energy never grows, with a moving bow it grows at most by
// the bounded bow work. The predictor only decides psi^, never stability.
//
// Predictor (per bow point, closed form): hysteresis rule (stick while the force needed to stick stays under
// F mu_s, tested on a two-sample average: the centred stick constraint leaves an undamped (-1)^n component), other
// contacts' influence estimated from their previous forces, the hair seen as a series admittance; in slip the
// sliding speed is the exact root of the quadratic  s + c mu(s) = |v|  for the hyperbolic friction law
//   mu(s, theta) = h(theta) nu [mu_d + (mu_s - mu_d) v0 / (v0 + s)]
// (h: thermal softening of the rosin, simplified Woodhouse 2003 model with a fast contact-spot and a slow bulk
// temperature driven by the frictional power; nu = 1 + rosin noise).
//
// Pluck: the bow contact doubles as a finger / plectrum: it grips the string through its compliance (the "hair"
// spring) while moving across, and lets go at its first slip (setReleaseOnSlip), the grip fading over a release time.
// The bridge output is the string's end force plus the coupling spring's force on the body. The spring contacts
// integrate their displacement from the contact velocity and are re-anchored on the modal state once per block.
#pragma once

#include <cstdint>
#include <cstring>

#include "../../dsp/Dsp.h"

namespace pnb {
namespace friction {

constexpr int kMaxModes = 96;      // transverse partials (user limit)
constexpr int kMaxTors = 16;       // torsional modes
constexpr int kMaxBodyCoupled = 8; // body modes coupled through the bridge
constexpr int kMaxAll = kMaxModes + kMaxTors + kMaxBodyCoupled + 8;  // 128: + the hammer, multiple of 8
constexpr int kMaxBowPoints = 5;
constexpr int kMaxContacts = kMaxBowPoints + 3;  // bow points, hammer, finger, bridge

// ---------------------------------------------------------------------------
/// e^x, |relative error| < 2e-7 for x in [-80, 80].
inline float fastExp(float x) {
    x = clampf(x, -80.f, 80.f);
    const float t = x * 1.44269504f;
    const float fi = std::floor(t + 0.5f);
    const float y = (t - fi) * 0.693147181f;
    const float p =
        1.f + y * (1.f + y * (0.5f + y * (0.166666667f + y * (0.0416666667f + y * (0.00833333333f + y * 0.00138888889f)))));
    const uint32_t bits = (uint32_t)((int32_t)fi + 127) << 23;
    float s;
    std::memcpy(&s, &bits, 4);
    return p * s;
}
/// ln x for x > 0 (normal floats), |error| < 1e-7.
inline float fastLog(float x) {
    uint32_t bits;
    std::memcpy(&bits, &x, 4);
    int e = (int)((bits >> 23) & 0xFF) - 127;
    bits = (bits & 0x007FFFFFu) | 0x3F800000u;
    float m;
    std::memcpy(&m, &bits, 4);
    if (m > 1.41421356f) { m *= 0.5f; ++e; }
    const float z = (m - 1.f) / (m + 1.f), z2 = z * z;
    return 2.f * z * (1.f + z2 * (0.333333333f + z2 * (0.2f + z2 * 0.142857143f))) + (float)e * 0.693147181f;
}
/// sin x for x in [0, pi/2] (absolute error < 6e-8, relative accuracy kept for small x).
inline float sinHalfPi(float x) {
    const float x2 = x * x;
    return x * (1.f + x2 * (-0.166666667f + x2 * (0.00833333333f + x2 * (-1.98412698e-4f + x2 * (2.75573192e-6f - x2 * 2.50521084e-8f)))));
}

// ---------------------------------------------------------------------------
/// Physical description of one string (SI units).
struct StringDesign {
    float f0 = 440.f;      // fundamental of the flexible string (Hz): partial n sits at n f0 sqrt(1 + B n^2)
    float Z0 = 0.2f;       // characteristic impedance (kg/s)
    float B = 1e-4f;       // inharmonicity coefficient
    float t60Lo = 1.f;     // T60 (s) of the fundamental
    float t60Hi = 0.15f;   // T60 (s) at fHi
    float fHi = 4000.f;
    float eta = 5e-4f;     // material loss factor (adds eta w / 2 to sigma)
    float jitter = 0.f;    // relative per-mode spread of the losses
    uint32_t seed = 1;
    int maxModes = kMaxModes;
    float fMax = 20000.f;      // highest mode allowed (Hz); also limited to 0.45 fs
    float torsion = 0.f;       // torsional / transverse fundamental ratio (0 = none)
    float torsionRho = 0.25f;  // Z0 / Z_torsion at the contact
    float torsionQ = 45.f;
};

/// Friction law, thermal rosin model and bow hair.
struct FrictionDesign {
    float muS = 0.8f, muD = 0.35f, v0 = 0.1f;  // mu(s) = muD + (muS - muD) v0 / (v0 + s)
    float eps = 1e-4f;      // stick regularisation (m/s)
    float soften = 0.f;     // relative friction drop of hot rosin (0 = thermal model off)
    float tauFast = 7e-4f, tauSlow = 0.25f, slowShare = 0.4f;
    float pRef = 0.05f;     // frictional power giving a unit steady contact temperature (W)
    float hairK = 4e4f;     // bow-hair stiffness per contact point (N/m); <= 0: rigid hair
    float hairR = 1.f;      // bow-hair damping per contact point (N s/m)
};

/// A hammer (felt or hard) striking the string: a free mass with a power-law contact (Hunt-Crossley damping).
///   F = K [eta]_+^p (1 + lambda d eta / dt),  eta = hammer displacement - string displacement at x (compression)
struct HammerDesign {
    float mass = 2e-3f;   // kg
    float K = 1e8f;       // N / m^p
    float p = 2.5f;       // stiffness exponent (felt 2.5..3.5, hard ~1.5)
    float lambda = 0.3f;  // Hunt-Crossley damping (s/m)
    float x = 0.12f;      // striking point (relative to L, from the bridge)
    float width = 0.f;    // contact width (relative to L)
};

/// Body modes coupled to the string through the bridge (two-way).
struct BridgeCoupling {
    int n = 0;                    // number of body modes (0 = no coupling)
    float f[kMaxBodyCoupled] = {};   // frequencies (Hz)
    float q[kMaxBodyCoupled] = {};   // quality factors
    float m[kMaxBodyCoupled] = {};   // effective masses at the bridge (kg)
    float x = 0.02f;              // string point coupled to the bridge (relative to L)
    float K = 0.f;                // coupling stiffness (N/m); <= 0: derived from the string tension (stiff link)
    float R = 0.f;                // coupling damping (N s/m)
};

// ---------------------------------------------------------------------------
class ModalBowedString {
public:
    void prepare(float fs);
    /// Changes the sample rate (keeps the design, resets the motion).
    void setSampleRate(float fs);
    void reset();
    /// Full design. The motion of the transverse partials that remain is kept.
    void design(const StringDesign& d);
    /// Fast retune (vibrato, glides, bends); redesigns beyond +-3 semitones.
    void setPitch(float f0);
    /// Bow: centre beta (distance to the bridge / L), hair-ribbon width / L, number of contact points (1..5).
    void setBow(float beta, float widthRel, int points = 3);
    void setPickup(float xRel);
    void setFriction(const FrictionDesign& f);
    /// Finger: on/off, position (relative to the bridge), stiffness (N/m) and damping (N s/m).
    void setFinger(bool on, float xRel, float K, float R);
    /// Two-way bridge coupling to body modes (n = 0 removes it).
    void setBridge(const BridgeCoupling& b);
    /// Multiplies every string mode's decay rate (finger lifted, string muted). 1 = design value.
    void setExtraDamping(float factor);
    /// Hammer (strike exciter): adds / removes the hammer's degree of freedom and its contact.
    void setHammer(bool on, const HammerDesign& h);
    /// Launches the hammer from `gap` metres below the string at its striking point, towards it at `velocity` m/s.
    void strike(float velocity, float gap);
    /// True while the hammer touches the string.
    bool hammerContact() const { return hammerOn_ && hammerEta_ > 0.f; }
    /// Pluck: the bow contact (finger / plectrum gripping the string through the hair compliance) lets go at its
    /// first slip and stays released until rearm().
    /// releaseTime: the grip fades out over this time (s) once the string slips (a fingertip rolls off the string,
    /// a plectrum snaps off it).
    void setReleaseOnSlip(bool on, float releaseTime = 0.f) {
        releaseOnSlip_ = on;
        relDecay_ = releaseTime > 0.f ? std::exp(-k_ / releaseTime) : 0.f;
        if (!on) { released_ = false; relGain_ = 1.f; }
    }
    void rearm() { released_ = false; relGain_ = 1.f; }
    bool released() const { return released_; }

    /// n samples: vB bow velocity (m/s), fB bow force (N, >= 0), nz relative rosin perturbation (may be null),
    /// ext external force applied at the bow centre (N, may be null). Writes the force on the bridge (N) and, if
    /// `pickup` is not null, the string velocity at the pickup (m/s).
    void process(const float* vB, const float* fB, const float* nz, float* bridge, float* pickup, int n,
                 const float* ext = nullptr);

    // ---- state / analysis
    double energy() const;  // discrete energy (J): modes (+ body, hammer) + hair + finger + bridge + hammer felt, >= 0
    bool sticking() const { return !bowSlip_; }  // the bow as a whole (the ribbon not sliding)
    unsigned slipCount() const { return slips_; }
    static constexpr int kSlipRing = 8;
    /// Interval (samples, sub-sample accurate) between slip onsets of the bow (0 = most recent).
    float slipInterval(int i) const { return slipIv_[(slips_ - (unsigned)i) & (kSlipRing - 1)]; }
    float relativeVelocity() const { return bow_[centre()].vrel; }
    float frictionForce() const;  // total over the bow points
    float temperature() const { const Bow& b = bow_[centre()]; return b.thF + b.thS; }
    int bowPoints() const { return nBow_; }
    bool pointSticking(int i) const { return bow_[i].stick; }
    int numModes() const { return nT_; }
    int numTorsional() const { return nR_; }
    int numBodyModes() const { return nBd_; }
    float modeFrequency(int i) const { return f0_ * ratio_[i]; }
    float modeDecay(int i) const { return sig_[i] * extraDamp_; }
    /// Bow admittance of the string alone (m/s per N): distributed over the bow points, without the hair.
    float admittance() const { return Ybow_; }
    float pitch() const { return f0_; }
    const StringDesign& stringDesign() const { return d_; }
    const FrictionDesign& frictionDesign() const { return fr_; }
    float beta() const { return beta_; }
    float sampleRate() const { return fs_; }
    float level() const { return level_; }
    bool finite() const;

private:
    struct Bow {
        float w = 1.f;              // share of the bow force
        float y0 = 0.f, y1 = 0.f;   // hair deflection y^{n-1}, y^n
        float fPrev = 0.f, vrel = 0.f, margin = -1.f, psi = 0.f;  // psi: last slip slope
        float vrelPred = 0.f;  // predicted sliding velocity (signed)
        float thF = 0.f, thS = 0.f;
        bool stick = true;
    };
    struct Spring {
        bool on = false;
        float K = 0.f, R = 0.f, u0 = 0.f, u1 = 0.f, fPrev = 0.f;  // u0 = u^{n-1}, u1 = u^n
    };

    int centre() const { return nBow_ / 2; }
    void updateModeCoefs(bool lossesToo);
    void updateCoupling();
    void updateY();
    void updateReduced();
    void updateThermalCoefs();
    void refreshFree();
    void refreshSprings();
    template <int C, bool kPick>
    float modalStep(int np, const float* f, float* dot, float& pickOut);

    float fs_ = 48000.f, k_ = 1.f / 48000.f;
    StringDesign d_;
    FrictionDesign fr_;
    BridgeCoupling br_;
    float f0_ = 440.f, M_ = 1e-3f, Ybow_ = 0.f;
    float beta_ = 0.1f, width_ = 0.f, pickX_ = 0.03f, extraDamp_ = 1.f;
    int nT_ = 0, nR_ = 0, nBd_ = 0, n_ = 0, np_ = 0;  // transverse, torsional, body, total, padded (multiple of 4)
    int nBow_ = 1, nC_ = 1, nN_ = 1;                  // bow points, contacts, nonlinear contacts (bow + hammer)
    int fingerIdx_ = -1, bridgeIdx_ = -1, hammerIdx_ = -1;  // contact indices
    int hammerDof_ = -1;                              // modal index of the hammer
    float fingerX_ = 0.5f;

    // per-mode data
    alignas(32) float q_[kMaxAll] = {};    // q^n
    alignas(32) float p_[kMaxAll] = {};    // q^n - q^{n-1}
    alignas(32) float a_[kMaxAll] = {};    // free part of q^{n+1} - q^{n-1}
    alignas(32) float A_[kMaxAll] = {};    // -(1-r)^2 - 4 r sin^2(w k / 2)
    alignas(32) float D1_[kMaxAll] = {};   // 1 + r^2
    alignas(32) float cf_[kMaxAll] = {};   // k^2 (1 + r^2) / M_i : response of q^{n+1} to a unit generalised force
    alignas(32) float brg_[kMaxAll] = {};  // bridge force per unit modal amplitude (transverse only)
    alignas(32) float pk_[kMaxAll] = {};   // pickup weight / (2k)
    alignas(32) float ratio_[kMaxAll] = {};  // frequency / f0 (body modes: absolute frequency / f0)
    alignas(32) float order_[kMaxAll] = {};  // string mode number
    alignas(32) float minv_[kMaxAll] = {};   // M / M_i
    alignas(32) float sig_[kMaxAll] = {};
    alignas(32) float r_[kMaxAll] = {};
    alignas(32) float phiC_[kMaxContacts + 1][kMaxAll] = {};  // contact coupling vectors (+1: external force row)
    alignas(32) float phiExt_[kMaxAll] = {};              // external force coupling (bow centre)
    bool off_[kMaxAll] = {};

    float Y_[kMaxContacts][kMaxContacts] = {};
    float Yr_[kMaxContacts][kMaxContacts] = {};  // bow-point admittance with the springs eliminated
    float Tbs_[kMaxBowPoints + 1][2] = {};       // Y_bS W (bow points and hammer)
    float Wss_[2][2] = {};                       // (Y_SS + diag(1/Z_S))^-1
    float sprZ_[2] = {};
    int sprIdx_[2] = {}, nSpr_ = 0;
    float dot_[kMaxContacts] = {};   // sum_i phiC_ci a_i
    float Yext_[kMaxContacts] = {};  // contact velocity per unit external force
    bool freeValid_ = false;
    Bow bow_[kMaxBowPoints];
    Spring finger_, bridge_;
    float hairA_ = 0.f;  // series admittance of the hair (s/kg)
    // hammer: quadratised contact energy psi = sqrt(2 V(eta)) (two interleaved steps, like the springs)
    bool hammerOn_ = false;
    HammerDesign hd_;
    float hammerG_ = 0.f;                       // sqrt(2K/(p+1)) (p+1)/2
    float psi0_ = 0.f, psi1_ = 0.f;             // psi^{n-1}, psi^n
    float uh0_ = 0.f, uh1_ = 0.f;               // contact displacement (string - hammer) at n-1, n
    float hammerEta_ = 0.f;
    bool releaseOnSlip_ = false, released_ = false;
    float relGain_ = 1.f, relDecay_ = 0.f;

    unsigned slips_ = 0;
    bool bowSlip_ = false;
    double clock_ = 0.0, lastOnset_ = -1.0;
    float slipIv_[kSlipRing] = {};
    float aF_ = 0.f, aS_ = 0.f;
    float level_ = 0.f;
};

}  // namespace friction
}  // namespace pnb
