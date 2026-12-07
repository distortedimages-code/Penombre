// Penombre — "Friction" engine core: a bowed stiff string in modal form.
//
// String (simply supported at the bridge x = 0 and at the finger/nut x = L), transverse displacement
//   u(x,t) = sum_n q_n(t) sin(n pi x / L),   n = 1..N
//   (M/2) [q_n'' + 2 sigma_n q_n' + w_n^2 q_n] = -Phi_n f(t)
// with  w_n = 2 pi f0 n sqrt(1 + B n^2)                       (stiff string, inharmonicity B)
//       sigma_n = (sigma0 + sigma1 w_n^2 + eta w_n / 2)(1 + jitter_n)   (two-parameter loss + material term)
//       M = Z0 / (2 f0)  total string mass (Z0 = sqrt(T rho A) characteristic impedance)
//       Phi_n = sin(n pi beta) W_n   bow coupling, W_n = spectrum of a Hann-shaped hair ribbon of width w
// Torsion (optional): the bow grips the string's surface, so the contact also moves with the torsional modes
//   xi_m (surface displacement), frequencies m kt f0, constant Q, equivalent mass M_t = M / (rho kt) so that the
//   torsional impedance at the surface is Z0 / rho (Woodhouse et al.: torsion eases Helmholtz motion).
//   They take part in the contact (same rank-1 coupling) but not in the bridge force.
// Bow: friction force f = F_B mu(...) sgn(v_rel), v_rel = sum_i Phi_i dq_i/dt - v_B (rank-1 coupling).
//
// Time stepping (one sample, k = 1/fs): each mode uses the exact (impulse-invariant) two-step recursion, which is
// the centred scheme  delta_tt q + 2 s~ delta_t. q + w~^2 q = -(2/M) Phi f  with  s~ k = tanh(sigma k) and
// w~^2 k^2 = 2 - 2 cos(w k)/cosh(sigma k) < 4: unconditionally stable, exact frequencies and decay rates.
// It is written in the well-conditioned (q, p = q^n - q^{n-1}) form (low modes at high rates stay in tune in float).
// The friction is linearly implicit: f = F_B psi^ v_rel with psi^ >= 0 evaluated EXPLICITLY (predictor below)
// and v_rel at the centred time. The update is a diagonal system plus a rank-1 term, solved in closed form
// (Sherman-Morrison reduces it to a scalar division): v_rel = v_free / (1 + Y F_B psi^).
// Discrete energy H = sum_i (M_i/2)[ (p_i/k)^2/2 + w~_i^2 q_i^{n+1} q_i^n / 2 ] >= 0 obeys
//   (H^{n+1/2} - H^{n-1/2})/k = -sum_i M_i s~_i (delta_t. q_i)^2 - F_B psi^ v_rel^2 - F_B psi^ v_rel v_B
// so with the bow at rest or lifted the energy never grows, and with a moving bow it grows at most by the bounded
// bow work F_B psi^ v_B^2 / 4: stability holds for ANY psi^ >= 0, whatever the predictor.
//
// Predictor (non-iterative, closed form): stick/slip decided with the hysteresis rule from the exactly known free
// velocity (stick while the force needed to stick, v_free / Y, stays under the static limit F_B mu_s, tested on a
// two-sample average: the centred stick constraint leaves an undamped (-1)^n component in the constraint force);
// in slip the sliding speed s solves s + Y F_B mu(s) = |v_free| on the slip branch, predicted by ONE tangent
// correction from the dynamic-friction bound (the curve is convex, so this lands on the branch from above);
// psi^ = mu(s)/s. In stick psi^ = mu_s / eps (regularised stick: creep speed ~ eps).
//
// Friction law: mu(s, theta) = h(theta) nu [mu_d + (mu_s - mu_d) exp(-s / v0)]  (steady-sliding curve of the
// Smith & Woodhouse type), nu = 1 + rosin noise, h(theta) = 1 - lambda theta / (1 + theta) the softening of the
// rosin with the contact temperature theta. Simplified Woodhouse (2003) thermal model: instead of solving heat
// diffusion in the rosin layer, a fast contact-spot temperature and a slow bulk temperature are first-order
// systems driven by the frictional power |f v_rel|; the softened rosin lowers both static and sliding friction
// (temperature memory -> friction / velocity hysteresis loops, softer stick->slip transitions).
#pragma once

