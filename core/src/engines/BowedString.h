// Penombre — "Archet": intimate bowed-string physical model.
//
// Per string (one per player of each voice):
//   * digital waveguide in velocity waves, split at the bow point into a bridge-side and a nut/finger-side
//     round-trip delay (4-point Lagrange fractional reads), one-pole frequency-dependent loss at the bridge
//     (designed per note from T60 targets, phase delay compensated), stiffness dispersion (allpass chain,
//     phase delay compensated) at the finger;
//   * a short, heavily damped torsional waveguide sharing the bow contact point;
//   * bow-string junction solved every sample with a hyperbolic friction curve (static/dynamic coefficients,
//     stick-slip with hysteresis, rosin noise modulating the friction coefficient).
// Instrument bodies are modal banks (SoA, ~28 two-pole resonators incl. A0, CBR, B1-/B1+, bridge hill),
// one per section player, fed by the sum of bridge forces of all voices for that player.
#pragma once

#include <cstdint>
#include <vector>

#include "Instrument.h"

namespace pnb {
namespace archet {

constexpr int kMaxVoices = 8;
constexpr int kMaxPlayers = 4;
constexpr int kSub = 32;         // internal control sub-block (samples at the internal rate)
constexpr int kDispStages = 4;   // stiffness allpass chain length
constexpr int kMaxModes = 32;    // body modal bank capacity
constexpr int kResampleMax = 160; // history re-timed when a string changes its sub-stepping
constexpr float kMinF0 = 25.f;   // lowest supported fundamental (Hz)

// ---------------------------------------------------------------------------
/// Power-of-two ring buffer with 4-point Lagrange fractional reads.
/// read(D): delay D (>= 2) relative to the sample about to be written.
class FracDelay {
public:
    void init(int maxDelay) {
        size_ = nextPow2(std::max(8, maxDelay + 8));
        mask_ = size_ - 1;
        buf_.assign((size_t)size_, 0.f);
        w_ = 0;
    }
    void clear() { std::fill(buf_.begin(), buf_.end(), 0.f); }
    /// Clears only the most recent `n` samples (all a read of delay <= n can reach).
    void clearRecent(int n) {
        n = std::min(n + 4, size_);
        for (int i = 0; i < n; ++i) buf_[(size_t)((w_ - i) & mask_)] = 0.f;
    }
    inline void write(float x) { w_ = (w_ + 1) & mask_; buf_[(size_t)w_] = x; }
    inline float read(float D) const {
        const float k = D - 1.f;
        const int i = (int)k;
        const float f = k - (float)i;
        const float xm1 = buf_[(size_t)((w_ - i + 1) & mask_)];
        const float x0 = buf_[(size_t)((w_ - i) & mask_)];
        const float x1 = buf_[(size_t)((w_ - i - 1) & mask_)];
        const float x2 = buf_[(size_t)((w_ - i - 2) & mask_)];
        // Lagrange-3 for a delay of (1 + f) measured from tap xm1
        const float fm1 = f - 1.f, fm2 = f - 2.f, fp1 = f + 1.f;
        const float h0 = -f * fm1 * fm2 * (1.f / 6.f);
        const float h1 = fp1 * fm1 * fm2 * 0.5f;
        const float h2 = -fp1 * f * fm2 * 0.5f;
        const float h3 = fp1 * f * fm1 * (1.f / 6.f);
        return h0 * xm1 + h1 * x0 + h2 * x1 + h3 * x2;
    }
    /// Integer delay D >= 1.
    inline float readInt(int D) const { return buf_[(size_t)((w_ - D + 1) & mask_)]; }
    int size() const { return size_; }
    /// Re-times the recent history for a doubled (up) or halved sample rate, the newest sample staying in place.
    /// `n` counts samples at the lower rate (clamped to kResampleMax); no allocation.
    void resample(int n, bool up) {
        float tmp[2 * kResampleMax + 4];
        n = std::max(1, std::min(n, std::min(kResampleMax, size_ / 2 - 4)));
        auto at = [&](int i) -> float& { return buf_[(size_t)((w_ - i) & mask_)]; };
        if (up) {
            for (int i = 0; i <= n + 1; ++i) tmp[i] = at(i);
            for (int i = 0; i < n; ++i) {
                const float am = tmp[i > 0 ? i - 1 : 0];
                at(2 * i) = tmp[i];
                at(2 * i + 1) = 0.5625f * (tmp[i] + tmp[i + 1]) - 0.0625f * (am + tmp[i + 2]);
            }
        } else {
            for (int i = 0; i <= 2 * n + 1; ++i) tmp[i] = at(i);
            for (int i = 0; i < n; ++i)
                at(i) = i == 0 ? tmp[0] : 0.25f * (tmp[2 * i - 1] + tmp[2 * i + 1]) + 0.5f * tmp[2 * i];
        }
    }

private:
    std::vector<float> buf_;
    int size_ = 0, mask_ = 0, w_ = 0;
};

// ---------------------------------------------------------------------------
/// Smooth random signal (two cascaded one-poles on gaussian noise), ~unit variance.
struct SlowNoise {
    float y1 = 0.f, y2 = 0.f, a = 0.01f, g = 1.f;
    void setup(float hz, float rate) {
        a = clampf(1.f - std::exp(-kTwoPi * hz / rate), 1e-6f, 0.5f);
        g = 2.f / std::sqrt(a);
    }
    inline float tick(Rng& r) {
        y1 += a * (r.gauss() - y1);
        y2 += a * (y1 - y2);
        return clampf(y2 * g, -2.5f, 2.5f);
    }
    void reset() { y1 = y2 = 0.f; }
};

// ---------------------------------------------------------------------------
/// Phase delay (samples) of y = a*x + x1 - a*y1 at normalised angular frequency w.
inline float allpassPhaseDelay(float a, float w) {
    return 1.f - (2.f / w) * std::atan2(a * std::sin(w), 1.f + a * std::cos(w));
}
/// Phase delay of the one-pole lowpass y = (1-a) x + a y1 at w.
inline float onePolePhaseDelay(float a, float w) {
    return std::atan2(a * std::sin(w), 1.f - a * std::cos(w)) / w;
}

/// Phase delay and magnitude of the DC blocker y = x - x1 + R*y1 at w.
/// (1 - cos w and 1 - R cos w are written with sin^2(w/2): R ~ 1 and w ~ 1e-3 at high rates / low notes.)
inline float dcBlockPhaseDelay(float R, float w) {
    const float h = std::sin(0.5f * w);
    return (0.5f * w + std::atan2(R * std::sin(w), (1.f - R) + 2.f * R * h * h) - 0.5f * kPi) / w;
}
inline float dcBlockMag(float R, float w) {
    const float h = std::sin(0.5f * w);
    const float num = 2.f * h;
    const float den = std::sqrt(std::max((1.f - R) * (1.f - R) + 4.f * R * h * h, 1e-20f));
    return num / den;
}

/// Designs the loop loss filter g*(1-a)/(1-a z^-1) so that the round-trip gain realises T60 = t0 at f0
/// and T60 = th at fh.
void designLoss(float f0, float fs, float t0, float th, float fh, float& g, float& a);
/// Allpass coefficient (<= 0) of a kDispStages chain giving stiffness inharmonicity B for a loop of length L.
float designDispersion(float B, float f0, float fs, float L);

// ---------------------------------------------------------------------------
/// One bowed string: transverse waveguide + torsional waveguide + friction junction.
struct StringCore {
    FracDelay bL, nL;    // transverse round trips: bow->bridge->bow, bow->finger->bow
    FracDelay tbL, tnL;  // torsional round trips
    Allpass1 disp[kDispStages];
    float lpS = 0.f, lossG = 0.99f, lossA = 0.3f;
    float tS = 0.f, tG = 0.8f, tA = 0.3f;
    // In-loop DC blocker, active only once the bow is lifted: while bowing, the DC mode of the loop is the
    // string's static deflection under the bow (physical); after the lift it must relax.
    float dcR = 0.9998f, dcX1 = 0.f, dcY1 = 0.f;
    bool dcOn = false;
    void setDcBlock(bool on) {
        if (!on && dcOn) dcY1 = dcX1;  // back to identity without a DC offset
        dcOn = on;
    }
    int tDb = 4, tDn = 30;
    float rho = 0.25f;                       // transverse / torsional impedance ratio at the contact
    float mus = 0.8f, mud = 0.35f, v0 = 0.1f;  // friction curve
    bool slip = false;
    unsigned slipEvents = 0;  // analysis: number of stick->slip transitions

