// Penombre — "Friction" engine core implementation (see ModalBowedString.h for the model and the scheme).
#include "ModalBowedString.h"

namespace pnb {
namespace friction {

namespace {
inline uint32_t mix32(uint32_t x) {
    x ^= x >> 16; x *= 0x21F0AAADu; x ^= x >> 15; x *= 0x735A2D97u; x ^= x >> 15;
    return x;
}
/// Deterministic value in [-1, 1) from (seed, index).
inline float hashBi(uint32_t seed, uint32_t i) {
    return (float)(mix32(seed * 0x9E3779B1u + i * 0x85EBCA77u + 0x3C6EF372u) >> 8) * (2.f / 16777216.f) - 1.f;
}
constexpr float kLn1000 = 6.90775528f;  // T60 -> decay rate: sigma = ln(1000) / T60
}  // namespace

void ModalBowedString::prepare(float fs) {
    fs_ = std::max(fs, 1000.f);
    k_ = 1.f / fs_;
    updateThermalCoefs();
    reset();
    design(d_);
}

void ModalBowedString::reset() {
    for (int i = 0; i < kMaxAll; ++i) q_[i] = p_[i] = a_[i] = 0.f;
    dot_ = 0.f;
    freeValid_ = true;
    stick_ = true;
    clock_ = 0.0;
    lastOnset_ = -1.0;
    margin_ = -1.f;
    for (float& x : slipIv_) x = 0.f;
    vRel_ = fLast_ = 0.f;
    thF_ = thS_ = 0.f;
    level_ = 0.f;
}

void ModalBowedString::setFriction(const FrictionDesign& f) {
    const bool tau = f.tauFast != fr_.tauFast || f.tauSlow != fr_.tauSlow;
    fr_ = f;
    if (tau) updateThermalCoefs();
}

void ModalBowedString::updateThermalCoefs() {
    aF_ = std::exp(-k_ / std::max(fr_.tauFast, 1e-5f));
    aS_ = std::exp(-k_ / std::max(fr_.tauSlow, 1e-4f));
}

void ModalBowedString::design(const StringDesign& d) {
    d_ = d;
    d_.f0 = clampf(d.f0, 8.f, 0.4f * fs_);
    d_.Z0 = std::max(d.Z0, 1e-4f);
    d_.B = clampf(d.B, 0.f, 0.05f);
    d_.torsion = d.torsion > 1.f ? d.torsion : 0.f;
    d_.torsionRho = clampf(d.torsionRho, 0.f, 4.f);
    d_.torsionQ = clampf(d.torsionQ, 2.f, 1000.f);
    f0_ = d_.f0;
    const float fLim = std::min(std::max(d_.fMax, d_.f0 * 1.01f), 0.45f * fs_);
    // ---- transverse partials
    const int maxN = std::max(1, std::min(d_.maxModes, kMaxModes));
    int nT = 0;
    while (nT < maxN) {
        const float nn = (float)(nT + 1);
        const float ratio = nn * std::sqrt(1.f + d_.B * nn * nn);
        if (nT > 0 && d_.f0 * ratio > fLim) break;
        ratio_[nT] = ratio;
        order_[nT] = nn;
        minv_[nT] = 1.f;
        ++nT;
    }
    // ---- torsional modes (harmonic, constant Q)
    int nR = 0;
    if (d_.torsion > 0.f && d_.torsionRho > 0.f) {
        while (nR < kMaxTors && d_.f0 * d_.torsion * (float)(nR + 1) <= fLim) {
            const int i = nT + nR;
            ratio_[i] = d_.torsion * (float)(nR + 1);
            order_[i] = (float)(nR + 1);
            minv_[i] = d_.torsionRho * d_.torsion;  // M / M_t with Z_t = Z0 / rho
            ++nR;
        }
    }
    // keep the motion of the transverse partials that survive; the (heavily damped) torsional modes restart
    // from rest when the layout moves
    const int keepT = std::min(nT, nT_);
    const bool sameLayout = nT == nT_ && nR == nR_;
    for (int i = keepT; i < kMaxAll; ++i) {
        if (sameLayout && i >= nT && i < nT + nR) continue;
        q_[i] = p_[i] = a_[i] = 0.f;
    }
    for (int i = nT + nR; i < kMaxAll; ++i) {
        ratio_[i] = order_[i] = minv_[i] = sig_[i] = r_[i] = 0.f;
        A_[i] = D1_[i] = phi_[i] = h_[i] = brg_[i] = pk_[i] = 0.f;
    }
    nT_ = nT;
    nR_ = nR;
    n_ = nT + nR;
    np_ = std::min(kMaxAll, (n_ + 7) & ~7);
    for (int i = 0; i < kMaxAll; ++i) off_[i] = false;

    // ---- losses: sigma(w) = sigma0 + sigma1 w^2 + eta w / 2, fitted to T60 at the fundamental and at fHi
    const float w1 = kTwoPi * d_.f0 * ratio_[0];
    const float wh = kTwoPi * std::max(d_.fHi, 1.5f * d_.f0);
    const float mat1 = 0.5f * d_.eta * w1, math = 0.5f * d_.eta * wh;
    const float sLo = kLn1000 / std::max(d_.t60Lo, 1e-3f);
    const float sHi = kLn1000 / std::max(std::min(d_.t60Hi, d_.t60Lo), 1e-3f);
    float sigma1 = ((sHi - math) - (sLo - mat1)) / std::max(wh * wh - w1 * w1, 1.f);
    sigma1 = std::max(sigma1, 0.f);
    float sigma0 = sLo - mat1 - sigma1 * w1 * w1;
    sigma0 = std::max(sigma0, 0.05f);
    for (int i = 0; i < nT_; ++i) {
        const float w = kTwoPi * d_.f0 * ratio_[i];
        float s = sigma0 + sigma1 * w * w + 0.5f * d_.eta * w;
        if (i > 0) s *= 1.f + d_.jitter * hashBi(d_.seed, (uint32_t)i);
        sig_[i] = std::max(s, 0.02f);
    }
    for (int i = nT_; i < n_; ++i) sig_[i] = kPi * d_.f0 * ratio_[i] / d_.torsionQ;
    updateModeCoefs(true);
    updateCoupling();
    setPickup(pickX_);
    freeValid_ = false;
}

void ModalBowedString::updateModeCoefs(bool lossesToo) {
    const float k = k_;
    const float nyq = 0.45f * fs_;
    // modes pushed above the safe limit by an upward pitch change are switched off (until the next design)
    for (int i = 0; i < n_; ++i) {
        if (!off_[i] && f0_ * ratio_[i] > nyq) {
            off_[i] = true;
            q_[i] = p_[i] = a_[i] = 0.f;
        }
    }
    if (lossesToo) {
        for (int i = 0; i < n_; ++i) {
            r_[i] = std::exp(-sig_[i] * extraDamp_ * k);
            D1_[i] = off_[i] ? 0.f : 1.f + r_[i] * r_[i];
        }
    }
    const float th = kPi * f0_ * k;  // half the phase increment of the flexible fundamental
    const float bScale = kTwoPi * d_.Z0 * f0_;
    for (int i = 0; i < n_; ++i) {
        if (off_[i]) { A_[i] = D1_[i] = brg_[i] = 0.f; continue; }
        const float s = sinHalfPi(th * ratio_[i]);
        const float r = r_[i], om = 1.f - r;
        A_[i] = -(om * om) - 4.f * r * s * s;
        const float nn = order_[i];
        brg_[i] = i < nT_ ? bScale * nn * (1.f + d_.B * nn * nn) : 0.f;
    }
    M_ = d_.Z0 / (2.f * f0_);
    // h and Y depend on M and on the losses
    const float c = k * k / M_;
    double y = 0.0, yt = 0.0;
    for (int i = 0; i < n_; ++i) {
        h_[i] = c * D1_[i] * phi_[i] * minv_[i];
        const double t = (double)phi_[i] * h_[i];
        y += t;
        if (i < nT_) yt += t;
    }
    Y_ = (float)(y * 0.5 * fs_);
    Yt_ = (float)(yt * 0.5 * fs_);
    freeValid_ = false;
}

void ModalBowedString::updateCoupling() {
    // sin(n pi beta) W(n u1), W(u) = sinc(u) / (1 - u^2/pi^2) the spectrum of a Hann-shaped ribbon, u1 = pi w / 2
    const float c = k_ * k_ / M_;
    double y = 0.0, yt = 0.0;
    for (int i = 0; i < n_; ++i) {
        const double nn = (double)order_[i];
        const double u = 0.5 * kPiD * (double)width_ * nn;
        double W = 1.0;
        if (u > 1e-6) {
            const double den = 1.0 - u * u / (kPiD * kPiD);
            W = std::fabs(den) < 1e-6 ? 0.5 : (std::sin(u) / u) / den;
        }
        phi_[i] = off_[i] ? 0.f : (float)(std::sin(kPiD * (double)beta_ * nn) * W);
        h_[i] = c * D1_[i] * phi_[i] * minv_[i];
        const double t = (double)phi_[i] * h_[i];
        y += t;
        if (i < nT_) yt += t;
    }
    Y_ = (float)(y * 0.5 * fs_);
    Yt_ = (float)(yt * 0.5 * fs_);
    freeValid_ = false;
}

void ModalBowedString::setBow(float beta, float widthRel) {
    beta = clampf(beta, 0.002f, 0.5f);
    widthRel = clampf(widthRel, 0.f, std::min(1.6f * beta, 0.2f));
    if (std::fabs(beta - beta_) < 1e-6f && std::fabs(widthRel - width_) < 1e-6f) return;
    beta_ = beta;
    width_ = widthRel;
    updateCoupling();
}

void ModalBowedString::setPickup(float xRel) {
    pickX_ = clampf(xRel, 0.001f, 0.5f);
    const float g = 0.5f * fs_;
    for (int i = 0; i < n_; ++i)
        pk_[i] = (i < nT_ && !off_[i]) ? (float)std::sin(kPiD * (double)pickX_ * (double)order_[i]) * g : 0.f;
}

void ModalBowedString::setExtraDamping(float factor) {
    factor = clampf(factor, 0.1f, 1000.f);
    if (std::fabs(factor - extraDamp_) < 1e-4f * extraDamp_) return;
    extraDamp_ = factor;
    updateModeCoefs(true);
}

void ModalBowedString::setPitch(float f0) {
    f0 = clampf(f0, 8.f, 0.4f * fs_);
    if (std::fabs(f0 - f0_) < 1e-6f * f0_) return;
    if (std::fabs(std::log(f0 / d_.f0)) > 0.17f) {  // beyond ~3 semitones: full redesign (keeps the motion)
        StringDesign d = d_;
        d.f0 = f0;
        design(d);
        return;
    }
    f0_ = f0;
    updateModeCoefs(false);
}

void ModalBowedString::refreshFree() {
    double s = 0.0;
    for (int i = 0; i < np_; ++i) {
        a_[i] = A_[i] * q_[i] + D1_[i] * p_[i];
        s += (double)phi_[i] * a_[i];
    }
    dot_ = (float)s;
    freeValid_ = true;
}

bool ModalBowedString::finite() const {
    float s = 0.f;
    for (int i = 0; i < np_; ++i) s += q_[i] + p_[i];
    return std::isfinite(s) && std::isfinite(thF_ + thS_) && std::isfinite(dot_);
}

double ModalBowedString::energy() const {
    // H = sum_i (M_i / (4 k^2)) [ p^2 - 2A/(1+r^2) q^{n+1} q^n ]
    double h = 0.0;
    for (int i = 0; i < n_; ++i) {
        if (off_[i] || D1_[i] <= 0.f) continue;
        const double q1 = q_[i], p = p_[i], q0 = q1 - p;
        h += (p * p - 2.0 * (double)A_[i] / (double)D1_[i] * q1 * q0) / (double)minv_[i];
    }
    return h * (double)M_ * 0.25 * (double)fs_ * (double)fs_;
}

// ---------------------------------------------------------------------------
#if defined(__GNUC__) || defined(__clang__)
// GCC / Clang / Emscripten vector extension (SSE, NEON or wasm SIMD128): left to the auto-vectoriser, the fused
// update + reductions were 2-4x slower at -O3 with some compilers (outer-loop interleaving).
typedef float V4 __attribute__((vector_size(16)));
static inline V4 ld4(const float* x) { V4 v; std::memcpy(&v, x, sizeof v); return v; }
static inline void st4(float* x, V4 v) { std::memcpy(x, &v, sizeof v); }
static inline float hsum(V4 v) { return (v[0] + v[2]) + (v[1] + v[3]); }

template <bool kPick>
inline float ModalBowedString::modalStep(int np, float f, float& dot, float& pickOut) {
    // q^{n+1} = q^n + p^{n+1},  p^{n+1} = a^n - p^n - h f,  a^{n+1} = A q^{n+1} + (1 + r^2) p^{n+1}
    const V4 fv = {f, f, f, f};
    V4 accD = {0.f, 0.f, 0.f, 0.f}, accB = accD, accP = accD;
    for (int m = 0; m < np; m += 4) {
        const V4 pOld = ld4(p_ + m);
        const V4 pn = ld4(a_ + m) - pOld - ld4(h_ + m) * fv;
        const V4 qn = ld4(q_ + m) + pn;
        st4(q_ + m, qn);
        st4(p_ + m, pn);
        const V4 an = ld4(A_ + m) * qn + ld4(D1_ + m) * pn;
        st4(a_ + m, an);
        accD += ld4(phi_ + m) * an;
        accB += ld4(brg_ + m) * qn;
        if (kPick) accP += ld4(pk_ + m) * (pn + pOld);
    }
    dot = hsum(accD);
    if (kPick) pickOut = hsum(accP);
    return hsum(accB);
}
#else
template <bool kPick>
inline float ModalBowedString::modalStep(int np, float f, float& dot, float& pickOut) {
    // portable fallback (other compilers): same arithmetic with 4 explicit lanes
    float accD[4] = {0.f, 0.f, 0.f, 0.f}, accB[4] = {0.f, 0.f, 0.f, 0.f}, accP[4] = {0.f, 0.f, 0.f, 0.f};
    for (int i = 0; i < np; i += 4) {
        for (int l = 0; l < 4; ++l) {
            const int m = i + l;
            const float pOld = p_[m];
            const float pn = a_[m] - pOld - h_[m] * f;
            const float qn = q_[m] + pn;
            q_[m] = qn;
            p_[m] = pn;
            const float an = A_[m] * qn + D1_[m] * pn;
            a_[m] = an;
            accD[l] += phi_[m] * an;
            accB[l] += brg_[m] * qn;
            if (kPick) accP[l] += pk_[m] * (pn + pOld);
        }
    }
    dot = (accD[0] + accD[2]) + (accD[1] + accD[3]);
    if (kPick) pickOut = (accP[0] + accP[2]) + (accP[1] + accP[3]);
    return (accB[0] + accB[2]) + (accB[1] + accB[3]);
}
#endif

void ModalBowedString::process(const float* vB, const float* fB, const float* nz, float* bridge, float* pickup,
                               int n) {
    if (!freeValid_) refreshFree();
    const int np = np_;
    const float inv2k = 0.5f * fs_;
    const float Y = Y_;
    const float lam = fr_.soften;
    const float v0 = std::max(fr_.v0, 1e-4f), iv0 = 1.f / v0;
    const float ieps = 1.f / std::max(fr_.eps, 1e-7f);
    const float muS0 = fr_.muS, muD0 = std::min(fr_.muD, fr_.muS);
    const float aF = aF_, aS = aS_;
    const float gF = (1.f - aF) * (1.f - fr_.slowShare) / std::max(fr_.pRef, 1e-9f);
    const float gS = (1.f - aS) * fr_.slowShare / std::max(fr_.pRef, 1e-9f);
    float thF = thF_, thS = thS_;
    float dot = dot_;
    bool stick = stick_;
    unsigned slips = slips_;
    float vrel = vRel_, f = fLast_;
    float margin = margin_;
    double clock = clock_;
    float peak = 0.f;

    for (int j = 0; j < n; ++j) {
        const float vb = vB[j];
        const float FB = fB[j] > 0.f ? fB[j] : 0.f;
        const float vfree = dot * inv2k - vb;
        const float fPrev = f;
        vrel = vfree;
        if (FB > 0.f) {
            // ---- friction coefficient: thermal softening x rosin noise
            const float th = thF + thS;
            const float sc = (1.f - lam * th / (1.f + th)) * std::max(1.f + (nz ? nz[j] : 0.f), 0.05f);
            const float muS = muS0 * sc, muD = muD0 * sc, dmu = muS - muD;
            const float c = Y * FB;  // relative-velocity drop per unit friction coefficient
            const float w = std::fabs(vfree);
            // ---- predictor: contact state by the hysteresis rule
            bool nowStick;
            if (stick) {
                // static limit tested on the force needed to stick averaged over two samples: the centred stick
                // constraint leaves an undamped (-1)^n component in the constraint force (trapezoidal-rule DAE
                // behaviour) that must not trigger slips; it is invisible to the modes (all below fs/2)
                const float m = std::fabs(0.5f * (vfree + Y * fPrev)) - c * muS;
                nowStick = m <= 0.f;
                if (!nowStick) {
                    // slip onset, interpolated between this sample and the previous one
                    const float fr = margin < 0.f ? clampf(-margin / (m - margin), 0.f, 1.f) : 0.f;
                    const double onset = clock + (double)j - 1.0 + (double)fr;
                    if (lastOnset_ >= 0.0) slipIv_[(slips + 1) & (kSlipRing - 1)] = (float)(onset - lastOnset_);
                    lastOnset_ = onset;
                }
                margin = m;
            } else {
                const float cd = c * dmu;
                if (cd > v0) nowStick = w < v0 * fastLog(cd * iv0) + c * muD + v0;  // slip branch ends at g_min
                else nowStick = w <= c * muS;
            }
            float psi;
            if (nowStick) {
                psi = muS * ieps;
            } else {
                // sliding speed on the slip branch: tangent correction from s0 = w - c muD (>= root, convex curve)
                const float s0 = w - c * muD;
                const float e0 = fastExp(-s0 * iv0);
                const float cde = c * dmu * e0;
                const float gp = 1.f - cde * iv0;
                float s1 = gp > 0.02f ? s0 - cde / gp : s0;
                s1 = std::max(s1, 1e-6f);
                psi = (muD + dmu * fastExp(-s1 * iv0)) / s1;
                if (stick) ++slips;
                margin = 1.f;
            }
            stick = nowStick;
            // ---- linearly implicit solve (Sherman-Morrison): psi >= 0 => energy-stable
            vrel = vfree / (1.f + c * psi);
            f = FB * psi * vrel;
            // ---- thermal rosin: contact spot (fast) + bulk (slow) temperatures driven by the frictional power
            const float P = std::fabs(f * vrel);
            thF = aF * thF + gF * P;
            thS = aS * thS + gS * P;
        } else {
            f = 0.f;
            stick = false;
            margin = 1.f;
            thF *= aF;
            thS *= aS;
        }

        // ---- modal update, fused with the next sample's free velocity
        float br;
        if (pickup) br = modalStep<true>(np, f, dot, pickup[j]);
        else { float unused; br = modalStep<false>(np, f, dot, unused); }
        bridge[j] = br;
        peak = std::max(peak, std::fabs(br));
    }
    // denormal hygiene (WebAssembly has no FTZ): flush tiny states once per block
    for (int i = 0; i < np; ++i) {
        if (std::fabs(q_[i]) < 1e-30f) q_[i] = 0.f;
        if (std::fabs(p_[i]) < 1e-30f) p_[i] = 0.f;
    }
    clock_ = clock + (double)n;
    margin_ = margin;
    dot_ = dot;
    stick_ = stick;
    slips_ = slips;
    vRel_ = vrel;
    fLast_ = f;
    thF_ = flushDenorm(thF);
    thS_ = flushDenorm(thS);
    level_ = std::max(peak, level_ * 0.9f);
}

}  // namespace friction
}  // namespace pnb