#include <cstdint>
#include <cstring>

#include "../../dsp/Dsp.h"

namespace pnb {
namespace friction {

constexpr int kMaxModes = 96;   // transverse partials (user limit)
constexpr int kMaxTors = 16;    // torsional modes
constexpr int kMaxAll = kMaxModes + kMaxTors;  // multiple of 8 (SIMD-friendly padding)

// ---------------------------------------------------------------------------
// Fast, branch-free transcendental helpers (per-sample scalar path and per-block mode updates).
/// e^x, |relative error| < 2e-7 for x in [-80, 80].
inline float fastExp(float x) {
    x = clampf(x, -80.f, 80.f);
    const float t = x * 1.44269504f;
    const float fi = std::floor(t + 0.5f);
    const float y = (t - fi) * 0.693147181f;  // |y| <= ln2 / 2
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
    bits = (bits & 0x007FFFFFu) | 0x3F800000u;  // mantissa in [1, 2)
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
    float Z0 = 0.2f;       // characteristic impedance sqrt(T rho A) (kg/s)
    float B = 1e-4f;       // inharmonicity coefficient
    float t60Lo = 1.f;     // T60 (s) of the fundamental
    float t60Hi = 0.15f;   // T60 (s) at fHi
    float fHi = 4000.f;
    float eta = 5e-4f;     // material loss factor (viscoelastic, adds eta w / 2 to sigma)
    float jitter = 0.f;    // relative per-mode spread of the losses (bridge / body irregularities)
    uint32_t seed = 1;
    int maxModes = kMaxModes;  // user limit (transverse partials)
    float fMax = 20000.f;      // highest mode allowed (Hz); also limited to 0.45 fs
    float torsion = 0.f;       // torsional / transverse fundamental ratio kt (0 = no torsion)
    float torsionRho = 0.25f;  // transverse / torsional impedance at the contact (Z0 / Z_t)
    float torsionQ = 45.f;     // Q of the torsional modes
};

/// Friction law and thermal rosin model.
struct FrictionDesign {
    float muS = 0.8f, muD = 0.35f, v0 = 0.15f;  // mu(s) = muD + (muS - muD) exp(-s / v0)
    float eps = 1e-4f;      // stick regularisation (m/s)
    float soften = 0.f;     // lambda: relative friction drop of hot rosin (0 = thermal model off)
    float tauFast = 1e-3f;  // contact-spot thermal time constant (s)
    float tauSlow = 0.3f;   // bulk (string / hair) thermal time constant (s)
    float slowShare = 0.5f; // steady-state share of the bulk temperature
    float pRef = 0.05f;     // frictional power giving a unit steady contact temperature (W)
};

// ---------------------------------------------------------------------------
class ModalBowedString {
public:
    void prepare(float fs);
    /// Zero motion and temperature (does not change the design).
    void reset();
    /// Full design: modes, losses, output weights. The motion of the remaining transverse modes is kept.
    void design(const StringDesign& d);
    /// Fast retune to a new flexible fundamental (vibrato / glides): mode frequencies, coupling and bridge
    /// weights follow; losses keep their design values. Redesigns when the pitch leaves +-3 semitones.
    void setPitch(float f0);
    /// Bow contact: beta = distance to the bridge / L, widthRel = hair-ribbon width / L.
    void setBow(float beta, float widthRel);
    /// Velocity pickup position (relative to the bridge).
    void setPickup(float xRel);
    void setFriction(const FrictionDesign& f);
    /// Multiplies every mode's decay rate (finger lifted, string muted). 1 = design value.
    void setExtraDamping(float factor);

    /// n samples: vB bow velocity (m/s), fB bow force (N, >= 0), nz relative rosin perturbation of mu (may be null).
    /// Writes the force on the bridge (N) and, if `pickup` is not null, the string velocity at the pickup (m/s).
    void process(const float* vB, const float* fB, const float* nz, float* bridge, float* pickup, int n);

