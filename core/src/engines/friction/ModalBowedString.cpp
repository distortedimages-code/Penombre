// Penombre — "Friction" engine core implementation (see ModalBowedString.h for the model and the scheme).
#include "ModalBowedString.h"

namespace pnb {
namespace friction {

namespace {
inline uint32_t mix32(uint32_t x) {
    x ^= x >> 16; x *= 0x21F0AAADu; x ^= x >> 15; x *= 0x735A2D97u; x ^= x >> 15;
    return x;
}
inline float hashBi(uint32_t seed, uint32_t i) {
    return (float)(mix32(seed * 0x9E3779B1u + i * 0x85EBCA77u + 0x3C6EF372u) >> 8) * (2.f / 16777216.f) - 1.f;
}
constexpr float kLn1000 = 6.90775528f;
constexpr float kHammerPark = 0.01f;  // m: a parked hammer rests this far from the string
/// Spectrum of a Hann-shaped contact of relative width w at mode number n (1 at w = 0).
inline double hannSpectrum(double n, double w) {
    const double u = 0.5 * kPiD * w * n;
    if (u < 1e-6) return 1.0;
    const double den = 1.0 - u * u / (kPiD * kPiD);
    return std::fabs(den) < 1e-6 ? 0.5 : (std::sin(u) / u) / den;
}
/// Small dense SPD solver for the contact forces: S = Y + diag(1/Z) over the active contacts (Z > 0), LDL^T.
struct Solver {
    int na = 0, idx[kMaxContacts] = {}, pos[kMaxContacts] = {};
    float L[kMaxContacts][kMaxContacts] = {}, D[kMaxContacts] = {};
    void factor(const float (*Y)[kMaxContacts], const float* Z, int nc) {
        na = 0;
        for (int c = 0; c < nc; ++c) {
            pos[c] = -1;
            if (Z[c] > 0.f) { pos[c] = na; idx[na++] = c; }
        }
        for (int r = 0; r < na; ++r) {
            const int cr = idx[r];
            for (int s = 0; s <= r; ++s) {
                float v = Y[cr][idx[s]] + (r == s ? 1.f / Z[cr] : 0.f);
                for (int t = 0; t < s; ++t) v -= L[r][t] * L[s][t] * D[t];
                if (r == s) D[r] = std::max(v, 1e-20f);
                else L[r][s] = v / D[s];
            }
        }
    }
    void solveVec(float* x) const {  // in place, over the active ordering
        for (int r = 0; r < na; ++r)
            for (int t = 0; t < r; ++t) x[r] -= L[r][t] * x[t];
        for (int r = 0; r < na; ++r) x[r] /= D[r];
        for (int r = na - 1; r >= 0; --r)
            for (int t = r + 1; t < na; ++t) x[r] -= L[t][r] * x[t];
    }
    /// f = S^-1 (v_free + f0 / Z) on the active contacts, 0 elsewhere.
    void solve(const float* vf, const float* Z, const float* f0, float* f) const {
        float x[kMaxContacts];
        for (int r = 0; r < na; ++r) x[r] = vf[idx[r]] + f0[idx[r]] / Z[idx[r]];
        solveVec(x);
        for (int c = 0; c < kMaxContacts; ++c) f[c] = 0.f;
        for (int r = 0; r < na; ++r) f[idx[r]] = x[r];
    }
    /// [S^-1]_cc for an active contact c.
    float inverseDiag(int c) const {
        float x[kMaxContacts] = {};
        x[pos[c]] = 1.f;
        solveVec(x);
        return std::max(x[pos[c]], 1e-20f);
    }
};
}  // namespace

void ModalBowedString::prepare(float fs) {
    fs_ = std::max(fs, 1000.f);
    k_ = 1.f / fs_;
    updateThermalCoefs();
    reset();
    design(d_);
}

void ModalBowedString::setSampleRate(float fs) {
    fs = std::max(fs, 1000.f);
    if (fs == fs_) return;
    fs_ = fs;
    k_ = 1.f / fs_;
    updateThermalCoefs();
    reset();
    design(d_);
}

void ModalBowedString::reset() {
    for (int i = 0; i < kMaxAll; ++i) q_[i] = p_[i] = a_[i] = 0.f;
    for (float& d : dot_) d = 0.f;
    freeValid_ = true;
    for (Bow& b : bow_) {
        b.y0 = b.y1 = 0.f;
        b.fPrev = b.vrel = 0.f;
        b.margin = -1.f;
        b.thF = b.thS = 0.f;
        b.stick = true;
    }
    finger_.u0 = finger_.u1 = finger_.fPrev = 0.f;
    bridge_.u0 = bridge_.u1 = bridge_.fPrev = 0.f;
    psi0_ = psi1_ = 0.f;
    hammerEta_ = 0.f;
    released_ = false;
    relGain_ = 1.f;
    if (hammerDof_ >= 0) q_[hammerDof_] = -kHammerPark;  // parked below the string (a_ = 0: no motion)
    uh0_ = uh1_ = hammerDof_ >= 0 ? kHammerPark : 0.f;
    clock_ = 0.0;
    lastOnset_ = -1.0;
    bowSlip_ = false;
    for (float& x : slipIv_) x = 0.f;
    level_ = 0.f;
}

void ModalBowedString::setFriction(const FrictionDesign& f) {
    const bool tau = f.tauFast != fr_.tauFast || f.tauSlow != fr_.tauSlow;
    const bool hair = f.hairK != fr_.hairK || f.hairR != fr_.hairR;
    fr_ = f;
    if (tau) updateThermalCoefs();
    if (hair) hairA_ = fr_.hairK > 0.f ? 1.f / (fr_.hairK * k_ + std::max(fr_.hairR, 0.f)) : 0.f;
}

void ModalBowedString::updateThermalCoefs() {
    aF_ = std::exp(-k_ / std::max(fr_.tauFast, 1e-5f));
    aS_ = std::exp(-k_ / std::max(fr_.tauSlow, 1e-4f));
    hairA_ = fr_.hairK > 0.f ? 1.f / (fr_.hairK * k_ + std::max(fr_.hairR, 0.f)) : 0.f;
}

// ---------------------------------------------------------------------------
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
    const int oldT = nT_, oldR = nR_, oldB = nBd_;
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
    // ---- torsional modes
    int nR = 0;
    if (d_.torsion > 0.f && d_.torsionRho > 0.f) {
        while (nR < kMaxTors && d_.f0 * d_.torsion * (float)(nR + 1) <= fLim) {
            const int i = nT + nR;
            ratio_[i] = d_.torsion * (float)(nR + 1);
            order_[i] = (float)(nR + 1);
            minv_[i] = d_.torsionRho * d_.torsion;
            ++nR;
        }
    }
    // ---- body modes (two-way bridge), hammer
    const int nB = std::max(0, std::min(br_.n, kMaxBodyCoupled));
    const int nH = hammerOn_ ? 1 : 0;
    const int oldH = hammerDof_ >= 0 ? 1 : 0;
    // keep the transverse motion; torsional / body modes / hammer restart from rest when the layout moves
    const bool sameLayout = nT == oldT && nR == oldR && nB == oldB && nH == oldH;
    for (int i = std::min(nT, oldT); i < kMaxAll; ++i) {
        if (sameLayout && i >= nT) continue;
        q_[i] = p_[i] = a_[i] = 0.f;
    }
    nT_ = nT;
    nR_ = nR;
    nBd_ = nB;
    n_ = nT + nR + nB + nH;
    hammerDof_ = nH ? nT + nR + nB : -1;
    if (nH && !sameLayout) {
        q_[hammerDof_] = -kHammerPark;
        psi0_ = psi1_ = 0.f;
        hammerEta_ = 0.f;
    }
    np_ = std::min(kMaxAll, (n_ + 3) & ~3);
    for (int i = n_; i < kMaxAll; ++i) {
        ratio_[i] = order_[i] = minv_[i] = sig_[i] = r_[i] = 0.f;
        q_[i] = p_[i] = a_[i] = A_[i] = D1_[i] = cf_[i] = brg_[i] = pk_[i] = phiExt_[i] = 0.f;
        for (auto& row : phiC_) row[i] = 0.f;
    }
    for (int i = 0; i < kMaxAll; ++i) off_[i] = false;

