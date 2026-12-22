// Penombre — "Lames": body, cavity, buzzers, sympathetic objects, mechanism. See LamesShared.h.
#include "LamesShared.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace pnb {
namespace lames {

namespace {
constexpr float kG = 9.81f;
constexpr float kBodyOut = 6.f;      // calibration of the body's radiation (output per m/s of modal velocity)
constexpr float kCavOut = 2500.f;    // cavity output per m^3/s of resonant volume velocity
constexpr float kCapOut = 0.6f;      // buzzers' output per m/s
constexpr float kSymCouple = 0.15f;  // sympathetic objects: share of the body force they receive
constexpr float kSymOut = 1.5f;
constexpr float kThumpForce = 2.5f;  // N at amp 1
constexpr float kClickOut = 0.02f;

// two-step modal coefficients (see LamesVoice.h)
inline void modal(float f, float sigma, float k, float& a2, float& A) {
    const float w = kTwoPi * f;
    sigma = std::min(sigma, 0.45f * w);
    const float r = std::exp(-sigma * k), s = std::sin(0.5f * w * k);
    a2 = r * r;
    A = -(1.f - r) * (1.f - r) - 4.f * r * s * s;
}
}  // namespace

void SharedPart::prepare(float fs) {
    fs_ = fs;
    k_ = 1.f / fs;
    actDec_ = std::exp(-1.f / (1.5f * fs));
    clickA_ = 0.f;
    whirA1_ = 1.f - std::exp(-kTwoPi * 1100.f / fs);
    whirA2_ = 1.f - std::exp(-kTwoPi * 220.f / fs);
    const int m = model_;
    model_ = -1;
    setModel(m < 0 ? 0 : m);
    reset();
}

void SharedPart::reset() {
    std::memset(bq_, 0, sizeof(bq_));
    std::memset(bp_, 0, sizeof(bp_));
    hq_ = hp_ = 0.f;
    lp1_ = lp2_ = 0.f;
    std::memset(sq_, 0, sizeof(sq_));
    std::memset(sp_, 0, sizeof(sp_));
    for (auto& c : caps_) c = Cap();
    for (int i = 0; i < nCaps_; ++i) caps_[i].sign = (i & 1) ? -1.f : 1.f;
    capsAsleep_ = false;
    capWake_ = false;
    for (auto& t : th_) t = Thump();
    clickLp_ = clickEnv_ = 0.f;
    activity_ = 0.f;
    whirLp1_ = whirLp2_ = whirHp_ = 0.f;
    silent_ = true;
    bodyLevel_ = 0.f;
}

void SharedPart::setModel(int m) {
    m = std::max(0, std::min(m, kNumModels - 1));
    if (m == model_) return;
    model_ = m;
    bodyDecayApplied_ = -1.f;
    cavTuneApplied_ = -99.f;
    buildBody();
    buildCavity();
    // buzzers
    const BodySpec& B = modelSpec(m).body;
    nCaps_ = B.caps;
    capMass_ = std::max(B.capMass, 1e-4f);
    capW2_ = (kTwoPi * 300.f) * (kTwoPi * 300.f);
    for (int i = 0; i < kMaxCaps; ++i) { caps_[i] = Cap(); caps_[i].sign = (i & 1) ? -1.f : 1.f; }
    for (int j = 0; j < kCapModes; ++j) {
        const float f = std::min(B.capModes[j] > 0.f ? B.capModes[j] : 3000.f, 0.4f * fs_);
        const float sg = kPi * f / std::max(B.capQ, 1.f);
        modal(f, sg, k_, capA2_[j], capAA_[j]);
        const float Mm = capMass_ * 0.3f;
        capB_[j] = k_ * k_ * (1.f + capA2_[j]) / (2.f * Mm);
        capOut_[j] = kCapOut * fs_ * (j == 0 ? 1.f : (j == 1 ? 0.7f : 0.5f));
    }
    // sympathetic objects: the model's first three mode ratios (at C5) and relative masses
    {
        DesignParams dp;
        dp.maxModes = 8;
        ModalSet s;
        designSet(m, 523.25f, dp, s);
        int k = 0;
        for (int i = 0; i < s.n && k < kSymModes; ++i) {
            if (k > 0 && s.f[i] / s.f[0] < sRatio_[k - 1] * 1.05f) continue;  // skip split pairs / near duplicates
            sRatio_[k] = s.f[i] / s.f[0];
            sMassRel_[k] = s.mass[i] / s.mass[0];
            ++k;
        }
        for (; k < kSymModes; ++k) { sRatio_[k] = 0.f; sMassRel_[k] = 1.f; }
    }
    symDirty_ = true;
}

void SharedPart::buildBody() {
    const ModelSpec& S = modelSpec(model_);
    const BodySpec& B = S.body;
    nb_ = std::min(B.n, kMaxBody);
    float gl, gr;
    for (int i = 0; i < nb_; ++i) {
        const BodyMode& m = B.m[i];
        const float f = std::min(m.f, 0.45f * fs_);
        modal(f, kPi * f / m.q * std::exp2((0.5f - set_.decay) * 1.2f), k_, ba2_[i], bA_[i]);
        bb_[i] = k_ * k_ * (1.f + ba2_[i]) / (2.f * m.mass);
        panGains(m.pan * (0.4f + 0.6f * set_.width), gl, gr);
        bL_[i] = m.gain * gl * 1.4142f * kBodyOut * S.bodyGain * fs_;
        bR_[i] = m.gain * gr * 1.4142f * kBodyOut * S.bodyGain * fs_;
        bRat_[i] = m.rattle;
        bVol_[i] = B.helmholtzHz > 0.f ? B.boardPump * m.gain : 0.f;  // the soundboard pumps the cavity (m^2)
    }
    bodyDecayApplied_ = set_.decay;
    lpA_ = 1.f - std::exp(-kTwoPi * std::min(B.forceLp, 0.4f * fs_) / fs_);
}

void SharedPart::buildCavity() {
    const BodySpec& B = modelSpec(model_).body;
    hasCavity_ = B.helmholtzHz > 0.f;
    if (!hasCavity_) {  // (a model without a cavity: nothing may linger from the previous one)
        hq_ = hp_ = 0.f;
        return;
    }
    // the hand over the hole narrows the port: lower and less damped (Helmholtz f ~ sqrt(port area))
    const float cover = clampf(set_.cover, 0.f, 1.f);
    const float f = B.helmholtzHz * std::exp2(set_.resoTune / 12.f) * std::sqrt(std::max(1.f - 0.85f * cover, 0.05f));
    const float q = B.helmholtzQ * (1.f + 1.5f * cover);
    const float sg = kPi * f / q;
    modal(std::min(f, 0.4f * fs_), sg, k_, ha2_, hA_);
    hb_ = k_ * k_ * (1.f + ha2_) * 0.5f * 2.f * sg;  // unit mass, drive 2 sigma U: band-pass of the volume velocity
    hGain_ = B.helmholtzGain * kCavOut * fs_;
    cavTuneApplied_ = set_.resoTune;
    cavCoverApplied_ = set_.cover;
}

void SharedPart::setSettings(const SharedSettings& s) {
    const bool widthChanged = std::fabs(s.width - set_.width) > 1e-3f;
    set_ = s;
    if (model_ < 0) return;
    if (std::fabs(set_.decay - bodyDecayApplied_) > 1e-3f || widthChanged) buildBody();
    if (hasCavity_ && (std::fabs(set_.resoTune - cavTuneApplied_) > 1e-3f || std::fabs(set_.cover - cavCoverApplied_) > 2e-3f))
        buildCavity();
    if (std::fabs(set_.decay - symDecayApplied_) > 1e-3f) symDirty_ = true;
}

void SharedPart::setHarmony(const int* chord, int nChord, const int* scale, int nScale) {
    float c[12], s[16];
    const int nc = std::min(nChord, 12), ns = std::min(nScale, 16);
    for (int i = 0; i < nc; ++i) c[i] = (float)chord[i];
    for (int i = 0; i < ns; ++i) s[i] = (float)scale[i];
    setHarmonyPitches(c, nc, s, ns, 12.f);
}

void SharedPart::setHarmonyPitches(const float* chord, int nChord, const float* scale, int nScale, float period) {
    period_ = period > 1.f && period < 48.f ? period : 12.f;
    nChord_ = std::max(0, std::min(nChord, 12));
    nScale_ = std::max(0, std::min(nScale, 16));
    // pitch classes within the period (fractional: microtonal tunings)
    for (int i = 0; i < nChord_; ++i) harmChord_[i] = std::isfinite(chord[i]) ? chord[i] - period_ * std::floor(chord[i] / period_) : 0.f;
    for (int i = 0; i < nScale_; ++i) harmScale_[i] = std::isfinite(scale[i]) ? scale[i] - period_ * std::floor(scale[i] / period_) : 0.f;
    symDirty_ = true;
}

void SharedPart::buildSympathetic() {
    symDirty_ = false;
    symDecayApplied_ = set_.decay;
    // register of the instrument's other objects
    static const float kCentre[kNumModels] = {72.f, 84.f, 72.f, 84.f, 67.f, 62.f, 64.f, 62.f, 90.f, 76.f, 60.f, 65.f};
    const float centre = kCentre[model_];
    const ModelSpec& S = modelSpec(model_);
    int n = 0;
    float notes[kMaxSym];
    // chord tones over two octaves first, then the scale tones of the octave
    for (int pass = 0; pass < 2 && n < kMaxSym; ++pass) {
        const float* pcs = pass == 0 ? harmChord_ : harmScale_;
        const int np = pass == 0 ? nChord_ : nScale_;
        for (int oct = 0; oct < (pass == 0 ? 2 : 1); ++oct)
            for (int i = 0; i < np && n < kMaxSym; ++i) {
                float note = pcs[i];
                while (note < centre - 6.f + period_ * (float)oct) note += period_;
                bool dup = false;
                for (int k = 0; k < n; ++k) dup |= std::fabs(notes[k] - note) < 0.5f;
                if (!dup) notes[n++] = note;
            }
    }
    if (n == 0) {  // no harmony yet: an open fifth on C
        notes[n++] = centre - 6.f;
        notes[n++] = centre + 1.f;
    }
    nSym_ = n;
    for (int e = 0; e < nSym_; ++e) {
        const float f1 = midiToHz(notes[e]);
        sF_[e] = f1;
        float gl, gr;
        panGains(clampf((notes[e] - centre) / 18.f, -1.f, 1.f) * set_.width, gl, gr);
        for (int k = 0; k < kSymModes; ++k) {
            const int j = e * kSymModes + k;
            const float f = f1 * sRatio_[k];
            if (sRatio_[k] <= 0.f || f > 0.42f * fs_) { sa2_[j] = sA_[j] = sb_[j] = sL_[j] = sR_[j] = 0.f; continue; }
            modal(f, modeSigma(S, f1, f, set_.decay, set_.hfDamp), k_, sa2_[j], sA_[j]);
            const float M = 0.02f * sMassRel_[k] * std::sqrt(523.f / f1);
            sb_[j] = k_ * k_ * (1.f + sa2_[j]) / (2.f * M);
            const float g = kSymOut * S.sympathy * fs_ * (k == 0 ? 1.f : 0.6f);
            sL_[j] = g * gl;
            sR_[j] = g * gr;
        }
    }
}

void SharedPart::thump(float amp, float delay) {
    for (auto& t : th_)
        if (t.len == 0) {
            t.wait = std::max(0, (int)(delay * fs_));
            t.len = std::max(4, (int)(0.003f * fs_));
            t.pos = 0;
            t.amp = amp;
            return;
        }
}

void SharedPart::process(const float* force, const float* vol, int n, float* outL, float* outR, Rng& rng) {
    if (model_ < 0) return;
    if (symDirty_) buildSympathetic();
    const ModelSpec& S = modelSpec(model_);
    const BodySpec& B = S.body;
    const float w = set_.weight;
    const float gain = S.gain;
    const float bodyLvl = 2.f * set_.body;                 // Corps 0.5 = calibrated level
    const float cavLvl = 2.f * set_.resonator;
    const float symLvl = 2.f * set_.sympathy;
    if (symLvl <= 0.f && nSym_ > 0) {  // switched off: nothing of them is heard any more, nothing should linger
        std::memset(sq_, 0, sizeof(sq_));
        std::memset(sp_, 0, sizeof(sp_));
    }
    const float mech = set_.mech;
    const bool caps = nCaps_ > 0 && set_.buzz > 0.01f;
    const float gEff = kG * std::exp2((0.5f - set_.buzz) * 3.f);   // Grésillement: looser parts lift off sooner
    const float capLvl = std::sqrt(clampf(set_.buzz, 0.f, 1.f)) * 2.f;
    const bool whir = B.whir > 0.f && mech > 0.f;
    const float thumpLvl = B.thump * mech;
    float act = 0.f, uMax = 0.f;
    if (capsAsleep_ && capWake_) capsAsleep_ = false;
    for (int t = 0; t < n; ++t) {
        // ---- mechanism: action thumps (a raised-cosine force into the body + a short click)
        float fThump = 0.f;
        for (auto& th : th_) {
            if (th.len == 0) continue;
            if (th.wait > 0) { --th.wait; continue; }
            const float ph = (float)th.pos / (float)th.len;
            fThump += th.amp * (0.5f - 0.5f * std::cos(kTwoPi * ph));
            if (th.pos == 0) {
                clickEnv_ = std::max(clickEnv_, th.amp);
                clickDec_ = std::exp(-1.f / (0.004f * fs_));
                clickA_ = 1.f - std::exp(-kTwoPi * std::min(B.thumpHz * 4.f, 0.4f * fs_) / fs_);
            }
            if (++th.pos >= th.len) th = Thump();
        }
        // the force the objects send through their mount (low-passed: the mount and the wood pass little above forceLp)
        lp1_ += lpA_ * ((force ? force[t] : 0.f) * w - lp1_);
        lp2_ += lpA_ * (lp1_ - lp2_);
        const float Fin = lp2_ + fThump * kThumpForce * thumpLvl;
        // ---- body
        float bl = 0.f, br = 0.f, uRat = 0.f, uVol = 0.f;
        for (int i = 0; i < nb_; ++i) {
            const float pn = ba2_[i] * bp_[i] + bA_[i] * bq_[i] + bb_[i] * Fin;
            bp_[i] = pn;
            bq_[i] += pn;
            bl += bL_[i] * pn;
            br += bR_[i] * pn;
            uRat += bRat_[i] * bq_[i];
            uVol += bVol_[i] * pn;
        }
        float L = bl * bodyLvl, R = br * bodyLvl;
        // ---- cavity
        if (hasCavity_) {
            const float U = (vol ? vol[t] : 0.f) * w + uVol * fs_;
            const float pn = ha2_ * hp_ + hA_ * hq_ + hb_ * U;
            hp_ = pn;
            hq_ += pn;
            const float c = hGain_ * pn * cavLvl;
            L += c;
            R += c;
        }
        // ---- buzzers: unilateral contact with the body (energy-quadratised power law), gravity holds them down
        uMax = std::max(uMax, std::fabs(uRat));
        if (caps && !capsAsleep_) {
            const float Ac = k_ * k_ / capMass_;
            for (int c = 0; c < nCaps_; ++c) {
                Cap& cp = caps_[c];
                const float u = uRat * cp.sign * (1.f - 0.3f * (float)c);
                // in flight, the nail / wire that holds the part pulls it back towards the body (spring, ~300 Hz)
                const float lift = std::max(cp.z1 - u, 0.f);
                const float zFree = 2.f * cp.z1 - cp.z0 - k_ * k_ * (gEff + capW2_ * lift);
                const float etaN = u - cp.z1;      // compression now (body above the cap's underside)
                const float etaFree = u - zFree;   // body motion over one sample is small: u^{n+1} ~ u^n
                float g = 0.f, Z = 0.f;
                if (etaN > 0.f) {
                    g = std::sqrt(0.5f * capK_ * (capP_ + 1.f)) * std::pow(etaN, 0.5f * (capP_ - 1.f));
                    Z = 0.25f * g * g + capLam_ * capK_ * std::pow(etaN, capP_) * 0.5f * fs_;
                } else {
                    cp.psi = 0.f;
                }
                float F = (g * cp.psi + Z * (etaFree - cp.etaPrev)) / (1.f + Z * Ac);
                if (!(F > 0.f)) F = 0.f;
                const float etaNext = etaFree - Ac * F;
                float psiN = cp.psi + 0.5f * g * (etaNext - cp.etaPrev);
                if (F == 0.f || psiN < 0.f) psiN = 0.f;
                cp.psi = psiN;
                cp.etaPrev = etaN;
                cp.z0 = cp.z1;
                cp.z1 = zFree + k_ * k_ * F / capMass_;
                // keep the cap near the body (it rests on it; a runaway would only come from a numerical fault)
                if (cp.z1 > u + 0.01f) { cp.z1 = u + 0.01f; cp.z0 = cp.z1; }
                if (cp.z1 < u - 0.01f) { cp.z1 = u - 0.01f; cp.z0 = cp.z1; }
                // impacts ring the cap; the steady weight (m g) does not
                const float Fdyn = F - capMass_ * gEff;
                if (F > 0.f && !cp.touching) ++capHits_;  // a landing
                cp.touching = F > 0.f;
                float cs = 0.f;
                for (int j = 0; j < kCapModes; ++j) {
                    const float pn = capA2_[j] * cp.mp[j] + capAA_[j] * cp.mq[j] + capB_[j] * Fdyn;
                    cp.mp[j] = pn;
                    cp.mq[j] += pn;
                    cs += capOut_[j] * pn;
                }
                cs *= capLvl;
                L += cs * (c & 1 ? 0.7f : 1.f);
                R += cs * (c & 1 ? 1.f : 0.7f);
            }
        }
        // ---- sympathetic objects (driven by the body force)
        if (symLvl > 0.f && nSym_ > 0) {
            const float Fs = Fin * kSymCouple;
            float sl = 0.f, sr = 0.f;
            for (int j = 0; j < nSym_ * kSymModes; ++j) {
                const float pn = sa2_[j] * sp_[j] + sA_[j] * sq_[j] + sb_[j] * Fs;
                sp_[j] = pn;
                sq_[j] += pn;
                sl += sL_[j] * pn;
                sr += sR_[j] * pn;
            }
            L += sl * symLvl;
            R += sr * symLvl;
        }
        // ---- clicks of the action and the music-box governor
        if (clickEnv_ > 1e-5f) {
            clickLp_ += clickA_ * (rng.bi() - clickLp_);
            const float c = clickLp_ * clickEnv_ * kClickOut * thumpLvl;
            L += c;
            R += c;
            clickEnv_ *= clickDec_;
            if (clickEnv_ <= 1e-5f) clickEnv_ = 0.f;
        }
        activity_ *= actDec_;
        if (whir) {
            if (activity_ > 1e-4f) {
                whirPhase_ += 31.f * k_;  // fan blades of the governor
                if (whirPhase_ >= 1.f) whirPhase_ -= 1.f;
                whirLp1_ += whirA1_ * (rng.bi() - whirLp1_);
                whirLp2_ += whirA2_ * (whirLp1_ - whirLp2_);
                const float bp = whirLp1_ - whirLp2_;
                const float am = 0.6f + 0.4f * std::sin(kTwoPi * whirPhase_);
                const float c = bp * am * activity_ * B.whir * mech * 0.004f;
                L += c;
                R += c * 0.8f;
            }
        }
        L *= gain;  // the instrument's output calibration (LamesModels: gain)
        R *= gain;
        outL[t] += L;
        outR[t] += R;
        act = std::max(act, std::fabs(L) + std::fabs(R));
    }
    for (int i = 0; i < nb_; ++i) { bq_[i] = flushDenorm(bq_[i]); bp_[i] = flushDenorm(bp_[i]); }
    for (int j = 0; j < nSym_ * kSymModes; ++j) { sq_[j] = flushDenorm(sq_[j]); sp_[j] = flushDenorm(sp_[j]); }
    hq_ = flushDenorm(hq_);
    hp_ = flushDenorm(hp_);
    // (WebAssembly has no flush-to-zero mode: a mount filter dying into denormals would slow every mode it feeds)
    lp1_ = flushDenorm(lp1_);
    lp2_ = flushDenorm(lp2_);
    // buzzers at rest on a still body fall asleep (their resting contact would otherwise chatter at -160 dB forever);
    // they wake up as soon as the body moves by more than a nanometre
    capWake_ = uMax > 1e-9f;
    if (nCaps_ > 0 && !capsAsleep_ && !capWake_) {
        float ce = 0.f;
        bool touching = true;
        for (int c = 0; c < nCaps_; ++c) {
            touching &= caps_[c].touching;
            for (int j = 0; j < kCapModes; ++j) ce += caps_[c].mp[j] * caps_[c].mp[j];
        }
        // (a resting contact may keep a residual chatter around -130 dB: below -120 dB the parts are at rest)
        if (touching && ce * capOut_[0] * capOut_[0] < 1e-12f) {
            capsAsleep_ = true;
            for (int c = 0; c < nCaps_; ++c) {
                Cap& cp = caps_[c];
                const float sign = cp.sign;
                cp = Cap();
                cp.sign = sign;
                // static rest: compression under the weight, the matching contact energy
                const float gEff = kG * std::exp2((0.5f - set_.buzz) * 3.f);
                const float eta = std::pow(capMass_ * gEff / capK_, 1.f / capP_);
                cp.z0 = cp.z1 = -eta;
                cp.etaPrev = eta;
                cp.psi = std::sqrt(2.f * capK_ * std::pow(eta, capP_ + 1.f) / (capP_ + 1.f));
            }
        }
    }
    bodyLevel_ = act;
    bool pend = false;
    for (const auto& th : th_) pend |= th.len > 0;
    // silent once the output and the stored motion are negligible (the buzzers then rest)
    float e = 0.f;
    for (int i = 0; i < nb_; ++i) e += bp_[i] * bp_[i];
    for (int j = 0; j < nSym_ * kSymModes; ++j) e += sp_[j] * sp_[j] * 1e-2f;
    e += hp_ * hp_ * 1e6f;
    dbg_[0] = act; dbg_[1] = e; dbg_[2] = activity_; dbg_[3] = clickEnv_; dbg_[4] = pend ? 1.f : 0.f;
    dbg_[5] = capsAsleep_ ? 1.f : 0.f;
    silent_ = !pend && act < 1e-6f && e < 1e-22f && activity_ < 1e-4f && clickEnv_ < 1e-5f && (nCaps_ == 0 || capsAsleep_ || set_.buzz <= 0.01f);
}

}  // namespace lames
}  // namespace pnb