    void init(int maxLoop) {
        bL.init(maxLoop / 2 + 64);
        nL.init(maxLoop + 64);
        tbL.init(maxLoop / 4 + 64);
        tnL.init(maxLoop / 2 + 64);
    }
    void clear() {
        bL.clear(); nL.clear(); tbL.clear(); tnL.clear();
        resetState();
    }
    void clearRecent(int loopLen) {
        bL.clearRecent(std::min(loopLen, bL.size()));
        nL.clearRecent(std::min(loopLen + 8, nL.size()));
        tbL.clearRecent(std::min(loopLen, tbL.size()));
        tnL.clearRecent(std::min(loopLen, tnL.size()));
        resetState();
    }
    void resetState() {
        lpS = tS = 0.f;
        dcX1 = dcY1 = 0.f;
        dcOn = false;
        for (auto& d : disp) d.reset();
        slip = false;
    }
    void setDispersion(float a) { for (auto& d : disp) d.a = a; }
    /// Doubles (up) or halves the internal rate of the string, keeping its motion (n: loop length, low rate).
    void resample(int n, bool up) {
        bL.resample(n, up); nL.resample(n, up); tbL.resample(n, up); tnL.resample(n, up);
    }

    /// One sample. vb: bow velocity, k: normalised bow force (velocity units, F*(1+rho)/(2Z)),
    /// noise: relative friction-coefficient perturbation. Returns the wave incident on the bridge.
    inline float tick(float vb, float k, float noise, float Db, float Dn) {
        // bridge side: incident wave, lossy reflection
        const float xb = bL.read(Db);
        lpS = flushDenorm(lpS + (1.f - lossA) * (xb - lpS));
        const float yb = -lossG * lpS;
        // finger side: dispersion + rigid reflection
        float xn = nL.read(Dn);
        for (int s = 0; s < kDispStages; ++s) xn = disp[s].tick(xn);
        const float xh = dcOn ? xn - dcX1 + dcR * dcY1 : xn;
        dcX1 = xn;
        dcY1 = flushDenorm(xh);
        const float yn = -xh;
        // torsional loop
        const float txb = tbL.readInt(tDb);
        tS = flushDenorm(tS + (1.f - tA) * (txb - tS));
        const float tyb = -tG * tS;
        const float tyn = -tnL.readInt(tDn);
        // friction junction
        const float dvh = (yb + yn + tyb + tyn) - vb;
        const float adv = std::fabs(dvh);
        const float nz = clampf(noise, -0.6f, 0.6f);
        const float md = mud * (1.f + nz);
        const float ms = std::max(mus * (1.f + nz), md + 0.02f);
        float dv = 0.f;
        if (!slip && adv > k * ms) { slip = true; ++slipEvents; }
        if (slip) {
            const float a = adv - k * md;
            const float b = v0 + a;
            const float D = b * b - 4.f * v0 * k * (ms - md);
            if (D >= 0.f) {
                const float x = 0.5f * ((a - v0) + std::sqrt(D));
                if (x > 0.f) dv = dvh >= 0.f ? x : -x;
                else slip = false;
            } else {
                slip = false;
            }
        }
        const float u = (dv - dvh) * (1.f / (1.f + rho));
        bL.write(yn + u);
        nL.write(yb + u);
        tbL.write(tyn + rho * u);
        tnL.write(tyb + rho * u);
        return xb;
    }
};

// ---------------------------------------------------------------------------
enum BodyType { kBodyViolin = 0, kBodyViola, kBodyCello, kBodyBass, kBodyViol, kNumBodies };

/// Modal instrument body (structure-of-arrays two-pole resonators, bandpass excitation x[n]-x[n-2]).
class Body {
public:
    void prepare(float fs) { fs_ = fs; reset(); }
    void reset();
    /// type: BodyType, slot: section player (varies the instrument), corps 0..1, mute 0..1
    void design(int type, int slot, float corps, float mute);
    /// in: bridge force. Adds into L/R.
    void process(const float* in, float* L, float* R, int n);
    float lastLevel() const { return level_; }

private:
    float fs_ = 48000.f;
    int n_ = 0;
    alignas(16) float c1_[kMaxModes] = {}, c2_[kMaxModes] = {}, b_[kMaxModes] = {};
    alignas(16) float gL_[kMaxModes] = {}, gR_[kMaxModes] = {};
    alignas(16) float y1_[kMaxModes] = {}, y2_[kMaxModes] = {};
    float x1_ = 0.f, x2_ = 0.f;
    float muteA_ = 0.f, muteS_ = 0.f;   // mute lowpass on the bridge force
    float dirG_ = 0.f, dirA_ = 0.f, dirS_ = 0.f;  // non-resonant (direct) radiation path, high-passed
    float level_ = 0.f;
};

/// Small stereo allpass diffuser (proximity "far" setting); not a reverb.
class Diffuser {
public:
    void prepare(float fs);
    void reset();
    inline void tick(float inL, float inR, float& outL, float& outR) {
        float l = inL, r = inR;
        for (int i = 0; i < 3; ++i) {
            const float dl = dL_[i].readInt(nL_[i]);
            const float yl = -g_ * l + dl;
            dL_[i].write(flushDenorm(l + g_ * yl));
            l = yl;
            const float dr = dR_[i].readInt(nR_[i]);
            const float yr = -g_ * r + dr;
            dR_[i].write(flushDenorm(r + g_ * yr));
            r = yr;
        }
        outL = l; outR = r;
    }

private:
    DelayLine dL_[3], dR_[3];
    int nL_[3] = {1, 1, 1}, nR_[3] = {1, 1, 1};
    float g_ = 0.55f;
};

/// Per-model physical/character presets.
struct ModelDef {
    int body;
    float t0;        // T60 (s) of the fundamental at 220 Hz with Amortissement = 0.4
    float hf;        // T60 ratio at ~4 kHz relative to the fundamental
    float stiffB;    // inharmonicity multiplier
    float rho, torsRatio;
    float mus, mud, v0;
    float speed;     // bow speed multiplier
    float press;     // relative pressure multiplier
    float noise;     // rosin noise multiplier
    float prox, mute;  // proximity / mute bias
    float human;     // extra humanisation
    float gain;      // output calibration (single note, velocity 0.8 -> about -13.3 dBFS median peak)
};
const ModelDef& modelDef(int m);
constexpr int kNumModels = 6;

/// Stiffness inharmonicity coefficient B for the Raideur parameter.
float stiffnessB(const ModelDef& md, float stiff);
/// Normalised bow force k for a bow speed vs, relative position beta and relative force relF (see pressureToRelForce).
float bowForce(const ModelDef& md, float vs, float beta, float relF);
/// Sets losses / friction / torsion of `s` for pitch f0 and computes the tuned bridge/finger delays.
/// beta is clamped to what the loop allows and returned.
void configureString(StringCore& s, const ModelDef& md, float f0, float fs, float damp, float dispA, float& beta,
                     float& Db, float& Dn);

/// Maps the Position parameter (0 = at the bridge .. 1 = over the fingerboard) to the relative bow position beta.
inline float positionToBeta(float pos) { return 0.018f * std::pow(0.34f / 0.018f, clampf(pos, 0.f, 1.f)); }
/// Maps Pression (0..1) to the bow force relative to the Schelleng maximum force at beta = 0.09
/// (piecewise log-linear: 0 -> flageolet-like multiple slip, 0.25 -> lower Helmholtz limit, 0.5 -> middle of the
/// Helmholtz regime, 0.8 -> upper limit, 1 -> raucous). The engine multiplies it by sqrt(0.09 / beta) so that the
/// playable band stays centred at any bow position.
inline float pressureToRelForce(float p) {
    static const float px[5] = {0.f, 0.25f, 0.5f, 0.8f, 1.f};
    static const float py[5] = {0.009f, 0.17f, 0.4f, 0.95f, 2.4f};
    p = clampf(p, 0.f, 1.f);
    int i = 0;
    while (i < 3 && p > px[i + 1]) ++i;
    const float t = (p - px[i]) / (px[i + 1] - px[i]);
    return py[i] * std::pow(py[i + 1] / py[i], t);
}
/// Maps Vitesse (0..1) to the bow speed (m/s-like units).
inline float speedToVelocity(float s) { return 0.04f * std::pow(15.f, clampf(s, 0.f, 1.f)); }

}  // namespace archet

// ===========================================================================
class BowedString : public Instrument {
public:
    static constexpr const char* kId = "archet";
    static constexpr const char* kName = "Archet";

