// Penombre — "Resonators": one sounding object in modal form. See ResonatorVoice.h.
#include "ResonatorVoice.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace pnb {
namespace resonators {

namespace {

inline float hsum8(const float* a) { return ((a[0] + a[4]) + (a[1] + a[5])) + ((a[2] + a[6]) + (a[3] + a[7])); }

/// Dot product over a padded mode array (8 independent lanes: vectorised without reassociation).
inline float dot(const float* __restrict a, const float* __restrict b, int n) {
    float acc[kLanes] = {0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f};
    for (int i = 0; i < n; i += kLanes)
        for (int j = 0; j < kLanes; ++j) acc[j] += a[i + j] * b[i + j];
    return hsum8(acc);
}

/// Friction at a sliding contact (closed form, stick / slip hysteresis), as in strings/Waveguide.cpp:
/// v = vh + Ytot f; stick while |f needed| <= Fe muS; slip speed u = larger root of u + c mu(u) = |vh - vb|.
inline float frictionSolve(float vh, float vb, float Fe, float Zt, float Ytot, float muS, float muD, float v0, bool& stuck,
                           float& power) {
    power = 0.f;
    if (Fe <= 1e-7f) { stuck = false; return 0.f; }
    const float dvh = vh - vb;
    const float fs = -dvh * Zt;
    if (stuck && std::fabs(fs) <= Fe * muS) return fs;
    const float a = std::fabs(dvh);
    const float c = Ytot * Fe;
    const float B = a - v0 - c * muD;
    const float C = v0 * (a - c * muS);
    const float disc = B * B + 4.f * C;
    if (disc >= 0.f && (C > 0.f || B > 0.f)) {
        const float u = 0.5f * (B + std::sqrt(disc));
        if (u > 0.f) {
            const float mag = Fe * (muD + (muS - muD) * v0 / (v0 + u));
            stuck = false;
            power = mag * u;
            return dvh > 0.f ? -mag : mag;
        }
    }
    stuck = true;
    return fs;
}

/// Solves M x = b for a small symmetric positive-definite M (n <= kMaxStress), in place (Gaussian elimination).
inline void solveSmall(float M[kMaxStress][kMaxStress], float* b, int n) {
    for (int i = 0; i < n; ++i) {
        const float inv = 1.f / M[i][i];
        for (int r = i + 1; r < n; ++r) {
            const float f = M[r][i] * inv;
            if (f == 0.f) continue;
            for (int c = i; c < n; ++c) M[r][c] -= f * M[i][c];
            b[r] -= f * b[i];
        }
    }
    for (int i = n - 1; i >= 0; --i) {
        float s = b[i];
        for (int c = i + 1; c < n; ++c) s -= M[i][c] * b[c];
        b[i] = s / M[i][i];
    }
}

}  // namespace

void ResonatorVoice::prepare(float fs) {
    fs_ = fs;
    k_ = 1.f / fs;
    reset();
}

void ResonatorVoice::reset() {
    std::memset(q_, 0, sizeof q_);
    std::memset(p_, 0, sizeof p_);
    std::memset(pf_, 0, sizeof pf_);
    for (int s = 0; s < kMaxStress; ++s) psi_[s] = 0.f;
    for (int b = 0; b < kMaxBands; ++b) { bandE_[b] = 0.f; bandAmp_[b] = 0.f; pendingE_[b] = 0.f; }
    for (int f = 0; f < 2 * kMaxBands; ++f) { bIc1_[f] = bIc2_[f] = bAmp_[f] = 0.f; }
    n_ = nPad_ = 0;
    contact_ = false;
    rubOn_ = false;
    rubF_ = rubV_ = rubFT_ = rubVT_ = 0.f;
    nlOn_ = false;
    active_ = fading_ = false;
    level_ = 0.f;
    damp_ = dampTarget_ = 0.f;
}

// -----------------------------------------------------------------------------------------------------------------
void ResonatorVoice::start(const VoiceSetup& s, bool keepMotion) {
    const bool keep = keepMotion && active_ && !fading_ && s.n == n_;
    if (!keep) {
        std::memset(q_, 0, sizeof q_);
        std::memset(p_, 0, sizeof p_);
        for (int b = 0; b < kMaxBands; ++b) { bandE_[b] = 0.f; bandAmp_[b] = 0.f; }
        for (int f = 0; f < 2 * kMaxBands; ++f) { bIc1_[f] = bIc2_[f] = bAmp_[f] = 0.f; }
        rubV_ = rubF_ = 0.f;
        hy_ = 0.f;
        stuck_ = false;
        theta_ = s.rubAngle;
        rot_ = 0.f;
        grainLp_ = roughLp_ = 0.f;
        damp_ = 0.f;
    }
    dampTarget_ = 0.f;  // a re-struck object is free again
    n_ = std::min(s.n, kMaxModes);
    nPad_ = (n_ + kLanes - 1) & ~(kLanes - 1);
    const float nyq = 0.47f * fs_;
    gain_ = s.gain;
    for (int i = 0; i < n_; ++i) {
        const bool audible = s.f[i] < nyq;
        w0_[i] = kTwoPi * std::min(s.f[i], nyq);
        sig0_[i] = 6.9078f / std::max(s.t60[i], 1e-3f);
        mass_[i] = std::max(s.mass[i], 1e-9f);
        phiS_[i] = audible ? s.phiS[i] : 0.f;
        oL_[i] = audible ? s.oL[i] * gain_ : 0.f;
        oR_[i] = audible ? s.oR[i] * gain_ : 0.f;
        rad_[i] = audible ? s.rad[i] * gain_ : 0.f;
        order_[i] = s.order[i];
        axis_[i] = s.axis[i];
        axC_[i] = std::cos((float)s.order[i] * s.axis[i]);
        axS_[i] = std::sin((float)s.order[i] * s.axis[i]);
        rubPhi_[i] = audible ? s.rubPhi[i] : 0.f;
        glideW_[i] = s.glideW[i];
        dampW_[i] = s.dampW[i];
    }
    for (int i = n_; i < kMaxModes; ++i) {
        q_[i] = p_[i] = 0.f;
        w0_[i] = w_[i] = 0.f;
        sig0_[i] = 0.f;
        mass_[i] = 1.f;
        phiS_[i] = oL_[i] = oR_[i] = rad_[i] = rubPhi_[i] = glideW_[i] = dampW_[i] = 0.f;
        order_[i] = 0;
        axis_[i] = axC_[i] = axS_[i] = 0.f;
        a2_[i] = A_[i] = b_[i] = bS_[i] = pc_[i] = pr_[i] = bc_[i] = br_[i] = pf_[i] = 0.f;
        for (int st = 0; st < kMaxStress; ++st) u_[st][i] = bu_[st][i] = 0.f;
    }
    // nonlinear plate
    nS_ = std::min(s.nStress, kMaxStress);
    nlC_ = s.nlC;
    invH2_ = 1.f / std::max(s.thick * s.thick, 1e-12f);
    for (int st = 0; st < kMaxStress; ++st)
        for (int i = 0; i < n_; ++i) u_[st][i] = st < nS_ ? s.u[st][i] : 0.f;
    if (nS_ <= 0 || nlC_ <= 0.f) nS_ = 0;
    nlOn_ = false;
    nlPeak_ = 0.f;
    for (int st = 0; st < kMaxStress; ++st) psi_[st] = 0.f;
    // glide
    glideSemis_ = s.glideSemis;
    glideInvE_ = 1.f / std::max(s.glideERef, 1e-20f);
    glideOn_ = std::fabs(glideSemis_) > 1e-4f;
    if (!keep) { glideNow_ = 0.f; glideApplied_ = 0.f; }
    glideCount_ = 0;
    decayApplied_ = -1.f;
    coefs(true);
    // strike
    contact_ = s.strike;
    if (contact_) {
        hm_ = std::max(s.hMass, 1e-4f);
        K_ = std::max(s.K, 1.f);
        pw_ = clampf(s.p, 1.f, 4.f);
        lam_ = std::max(s.lambda, 0.f);
        rough_ = s.roughness;
        vStrike_ = std::max(s.speed, 0.f);
        wait_ = std::max(s.delay, 0);
        arrived_ = false;
        cCount_ = sepCount_ = 0;
        psiC_ = 0.f;
        cTime_ = cPeak_ = 0.f;
        y0_ = y1_ = etaPrev_ = 0.f;
        Ac_ = k_ * k_ / hm_ + dot(bS_, phiS_, nPad_);
    }
    // rub
    rubKind_ = s.rubKind;
    radius_ = std::max(s.radius, 0.005f);
    muS_ = s.muS; muD_ = s.muD; v0_ = std::max(s.v0, 1e-4f);
    sK_ = s.serialK; sR_ = std::max(s.serialR, 1e-3f);
    chK_ = s.chatterK;
    grain_ = s.grain;
    rubAtt_ = std::max(s.rubAttack, 0.01f);
    rubDelay_ = s.rubDelay;
    rubOn_ = false;
    rubVT_ = rubFT_ = 0.f;
    spin_ = s.spin;
    micL_ = s.micL;
    micR_ = s.micR;
    rubPow_ = 0.f;
    chatter_ = 0;
    inContactR_ = true;
    geoCount_ = 0;
    if (rubKind_ != kRubNone) rubGeometry(rubKind_ == kRubSpin ? theta_ - rot_ : theta_);
    if (rubKind_ == kRubSpin) micGeometry(rot_);
    // statistical bands
    nBands_ = 0;
    for (int b = 0; b < std::min(s.nBands, kMaxBands); ++b) {
        if (s.bandF[b] > 0.45f * fs_) break;
        for (int ch = 0; ch < 2; ++ch) {
            Svf f;
            f.set(s.bandF[b] * (ch ? 1.013f : 1.f), s.bandQ[b], fs_);
            const int i = 2 * nBands_ + ch;
            bA1_[i] = f.a1; bA2_[i] = f.a2; bA3_[i] = f.a3; bK_[i] = f.k;
            bRng_[i] = (s.seed * 0x9E3779B9u) ^ (0x85EBCA6Bu * (uint32_t)(i + 1)) ^ 0x2545F491u;
            if (!bRng_[i]) bRng_[i] = 1u;
        }
        bandT60_[nBands_] = std::max(s.bandT60[b], 0.01f);
        // unit-rms band noise: the bandpass (peak 1) of uniform noise has rms sqrt(1/3 * pi B / fs), B = f / Q
        const float B = s.bandF[b] / std::max(s.bandQ[b], 0.3f);
        bandGain_[nBands_] = s.bandGain[b] * gain_ * std::sqrt(3.f * fs_ / (kPi * B));
        pendingE_[nBands_] = s.bandE0[b];
        ++nBands_;
    }
    for (int b = nBands_; b < kMaxBands; ++b) {
        bandE_[b] = 0.f; bandAmp_[b] = 0.f; pendingE_[b] = 0.f;
        bA1_[2 * b] = bA1_[2 * b + 1] = bA2_[2 * b] = bA2_[2 * b + 1] = bA3_[2 * b] = bA3_[2 * b + 1] = 0.f;
        bIc1_[2 * b] = bIc1_[2 * b + 1] = bIc2_[2 * b] = bIc2_[2 * b + 1] = bAmp_[2 * b] = bAmp_[2 * b + 1] = 0.f;
    }
    bandFeed_ = s.bandFeed;
    rng_.seed(s.seed);
    rngKey_.seed(s.seedKey);
    freshA_ = std::sqrt(clampf(s.fresh, 0.f, 1.f));
    freshB_ = std::sqrt(1.f - clampf(s.fresh, 0.f, 1.f));
    energyRef_ = std::max(0.5f * s.hMass * s.speed * s.speed, 1e-12f);
    active_ = true;
    fading_ = false;
    fadeGain_ = 1.f;
    silentFor_ = 0.f;
    levelDec_ = std::exp(-k_ * (float)kVBlock / 0.08f);
}

void ResonatorVoice::setRub(bool on, float speed, float force) {
    if (rubKind_ == kRubNone) return;
    rubOn_ = on;
    if (on) {
        rubVT_ = std::max(speed, 0.f);
        rubFT_ = std::max(force, 0.f);
    } else {
        rubFT_ = 0.f;
    }
}

void ResonatorVoice::setDamper(float sigma, float time) {
    dampTarget_ = std::max(sigma, 0.f);
    dampRate_ = 1.f / std::max(time, 1e-3f);
}

void ResonatorVoice::setLive(float decayScale, float freqMul) {
    decayScale_ = clampf(decayScale, 0.05f, 20.f);
    freqMul_ = clampf(freqMul, 0.25f, 4.f);
}

void ResonatorVoice::startFade(float seconds) {
    if (!active_) return;
    fading_ = true;
    fadeStep_ = 1.f / std::max(1.f, seconds * fs_);
}

bool ResonatorVoice::finite() const {
    for (int i = 0; i < n_; ++i)
        if (!std::isfinite(q_[i]) || !std::isfinite(p_[i])) return false;
    for (int s = 0; s < nS_; ++s)
        if (!std::isfinite(psi_[s])) return false;
    return std::isfinite(level_);
}

/// The scheme's own (discrete) energy of a mode: kinetic (p / k)^2 and the potential w~^2 q^n q^{n-1}, with
/// w~ = 2 sin(w k / 2) / k: exactly conserved by the lossless recursion.
float ResonatorVoice::modeEnergy(int i) const {
    const float v = p_[i] * fs_;
    const float sn = 2.f * std::sin(0.5f * w_[i] * k_) * fs_;
    return 0.5f * mass_[i] * (v * v + sn * sn * q_[i] * (q_[i] - p_[i]));
}
float ResonatorVoice::totalEnergy() const {
    float e = 0.f;
    for (int i = 0; i < n_; ++i) e += modeEnergy(i);
    return e;
}
float ResonatorVoice::nlEnergy() const {
    float e = 0.f;
    for (int s = 0; s < nS_; ++s) e += 0.5f * psi_[s] * psi_[s];
    return e;
}

// -----------------------------------------------------------------------------------------------------------------
void ResonatorVoice::coefs(bool all) {
    const float gl = glideNow_;
    for (int i = 0; i < n_; ++i) {
        if (!all && glideW_[i] == 0.f) continue;
        const float sig = sig0_[i] / decayScale_ + damp_ * dampW_[i];
        float w = w0_[i] * freqMul_;
        if (glideW_[i] != 0.f && gl != 0.f) w *= std::exp2(gl * glideW_[i] * (1.f / 12.f));
        w = std::min(w, 0.98f * kPi * fs_);
        const float r = std::exp(-sig * k_);
        const float sn = std::sin(0.5f * w * k_);
        a2_[i] = r * r;
        A_[i] = -(1.f - r) * (1.f - r) - 4.f * r * sn * sn;
        w_[i] = w;
        if (all) {
            b_[i] = k_ * k_ * (1.f + r * r) * 0.5f / mass_[i];
            bS_[i] = b_[i] * phiS_[i];
            for (int s = 0; s < nS_; ++s) bu_[s][i] = b_[i] * u_[s][i];
        }
    }
    if (all) {
        for (int s = 0; s < nS_; ++s) {
            for (int t = 0; t < nS_; ++t) U_[s][t] = dot(bu_[s], u_[t], nPad_);
            uBS_[s] = dot(u_[s], bS_, nPad_);
        }
        if (contact_) Ac_ = k_ * k_ / hm_ + dot(bS_, phiS_, nPad_);
        if (rubKind_ != kRubNone) rubGeometry(rubKind_ == kRubSpin ? theta_ - rot_ : theta_);
        decayApplied_ = decayScale_;
        freqApplied_ = freqMul_;
        dampApplied_ = damp_;
    }
    glideApplied_ = gl;
}

/// Contact shapes of a rub at angle theta (rings: each doublet component cos(m(theta - axis)), tangential / m).
void ResonatorVoice::rubGeometry(float theta) {
    if (rubKind_ == kRubFixed) {
        for (int i = 0; i < nPad_; ++i) { pc_[i] = rubPhi_[i]; pr_[i] = 0.f; }
    } else {
        // e^{i m theta} for m = 0..15 by repeated multiplication
        float cm[16], sm[16];
        const float c1 = std::cos(theta), s1 = std::sin(theta);
        cm[0] = 1.f; sm[0] = 0.f;
        for (int m = 1; m < 16; ++m) { cm[m] = cm[m - 1] * c1 - sm[m - 1] * s1; sm[m] = sm[m - 1] * c1 + cm[m - 1] * s1; }
        for (int i = 0; i < n_; ++i) {
            const int m = std::min(order_[i], 15);
            // cos(m theta - m axis), sin(m theta - m axis)
            const float c = cm[m] * axC_[i] + sm[m] * axS_[i];
            const float s = sm[m] * axC_[i] - cm[m] * axS_[i];
            const float sc = rubPhi_[i];   // the contact's reach on this mode (height on the wall)
            if (m > 0) { pr_[i] = c * sc; pc_[i] = -s * sc / (float)m; }
            else { pr_[i] = sc; pc_[i] = 0.f; }
        }
    }
    float y = 0.f;
    for (int i = 0; i < nPad_; ++i) {
        bc_[i] = b_[i] * pc_[i];
        br_[i] = b_[i] * pr_[i];
        y += bc_[i] * pc_[i];
    }
    Yc_ = y * fs_;
    for (int s = 0; s < nS_; ++s) {
        uBC_[s] = dot(u_[s], bc_, nPad_);
        uBR_[s] = dot(u_[s], br_, nPad_);
    }
}

/// Microphones of a spinning object (glass harmonica): they turn the other way in the object's frame. Same reading
/// as the design (ResonatorModels.cpp): each mode at the aim, +-spread/2 of phase between the channels.
void ResonatorVoice::micGeometry(float rot) {
    const float aim = micL_ - rot, h = 0.5f * micR_;
    float cm[16], sm[16];
    const float c1 = std::cos(aim), s1 = std::sin(aim);
    cm[0] = 1.f; sm[0] = 0.f;
    for (int m = 1; m < 16; ++m) { cm[m] = cm[m - 1] * c1 - sm[m - 1] * s1; sm[m] = sm[m - 1] * c1 + cm[m - 1] * s1; }
    const float ch = std::cos(h), sh = std::sin(h);
    for (int i = 0; i < n_; ++i) {
        const int m = std::min(order_[i], 15);
        // x = m (aim - axis): cos(x -+ h) = cos x cos h +- sin x sin h
        const float cx = cm[m] * axC_[i] + sm[m] * axS_[i];
        const float sx = sm[m] * axC_[i] - cm[m] * axS_[i];
        oL_[i] = rad_[i] * (cx * ch + sx * sh);
        oR_[i] = rad_[i] * (cx * ch - sx * sh);
    }
}

// -----------------------------------------------------------------------------------------------------------------
float ResonatorVoice::strikeForce(const float* pf) {
    const float u0 = dot(phiS_, q_, nPad_);
    const float uf = u0 + dot(phiS_, pf, nPad_);
    if (!arrived_) {
        arrived_ = true;
        // the beater arrives: against the surface now, approaching at its speed
        const float um1 = u0 - dot(phiS_, p_, nPad_);
        y0_ = u0;
        y1_ = um1 - vStrike_ * k_;
        etaPrev_ = y1_ - um1;
        for (int b = 0; b < nBands_; ++b) { bandE_[b] += pendingE_[b]; pendingE_[b] = 0.f; }
    }
    const float yf = 2.f * y0_ - y1_;
    const float eta = y0_ - u0;
    const float etaf = yf - uf;
    float g = 0.f, R = 0.f;
    if (eta > 0.f) {
        const float ep = std::pow(eta, pw_);
        g = std::sqrt(0.5f * K_ * (pw_ + 1.f) * ep / eta);
        R = lam_ * K_ * ep;
    }
    const float Z = 0.25f * g * g + R * 0.5f * fs_;
    float F = (g * psiC_ + Z * (etaf - etaPrev_)) / (1.f + Z * Ac_);
    if (F < 0.f) F = 0.f;
    if (rough_ > 0.f && F > 0.f) {
        // a rough surface (felt fibres, skin ridges): the force flickers a little while in contact
        roughLp_ += 0.35f * (freshA_ * rng_.bi() + freshB_ * rngKey_.bi() - roughLp_);
        F *= std::max(0.f, 1.f + rough_ * 1.7f * roughLp_);
    }
    const float etaNext = etaf - Ac_ * F;
    psiC_ = std::max(0.f, psiC_ + 0.5f * g * (etaNext - etaPrev_));
    etaPrev_ = eta;
    y1_ = y0_;
    y0_ = yf - k_ * k_ * F / hm_;
    if (F > 0.f) {
        ++cCount_;
        cPeak_ = std::max(cPeak_, F);
        sepCount_ = 0;
    } else if (cCount_ > 0) {
        if (sepCount_ == 0 && cTime_ <= 0.f) cTime_ = (float)cCount_ * k_;   // first contact (a rebound may follow)
        ++sepCount_;
    }
    // the beater leaves (the player lifts it: no second blow); safety: 40 ms at most
    if ((cCount_ > 0 && sepCount_ > 6 && etaNext < 0.f) || cCount_ + sepCount_ > (int)(0.04f * fs_)) {
        contact_ = false;
        if (cTime_ <= 0.f) cTime_ = (float)cCount_ * k_;
    }
    return F;
}

float ResonatorVoice::rubForce(const float* pf, float& fnOut) {
    // radial contact: a spring pressed against the rim with the hand's force; the rim swinging away unloads it
    float Fn = rubF_;
    if (chK_ > 0.f) {
        const float ur = dot(pr_, q_, nPad_);
        Fn = rubF_ + chK_ * ur;
        if (Fn <= 0.f) {
            Fn = 0.f;
            if (inContactR_) ++chatter_;
            inContactR_ = false;
        } else {
            inContactR_ = true;
        }
        fnOut = Fn;
    } else {
        fnOut = 0.f;
    }
    const float vh = dot(pc_, pf, nPad_) * fs_;
    // rubbing grain: the friction flickers (rosin, leather, skin ridges)
    grainLp_ += 0.2f * (freshA_ * rng_.bi() + freshB_ * rngKey_.bi() - grainLp_);
    const float m = 1.f + grain_ * 2.f * grainLp_;
    const bool ser = sK_ > 0.f;
    const float Ytot = Yc_ + (ser ? 1.f / sR_ : 0.f);
    const float vbe = ser ? rubV_ + sK_ * hy_ / sR_ : rubV_;
    float pw = 0.f;
    const float f = frictionSolve(vh, vbe, Fn * m, 1.f / std::max(Ytot, 1e-12f), Ytot, muS_, muD_, v0_, stuck_, pw);
    if (ser) {
        const float e = std::exp(-sK_ * k_ / sR_);
        hy_ = flushDenorm(hy_ * e + f * (1.f - e) / sK_);
    }
    rubPow_ += 0.001f * (pw - rubPow_);
    return f;
}

// -----------------------------------------------------------------------------------------------------------------
/// Free vibration: each group of 8 modes keeps its state in registers while the samples of the block run past; the
/// outputs are accumulated lane by lane and summed once per sample at the end (vectorises without reassociation).
void ResonatorVoice::renderFree(int n, float* L, float* R) {
    alignas(32) float accL[kVBlock][kLanes], accR[kVBlock][kLanes];
    std::memset(accL, 0, sizeof(float) * kLanes * (size_t)n);
    std::memset(accR, 0, sizeof(float) * kLanes * (size_t)n);
    for (int g = 0; g < nPad_; g += kLanes) {
        float pp[kLanes], qq[kLanes], a2[kLanes], AA[kLanes], ol[kLanes], orr[kLanes];
        for (int j = 0; j < kLanes; ++j) {
            pp[j] = p_[g + j]; qq[j] = q_[g + j]; a2[j] = a2_[g + j]; AA[j] = A_[g + j]; ol[j] = oL_[g + j]; orr[j] = oR_[g + j];
        }
        for (int s = 0; s < n; ++s) {
            float* __restrict al = accL[s];
            float* __restrict ar = accR[s];
            for (int j = 0; j < kLanes; ++j) {
                const float pn = a2[j] * pp[j] + AA[j] * qq[j];
                pp[j] = pn;
                qq[j] += pn;
                al[j] += ol[j] * pn;
                ar[j] += orr[j] * pn;
            }
        }
        for (int j = 0; j < kLanes; ++j) { p_[g + j] = pp[j]; q_[g + j] = qq[j]; }
    }
    for (int s = 0; s < n; ++s) {
        L[s] += hsum8(accL[s]);
        R[s] += hsum8(accR[s]);
    }
}

void ResonatorVoice::renderForced(int n, float* L, float* R) {
    switch (nlOn_ ? nS_ : 0) {
        case 1: forced<1>(n, L, R); break;
        case 2: forced<2>(n, L, R); break;
        case 3: forced<3>(n, L, R); break;
        case 4: forced<4>(n, L, R); break;
        default: forced<0>(n, L, R); break;
    }
}

/// Forced vibration, sample by sample: (1) the free prediction and the stress projections, (2) the contact forces,
/// (3) the S x S solve of the energy-quadratised nonlinear plate, (4) correction, update and output.
/// The two passes over the modes use 4-wide vectors (GCC / Clang vector extensions: SSE natively, SIMD128 in
/// WebAssembly); other compilers take the scalar loops.
#if defined(__GNUC__) || defined(__clang__)
#define PNB_RES_V4 1
typedef float v4f __attribute__((vector_size(16)));
static inline v4f ld4(const float* p) { v4f v; std::memcpy(&v, p, 16); return v; }
static inline void st4(float* p, v4f v) { std::memcpy(p, &v, 16); }
static inline float hsum4(v4f v) { return (v[0] + v[2]) + (v[1] + v[3]); }
#endif

template <int S>
void ResonatorVoice::forced(int n, float* L, float* R) {
    const bool rub = rubKind_ != kRubNone && rubF_ > 0.f;
    const bool rotating = rub && (rubKind_ == kRubRim || rubKind_ == kRubSpin);
    constexpr int SS = S > 0 ? S : 1;
    for (int s = 0; s < n; ++s) {
        float z[SS], w[SS];
#if PNB_RES_V4
        {
            v4f zv[SS], wv[SS];
            for (int t = 0; t < SS; ++t) zv[t] = wv[t] = v4f{0.f, 0.f, 0.f, 0.f};
            for (int k = 0; k < nPad_; k += 4) {
                const v4f q = ld4(q_ + k), p = ld4(p_ + k);
                const v4f pf = ld4(a2_ + k) * p + ld4(A_ + k) * q;
                st4(pf_ + k, pf);
                const v4f pp = p + pf;
                for (int t = 0; t < S; ++t) {
                    const v4f u = ld4(u_[t] + k);
                    zv[t] += u * q;
                    wv[t] += u * pp;
                }
            }
            for (int t = 0; t < SS; ++t) { z[t] = hsum4(zv[t]); w[t] = hsum4(wv[t]); }
        }
#else
        for (int t = 0; t < SS; ++t) z[t] = w[t] = 0.f;
        for (int k = 0; k < nPad_; ++k) {
            const float pf = a2_[k] * p_[k] + A_[k] * q_[k];
            pf_[k] = pf;
            for (int t = 0; t < S; ++t) {
                z[t] += u_[t][k] * q_[k];
                w[t] += u_[t][k] * (p_[k] + pf);
            }
        }
#endif
        float Fs = 0.f, Ff = 0.f, Fn = 0.f;
        if (contact_) {
            if (wait_ > 0) --wait_;
            else Fs = strikeForce(pf_);
        }
        if (rub) {
            if (rotating && (geoCount_++ & 7) == 0) {
                if (rubKind_ == kRubRim) theta_ += rubV_ / radius_ * 8.f * k_;
                rubGeometry(rubKind_ == kRubSpin ? theta_ - rot_ : theta_);
            }
            Ff = rubForce(pf_, Fn);
        }
        float c[SS];
        for (int t = 0; t < SS; ++t) c[t] = 0.f;
        if (S > 0) {
            float gz[SS], rhs[SS];
            float M[kMaxStress][kMaxStress];
            for (int t = 0; t < S; ++t) {
                const float y = w[t] + Fs * uBS_[t] + Ff * uBC_[t] - Fn * uBR_[t];
                gz[t] = 2.f * nlC_ * z[t] * invH2_;
                rhs[t] = psi_[t] + 0.25f * gz[t] * y;
            }
            for (int a = 0; a < S; ++a)
                for (int b = 0; b < S; ++b) M[a][b] = (a == b ? 1.f : 0.f) + 0.25f * gz[a] * gz[b] * U_[a][b];
            solveSmall(M, rhs, S);
            for (int t = 0; t < S; ++t) {
                c[t] = gz[t] * rhs[t];
                psi_[t] = 2.f * rhs[t] - psi_[t];
            }
        }
#if PNB_RES_V4
        {
            v4f al = {0.f, 0.f, 0.f, 0.f}, ar = {0.f, 0.f, 0.f, 0.f};
            const v4f fs4 = {Fs, Fs, Fs, Fs}, ff4 = {Ff, Ff, Ff, Ff}, fn4 = {Fn, Fn, Fn, Fn};
            const bool ext = Fs != 0.f || Ff != 0.f || Fn != 0.f;
            for (int k = 0; k < nPad_; k += 4) {
                v4f pn = ld4(pf_ + k);
                if (ext) pn += ld4(bS_ + k) * fs4 + ld4(bc_ + k) * ff4 - ld4(br_ + k) * fn4;
                for (int t = 0; t < S; ++t) pn -= c[t] * ld4(bu_[t] + k);
                st4(p_ + k, pn);
                st4(q_ + k, ld4(q_ + k) + pn);
                al += ld4(oL_ + k) * pn;
                ar += ld4(oR_ + k) * pn;
            }
            L[s] += hsum4(al);
            R[s] += hsum4(ar);
        }
#else
        float l = 0.f, r = 0.f;
        for (int k = 0; k < nPad_; ++k) {
            float pn = pf_[k] + bS_[k] * Fs + bc_[k] * Ff - br_[k] * Fn;
            for (int t = 0; t < S; ++t) pn -= c[t] * bu_[t][k];
            p_[k] = pn;
            q_[k] += pn;
            l += oL_[k] * pn;
            r += oR_[k] * pn;
        }
        L[s] += l;
        R[s] += r;
#endif
    }
}

void ResonatorVoice::glide() {
    float E = 0.f;
    for (int i = 0; i < n_; ++i)
        if (glideW_[i] > 0.f) E += modeEnergy(i) * glideW_[i];
    glideNow_ = glideSemis_ * std::min(E * glideInvE_, 2.f);
    if (std::fabs(glideNow_ - glideApplied_) > 0.002f) coefs(false);
}

void ResonatorVoice::bands(int n, float* L, float* R) {
    if (nBands_ == 0) return;
    const float dt = (float)n * k_;
    // nonlinear activity: share of the energy held by the in-plane stretching (0 when linear)
    float act = 0.f, eTop = 0.f;
    if (nS_ > 0 && nlOn_) {
        const float eL = totalEnergy();
        act = eL > 0.f ? std::min(1.f, nlEnergy() / eL) : 0.f;
        // the top quarter of the bank feeds the first unresolved band
        for (int i = (3 * n_) / 4; i < n_; ++i) eTop += modeEnergy(i);
    }
    const float rate = bandFeed_ * std::sqrt(act);
    float src = eTop;
    bool any = false;
    alignas(16) float da[2 * kMaxBands + 4] = {};   // (padding lanes of the vectors stay at zero)
    for (int b = 0; b < nBands_; ++b) {
        float& E = bandE_[b];
        E *= std::exp(-(13.8155f / bandT60_[b] + 2.f * damp_) * dt);   // a hand on the object damps these modes too
        if (rate > 0.f) {
            const float moved = std::min(src, src * rate * dt);
            E += moved;
            if (b > 0) bandE_[b - 1] -= moved;  // the cascade carries the band's energy one band up
        }
        src = E;
        E = flushDenorm(E);
        float target = std::sqrt(std::max(E, 0.f)) * bandGain_[b];
        if (target < 3e-7f && bandAmp_[b] < 3e-7f) target = 0.f;   // below -130 dBFS
        const float a0 = bandAmp_[b];
        bandAmp_[b] = target;
        any = any || target > 0.f || a0 > 0.f;
        for (int ch = 0; ch < 2; ++ch) {
            bAmp_[2 * b + ch] = a0 * bK_[2 * b + ch];
            da[2 * b + ch] = (target - a0) * bK_[2 * b + ch] / (float)n;
        }
    }
    if (!any) return;
    const int nf = 2 * nBands_;
#if PNB_RES_V4
    typedef uint32_t v4u __attribute__((vector_size(16)));
    const int ng = (nf + 3) / 4;
    for (int s = 0; s < n; ++s) {
        float l = 0.f, r = 0.f;
        for (int g = 0; g < ng; ++g) {
            const int o = 4 * g;
            v4u x;
            std::memcpy(&x, bRng_ + o, 16);
            x ^= x << 13; x ^= x >> 17; x ^= x << 5;
            std::memcpy(bRng_ + o, &x, 16);
            typedef int32_t v4i __attribute__((vector_size(16)));
            const v4f nz = __builtin_convertvector((v4i)x, v4f) * (1.f / 2147483648.f);
            const v4f ic1 = ld4(bIc1_ + o), ic2 = ld4(bIc2_ + o);
            const v4f v3 = nz - ic2;
            const v4f a2 = ld4(bA2_ + o);
            const v4f v1 = ld4(bA1_ + o) * ic1 + a2 * v3;
            const v4f v2 = ic2 + a2 * ic1 + ld4(bA3_ + o) * v3;
            st4(bIc1_ + o, 2.f * v1 - ic1);
            st4(bIc2_ + o, 2.f * v2 - ic2);
            const v4f am = ld4(bAmp_ + o) + ld4(da + o);
            st4(bAmp_ + o, am);
            const v4f y = v1 * am;
            l += y[0] + y[2];
            r += y[1] + y[3];
        }
        L[s] += l;
        R[s] += r;
    }
#else
    for (int s = 0; s < n; ++s) {
        float l = 0.f, r = 0.f;
        for (int f = 0; f < nf; ++f) {
            uint32_t x = bRng_[f];
            x ^= x << 13; x ^= x >> 17; x ^= x << 5;
            bRng_[f] = x;
            const float nz = (float)(int32_t)x * (1.f / 2147483648.f);
            const float v3 = nz - bIc2_[f];
            const float v1 = bA1_[f] * bIc1_[f] + bA2_[f] * v3;
            const float v2 = bIc2_[f] + bA2_[f] * bIc1_[f] + bA3_[f] * v3;
            bIc1_[f] = 2.f * v1 - bIc1_[f];
            bIc2_[f] = 2.f * v2 - bIc2_[f];
            bAmp_[f] += da[f];
            const float y = v1 * bAmp_[f];
            if (f & 1) r += y; else l += y;
        }
        L[s] += l;
        R[s] += r;
    }
#endif
    for (int f = 0; f < nf; ++f) { bIc1_[f] = flushDenorm(bIc1_[f]); bIc2_[f] = flushDenorm(bIc2_[f]); }
    for (int f = nf; f < 2 * kMaxBands; ++f) bIc1_[f] = bIc2_[f] = bAmp_[f] = 0.f;
}

void ResonatorVoice::render(int n, float* L, float* R) {
    if (!active_) return;
    const float dt = (float)n * k_;
    // damper / hand: lands over its time
    if (damp_ != dampTarget_) {
        const float a = std::min(1.f, dt * dampRate_);
        damp_ += (dampTarget_ - damp_) * a;
        if (std::fabs(damp_ - dampTarget_) < 0.02f + 0.01f * dampTarget_) damp_ = dampTarget_;
    }
    // the rubbing hand: comes up to speed, presses, lifts
    if (rubKind_ != kRubNone) {
        if (rubDelay_ > 0.f) rubDelay_ -= dt;
        const bool go = rubOn_ && rubDelay_ <= 0.f;
        const float vt = go ? rubVT_ : rubV_;
        const float ft = go ? rubFT_ : 0.f;
        rubV_ += (vt - rubV_) * (1.f - std::exp(-dt * 3.f / rubAtt_));
        rubF_ += (ft - rubF_) * (1.f - std::exp(-dt / (go ? 0.03f + 0.25f * rubAtt_ : 0.05f)));
        if (!go && rubF_ < 1e-4f) rubF_ = 0.f;
    }
    if (decayScale_ != decayApplied_ || freqMul_ != freqApplied_ || damp_ != dampApplied_) coefs(true);
    if (glideOn_) glide();
    // the nonlinear plate is computed while it matters (stretching energy above 1e-6 of the vibration)
    if (nS_ > 0) {
        const float e = totalEnergy();
        float v = 0.f;
        for (int s = 0; s < nS_; ++s) {
            const float z = dot(u_[s], q_, nPad_);
            const float ps = nlC_ * z * z * invH2_;
            v += 0.5f * ps * ps;
        }
        // the stretching energy passes through zero twice a period: the gate follows its peak over ~0.2 s, with
        // hysteresis (on at a strike or above 2e-3 of the vibration energy, off below 3e-4: frequency effects of
        // that order are far below a cent)
        const float share = e > 0.f ? v / e : 0.f;
        nlPeak_ = std::max(share, nlPeak_ * std::exp(-dt / 0.2f));
        const bool want = contact_ || (e > 1e-9f * energyRef_ && nlPeak_ > (nlOn_ ? 3e-4f : 2e-3f));
        if (want && !nlOn_) {
            for (int s = 0; s < nS_; ++s) {
                const float z = dot(u_[s], q_, nPad_);
                psi_[s] = nlC_ * z * z * invH2_;
            }
            nlOn_ = true;
        } else if (!want && nlOn_) {
            nlOn_ = false;
            for (int s = 0; s < nS_; ++s) psi_[s] = 0.f;
        }
    }
    float tL[kVBlock], tR[kVBlock];
    std::fill(tL, tL + n, 0.f);
    std::fill(tR, tR + n, 0.f);
    const bool forced = contact_ || nlOn_ || (rubKind_ != kRubNone && rubF_ > 0.f);
    // a spinning glass turns its doublets past the microphones: their weights are refreshed every 8 samples
    const bool spinning = rubKind_ == kRubSpin && spin_ != 0.f;
    const int chunk = spinning ? 8 : n;
    for (int o = 0; o < n; o += chunk) {
        const int m = std::min(chunk, n - o);
        if (spinning) {
            rot_ += spin_ * (float)m * k_;
            if (rot_ > 6283.1853f) rot_ -= 6283.1853f;  // 1000 turns
            micGeometry(rot_);
        }
        if (forced) renderForced(m, tL + o, tR + o);
        else renderFree(m, tL + o, tR + o);
    }
    bands(n, tL, tR);
    // modes that have died away are set to zero before they reach the denormal range (WebAssembly has no
    // flush-to-zero; natively the engine also runs with FTZ / DAZ)
    for (int i = 0; i < nPad_; ++i)
        if (std::fabs(q_[i]) < 1e-20f && std::fabs(p_[i]) < 1e-20f) q_[i] = p_[i] = 0.f;
    float peak = 0.f;
    if (fading_) {
        for (int s = 0; s < n; ++s) {
            fadeGain_ = std::max(0.f, fadeGain_ - fadeStep_);
            const float g = fadeGain_ * fadeGain_;
            tL[s] *= g;
            tR[s] *= g;
        }
    }
    for (int s = 0; s < n; ++s) {
        L[s] += tL[s];
        R[s] += tR[s];
        peak = std::max(peak, std::fabs(tL[s]) + std::fabs(tR[s]));
    }
    level_ = std::max(level_ * levelDec_, peak);
    if (fading_ && fadeGain_ <= 0.f) { kill(); return; }
    // silent (-110 dBFS), nothing pressing or coming: the voice is free
    const bool excited = contact_ || rubbing() || (rubOn_ && rubDelay_ > 0.f);
    if (!excited && peak < 3e-6f) {
        silentFor_ += dt;
        if (silentFor_ > 0.12f) kill();
    } else {
        silentFor_ = 0.f;
    }
    if (!finite()) kill();
}

}  // namespace resonators
}  // namespace pnb
