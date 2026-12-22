// Penombre — "Lames": modal object + energy-quadratised contact. See LamesVoice.h.
#include "LamesVoice.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace pnb {
namespace lames {

namespace {
constexpr float kQMax = 5e-3f;   // clip of the displacement entering the quadratic coupling (5 mm)
constexpr float kTubeOut = 1000.f;  // air resonator output per m^3/s of resonant volume velocity
inline float lane(const float* a) {
    return ((a[0] + a[1]) + (a[2] + a[3])) + ((a[4] + a[5]) + (a[6] + a[7]));
}
}  // namespace

void LamesVoice::prepare(float fs) {
    fs_ = fs;
    k_ = 1.f / fs;
    reset();
}

void LamesVoice::reset() {
    std::memset(q_, 0, sizeof(q_));
    std::memset(p_, 0, sizeof(p_));
    c_ = Contact();
    pendingPluck_ = false;
    active_ = fading_ = false;
    fadeGain_ = 1.f;
    level_ = 0.f;
    damp_ = dampTarget_ = 0.f;
    dampApplied_ = -1.f;
    for (int i = 0; i < kMaxTubes; ++i) tq_[i] = tp_[i] = 0.f;
    waitN_ = 0;
    waitKind_ = 0;
    disc0_ = disc1_ = discApplied_ = 1.f;
    discDetune_ = 0.f;
    panOff_ = 0.f;
}

// ---------------------------------------------------------------------------------------------------------------
void LamesVoice::beginDesign() {
    layers_ = 0;
    prevTubes_ = nTube_;
    nTube_ = 0;
    nlLo_[0] = nlLo_[1] = nlHi_[0] = nlHi_[1] = -1;
    nlAlpha_[0] = nlAlpha_[1] = 0.f;
    prevN_ = n_;
    n_ = 0;
}

void LamesVoice::addLayer(const ModalSet& s, float weight, float gain, float drive, float beatHz, float damperR, int tube,
                          float tubeQ, float tubeGain, float tubeLoad, float tubeRatio) {
    if (layers_ >= 2 || s.n <= 0) return;
    int start = (n_ + kLanes - 1) & ~(kLanes - 1);
    for (int j = n_; j < start && j < kMaxVoiceModes; ++j) {
        w0_[j] = 0.f; mass_[j] = 1.f; phi_[j] = 0.f; rad_[j] = 0.f; bodyW_[j] = volW_[j] = 0.f; sD_[j] = 0.f;
        sSup_[j] = 1.f; sEta_[j] = sHf_[j] = sExtra_[j] = 0.f; side_[j] = 0.f; driven_[j] = false;
    }
    if (start >= kMaxVoiceModes) return;
    n_ = start;
    const float sw = std::sqrt(clampf(weight, 0.f, 1.f));
    // (modes above 22 kHz are not heard: at 2x the decimator would remove them; they still cost)
    const float fMax = std::min(0.45f * fs_, 22000.f);
    const float f1 = s.f[0];
    const bool twin = beatHz > 0.01f;
    const float tw = twin ? 0.5f * beatHz / f1 : 0.f;
    const float g = gain * (twin ? 0.72f : 1.f);
    const int L = layers_++;
    layerStart_[L] = n_;
    layerPan_[L] = clampf(s.pan, -1.f, 1.f);
    int map[kMaxSet];
    // the air resonator under the object is driven by its fundamental's volume velocity: orient the drive so that it
    // reinforces the fundamental (the open end faces the listener with the object)
    const float volSign = s.vol[0] < 0.f ? -1.f : 1.f;
    for (int pass = 0; pass < (twin ? 2 : 1); ++pass) {
        const float fm = pass == 0 ? 1.f - tw : 1.f + tw;
        for (int i = 0; i < s.n; ++i) {
            if (pass == 0) map[i] = -1;
            const float f = s.f[i] * fm;
            if (f >= fMax || n_ >= kMaxVoiceModes) continue;
            const int j = n_++;
            if (pass == 0) map[i] = j;
            w0_[j] = kTwoPi * f;
            sSup_[j] = s.sSup[i]; sEta_[j] = s.sEta[i]; sHf_[j] = s.sHf[i]; sExtra_[j] = 0.f;
            mass_[j] = s.mass[i];
            phi_[j] = s.phiS[i] * sw;
            driven_[j] = pass == 1;
            sD_[j] = damperR * s.phiD[i] * s.phiD[i] / (2.f * s.mass[i]);
            rad_[j] = s.rad[i] * g * sw;
            side_[j] = s.side[i] * (pass == 1 ? -1.f : 1.f);
            bodyW_[j] = s.body[i] * sw * drive;
            volW_[j] = s.vol[i] * sw * volSign * drive;
        }
    }
    layerEnd_[L] = n_;
    if (s.nlLow >= 0 && s.nlHigh >= 0 && map[s.nlLow] >= 0 && map[s.nlHigh] >= 0 &&
        (map[s.nlLow] / kLanes) == (map[s.nlHigh] / kLanes)) {
        nlLo_[L] = map[s.nlLow];
        nlHi_[L] = map[s.nlHigh];
        nlAlpha_[L] = s.nlAlpha;
    }
    // air resonator(s) tuned to the fundamental: closed tube (f, ~3f) or box (f); the air column also loads the bar
    // (radiation damping of the modes it resonates with)
    if (tube > 0 && nTube_ + 2 <= kMaxTubes) {
        const int nt = tube == 1 ? 2 : 1;
        for (int t = 0; t < nt; ++t) {
            // closed tube: odd resonances, the second a little under 3 f (the end correction grows with frequency)
            tubeF0_[nTube_] = f1 * tubeRatio * (t == 0 ? 1.f : 2.98f);
            tubeQ_[nTube_] = tubeQ * (t == 0 ? 1.f : 1.6f);
            tubeG_[nTube_] = kTubeOut * tubeGain * g * sw * (t == 0 ? 1.f : 0.35f);
            ++nTube_;  // (its air keeps moving when the same bar is struck again: endDesign clears it otherwise)
        }
        // the load falls off as the tube is detuned from the mode (a resonance of quality tubeQ)
        for (int j = layerStart_[L]; j < layerEnd_[L]; ++j) {
            const float rel = w0_[j] / (kTwoPi * f1);
            if (std::fabs(rel - 1.f) < 0.03f) {
                const float x = 2.f * tubeQ * (rel / tubeRatio - 1.f);
                const float nominal = sigmaOf(sSup_[j], sEta_[j], sHf_[j], 0.5f, 0.5f);
                sExtra_[j] = (tubeLoad > 0.f ? tubeLoad * nominal : 0.4f) / (1.f + x * x);
            }
        }
        tubeAppliedTune_ = -99.f;
    }
}

void LamesVoice::endDesign(bool keepState) {
    np_ = (n_ + kLanes - 1) & ~(kLanes - 1);
    for (int j = n_; j < np_; ++j) {
        w0_[j] = 0.f; mass_[j] = 1.f; phi_[j] = 0.f; rad_[j] = 0.f; bodyW_[j] = volW_[j] = 0.f; sD_[j] = 0.f;
        sSup_[j] = 1.f; sEta_[j] = sHf_[j] = sExtra_[j] = 0.f; side_[j] = 0.f; driven_[j] = false;
    }
    if (!keepState || n_ != prevN_ || nTube_ != prevTubes_) {
        std::memset(q_, 0, sizeof(float) * (size_t)kMaxVoiceModes);
        std::memset(p_, 0, sizeof(float) * (size_t)kMaxVoiceModes);
        for (int i = 0; i < kMaxTubes; ++i) tq_[i] = tp_[i] = 0.f;
        c_ = Contact();
        pendingPluck_ = false;
    } else {
        for (int j = n_; j < np_; ++j) q_[j] = p_[j] = 0.f;
    }
    useB_ = useV_ = false;
    for (int j = 0; j < n_; ++j) {
        useB_ |= bodyW_[j] != 0.f;
        useV_ |= volW_[j] != 0.f;
    }
    useV_ |= nTube_ > 0;
    for (int j = 0; j < np_; ++j) w_[j] = w0_[j] * bend_;
    dampApplied_ = -1.f;
    computeCoefs(0, np_);
    stereoDirty_ = true;
    setStereo(width_);
    tubeAppliedTune_ = -99.f;
    setTubeLevel(tubeLevel_, tubeTune_);
    active_ = true;
    fading_ = false;
    fadeGain_ = 1.f;
}

void LamesVoice::computeCoefs(int from, int to) {
    float Y = 0.f;
    for (int j = from; j < to; ++j) {
        const float w = w_[j];
        if (w <= 0.f) {
            a2_[j] = A_[j] = b_[j] = obs_[j] = 0.f;
            sig_[j] = 0.f;
            continue;
        }
        float sg = sigmaOf(sSup_[j], sEta_[j], sHf_[j], decay_, hfDamp_) + sExtra_[j] * tubeLevel_ * discApplied_ + damp_ * sD_[j];
        sg = std::min(sg, 0.45f * w);
        sig_[j] = sg;
        const float r = std::exp(-sg * k_);
        const float s = std::sin(0.5f * w * k_);
        a2_[j] = r * r;
        A_[j] = -(1.f - r) * (1.f - r) - 4.f * r * s * s;
        b_[j] = k_ * k_ * (1.f + r * r) / (2.f * mass_[j]) * phi_[j];
        obs_[j] = driven_[j] ? 0.f : phi_[j];
        Y += b_[j] * obs_[j];
    }
    if (from == 0 && to >= np_) Y_ = Y;
    else {
        Y = 0.f;
        for (int j = 0; j < np_; ++j) Y += b_[j] * obs_[j];
        Y_ = Y;
    }
    for (int L = 0; L < 2; ++L) {
        if (nlLo_[L] < 0) continue;
        const int lo = nlLo_[L], hi = nlHi_[L];
        nlBL_[L] = k_ * k_ * (1.f + a2_[lo]) / (2.f * mass_[lo]);
        nlBH_[L] = k_ * k_ * (1.f + a2_[hi]) / (2.f * mass_[hi]);
    }
    dampApplied_ = damp_;
}

void LamesVoice::refreshTubeLoad() {
    // only the modes the tubes load move: their coefficients, then the contact admittance
    for (int j = 0; j < np_; ++j) {
        if (sExtra_[j] <= 0.f || w_[j] <= 0.f) continue;
        const float w = w_[j];
        float sg = sigmaOf(sSup_[j], sEta_[j], sHf_[j], decay_, hfDamp_) + sExtra_[j] * tubeLevel_ * discApplied_ + damp_ * sD_[j];
        sg = std::min(sg, 0.45f * w);
        sig_[j] = sg;
        const float r = std::exp(-sg * k_);
        const float sn = std::sin(0.5f * w * k_);
        a2_[j] = r * r;
        A_[j] = -(1.f - r) * (1.f - r) - 4.f * r * sn * sn;
        b_[j] = k_ * k_ * (1.f + r * r) / (2.f * mass_[j]) * phi_[j];
    }
    float Y = 0.f;
    for (int j = 0; j < np_; ++j) Y += b_[j] * obs_[j];
    Y_ = Y;
}

void LamesVoice::setDisc(float open0, float open1, float detuneSemis) {
    disc0_ = clampf(open0, 0.f, 1.f);
    disc1_ = clampf(open1, 0.f, 1.f);
    if (nTube_ <= 0) return;
    const float mid = 0.5f * (disc0_ + disc1_);
    if (std::fabs(mid - discApplied_) > 2e-3f) {
        discApplied_ = mid;
        if (active_) refreshTubeLoad();
    }
    if (std::fabs(detuneSemis - discDetune_) > 1e-3f) {
        discDetune_ = detuneSemis;
        tubeAppliedTune_ = -99.f;
        setTubeLevel(tubeLevel_, tubeTune_);
    }
}

void LamesVoice::setLosses(float decay, float hfDamp) {
    if (std::fabs(decay - decay_) < 1e-4f && std::fabs(hfDamp - hfDamp_) < 1e-4f) return;
    decay_ = decay;
    hfDamp_ = hfDamp;
    if (active_) computeCoefs(0, np_);
}

void LamesVoice::setStereo(float width) {
    if (!stereoDirty_ && std::fabs(width - width_) < 1e-4f) return;
    stereoDirty_ = false;
    width_ = width;
    for (int L = 0; L < std::max(layers_, 1); ++L) {
        // the keys spread across the instrument with the width; the modes' own radiation adds the rest
        float gl, gr;
        panGains(clampf(layerPan_[L] * (0.3f + 0.7f * width) + panOff_, -1.f, 1.f), gl, gr);
        gl *= 1.41421356f;
        gr *= 1.41421356f;
        const int from = L == 0 ? 0 : layerStart_[L];
        const int to = L + 1 < layers_ ? layerStart_[L + 1] : np_;
        for (int j = from; j < to; ++j) {
            const float s = side_[j] * width;
            cL_[j] = rad_[j] * (1.f + s) * gl * fs_;
            cR_[j] = rad_[j] * (1.f - s) * gr * fs_;
            cB_[j] = bodyW_[j];
            cV_[j] = volW_[j] * fs_;
        }
    }
}

void LamesVoice::setTubeLevel(float level, float tune) {
    if (std::fabs(level - tubeLevel_) > 1e-4f) {
        tubeLevel_ = level;
        if (active_) computeCoefs(0, np_);
    }
    if (std::fabs(tune - tubeAppliedTune_) < 1e-4f && nTube_ > 0) return;
    tubeTune_ = tune;
    tubeAppliedTune_ = tune;
    const float ratio = std::exp2((tune + discDetune_) / 12.f) * bend_;
    for (int t = 0; t < nTube_; ++t) {
        const float w = std::min(kTwoPi * tubeF0_[t] * ratio, 0.9f * kPi * fs_);
        const float sg = w / (2.f * tubeQ_[t]);
        const float r = std::exp(-sg * k_);
        const float s = std::sin(0.5f * w * k_);
        ta2_[t] = r * r;
        tA_[t] = -(1.f - r) * (1.f - r) - 4.f * r * s * s;
        // unit mass, drive 2 sigma U: the resonator's velocity equals the volume velocity at resonance (band-pass)
        tb_[t] = k_ * k_ * (1.f + r * r) * 0.5f * 2.f * sg;
    }
}

void LamesVoice::setDamping(float amount, float tc) {
    dampTarget_ = clampf(amount, 0.f, 1.f);
    dampCoef_ = tc <= 0.f ? 1.f : 1.f - std::exp(-(float)kMaxBlock * k_ / tc);
}

void LamesVoice::setBend(float semitones) {
    const float b = std::exp2(semitones / 12.f);
    if (std::fabs(b - bend_) < 1e-6f) return;
    bend_ = b;
    for (int j = 0; j < np_; ++j) w_[j] = w0_[j] * b;
    if (active_) {
        computeCoefs(0, np_);
        tubeAppliedTune_ = -99.f;
        setTubeLevel(tubeLevel_, tubeTune_);
    }
}

float LamesVoice::modeDecay(int i) const { return sig_[i]; }

// ---------------------------------------------------------------------------------------------------------------
void LamesVoice::strike(const ContactDesign& c, float velocity, int delay) {
    if (!active_) return;
    if (delay > 0) {
        waitN_ = delay;
        waitKind_ = 1;
        waitC_ = c;
        waitVel_ = velocity;
        return;
    }
    startStrike(c, velocity);
}

void LamesVoice::startStrike(const ContactDesign& c, float velocity) {
    pendingPluck_ = false;
    waitN_ = 0;
    float un = 0.f, uPrev = 0.f;
    for (int j = 0; j < np_; ++j) {
        un += obs_[j] * q_[j];
        uPrev += obs_[j] * (q_[j] - p_[j]);
    }
    Contact& C = c_;
    C = Contact();
    C.active = true;
    C.kind = c.kind;
    C.m = std::max(c.mass, 1e-4f);
    C.K = C.K0 = std::max(c.K, 1.f);
    C.p = clampf(c.p, 1.f, 4.f);
    C.lam = std::max(c.lambda, 0.f);
    C.noise = c.noise;
    C.nA = 1.f - std::exp(-kTwoPi * std::min(c.noiseHz, 0.45f * fs_) * k_);
    C.maxCount = (int)(0.25f * fs_);
    cTime_ = 0.f;
    cPeak_ = 0.f;
    eBal_ = 0.f;
    peakLevel_ = level_;
    ++cCount_;
    if (c.kind == kStrike) {
        C.v = std::max(c.v * velocity, 1e-4f);
        C.y1 = un;
        C.y0 = un - C.v * k_;
        C.etaPrev = C.y0 - uPrev;
        C.psi = 0.f;
        eIn_ = 0.5f * C.m * C.v * C.v;
    } else if (c.kind == kPluck) {
        // the plucker has pushed the tine quasi-statically to `lift` at its contact point: start from that static
        // deflection (exact for the discrete system: q = b F / (-A)), the plucker then slips off
        const float lift = std::max(c.lift * velocity, 1e-7f);
        float C1 = 0.f;
        for (int j = 0; j < np_; ++j)
            if (A_[j] < 0.f) C1 += obs_[j] * b_[j] / (-A_[j]);
        const float F0 = C1 > 0.f ? lift / C1 : 0.f;
        un = 0.f;
        for (int j = 0; j < np_; ++j) {
            if (A_[j] < 0.f) q_[j] += b_[j] * F0 / (-A_[j]);  // q^n and q^{n-1} both move: no velocity jump
            un += obs_[j] * q_[j];
        }
        const float eta0 = std::pow(F0 / C.K, 1.f / C.p);
        C.v = c.v;
        C.y1 = un + eta0;
        C.y0 = C.y1 - C.v * k_;
        C.etaPrev = eta0;
        C.psi = std::sqrt(2.f * C.K * std::pow(eta0, C.p + 1.f) / (C.p + 1.f));
        C.lift = lift;
        C.releasing = true;
        C.relLen = std::max(2.f, c.slip * fs_);
        C.relPos = 0.f;
        eIn_ = 0.5f * F0 * lift;  // elastic energy stored in the tine
    } else {  // stop
        C.v = 0.f;
        C.y1 = C.y0 = c.lift;  // stop surface (negative: below the rest position)
        C.etaPrev = C.y0 - uPrev;
        C.psi = 0.f;
        eIn_ = 0.f;
    }
}

void LamesVoice::damperThenPluck(const ContactDesign& stop, const ContactDesign& next, float velocity, float seconds, int delay) {
    if (!active_) return;
    if (delay > 0) {
        waitN_ = delay;
        waitKind_ = 2;
        waitC_ = stop;
        waitNext_ = next;
        waitVel_ = velocity;
        waitSecs_ = seconds;
        return;
    }
    startStrike(stop, 1.f);
    c_.maxCount = std::max(1, (int)(seconds * fs_));
    pend_ = next;
    pendVel_ = velocity;
    pendingPluck_ = true;
}

void LamesVoice::startFade(float seconds) {
    fading_ = true;
    fadeStep_ = 1.f / std::max(1.f, seconds * fs_);
}

// ---------------------------------------------------------------------------------------------------------------
void LamesVoice::contactStep(float un, float uf, float& F) {
    Contact& C = c_;
    float yFree;
    float Ac = Y_;
    if (C.kind == kStrike) {
        yFree = 2.f * C.y1 - C.y0;
        Ac += k_ * k_ / C.m;
    } else {
        yFree = C.y1 + C.v * k_;
    }
    const float etaN = C.y1 - un;
    const float etaFree = yFree - uf;
    float g = 0.f, Z = 0.f;
    if (etaN > 0.f) {
        const float ep = std::pow(etaN, C.p);
        g = std::sqrt(0.5f * C.K * (C.p + 1.f)) * std::pow(etaN, 0.5f * (C.p - 1.f));
        Z = 0.25f * g * g + C.lam * C.K * ep * 0.5f * fs_;
    } else {
        C.psi = 0.f;  // separated: the contact holds no energy
    }
    F = (g * C.psi + Z * (etaFree - C.etaPrev)) / (1.f + Z * Ac);
    if (!(F > 0.f)) F = 0.f;  // no adhesion (also catches NaN)
    const float etaNext = etaFree - Ac * F;
    float psiN = C.psi + 0.5f * g * (etaNext - C.etaPrev);
    if (F == 0.f || psiN < 0.f) psiN = 0.f;  // only ever removes stored energy
    // energy created by the contact over this step (elastic part exact, damping >= 0): should stay <= 0 (tests)
    eBal_ += 0.5f * (psiN * psiN - C.psi * C.psi) - F * (etaNext - C.etaPrev) * 0.5f;
    C.psi = psiN;
    C.etaPrev = etaN;
    C.y0 = C.y1;
    C.y1 = C.kind == kStrike ? yFree - k_ * k_ * F / C.m : yFree;
    ++C.count;
    if (F > 0.f) {
        cTime_ += k_;
        cPeak_ = std::max(cPeak_, F);
    }
    // end of the contact
    if (C.kind == kStrike) {
        if (etaNext < 0.f && !C.separated) C.separated = true;
        if (C.separated) {
            // after the rebound the player's wrist pulls the mallet away: a 400 m/s^2 acceleration from 1 ms on (the
            // re-contacts of that first millisecond are the real double strikes of a soft mallet on a light object)
            ++C.sepCount;
            if (C.sepCount > (int)(1e-3f * fs_)) C.y1 -= 400.f * k_ * k_;
            if (etaNext < -3e-3f || C.sepCount > (int)(0.04f * fs_)) C.active = false;
        }
    } else if (C.kind == kPluck) {
        if (!C.releasing && un >= C.lift) C.releasing = true;
        if (C.releasing) {
            // the plucker slides off the tip: its grip vanishes smoothly over the slip time (raised cosine: no corner,
            // the release excites the tine up to ~ 1 / slip, like a real thumb pad or pin)
            C.relPos += 1.f;
            const float Kn = C.relPos >= C.relLen ? 0.f : C.K0 * 0.5f * (1.f + std::cos(kPi * C.relPos / C.relLen));
            C.psi *= C.K > 0.f ? std::sqrt(Kn / C.K) : 0.f;  // V scales with K: the stored energy only decreases
            C.K = Kn;
            if (C.relPos >= C.relLen) C.active = false;
        }
    }
    if (C.count > C.maxCount) C.active = false;
}

void LamesVoice::renderContact(int from, int n, float* lanes, Rng& rng, int& done) {
    float* aL = lanes;
    float* aR = lanes + kMaxBlock * kLanes;
    float* aB = lanes + 2 * kMaxBlock * kLanes;
    float* aV = lanes + 3 * kMaxBlock * kLanes;
    int t = from;
    for (; t < n; ++t) {
        if (!c_.active) {
            if (pendingPluck_) {
                pendingPluck_ = false;
                startStrike(pend_, pendVel_);
            } else {
                break;
            }
        }
        float un = 0.f, uf = 0.f;
        for (int j = 0; j < np_; ++j) {
            const float pf = a2_[j] * p_[j] + A_[j] * q_[j];
            pf_[j] = pf;
        }
        for (int L = 0; L < layers_; ++L) {
            if (nlLo_[L] < 0 || nlAlpha_[L] == 0.f) continue;
            const float ql = clampf(q_[nlLo_[L]], -kQMax, kQMax), qh = clampf(q_[nlHi_[L]], -kQMax, kQMax);
            pf_[nlLo_[L]] += nlBL_[L] * (-2.f * nlAlpha_[L] * ql * qh);
            pf_[nlHi_[L]] += nlBH_[L] * (-nlAlpha_[L] * ql * ql);
        }
        for (int j = 0; j < np_; ++j) {
            un += obs_[j] * q_[j];
            uf += obs_[j] * (q_[j] + pf_[j]);
        }
        float F = 0.f;
        contactStep(un, uf, F);
        float* l = aL + t * kLanes;
        float* r = aR + t * kLanes;
        float* bo = aB + t * kLanes;
        float* vo = aV + t * kLanes;
        for (int j = 0; j < np_; ++j) {
            const float pn = pf_[j] + b_[j] * F;
            p_[j] = pn;
            q_[j] += pn;
            const int ln = j & (kLanes - 1);
            l[ln] += cL_[j] * pn;
            r[ln] += cR_[j] * pn;
            bo[ln] += cB_[j] * q_[j];
            vo[ln] += cV_[j] * pn;
        }
        // contact noise (scraping pin, nail, finger slap): white noise shaped by the force
        if (c_.noise > 0.f && F > 0.f) {
            c_.nLp += c_.nA * (rng.bi() * F / std::max(cPeak_, 1e-9f) - c_.nLp);
            const float nz = c_.noise * c_.nLp * noiseScale_;
            l[0] += nz;
            r[0] += nz;
        }
    }
    done = t;
}

template <bool kB, bool kV>
void LamesVoice::renderFree(int from, int n, float* lanes) {
    if (from >= n) return;
    float* aL = lanes;
    float* aR = lanes + kMaxBlock * kLanes;
    float* aB = lanes + 2 * kMaxBlock * kLanes;
    float* aV = lanes + 3 * kMaxBlock * kLanes;
    for (int g = 0; g < np_; g += kLanes) {
        alignas(32) float lq[kLanes], lp[kLanes], la[kLanes], lA[kLanes], cl[kLanes], cr[kLanes], cb[kLanes], cv[kLanes];
        for (int j = 0; j < kLanes; ++j) {
            lq[j] = q_[g + j]; lp[j] = p_[g + j]; la[j] = a2_[g + j]; lA[j] = A_[g + j];
            cl[j] = cL_[g + j]; cr[j] = cR_[g + j]; cb[j] = cB_[g + j]; cv[j] = cV_[g + j];
        }
        int nlL = -1;
        for (int L = 0; L < layers_; ++L)
            if (nlLo_[L] >= g && nlLo_[L] < g + kLanes && nlAlpha_[L] != 0.f) nlL = L;
        if (nlL >= 0) {
            const int lo = nlLo_[nlL] - g, hi = nlHi_[nlL] - g;
            const float al = nlAlpha_[nlL], bl = nlBL_[nlL], bh = nlBH_[nlL];
            for (int t = from; t < n; ++t) {
                const float ql = clampf(lq[lo], -kQMax, kQMax), qh = clampf(lq[hi], -kQMax, kQMax);
                const float el = bl * (-2.f * al * ql * qh), eh = bh * (-al * ql * ql);
                for (int j = 0; j < kLanes; ++j) {
                    const float pn = la[j] * lp[j] + lA[j] * lq[j];
                    lp[j] = pn;
                }
                lp[lo] += el;
                lp[hi] += eh;
                for (int j = 0; j < kLanes; ++j) lq[j] += lp[j];
                float* l = aL + t * kLanes;
                float* r = aR + t * kLanes;
                for (int j = 0; j < kLanes; ++j) { l[j] += cl[j] * lp[j]; r[j] += cr[j] * lp[j]; }
                if (kB) { float* bo = aB + t * kLanes; for (int j = 0; j < kLanes; ++j) bo[j] += cb[j] * lq[j]; }
                if (kV) { float* vo = aV + t * kLanes; for (int j = 0; j < kLanes; ++j) vo[j] += cv[j] * lp[j]; }
            }
        } else {
            for (int t = from; t < n; ++t) {
                for (int j = 0; j < kLanes; ++j) {
                    const float pn = la[j] * lp[j] + lA[j] * lq[j];
                    lp[j] = pn;
                    lq[j] += pn;
                }
                float* l = aL + t * kLanes;
                float* r = aR + t * kLanes;
                for (int j = 0; j < kLanes; ++j) { l[j] += cl[j] * lp[j]; r[j] += cr[j] * lp[j]; }
                if (kB) { float* bo = aB + t * kLanes; for (int j = 0; j < kLanes; ++j) bo[j] += cb[j] * lq[j]; }
                if (kV) { float* vo = aV + t * kLanes; for (int j = 0; j < kLanes; ++j) vo[j] += cv[j] * lp[j]; }
            }
        }
        for (int j = 0; j < kLanes; ++j) { q_[g + j] = flushDenorm(lq[j]); p_[g + j] = flushDenorm(lp[j]); }
    }
}

void LamesVoice::render(int n, const VoiceBus& bus) {
    Rng& rng = rng_;
    if (!active_ || n <= 0) return;
    n = std::min(n, kMaxBlock);
    // damper / hand: smoothed amount, coefficients refreshed when it moved
    damp_ += (dampTarget_ - damp_) * dampCoef_;
    if (std::fabs(damp_ - dampTarget_) < 1e-4f) damp_ = dampTarget_;
    if (std::fabs(damp_ - dampApplied_) > 1e-3f || (damp_ == 0.f && dampApplied_ != 0.f)) computeCoefs(0, np_);

    float* lanes = lanes_;
    std::memset(lanes, 0, sizeof(float) * 4 * kMaxBlock * kLanes);
    int done = 0;
    if (waitN_ > 0) {
        // the strike is due later (micro-delay): the object rings on until then (a previous contact may still act)
        const int d = std::min(waitN_, n);
        int dd = 0;
        if (c_.active || pendingPluck_) renderContact(0, d, lanes, rng, dd);
        if (useB_) {
            if (useV_) renderFree<true, true>(dd, d, lanes);
            else renderFree<true, false>(dd, d, lanes);
        } else {
            if (useV_) renderFree<false, true>(dd, d, lanes);
            else renderFree<false, false>(dd, d, lanes);
        }
        waitN_ -= d;
        done = d;
        if (waitN_ == 0) {
            if (waitKind_ == 2) {
                startStrike(waitC_, 1.f);
                c_.maxCount = std::max(1, (int)(waitSecs_ * fs_));
                pend_ = waitNext_;
                pendVel_ = waitVel_;
                pendingPluck_ = true;
            } else {
                startStrike(waitC_, waitVel_);
            }
            waitKind_ = 0;
        }
    }
    if (waitN_ == 0 && (c_.active || pendingPluck_)) renderContact(done, n, lanes, rng, done);
    if (useB_) {
        if (useV_) renderFree<true, true>(done, n, lanes);
        else renderFree<true, false>(done, n, lanes);
    } else {
        if (useV_) renderFree<false, true>(done, n, lanes);
        else renderFree<false, false>(done, n, lanes);
    }
    // reduce the lanes, per-voice air resonators, fade
    const float* aL = lanes;
    const float* aR = lanes + kMaxBlock * kLanes;
    const float* aB = lanes + 2 * kMaxBlock * kLanes;
    const float* aV = lanes + 3 * kMaxBlock * kLanes;
    float gl = 1.f, gr = 1.f;
    if (nTube_ > 0) {
        panGains(clampf(layerPan_[0] * (0.3f + 0.7f * width_) + panOff_, -1.f, 1.f), gl, gr);
        gl *= 1.41421356f * fs_;
        gr *= 1.41421356f * fs_;
    }
    float peak = 0.f;
    const float dDisc = (disc1_ - disc0_) / (float)n;
    for (int t = 0; t < n; ++t) {
        float l = lane(aL + t * kLanes), r = lane(aR + t * kLanes);
        const float vol = useV_ ? lane(aV + t * kLanes) : 0.f;
        if (nTube_ > 0) {
            // the discs narrow the mouth: drive and radiation pass through the same opening
            const float open = disc0_ + dDisc * (float)t;
            const float vin = vol * open;
            float tub = 0.f;
            for (int k = 0; k < nTube_; ++k) {
                const float pn = ta2_[k] * tp_[k] + tA_[k] * tq_[k] + tb_[k] * vin;
                tp_[k] = pn;
                tq_[k] += pn;
                tub += tubeG_[k] * pn;
            }
            tub *= tubeLevel_ * open;
            l += tub * gl;
            r += tub * gr;
        }
        float g = 1.f;
        if (fading_) {
            fadeGain_ = std::max(0.f, fadeGain_ - fadeStep_);
            g = fadeGain_ * fadeGain_ * (3.f - 2.f * fadeGain_);
        }
        l *= g;
        r *= g;
        bus.L[t] += l;
        bus.R[t] += r;
        if (useB_) bus.force[t] += g * lane(aB + t * kLanes);
        if (useV_) bus.vol[t] += g * vol;
        peak = std::max(peak, std::max(std::fabs(l), std::fabs(r)));
    }
    for (int k = 0; k < nTube_; ++k) { tq_[k] = flushDenorm(tq_[k]); tp_[k] = flushDenorm(tp_[k]); }
    // level: incoherent sum of the modal contributions (does not vanish at zero crossings)
    float e = 0.f;
    for (int j = 0; j < np_; ++j) {
        const float wk = w_[j] * k_;
        const float c = std::fabs(cL_[j]) + std::fabs(cR_[j]);
        e += c * c * (p_[j] * p_[j] + wk * wk * q_[j] * q_[j]);
    }
    float te = 0.f;
    for (int k = 0; k < nTube_; ++k) te += tp_[k] * tp_[k];
    level_ = std::max(std::sqrt(e) * 0.5f, peak) * (fading_ ? fadeGain_ : 1.f) + std::sqrt(te) * fs_ * 1e-3f;
    if (!std::isfinite(level_)) {  // never expected (energy-stable scheme); keeps a fault from spreading
        reset();
        return;
    }
    if (fading_ && fadeGain_ <= 0.f) {
        active_ = false;
        fading_ = false;
    }
    // silent: 80 dB under the note's own peak, or under -114 dBFS
    peakLevel_ = std::max(peakLevel_, level_);
    if (!c_.active && !pendingPluck_ && waitN_ == 0 && level_ < std::max(2e-6f, 1e-4f * peakLevel_)) active_ = false;
}

double LamesVoice::energy() const {
    double E = 0.0;
    for (int j = 0; j < n_; ++j) {
        if (w_[j] <= 0.f) continue;
        // centred-scheme energy: M/2 [ ((q^n - q^{n-1})/k)^2 + w~^2 q^n q^{n-1} ], w~^2 k^2 = 2 - 2 cos(w k)/cosh(s k)
        const double k = k_, w = w_[j], s = sig_[j];
        const double wt2 = (2.0 - 2.0 * std::cos(w * k) / std::cosh(s * k)) / (k * k);
        const double qn = q_[j], qm = q_[j] - p_[j];
        E += 0.5 * mass_[j] * ((double)p_[j] * p_[j] / (k * k) + wt2 * qn * qm);
    }
    return E;
}

bool LamesVoice::finite() const {
    for (int j = 0; j < np_; ++j)
        if (!std::isfinite(q_[j]) || !std::isfinite(p_[j])) return false;
    return true;
}

}  // namespace lames
}  // namespace pnb