    enum Param {
        kModel = 0,
        kPressure, kSpeed, kPosition, kNoise, kAttack, kRelease,
        kVibrato, kVibRate, kVibDelay, kHuman, kIntonation, kGlide,
        kBody, kMute, kStiffness, kDamping, kProximity,
        kSection, kMode, kVoices,
        kNumParams
    };
    enum Model { kViolin = 0, kViola, kCello, kBass, kIntimate, kViol };

    static void addParams(ParamBuilder& b);

    BowedString();
    void prepare(double sampleRate, int maxBlock) override;
    void reset() override;
    void setParams(const float* p) override;
    void noteOn(float note, float velocity) override;
    void noteOff(float note) override;
    void allNotesOff(bool hard) override;
    void process(float* outL, float* outR, int numSamples) override;
    int oversampling(int quality) const override { return quality <= 0 ? 1 : 2; }
    bool isSilent() const override;

    /// Analysis helpers for tests.
    int activeVoices() const;
    unsigned slipEvents(int voice, int player) const { return voices_[voice].pl[player].s.slipEvents; }
    float earCorrection(int voice, int player) const { return voices_[voice].pl[player].earCorr; }

private:
    struct Player {
        archet::StringCore s;
        Rng rng;
        // bow
        int stage = 0;  // 0 idle, 1 bowing, 2 releasing (lifting), 3 ringing (bow off)
        float t = 0.f, tRel = 0.f;
        float fm = 0.f;          // force envelope (relative)
        float speed = 0.f;       // signed bow speed (relative to the stroke's sustain speed)
        float prevSpeed = 0.f, bcDur = 0.f;
        float relSpeed0 = 0.f;
        int dir = 1;
        float acc = 0.f, accTau = 0.1f;
        float vel = 0.f;         // stroke velocity (0..1)
        float startDelay = 0.f;  // seconds before this player's stroke actually starts
        bool pending = false;    // stroke waiting for startDelay
        float pendVel = 0.f;
        bool pendBowChange = false;
        // per-sample ramps
        float curV = 0.f, curK = 0.f, curDb = 8.f, curDn = 40.f, curG = 0.f;
        bool rampInit = false;
        int sub = 1;  // string sub-steps per sample (2 for short loops, see controlPlayer)
        float compG = 0.f, compHi = 0.f;  // output gain compensation (frozen once the bow leaves)
        // left hand
        float vibPhase = 0.f, vibEnv = 0.f, vibT = 0.f, vibRateVar = 1.f;
        float inton0 = 0.f, intonT = 0.f;
        archet::SlowNoise nF, nV, nP, nVR, nVD, nDrift, nBreath;
        float detune = 0.f, varF = 1.f, varV = 1.f, varP = 1.f;
        float pan = 0.f;
        // noise filters
        float nzHp = 0.f, nzLp = 0.f, nzLp2 = 0.f, hairLp = 0.f, hairHp = 0.f;
        float dcx = 0.f;  // DC estimate of the bridge wave (the static-deflection mode is inaudible)
        float tiltLp = 0.f, curHi = 0.f;  // position-dependent spectral tilt (ponticello bright / tasto dark)
        // stiffness design cache
        float dispF0 = -1.f, dispStiff = -1.f, dispA = 0.f;
        // "ear": quadrature demodulation of the string at the intended pitch -> slow finger correction
        float earC = 1.f, earS = 0.f, earCw = 1.f, earSw = 0.f;
        float earZr = 0.f, earZi = 0.f, earPw = 0.f;
        float earR1 = 0.f, earI1 = 0.f, earR2 = 0.f, earI2 = 0.f, earP1 = 0.f, earP2 = 0.f;
        float earPr = 0.f, earPi = 0.f;
        float earCorr = 0.f;  // cents
        float level = 0.f, quiet = 0.f;
        bool active = false;
    };
    struct Voice {
        Player pl[archet::kMaxPlayers];
        bool active = false, gate = false;
        float note = 60.f, vel = 0.8f;
        float pitchFrom = 60.f, pitchTo = 60.f, pitchCur = 60.f, glideT = 1.f, glideDur = 0.f;
        int players = 1;
        // steal (fade-out then restart)
        int stealState = 0;
        float stealGain = 1.f;
        float pendNote = 0.f, pendVel = 0.f;
        float t = 0.f;
    };