    // ---- state / analysis
    double energy() const;  // discrete energy (J), non-negative
    bool sticking() const { return stick_; }
    unsigned slipCount() const { return slips_; }
    static constexpr int kSlipRing = 8;
    /// Interval (samples, sub-sample accurate) between the onsets of slip number slipCount()-i and the one before,
    /// i = 0..kSlipRing-1 (0 = most recent). Onsets are interpolated on the static-limit crossing.
    float slipInterval(int i) const { return slipIv_[(slips_ - (unsigned)i) & (kSlipRing - 1)]; }
    float relativeVelocity() const { return vRel_; }
    float frictionForce() const { return fLast_; }
    float temperature() const { return thF_ + thS_; }
    float softening() const { return 1.f - fr_.soften * (thF_ + thS_) / (1.f + thF_ + thS_); }
    int numModes() const { return nT_; }       // transverse partials
    int numTorsional() const { return nR_; }
    float modeFrequency(int i) const { return f0_ * ratio_[i]; }  // i < numModes(): transverse
    float modeDecay(int i) const { return sig_[i] * extraDamp_; }
    float admittance() const { return Y_; }   // bow-point admittance of the discrete string (m/s per N)
    float admittanceTransverse() const { return Yt_; }
    float pitch() const { return f0_; }
    const StringDesign& stringDesign() const { return d_; }
    const FrictionDesign& frictionDesign() const { return fr_; }
    float beta() const { return beta_; }
    /// Peak bridge force of the last block (decaying), for voice management.
    float level() const { return level_; }
    bool finite() const;

private:
    void updateModeCoefs(bool lossesToo);
    void updateCoupling();
    void updateThermalCoefs();
    void refreshFree();
    template <bool kPick>
    float modalStep(int np, float f, float& dot, float& pickOut);

    float fs_ = 48000.f, k_ = 1.f / 48000.f;
    StringDesign d_;
    FrictionDesign fr_;
    float f0_ = 440.f, M_ = 1e-3f, Y_ = 0.f, Yt_ = 0.f;
    float beta_ = 0.1f, width_ = 0.f, pickX_ = 0.03f, extraDamp_ = 1.f;
    int nT_ = 0, nR_ = 0, n_ = 0, np_ = 0;  // transverse, torsional, total, padded (multiple of 8)

    // per-mode data (structure of arrays): transverse modes [0, nT), torsional [nT, nT + nR)
    alignas(32) float q_[kMaxAll] = {};    // q^n
    alignas(32) float p_[kMaxAll] = {};    // q^n - q^{n-1}
    alignas(32) float a_[kMaxAll] = {};    // free part of q^{n+1} - q^{n-1}
    alignas(32) float A_[kMaxAll] = {};    // c1 + c2 - 1 = -(1-r)^2 - 4 r sin^2(w k / 2)
    alignas(32) float D1_[kMaxAll] = {};   // 1 + r^2
    alignas(32) float phi_[kMaxAll] = {};  // bow coupling (mode shape averaged over the hair width)
    alignas(32) float h_[kMaxAll] = {};    // k^2 (1 + r^2) Phi / M_i  (response of q^{n+1} to a unit force)
    alignas(32) float brg_[kMaxAll] = {};  // bridge force per unit modal amplitude (transverse only)
    alignas(32) float pk_[kMaxAll] = {};   // pickup weight / (2k) (transverse only)
    alignas(32) float ratio_[kMaxAll] = {};  // frequency / f0
    alignas(32) float order_[kMaxAll] = {};  // mode number (shape sin(order pi x / L))
    alignas(32) float minv_[kMaxAll] = {};   // M / M_i (1 for transverse modes)
    alignas(32) float sig_[kMaxAll] = {};    // design decay rates (1/s)
    alignas(32) float r_[kMaxAll] = {};      // exp(-sigma k)
    bool off_[kMaxAll] = {};                 // switched off (pushed above the safe limit by a pitch rise)

    float dot_ = 0.f;  // sum Phi a (free bow-point velocity * 2k)
    bool freeValid_ = false;
    bool stick_ = true;
    unsigned slips_ = 0;
    double clock_ = 0.0, lastOnset_ = -1.0;  // sample clock, previous slip onset
    float margin_ = -1.f;                     // stick margin of the previous sample (needed - available force)
    float slipIv_[kSlipRing] = {};
    float vRel_ = 0.f, fLast_ = 0.f;
    float thF_ = 0.f, thS_ = 0.f, aF_ = 0.f, aS_ = 0.f;
    float level_ = 0.f;
};

}  // namespace friction
}  // namespace pnb
