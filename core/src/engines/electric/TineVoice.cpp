// Penombre — "Electric": struck tine / reed with its pickup. See TineVoice.h.
#include "TineVoice.h"

#include <algorithm>
#include <cmath>

namespace pnb {
namespace electric {

void TineVoice::prepare(float fs) {
    fs_ = fs;
    k_ = 1.f / fs;
    reset();
}

void TineVoice::reset() {
    for (int i = 0; i < kTMax; ++i) { q_[i] = p_[i] = 0.f; }
    n_ = 0;
    contact_ = false;
    wait_ = 0;
    active_ = fading_ = false;
    level_ = 0.f;
    damp_ = dampTarget_ = 0.f;
    thumpEnv_ = 0.f;
    primed_ = false;
}

void TineVoice::strike(const TineSetup& s, bool keepMotion) {
    const bool keep = keepMotion && active_ && !fading_ && s.n == n_;
    if (!keep)
        for (int i = 0; i < kTMax; ++i) q_[i] = p_[i] = 0.f;
    n_ = std::min(s.n, kTMax);
    const float nyq = 0.45f * fs_;
    for (int i = 0; i < n_; ++i) {
        w0_[i] = kTwoPi * std::min(s.f[i], nyq);
        sig0_[i] = std::max(s.sigma[i], 0.01f);
        mass_[i] = std::max(s.mass[i], 1e-7f);
        // a mode above the band is silenced (kept for the contact's admittance, not heard)
        const bool audible = s.f[i] < nyq;
        phiS_[i] = s.phiS[i];
        side_[i] = s.side[i];
        cx_[i] = audible ? s.cx[i] : 0.f;
        cy_[i] = audible ? s.cy[i] : 0.f;
        tine_[i] = s.tine[i];
    }
    decayApplied_ = -1.f;
    damp_ = dampTarget_ = 0.f;
    // hammer (its mass enters the contact admittance computed by coefs())
    hm_ = std::max(s.hMass, 1e-4f);
    K_ = std::max(s.K, 1.f);
    pw_ = clampf(s.p, 1.f, 4.f);
    lam_ = std::max(s.lambda, 0.f);
    coefs();
    startSpeed_ = std::max(s.speed, 0.f);
    wait_ = std::max(s.delay, 0);
    contact_ = true;
    cCount_ = 0;
    sepCount_ = 0;
    psi_ = 0.f;
    cTime_ = 0.f;
    cPeak_ = 0.f;
    tipPeak_ = 0.f;
    y0_ = y1_ = 0.f;
    etaPrev_ = 0.f;
    arrived_ = false;
    // the hammer is placed against the tine when its wait is over (see render)
    // pickup
    pickup_ = s.pickup;
    gain_ = s.gain;
    panGains(s.pan, gL_, gR_);
    gL_ *= 1.41421356f;
    gR_ *= 1.41421356f;
    setPickup(s.d, s.x0, s.soft);
    if (!keep) {
        invD_ = tInvD_; x0_ = tX0_; invSoft_ = tInvSoft_; h_ = tH_;
        primed_ = false;
    }
    thumpAmp_ = s.thump;
    rng_.seed(s.seed);
    thLp_ = 0.f;
    thumpEnv_ = 0.f;
    thumpDec_ = std::exp(-k_ / 0.007f);
    thA_ = 1.f - std::exp(-kTwoPi * 260.f * k_);
    active_ = true;
    fading_ = false;
    fadeGain_ = 1.f;
    silentFor_ = 0.f;
    levelDec_ = std::exp(-k_ * (float)kTBlock / 0.08f);
}

void TineVoice::setDamper(bool on, float sigmaD) { dampTarget_ = on ? std::max(sigmaD, 0.f) : 0.f; }

void TineVoice::setLive(float decayScale, float bendRatio) {
    decayScale_ = clampf(decayScale, 0.05f, 20.f);
    bend_ = clampf(bendRatio, 0.25f, 4.f);
}

void TineVoice::setPickup(float d, float x0, float soft) {
    if (pickup_ == kMagnetic) {
        tInvD_ = 1.f / std::max(d, 1e-6f);
        tX0_ = x0;
    } else {
        tH_ = std::max(d, 1e-6f);
        tX0_ = x0;
        tInvSoft_ = 1.f / std::max(soft, 1e-6f);
    }
}

void TineVoice::coefs() {
    for (int i = 0; i < n_; ++i) {
        const float sig = sig0_[i] / decayScale_ + damp_ * tine_[i] * tine_[i];
        float w = w0_[i] * bend_;
        w = std::min(w, 0.98f * kPi * fs_);
        const float r = std::exp(-sig * k_);
        const float s = std::sin(0.5f * w * k_);
        a2_[i] = r * r;
        A_[i] = -(1.f - r) * (1.f - r) - 4.f * r * s * s;
        const float kk = k_ * k_ * (1.f + r * r) * 0.5f / mass_[i];
        b_[i] = kk * phiS_[i];
        bs_[i] = kk * side_[i];
        w_[i] = w;
    }
    float Y = 0.f;
    for (int i = 0; i < n_; ++i) Y += b_[i] * phiS_[i];
    Ac_ = k_ * k_ / hm_ + Y;
    decayApplied_ = decayScale_;
    bendApplied_ = bend_;
    dampApplied_ = damp_;
}

void TineVoice::startFade(float seconds) {
    if (!active_) return;
    fading_ = true;
    fadeStep_ = 1.f / std::max(1.f, seconds * fs_);
}

bool TineVoice::finite() const {
    for (int i = 0; i < n_; ++i)
        if (!std::isfinite(q_[i]) || !std::isfinite(p_[i])) return false;
    return std::isfinite(level_);
}

/// One sample with the hammer touching (or about to touch) the tine: linearly implicit contact solve.
void TineVoice::contactSample(float& xTip, float& yTip) {
    float pf[kTMax], qf[kTMax];
    float u0 = 0.f, uf = 0.f;
    for (int i = 0; i < n_; ++i) {
        u0 += phiS_[i] * q_[i];
        pf[i] = a2_[i] * p_[i] + A_[i] * q_[i];
        qf[i] = q_[i] + pf[i];
        uf += phiS_[i] * qf[i];
    }
    if (!arrived_) {
        arrived_ = true;
        // the hammer arrives: against the tine now, approaching at its speed
        float um1 = 0.f;
        for (int i = 0; i < n_; ++i) um1 += phiS_[i] * (q_[i] - p_[i]);
        y0_ = u0;
        y1_ = um1 - startSpeed_ * k_;
        etaPrev_ = y1_ - um1;
        thumpEnv_ = thumpAmp_;
    }
    const float yf = 2.f * y0_ - y1_;
    const float eta = y0_ - u0;
    const float etaf = yf - uf;
    float g = 0.f, R = 0.f;
    if (eta > 0.f) {
        const float ep = std::pow(eta, pw_);
        g = std::sqrt(0.5f * K_ * (pw_ + 1.f) * ep / eta);  // dpsi/deta, psi = sqrt(2 K eta^(p+1) / (p+1))
        R = lam_ * K_ * ep;
    }
    const float Z = 0.25f * g * g + R * 0.5f * fs_;
    float F = (g * psi_ + Z * (etaf - etaPrev_)) / (1.f + Z * Ac_);
    if (F < 0.f) F = 0.f;
    const float etaNext = etaf - Ac_ * F;
    psi_ = std::max(0.f, psi_ + 0.5f * g * (etaNext - etaPrev_));
    etaPrev_ = eta;
    float x = 0.f, y = 0.f;
    for (int i = 0; i < n_; ++i) {
        p_[i] = pf[i] + b_[i] * F + bs_[i] * F;
        q_[i] = qf[i] + b_[i] * F + bs_[i] * F;
        x += cx_[i] * q_[i];
        y += cy_[i] * q_[i];
    }
    y1_ = y0_;
    y0_ = yf - k_ * k_ * F / hm_;
    if (F > 0.f) {
        ++cCount_;
        cPeak_ = std::max(cPeak_, F);
        sepCount_ = 0;
    } else if (cCount_ > 0) {
        ++sepCount_;
    }
    // the hammer leaves (escapement and back-check: no second blow); safety: 25 ms at most
    if ((cCount_ > 0 && sepCount_ > 6 && etaNext < 0.f) || cCount_ + sepCount_ > (int)(0.025f * fs_)) {
        contact_ = false;
        cTime_ = (float)cCount_ * k_;
    }
    xTip = x;
    yTip = y;
}

void TineVoice::render(int n, float* L, float* R) {
    if (!active_) return;
    // damper felt: lands over a few milliseconds
    const float da = 1.f - std::exp(-(float)n * k_ / 0.006f);
    damp_ += (dampTarget_ - damp_) * da;
    if (std::fabs(damp_ - dampTarget_) < 1e-3f) damp_ = dampTarget_;
    if (decayApplied_ != decayScale_ || bendApplied_ != bend_ || dampApplied_ != damp_) coefs();
    // pickup geometry ramps across the block
    const float inv = 1.f / (float)n;
    const float dInvD = (tInvD_ - invD_) * inv, dX0 = (tX0_ - x0_) * inv, dH = (tH_ - h_) * inv,
                dSoft = (tInvSoft_ - invSoft_) * inv;
    float peak = 0.f, xPeak = 0.f;
    const float gl = gL_ * gain_, gr = gR_ * gain_;
    for (int s = 0; s < n; ++s) {
        float x = 0.f, y = 0.f;
        if (contact_ && wait_ <= 0) {
            contactSample(x, y);
        } else {
            if (wait_ > 0) --wait_;
            for (int i = 0; i < n_; ++i) {
                const float pn = a2_[i] * p_[i] + A_[i] * q_[i];
                p_[i] = pn;
                q_[i] += pn;
                x += cx_[i] * q_[i];
                y += cy_[i] * q_[i];
            }
        }
        invD_ += dInvD;
        x0_ += dX0;
        h_ += dH;
        invSoft_ += dSoft;
        float phi;
        if (pickup_ == kMagnetic) {
            const float X = (x + x0_) * invD_, Yy = y * invD_;
            const float t = 1.f / (1.f + X * X + Yy * Yy);
            phi = t * t;
        } else {
            const float z = x - x0_ + 0.15f * y;
            phi = 0.5f * (fastTanh((z + h_) * invSoft_) - fastTanh((z - h_) * invSoft_));
        }
        if (!primed_) { phiPrev_ = phi; primed_ = true; }
        float out = phi - phiPrev_;
        phiPrev_ = phi;
        // mechanical thump of the key and hammer (heard through the case, low and short)
        if (thumpEnv_ > 1e-7f) {
            thLp_ += thA_ * (rng_.bi() * thumpEnv_ - thLp_);
            out += thLp_ * 0.02f;
            thumpEnv_ *= thumpDec_;
        }
        float g = 1.f;
        if (fading_) {
            fadeGain_ -= fadeStep_;
            if (fadeGain_ <= 0.f) { fadeGain_ = 0.f; }
            g = fadeGain_ * fadeGain_;
        }
        const float o = out * g;
        L[s] += o * gl;
        R[s] += o * gr;
        peak = std::max(peak, std::fabs(o));
        xPeak = std::max(xPeak, std::fabs(x) + std::fabs(y));
    }
    tipPeak_ = std::max(tipPeak_, xPeak);
    level_ = std::max(level_ * levelDec_, peak * gain_);
    if (fading_ && fadeGain_ <= 0.f) { kill(); return; }
    // silent: no hammer coming and the tip barely moves
    const float rel = xPeak * (pickup_ == kMagnetic ? invD_ : 1.f / std::max(h_, 1e-6f));
    if (!contact_ && rel < 2e-5f) {
        silentFor_ += (float)n * k_;
        if (silentFor_ > 0.05f) kill();
    } else {
        silentFor_ = 0.f;
    }
}

}  // namespace electric
}  // namespace pnb