    // ---- string losses: sigma(w) = sigma0 + sigma1 w^2 + eta w / 2 fitted to T60 at the fundamental and at fHi
    const float w1 = kTwoPi * d_.f0 * ratio_[0];
    const float wh = kTwoPi * std::max(d_.fHi, 1.5f * d_.f0);
    const float mat1 = 0.5f * d_.eta * w1, math = 0.5f * d_.eta * wh;
    const float sLo = kLn1000 / std::max(d_.t60Lo, 1e-3f);
    const float sHi = kLn1000 / std::max(std::min(d_.t60Hi, d_.t60Lo), 1e-3f);
    float sigma1 = ((sHi - math) - (sLo - mat1)) / std::max(wh * wh - w1 * w1, 1.f);
    sigma1 = std::max(sigma1, 0.f);
    const float sigma0 = std::max(sLo - mat1 - sigma1 * w1 * w1, 0.05f);
    for (int i = 0; i < nT_; ++i) {
        const float w = kTwoPi * d_.f0 * ratio_[i];
        float s = sigma0 + sigma1 * w * w + 0.5f * d_.eta * w;
        if (i > 0) s *= 1.f + d_.jitter * hashBi(d_.seed, (uint32_t)i);
        sig_[i] = std::max(s, 0.02f);
    }
    for (int i = nT_; i < nT_ + nR_; ++i) sig_[i] = kPi * d_.f0 * ratio_[i] / d_.torsionQ;
    for (int m = 0; m < nBd_; ++m) {
        const int i = nT_ + nR_ + m;
        const float fb = clampf(br_.f[m], 10.f, 0.4f * fs_);
        ratio_[i] = fb / f0_;  // kept at the absolute body frequency in updateModeCoefs
        order_[i] = 0.f;
        sig_[i] = kPi * fb / std::max(br_.q[m], 0.5f);
    }
    if (hammerDof_ >= 0) {  // a free mass: no stiffness, no loss
        ratio_[hammerDof_] = order_[hammerDof_] = sig_[hammerDof_] = 0.f;
    }
    updateModeCoefs(true);
    updateCoupling();
    setPickup(pickX_);
    freeValid_ = false;
}

void ModalBowedString::updateModeCoefs(bool lossesToo) {
    const float k = k_;
    const float nyq = 0.45f * fs_;
    const int nS = nT_ + nR_;
    // body modes keep their absolute frequency when the string is retuned
    for (int m = 0; m < nBd_; ++m) ratio_[nS + m] = clampf(br_.f[m], 10.f, 0.4f * fs_) / f0_;
    for (int i = 0; i < n_; ++i) {
        if (!off_[i] && f0_ * ratio_[i] > nyq) {
            off_[i] = true;
            q_[i] = p_[i] = a_[i] = 0.f;
        }
    }
    if (lossesToo) {
        for (int i = 0; i < n_; ++i) {
            const float s = i < nS ? sig_[i] * extraDamp_ : sig_[i];  // body modes are not damped by the finger
            r_[i] = std::exp(-s * k);
            D1_[i] = off_[i] ? 0.f : 1.f + r_[i] * r_[i];
        }
    }
    M_ = d_.Z0 / (2.f * f0_);
    for (int m = 0; m < nBd_; ++m) minv_[nS + m] = M_ / (2.f * std::max(br_.m[m], 1e-4f));
    if (hammerDof_ >= 0) minv_[hammerDof_] = M_ / (2.f * std::max(hd_.mass, 1e-5f));
    // the bridge link holds the string near x_c almost like a second end: the vibrating length is shortened by
    // about x_c, compensated here so that the coupled string stays in tune
    const float comp = nBd_ > 0 ? 1.f - 0.95f * clampf(br_.x, 0.f, 0.2f) : 1.f;
    const float th = kPi * f0_ * k;
    const float bScale = kTwoPi * d_.Z0 * f0_;
    const float c = k * k / M_;
    for (int i = 0; i < n_; ++i) {
        if (off_[i]) { A_[i] = D1_[i] = brg_[i] = cf_[i] = 0.f; continue; }
        const float s = sinHalfPi(th * ratio_[i] * (i < nS ? comp : 1.f));
        const float r = r_[i], om = 1.f - r;
        A_[i] = -(om * om) - 4.f * r * s * s;
        const float nn = order_[i];
        brg_[i] = i < nT_ ? bScale * nn * (1.f + d_.B * nn * nn) : 0.f;
        cf_[i] = c * D1_[i] * minv_[i];
    }
    updateY();
    freeValid_ = false;
}

void ModalBowedString::updateCoupling() {
    const int nS = nT_ + nR_;
    nBow_ = std::max(1, std::min(nBow_, kMaxBowPoints));
    // bow points spread over the ribbon, each a Hann-shaped contact of width w / K
    const double w = (double)width_, sub = w / (double)nBow_;
    for (int b = 0; b < nBow_; ++b) {
        const double x = (double)beta_ + ((double)b - 0.5 * (double)(nBow_ - 1)) * sub;
        bow_[b].w = 1.f / (float)nBow_;
        float* row = phiC_[b];
        for (int i = 0; i < nS; ++i) {
            const double nn = (double)order_[i];
            row[i] = off_[i] ? 0.f : (float)(std::sin(kPiD * x * nn) * hannSpectrum(nn, sub));
        }
        for (int i = nS; i < kMaxAll; ++i) row[i] = 0.f;
    }
    // external force (exciters): the whole ribbon
    for (int i = 0; i < nS; ++i) {
        const double nn = (double)order_[i];
        phiExt_[i] = off_[i] ? 0.f : (float)(std::sin(kPiD * (double)beta_ * nn) * hannSpectrum(nn, w));
    }
    for (int i = nS; i < kMaxAll; ++i) phiExt_[i] = 0.f;
    int c = nBow_;
    fingerIdx_ = bridgeIdx_ = hammerIdx_ = -1;
    if (hammerDof_ >= 0) {
        hammerIdx_ = c++;
        float* row = phiC_[hammerIdx_];
        const double xh = clampf(hd_.x, 0.002f, 0.998f), wh = clampf(hd_.width, 0.f, 0.2f);
        for (int i = 0; i < kMaxAll; ++i) {
            if (i < nT_) row[i] = off_[i] ? 0.f : (float)(std::sin(kPiD * xh * (double)order_[i]) * hannSpectrum(order_[i], wh));
            else row[i] = i == hammerDof_ ? -1.f : 0.f;
        }
    }
    nN_ = c;
    if (finger_.on) {
        fingerIdx_ = c++;
        float* row = phiC_[fingerIdx_];
        for (int i = 0; i < kMaxAll; ++i)
            row[i] = (i < nT_ && !off_[i]) ? (float)std::sin(kPiD * (double)fingerX_ * (double)order_[i]) : 0.f;
    }
    if (nBd_ > 0) {
        bridgeIdx_ = c++;
        float* row = phiC_[bridgeIdx_];
        const double xc = clampf(br_.x, 0.002f, 0.2f);
        for (int i = 0; i < kMaxAll; ++i) {
            if (i < nT_) row[i] = off_[i] ? 0.f : (float)std::sin(kPiD * xc * (double)order_[i]);
            else if (i >= nS && i < nS + nBd_) row[i] = -1.f;  // body bridge displacement = sum of the body modes
            else row[i] = 0.f;
        }
        bridge_.on = true;
        // stiff link: well above the string's local stiffness near the bridge, T / (x_c L) = 2 Z0 f0 / x_c
        bridge_.K = br_.K > 0.f ? br_.K : 20.f * 2.f * d_.Z0 * f0_ / (float)xc;
        bridge_.R = br_.R > 0.f ? br_.R : 0.05f * bridge_.K * k_;
    } else {
        bridge_.on = false;
    }
    for (int r = c; r < kMaxContacts; ++r)
        for (int i = 0; i < kMaxAll; ++i) phiC_[r][i] = 0.f;
    nC_ = c;
    updateY();
    refreshSprings();
    freeValid_ = false;
}

void ModalBowedString::updateY() {
    const double s2k = 0.5 * (double)fs_;
    for (int c = 0; c < nC_; ++c) {
        for (int e = c; e < nC_; ++e) {
            double y = 0.0;
            for (int i = 0; i < n_; ++i) y += (double)phiC_[c][i] * phiC_[e][i] * cf_[i];
            Y_[c][e] = Y_[e][c] = (float)(y * s2k);
        }
        double ye = 0.0;
        for (int i = 0; i < n_; ++i) ye += (double)phiC_[c][i] * phiExt_[i] * cf_[i];
        Yext_[c] = (float)(ye * s2k);
    }
    double yb = 0.0;
    for (int c = 0; c < nBow_; ++c)
        for (int e = 0; e < nBow_; ++e) yb += (double)bow_[c].w * bow_[e].w * Y_[c][e];
    Ybow_ = (float)yb;
    updateReduced();
}

void ModalBowedString::updateReduced() {
    // spring contacts (finger, bridge) have a constant impedance: eliminate them once per block
    nSpr_ = 0;
    if (fingerIdx_ >= 0) { sprIdx_[nSpr_] = fingerIdx_; sprZ_[nSpr_] = finger_.K * k_ + finger_.R; ++nSpr_; }
    if (bridgeIdx_ >= 0) { sprIdx_[nSpr_] = bridgeIdx_; sprZ_[nSpr_] = bridge_.K * k_ + bridge_.R; ++nSpr_; }
    for (int sI = 0; sI < nSpr_; ++sI) sprZ_[sI] = std::max(sprZ_[sI], 1e-9f);
    // W = (Y_SS + diag(1/Z_S))^-1
    float S[2][2] = {{0.f, 0.f}, {0.f, 0.f}};
    for (int a = 0; a < nSpr_; ++a)
        for (int b = 0; b < nSpr_; ++b) S[a][b] = Y_[sprIdx_[a]][sprIdx_[b]] + (a == b ? 1.f / sprZ_[a] : 0.f);
    if (nSpr_ == 1) {
        Wss_[0][0] = 1.f / S[0][0];
    } else if (nSpr_ == 2) {
        const float det = std::max(S[0][0] * S[1][1] - S[0][1] * S[1][0], 1e-30f);
        Wss_[0][0] = S[1][1] / det; Wss_[1][1] = S[0][0] / det;
        Wss_[0][1] = -S[0][1] / det; Wss_[1][0] = -S[1][0] / det;
    }
    for (int b = 0; b < nN_; ++b) {
        for (int sI = 0; sI < nSpr_; ++sI) {
            float t = 0.f;
            for (int s2 = 0; s2 < nSpr_; ++s2) t += Y_[b][sprIdx_[s2]] * Wss_[s2][sI];
            Tbs_[b][sI] = t;
        }
        for (int e = 0; e < nN_; ++e) {
            float y = Y_[b][e];
            for (int sI = 0; sI < nSpr_; ++sI) y -= Tbs_[b][sI] * Y_[sprIdx_[sI]][e];
            Yr_[b][e] = y;
        }
    }
}

void ModalBowedString::refreshSprings() {
    // spring contacts store their displacement; recompute it from the modal state when the coupling moved
    auto disp = [&](int c, float& u0, float& u1) {
        double s1 = 0.0, s0 = 0.0;
        for (int i = 0; i < n_; ++i) {
            s1 += (double)phiC_[c][i] * q_[i];
            s0 += (double)phiC_[c][i] * (q_[i] - p_[i]);
        }
        u1 = (float)s1;
        u0 = (float)s0;
    };
    if (fingerIdx_ >= 0) disp(fingerIdx_, finger_.u0, finger_.u1);
    if (bridgeIdx_ >= 0) disp(bridgeIdx_, bridge_.u0, bridge_.u1);
    if (hammerIdx_ >= 0) disp(hammerIdx_, uh0_, uh1_);
}

void ModalBowedString::setBow(float beta, float widthRel, int points) {
    beta = clampf(beta, 0.002f, 0.5f);
    widthRel = clampf(widthRel, 0.f, std::min(1.6f * beta, 0.2f));
    points = std::max(1, std::min(points, kMaxBowPoints));
    if (std::fabs(beta - beta_) < 1e-6f && std::fabs(widthRel - width_) < 1e-6f && points == nBow_) return;
    if (points != nBow_) {
        // a new split of the ribbon: every point restarts from the centre point's state, force shared out
        const Bow ref = bow_[nBow_ / 2];
        const float sc = (float)nBow_ / (float)points;
        for (Bow& b : bow_) {
            b = ref;
            b.fPrev = ref.fPrev * sc;
            b.y0 = ref.y0 * sc;
            b.y1 = ref.y1 * sc;
        }
    }
    beta_ = beta;
    width_ = widthRel;
    nBow_ = points;
    updateCoupling();
}

void ModalBowedString::setFinger(bool on, float xRel, float K, float R) {
    xRel = clampf(xRel, 0.005f, 0.995f);
    K = std::max(K, 0.f);
    R = std::max(R, 0.f);
    if (on == finger_.on && (!on || (std::fabs(xRel - fingerX_) < 1e-6f && K == finger_.K && R == finger_.R))) return;
    const bool moved = on != finger_.on || std::fabs(xRel - fingerX_) >= 1e-6f;
    finger_.on = on;
    finger_.K = K;
    finger_.R = R;
    fingerX_ = xRel;
    if (moved) updateCoupling();
    else updateReduced();
}

void ModalBowedString::setBridge(const BridgeCoupling& b) {
    br_ = b;
    br_.n = std::max(0, std::min(b.n, kMaxBodyCoupled));
    design(d_);
}

void ModalBowedString::setHammer(bool on, const HammerDesign& h) {
    const bool layout = on != hammerOn_;
    const bool where = std::fabs(h.x - hd_.x) > 1e-6f || std::fabs(h.width - hd_.width) > 1e-6f;
    const bool mass = h.mass != hd_.mass;
    hd_ = h;
    hd_.p = clampf(h.p, 1.f, 4.f);
    hd_.K = std::max(h.K, 0.f);
    hd_.lambda = std::max(h.lambda, 0.f);
    hammerG_ = std::sqrt(2.f * hd_.K / (hd_.p + 1.f)) * 0.5f * (hd_.p + 1.f);
    hammerOn_ = on;
    if (layout) design(d_);
    else if (on && where) updateCoupling();
    else if (on && mass) updateModeCoefs(false);
}

void ModalBowedString::strike(float velocity, float gap) {
    if (hammerDof_ < 0 || hammerIdx_ < 0) return;
    const int h = hammerDof_;
    const float* row = phiC_[hammerIdx_];
    double us = 0.0, us0 = 0.0;
    for (int i = 0; i < nT_; ++i) {
        us += (double)row[i] * q_[i];
        us0 += (double)row[i] * (q_[i] - p_[i]);
    }
    // hammer at us - gap, moving up at `velocity`: q^n - q^{n-1} = v k
    const float step = velocity * k_;
    q_[h] = (float)us - std::max(gap, 0.f);
    p_[h] = step;
    uh1_ = (float)us - q_[h];
    uh0_ = (float)us0 - (q_[h] - step);
    psi0_ = psi1_ = 0.f;
    hammerEta_ = -uh1_;
    freeValid_ = false;
}

void ModalBowedString::setPickup(float xRel) {
    pickX_ = clampf(xRel, 0.001f, 0.5f);
    const float g = 0.5f * fs_;
    for (int i = 0; i < kMaxAll; ++i)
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
    for (int c = 0; c < kMaxContacts; ++c) dot_[c] = 0.f;
    for (int i = 0; i < np_; ++i) a_[i] = A_[i] * q_[i] + D1_[i] * p_[i];
    for (int c = 0; c < nC_; ++c) {
        double s = 0.0;
        for (int i = 0; i < np_; ++i) s += (double)phiC_[c][i] * a_[i];
        dot_[c] = (float)s;
    }
    freeValid_ = true;
}

bool ModalBowedString::finite() const {
    float s = 0.f;
    for (int i = 0; i < np_; ++i) s += q_[i] + p_[i];
    for (int b = 0; b < nBow_; ++b) s += bow_[b].y1 + bow_[b].thF + bow_[b].fPrev;
    s += finger_.u1 + bridge_.u1 + psi1_ + uh1_;
    return std::isfinite(s);
}

float ModalBowedString::frictionForce() const {
    float f = 0.f;
    for (int b = 0; b < nBow_; ++b) f += bow_[b].fPrev;
    return f;
}

double ModalBowedString::energy() const {
    double h = 0.0;
    for (int i = 0; i < n_; ++i) {
        if (off_[i] || D1_[i] <= 0.f) continue;
        const double q1 = q_[i], p = p_[i], q0 = q1 - p;
        h += (p * p - 2.0 * (double)A_[i] / (double)D1_[i] * q1 * q0) / (double)minv_[i];
    }
    double e = h * (double)M_ * 0.25 * (double)fs_ * (double)fs_;
    if (fr_.hairK > 0.f)
        for (int b = 0; b < nBow_; ++b) e += 0.25 * fr_.hairK * ((double)bow_[b].y1 * bow_[b].y1 + (double)bow_[b].y0 * bow_[b].y0);
    if (fingerIdx_ >= 0) e += 0.25 * finger_.K * ((double)finger_.u1 * finger_.u1 + (double)finger_.u0 * finger_.u0);
    if (bridgeIdx_ >= 0) e += 0.25 * bridge_.K * ((double)bridge_.u1 * bridge_.u1 + (double)bridge_.u0 * bridge_.u0);
    if (hammerIdx_ >= 0) e += 0.25 * ((double)psi1_ * psi1_ + (double)psi0_ * psi0_);
    return e;
}

// ---------------------------------------------------------------------------
#if defined(__GNUC__) || defined(__clang__)
// GCC / Clang / Emscripten vector extension (SSE, NEON or wasm SIMD128): left to the auto-vectoriser, the fused
// update + reductions were 2-4x slower at -O3 with some compilers (outer-loop interleaving).
typedef float V4 __attribute__((vector_size(16)));
static inline V4 ld4(const float* x) { V4 v; std::memcpy(&v, x, sizeof v); return v; }
static inline void st4(float* x, V4 v) { std::memcpy(x, &v, sizeof v); }
static inline float hsum(V4 v) { return (v[0] + v[2]) + (v[1] + v[3]); }
static inline V4 splat(float x) { const V4 v = {x, x, x, x}; return v; }

template <int C, bool kPick>
inline float ModalBowedString::modalStep(int np, const float* f, float* dot, float& pickOut) {
    // q^{n+1} = q^n + p^{n+1},  p^{n+1} = a^n - p^n - cf sum_c Phi_c f_c,  a^{n+1} = A q^{n+1} + (1 + r^2) p^{n+1}
    V4 fv[C], acc[C];
    for (int c = 0; c < C; ++c) { fv[c] = splat(f[c]); acc[c] = splat(0.f); }
    V4 accB = splat(0.f), accP = splat(0.f);
    for (int m = 0; m < np; m += 4) {
        V4 g = ld4(phiC_[0] + m) * fv[0];
        for (int c = 1; c < C; ++c) g += ld4(phiC_[c] + m) * fv[c];
        const V4 pOld = ld4(p_ + m);
        const V4 pn = ld4(a_ + m) - pOld - ld4(cf_ + m) * g;
        const V4 qn = ld4(q_ + m) + pn;
        st4(q_ + m, qn);
        st4(p_ + m, pn);
        const V4 an = ld4(A_ + m) * qn + ld4(D1_ + m) * pn;
        st4(a_ + m, an);
        for (int c = 0; c < C; ++c) acc[c] += ld4(phiC_[c] + m) * an;
        accB += ld4(brg_ + m) * qn;
        if (kPick) accP += ld4(pk_ + m) * (pn + pOld);
    }
    for (int c = 0; c < C; ++c) dot[c] = hsum(acc[c]);
    if (kPick) pickOut = hsum(accP);
    return hsum(accB);
}
#else
template <int C, bool kPick>
inline float ModalBowedString::modalStep(int np, const float* f, float* dot, float& pickOut) {
    float acc[C][4] = {}, accB[4] = {}, accP[4] = {};
    for (int i = 0; i < np; i += 4) {
        for (int l = 0; l < 4; ++l) {
            const int m = i + l;
            float g = 0.f;
            for (int c = 0; c < C; ++c) g += phiC_[c][m] * f[c];
            const float pOld = p_[m];
            const float pn = a_[m] - pOld - cf_[m] * g;
            const float qn = q_[m] + pn;
            q_[m] = qn;
            p_[m] = pn;
            const float an = A_[m] * qn + D1_[m] * pn;
            a_[m] = an;
            for (int c = 0; c < C; ++c) acc[c][l] += phiC_[c][m] * an;
            accB[l] += brg_[m] * qn;
            if (kPick) accP[l] += pk_[m] * (pn + pOld);
        }
    }
    for (int c = 0; c < C; ++c) dot[c] = (acc[c][0] + acc[c][2]) + (acc[c][1] + acc[c][3]);
    if (kPick) pickOut = (accP[0] + accP[2]) + (accP[1] + accP[3]);
    return (accB[0] + accB[2]) + (accB[1] + accB[3]);
}
#endif

void ModalBowedString::process(const float* vB, const float* fB, const float* nz, float* bridge, float* pickup, int n,
                               const float* ext) {
    if (!freeValid_) refreshFree();
    // the spring contacts integrate their displacement from the contact velocity; re-anchor it on the modal state
    // once per block so that rounding (or a mode switched off) never leaves a static force behind
    refreshSprings();
    // a hammer that has left the string and flies away is caught (its kinetic energy removed)
    if (hammerDof_ >= 0 && hammerEta_ < 0.f && uh1_ > 0.004f && uh1_ > uh0_) {
        const int h = hammerDof_;
        p_[h] = 0.f;
        dot_[hammerIdx_] += a_[h];  // phi = -1 on the hammer's degree of freedom
        a_[h] = 0.f;
        q_[h] -= 0.02f;  // and parked well away from the vibrating string (no potential energy: free to move)
        uh1_ += 0.02f;
        uh0_ = uh1_;
    }
    const int np = np_;
    const int nb = nBow_, nc = nC_, nN = nN_, hI = hammerIdx_;
    // the external force rides as one more (known) column of the modal step
    const bool hasExt = ext != nullptr;
    if (hasExt) for (int i = 0; i < kMaxAll; ++i) phiC_[nc][i] = phiExt_[i];
    const float inv2k = 0.5f * fs_;
    const float k = k_;
    const float lam = fr_.soften;
    const float v0 = std::max(fr_.v0, 1e-4f);
    const float ieps = 1.f / std::max(fr_.eps, 1e-7f);
    const float muS0 = fr_.muS, muD0 = std::min(fr_.muD, fr_.muS);
    const float aF = aF_, aS = aS_;
    const float gF = (1.f - aF) * (1.f - fr_.slowShare) / std::max(fr_.pRef, 1e-9f);
    const float gS = (1.f - aS) * fr_.slowShare / std::max(fr_.pRef, 1e-9f);
    const float ha = hairA_, hk = std::max(fr_.hairK, 0.f);
    double clock = clock_;
    float peak = 0.f;

    float f[kMaxContacts + 1], Z[kMaxContacts], f0[kMaxContacts], Zf[kMaxBowPoints], vf[kMaxContacts];
    const float hp = 0.5f * (hd_.p - 1.f), hK = hd_.K, hL = hd_.lambda, hG = hammerG_;

    for (int j = 0; j < n; ++j) {
        const float vb = vB[j];
        const float FB = fB[j] > 0.f ? fB[j] : 0.f;
        const float e = hasExt ? ext[j] : 0.f;
        for (int c = 0; c < nc; ++c) vf[c] = dot_[c] * inv2k - Yext_[c] * e;

        // ---- spring contacts (finger, bridge): constant impedance Z = K k + R, f0 = K u^{n-1}; they are eliminated
        // in closed form (Schur complement precomputed per block), so the bow sees a reduced admittance Yr and a
        // corrected free velocity, and their forces follow as  f_S = W (r_S - Y_Sb f_b)
        float rS[2] = {0.f, 0.f};
        for (int sI = 0; sI < nSpr_; ++sI) {
            const int c = sprIdx_[sI];
            const Spring& Sp = sI == 0 && fingerIdx_ >= 0 ? finger_ : bridge_;
            Z[c] = sprZ_[sI];
            f0[c] = Sp.K * Sp.u0;
            rS[sI] = vf[c] + f0[c] / Z[c];
        }
        float vfb[kMaxBowPoints + 1];
        for (int b = 0; b < nN; ++b) {
            float v = vf[b];
            for (int sI = 0; sI < nSpr_; ++sI) v -= Tbs_[b][sI] * rS[sI];
            vfb[b] = v;
        }
        // ---- bow points
        const float noise = std::max(1.f + (nz ? nz[j] : 0.f), 0.05f);
        if (released_) relGain_ = relGain_ * relDecay_ < 1e-4f ? 0.f : relGain_ * relDecay_;  // the grip fades
        float muSb[kMaxBowPoints], muDb[kMaxBowPoints], Fb[kMaxBowPoints], hsb[kMaxBowPoints];
        for (int b = 0; b < nb; ++b) {
            Bow& B = bow_[b];
            Fb[b] = FB * B.w * relGain_;
            const float th = B.thF + B.thS;
            const float sc = (1.f - lam * th / (1.f + th)) * noise;
            muSb[b] = muS0 * sc;
            muDb[b] = muD0 * sc;
            hsb[b] = ha * hk * B.y0;
        }
        float onsetFrac = 0.f;
        // hysteresis rule + exact slip root of the quadratic  s + c mu(s) = |v|  (hyperbolic friction law) for
        // point b with admittance Ye (every other contact reacting) and relative free velocity vfe
        auto decide = [&](int b, float Ye, float vfe, float fStick) {
            Bow& B = bow_[b];
            const float Ys = Ye + ha;
            const float c = Ys * Fb[b];
            const float w = std::fabs(vfe);
            const float muS = muSb[b], muD = muDb[b];
            bool nowStick = false;
            float m = 1.f;
            if (B.stick) {
                m = std::fabs(0.5f * (fStick + B.fPrev)) - Fb[b] * muS;
                nowStick = m <= 0.f;
            }
            float psi = muS * ieps;
            if (!nowStick) {
                const float A1 = v0 + c * muD - w;
                const float D = A1 * A1 - 4.f * v0 * (c * muS - w);
                const float sl = D >= 0.f ? 0.5f * (std::sqrt(D) - A1) : -1.f;
                if (sl > 1e-7f) {
                    psi = (muD + (muS - muD) * v0 / (v0 + sl)) / sl;
                    B.vrelPred = vfe >= 0.f ? sl : -sl;
                    if (B.stick) onsetFrac = B.margin < 0.f ? clampf(-B.margin / (m - B.margin), 0.f, 1.f) : 0.f;
                    B.stick = false;
                    B.margin = 1.f;
                    B.psi = psi;
                } else {
                    nowStick = true;  // no slip branch: (re)capture
                }
            }
            if (nowStick) {
                B.margin = B.stick ? m : -1.f;
                B.stick = true;
                psi = muS * ieps;
            }
            Zf[b] = Fb[b] * psi;
            Z[b] = Zf[b] / (1.f + Zf[b] * ha);
            f0[b] = Z[b] * (hsb[b] - vb);
        };
        // ---- hammer: quadratised contact energy, linear in the contact velocity (Z = k g^2 + Hunt-Crossley damping)
        float gH = 0.f;
        bool hammerActive = false;
        if (hI >= 0) {
            const float eta = -uh1_;
            hammerEta_ = eta;
            if (eta > 0.f) {
                gH = hG * std::pow(eta, hp);
                Z[hI] = k * gH * gH + hL * hK * std::pow(eta, hd_.p);
                f0[hI] = -gH * psi0_;
                hammerActive = Z[hI] > 0.f;
            }
            if (!hammerActive) {
                Z[hI] = f0[hI] = 0.f;
                if (uh0_ > 0.f) psi0_ = psi1_ = 0.f;  // separated: no stored contact energy left
            }
        }
        if (hammerActive) {
            // bow points (if any) and the hammer together: stage 1 with the bow's previous laws, decisions, stage 2
            bool bowOn = false;
            for (int b = 0; b < nb; ++b) {
                Bow& B = bow_[b];
                if (Fb[b] <= 0.f) {
                    Z[b] = f0[b] = Zf[b] = 0.f;
                    B.stick = false;
                    B.margin = 1.f;
                    continue;
                }
                bowOn = true;
                Zf[b] = Fb[b] * (B.stick ? muSb[b] * ieps : B.psi);
                Z[b] = Zf[b] / (1.f + Zf[b] * ha);
                f0[b] = Z[b] * (hsb[b] - vb);
            }
            Solver S1;
            S1.factor(Yr_, Z, nN);
            S1.solve(vfb, Z, f0, f);
            if (bowOn) {
                for (int b = 0; b < nb; ++b) {
                    if (Fb[b] <= 0.f) continue;
                    const float Ye = std::max(1.f / S1.inverseDiag(b) - 1.f / Z[b], 0.f);
                    const float vc = (f[b] - f0[b]) / Z[b];
                    decide(b, Ye, vc + Ye * f[b] - vb + hsb[b], f[b]);
                }
                Solver S2;
                S2.factor(Yr_, Z, nN);
                S2.solve(vfb, Z, f0, f);
            }
        } else if (nb == 1) {
            // one contact point: everything is scalar
            Bow& B = bow_[0];
            if (Fb[0] <= 0.f) {
                Z[0] = f0[0] = Zf[0] = f[0] = 0.f;
                B.stick = false;
                B.margin = 1.f;
            } else {
                const float Ye = Yr_[0][0];
                const float vfe = vfb[0] - vb + hsb[0];
                decide(0, Ye, vfe, vfe / (Ye + ha));
                f[0] = (vfb[0] + f0[0] / Z[0]) / (Ye + 1.f / Z[0]);
            }
        } else {
            // stage 1: every point on its previous law; stage 2: per point (Schur complement admittance
            // Y_eff = 1/[S^-1]_kk - 1/Z_k, free relative velocity, decision); stage 3: final solve
            for (int b = 0; b < nb; ++b) {
                Bow& B = bow_[b];
                if (Fb[b] <= 0.f) {
                    Z[b] = f0[b] = Zf[b] = 0.f;
                    B.stick = false;
                    B.margin = 1.f;
                    continue;
                }
                Zf[b] = Fb[b] * (B.stick ? muSb[b] * ieps : B.psi);
                Z[b] = Zf[b] / (1.f + Zf[b] * ha);
                f0[b] = Z[b] * (hsb[b] - vb);
            }
            Solver S1;
            S1.factor(Yr_, Z, nb);
            S1.solve(vfb, Z, f0, f);
            for (int b = 0; b < nb; ++b) {
                if (Fb[b] <= 0.f) continue;
                const float Ye = std::max(1.f / S1.inverseDiag(b) - 1.f / Z[b], 0.f);
                const float vc = (f[b] - f0[b]) / Z[b];
                decide(b, Ye, vc + Ye * f[b] - vb + hsb[b], f[b]);
            }
            Solver S2;
            S2.factor(Yr_, Z, nb);
            S2.solve(vfb, Z, f0, f);
        }
        if (hI >= 0 && !hammerActive) f[hI] = 0.f;
        // the bow slips when the ribbon as a whole slides (force-weighted relative velocity beyond 2 |v_B|,
        // recapture below |v_B| / 2): partial slips of edge points during the stick phase are not bow slips
        if (FB > 0.f) {
            float vr = 0.f;
            for (int b = 0; b < nb; ++b) vr += bow_[b].w * (bow_[b].stick ? 0.f : bow_[b].vrelPred);
            const float av = std::fabs(vb) + 1e-4f;
            const bool sl = bowSlip_ ? std::fabs(vr) > 0.5f * av : std::fabs(vr) > 2.f * av;
            if (sl && !bowSlip_) {
                if (releaseOnSlip_) released_ = true;  // pluck: the finger / plectrum lets go
                const double onset = clock + (double)j - 1.0 + (double)onsetFrac;
                if (lastOnset_ >= 0.0) slipIv_[(slips_ + 1) & (kSlipRing - 1)] = (float)(onset - lastOnset_);
                lastOnset_ = onset;
                ++slips_;
            }
            bowSlip_ = sl;
        } else {
            bowSlip_ = false;
        }
        // spring forces from the bow forces
        if (nSpr_ > 0) {
            float t[2];
            for (int sI = 0; sI < nSpr_; ++sI) {
                float v = rS[sI];
                for (int b = 0; b < nN; ++b) v -= Y_[sprIdx_[sI]][b] * f[b];
                t[sI] = v;
            }
            for (int sI = 0; sI < nSpr_; ++sI) {
                float v = 0.f;
                for (int s2 = 0; s2 < nSpr_; ++s2) v += Wss_[sI][s2] * t[s2];
                f[sprIdx_[sI]] = v;
            }
        }

        // ---- contact states
        for (int b = 0; b < nb; ++b) {
            Bow& B = bow_[b];
            if (Z[b] <= 0.f) {
                B.y0 *= 0.999f;  // the lifted hair relaxes (its energy only decreases)
                B.y1 *= 0.999f;
                B.vrel = 0.f;
                B.fPrev = 0.f;
                B.thF *= aF;
                B.thS *= aS;
                continue;
            }
            B.vrel = Zf[b] > 0.f ? f[b] / Zf[b] : 0.f;
            const float wv = ha * (f[b] - hk * B.y0);
            const float yn = B.y0 + 2.f * k * wv;
            B.y0 = B.y1;
            B.y1 = yn;
            const float P = std::fabs(f[b] * B.vrel);
            B.thF = aF * B.thF + gF * P;
            B.thS = aS * B.thS + gS * P;
            B.fPrev = f[b];
        }
        if (fingerIdx_ >= 0) {
            const float v = (f[fingerIdx_] - f0[fingerIdx_]) / Z[fingerIdx_];
            const float un = finger_.u0 + 2.f * k * v;
            finger_.u0 = finger_.u1;
            finger_.u1 = un;
            finger_.fPrev = f[fingerIdx_];
        }
        if (bridgeIdx_ >= 0) {
            const float v = (f[bridgeIdx_] - f0[bridgeIdx_]) / Z[bridgeIdx_];
            const float un = bridge_.u0 + 2.f * k * v;
            bridge_.u0 = bridge_.u1;
            bridge_.u1 = un;
            bridge_.fPrev = f[bridgeIdx_];
        }
        if (hI >= 0) {
            // contact velocity: from the law while in contact, else the free velocity less the other contacts' effect
            float v;
            if (hammerActive) {
                v = (f[hI] - f0[hI]) / Z[hI];
            } else {
                v = vf[hI];
                for (int c = 0; c < nc; ++c) v -= Y_[hI][c] * f[c];
            }
            const float pn = std::max(psi0_ - 2.f * k * gH * v, 0.f);
            psi0_ = psi1_;
            psi1_ = pn;
            const float un = uh0_ + 2.f * k * v;
            uh0_ = uh1_;
            uh1_ = un;
        }

        // ---- modal step (external force as an extra known column)
        int C = nc;
        if (hasExt) f[C++] = e;
        float br, pkv = 0.f;
        float* dt = dot_;
        float dummy[kMaxContacts + 1];
        float* dd = hasExt ? dummy : dt;
        switch ((C << 1) | (pickup ? 1 : 0)) {
#define FRICTION_STEP(N)                                                     \
    case (N << 1): br = modalStep<N, false>(np, f, dd, pkv); break;         \
    case ((N << 1) | 1): br = modalStep<N, true>(np, f, dd, pkv); break;
            FRICTION_STEP(1) FRICTION_STEP(2) FRICTION_STEP(3) FRICTION_STEP(4)
            FRICTION_STEP(5) FRICTION_STEP(6) FRICTION_STEP(7) FRICTION_STEP(8) FRICTION_STEP(9)
#undef FRICTION_STEP
            default: br = 0.f; break;
        }
        if (hasExt) for (int c = 0; c < nc; ++c) dt[c] = dd[c];
        // the force on the bridge: the string's end force plus the coupling spring's force on the body (with the
        // stiff coupling near the end, the spring carries most of it)
        if (bridgeIdx_ >= 0) br += f[bridgeIdx_];
        bridge[j] = br;
        if (pickup) pickup[j] = pkv;
        peak = std::max(peak, std::fabs(br));
    }
    if (hasExt) for (int i = 0; i < kMaxAll; ++i) phiC_[nc][i] = 0.f;
    // denormal hygiene (WebAssembly has no FTZ)
    for (int i = 0; i < np; ++i) {
        if (std::fabs(q_[i]) < 1e-30f) q_[i] = 0.f;
        if (std::fabs(p_[i]) < 1e-30f) p_[i] = 0.f;
    }
    for (int b = 0; b < nb; ++b) {
        bow_[b].y0 = flushDenorm(bow_[b].y0);
        bow_[b].y1 = flushDenorm(bow_[b].y1);
        bow_[b].thF = flushDenorm(bow_[b].thF);
        bow_[b].thS = flushDenorm(bow_[b].thS);
    }
    finger_.u0 = flushDenorm(finger_.u0); finger_.u1 = flushDenorm(finger_.u1);
    bridge_.u0 = flushDenorm(bridge_.u0); bridge_.u1 = flushDenorm(bridge_.u1);
    clock_ = clock + (double)n;
    level_ = std::max(peak, level_ * 0.9f);
}

}  // namespace friction
}  // namespace pnb