    void startNote(int vi, float note, float vel, bool fresh);
    void restrikeVoice(Voice& v, float note, float vel, bool legatoSlide);
    void startStroke(Player& p, float vel, bool bowChange);
    void releaseVoice(Voice& v);
    void renderVoice(Voice& v, int n);
    void controlPlayer(Voice& v, Player& p, float dt, float& targV, float& targK, float& targDb,
                       float& targDn, float& targG, float& targHi);
    void earUpdate(Player& p, int m, float dt);
    void updateBodies(bool force);
    float voiceLevel(int i) const;

    double fs_ = 48000.0;
    float fsf_ = 48000.f;
    int maxBlock_ = 0;
    bool prepared_ = false;

    float p_[kNumParams] = {};
    // smoothed continuous params
    float sPress_ = 0.5f, sSpeed_ = 0.5f, sPos_ = 0.5f, sNoise_ = 0.3f;
    float sBody_ = 0.6f, sMute_ = 0.f, sProx_ = 0.6f, sStiff_ = 0.3f, sDamp_ = 0.4f;
    int model_ = 0, players_ = 1, maxVoices_ = 6;
    bool mono_ = false;
    float bodyDesignCorps_ = -1.f, bodyDesignMute_ = -1.f;
    int bodyDesignModel_ = -1;
    float proxDesign_ = -1.f;

    Voice voices_[archet::kMaxVoices];
    VoiceAllocator<archet::kMaxVoices> alloc_;
    // mono-legato note stack
    float stack_[16] = {};
    int stackN_ = 0;

    archet::Body bodies_[archet::kMaxPlayers];
    archet::Diffuser diff_;
    Biquad toneL_[2], toneR_[2];
    DcBlocker dcL_, dcR_;
    float wetLpL_ = 0.f, wetLpR_ = 0.f;

    std::vector<float> bodyIn_[archet::kMaxPlayers];
    std::vector<float> hairIn_[archet::kMaxPlayers];
    std::vector<float> mixL_, mixR_, tmpL_, tmpR_;
    float panL_[archet::kMaxPlayers] = {}, panR_[archet::kMaxPlayers] = {};
    float tail_ = 0.f;   // seconds since the last voice was active
    float outLevel_ = 0.f;
    Rng rng_{0x51ED270Bu};
    unsigned noteCounter_ = 0;
};

}  // namespace pnb
