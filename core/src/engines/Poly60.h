// Penombre — "Poly 60": a 6-voice (up to 12) DCO polysynth model after the classic 1982 DCO poly
// with a 4-pole OTA low-pass and a BBD stereo chorus.
//
// Signal path (everything runs at the internal, oversampled rate):
//   * DCO per voice: rising ramp, comparator pulse (PW manual / LFO / ENV), flip-flop square sub one
//     octave down, white noise. Discontinuities are corrected with a linear-phase windowed-sinc BLEP
//     (Kaiser, 90 dB) that band-limits the DCO to the AUDIO band (pass 19 kHz, stop 29 kHz) at
//     every internal rate: the oscillator itself never aliases, and with 2x/4x oversampling the
//     nonlinear OTA stages have the headroom they need (their products land above the audio band
//     and are removed by the decimator). Look-ahead of D samples (0.3 ms) makes it linear phase.
//     Phase accumulator is stable; "Âge" adds per-voice static detune + slow drift, cutoff /
//     resonance / envelope tolerances and a tiny noise floor.
//   * VCF per voice: 4 cascaded OTA integrators y' = wc * tanh(x - y) (TPT), global resonance
//     feedback (self-oscillates), partial input compensation so that bass thins out as resonance
//     rises (authentic). Solved with zero-delay feedback: each OTA tanh is linearised as
//     tanh(v) = T*v with T taken from the previous sample (cheap, unconditionally stable), the
//     linear loop is then solved exactly.
//   * VCA: ENV or GATE. One shared ADSR (VCF + VCA), near-linear attack, exponential D/R.
//   * Global: triangle LFO with delay (fade-in) -> pitch, PWM, VCF. HPF (4 positions, after the
//     voice sum), BBD chorus (I / II / I+II): 4-pole pre/post band-limiting ~9 kHz, Hermite-read
//     modulated delay, rounded-triangle LFO, compander-style signal-dependent hiss, stereo by
//     adding / subtracting the delayed path. Gentle output soft saturation.
#pragma once

#include <cstdint>
#include <vector>

#include "Instrument.h"

namespace pnb {
namespace poly60 {

constexpr int kMaxVoices = 12;
constexpr int kBlepPhases = 128;   // fractional resolution of the BLEP table
constexpr int kBlepMaxHalf = 120;  // max look-ahead (samples, reached at 384 kHz internal)

/// 2^x, |x| < 40, relative error < 2e-7 (round-to-nearest split, degree-6 polynomial).
inline float exp2Fast(float x) {
    x = clampf(x, -40.f, 40.f);
    const int ir = (int)(x + 40.5f) - 40;  // round to nearest (truncation of a positive value = floor)
    const float f = x - (float)ir;
    const float p = 1.f + f * (0.693147181f + f * (0.240226507f + f * (0.0555041087f + f * (0.00961812911f + f * (0.00133335581f + f * 0.000154035304f)))));
    const uint32_t bits = (uint32_t)(ir + 127) << 23;
    float s;
    std::memcpy(&s, &bits, sizeof s);
    return p * s;
}
/// tan(w) for w in [0, 1.5] (Pade 5/4, relative error < 2e-4 at 1.5, < 1e-6 below 1).
inline float tanPade(float w) {
    w = clampf(w, 0.f, 1.5f);
    const float w2 = w * w;
    return w * (945.f + w2 * (-105.f + w2)) / (945.f + w2 * (-420.f + w2 * 15.f));
}
/// tanh(x)/x, smooth and finite everywhere (same Pade 7/6 as pnb::fastTanh).
inline float tanhDivX(float x) {
    const float a = std::fabs(x);
    if (a > 4.97f) return 1.f / a;
    const float x2 = x * x;
    return (135135.f + x2 * (17325.f + x2 * (378.f + x2))) / (135135.f + x2 * (62370.f + x2 * (3150.f + x2 * 28.f)));
}

/// Band-limited step residual table (windowed sinc, linear phase, look-ahead D samples).
class BlepTable {
public:
    void design(double sampleRate);
    int half() const { return D_; }
    int width() const { return 2 * D_; }
    const float* step() const { return step_.data(); }

private:
    int D_ = 4;
    std::vector<float> step_;  // [(kBlepPhases+1) * 2D], row j = fractional phase j/P
};

/// Per-voice look-ahead accumulator: naive samples + BLEP corrections, output delayed by D.
struct BlepRing {
    static constexpr int kSize = 256, kMask = kSize - 1;
    float buf[kSize];
    int pos = 0;
    void clear() { std::memset(buf, 0, sizeof buf); pos = 0; }
    /// amp = step height, d = time elapsed since the step, in samples, [0, 1).
    inline void addStep(const BlepTable& t, float amp, float d) {
        const int W = t.width();
        const float jf = clampf(d, 0.f, 1.f) * (float)kBlepPhases;
        int j0 = (int)jf;
        if (j0 > kBlepPhases - 1) j0 = kBlepPhases - 1;
        const float fr = jf - (float)j0;
        const float* r0 = t.step() + j0 * W;
        const float* r1 = r0 + W;
        const int idx = (pos - t.half() + kSize) & kMask;
        const int n1 = std::min(W, kSize - idx);  // split at the wrap: two contiguous (vectorisable) runs
        float* b = buf + idx;
        for (int i = 0; i < n1; ++i) b[i] += amp * (r0[i] + fr * (r1[i] - r0[i]));
        for (int i = n1; i < W; ++i) buf[i - n1] += amp * (r0[i] + fr * (r1[i] - r0[i]));
    }
    inline float tick(float naive, int D) {
        buf[pos] += naive;
        const int o = (pos - D + kSize) & kMask;
        const float y = buf[o];
        buf[o] = 0.f;
        pos = (pos + 1) & kMask;
        return y;
    }
};

/// ADSR with RC attack toward an overshoot target (near-linear), exponential decay / release.
struct Env {
    enum Stage { Idle, Attack, Decay, Sustain, Release };
    Stage stage = Idle;
    float level = 0.f, sus = 1.f;
    float aC = 0.f, dC = 0.f, rC = 0.f, susC = 0.f;
    float lastA = -1.f, lastD = -1.f, lastR = -1.f, sr = 48000.f;
    static constexpr float kTarget = 1.6f;
    void prepare(float sampleRate) { sr = sampleRate; lastA = lastD = lastR = -1.f; susC = 1.f - std::exp(-1.f / (0.004f * sr)); }
    void set(float a, float d, float s, float r);
    void gateOn() { stage = Attack; }
    void gateOff() { if (stage != Idle) stage = Release; }
    void kill() { stage = Idle; level = 0.f; }
    inline float tick() {
        switch (stage) {
            case Attack:
                level += (kTarget - level) * aC;
                if (level >= 1.f) { level = 1.f; stage = Decay; }
                break;
            case Decay:
                level = sus + (level - sus) * dC;
                if (std::fabs(level - sus) < 2e-5f) stage = Sustain;
                break;
            case Sustain: level += (sus - level) * susC; break;
            case Release:
                level *= rC;
                if (level < 2e-5f) { level = 0.f; stage = Idle; }
                break;
            case Idle: default: level = 0.f; break;
        }
        return level;
    }
};

/// BBD chorus (modes 0 off, 1 = I, 2 = II, 3 = I+II). Mono in, stereo out (dry +/- wet).
class BbdChorus {
public:
    void prepare(float sampleRate);
    void reset();
    void setMode(int mode) { mode_ = mode < 0 ? 0 : (mode > 3 ? 3 : mode); }
    void setNoise(float amount) { noise_ = clampf(amount, 0.f, 1.f); }
    /// Block-rate update (n samples follow).
    void block(int n);
    inline void tick(float x, float& l, float& r);
    float currentDelayMs() const { return lastDelay_ * 1000.f / sr_; }

private:
    DelayLine line_;
    Svf pre1_, pre2_, post1_, post2_;
    OnePole wetHp_;
    Rng rng_{0xB0B0CAFEu};
    float sr_ = 48000.f;
    int mode_ = 1;
    float noise_ = 0.25f;
    float phase_ = 0.f, inc_ = 0.f;
    float center_ = 0.f, depth_ = 0.f, wet_ = 0.f;      // smoothed (samples, samples, gain)
    float centerInc_ = 0.f, depthInc_ = 0.f, wetInc_ = 0.f;
    float envAtt_ = 0.f, envRel_ = 0.f, env_ = 0.f;
    float lastDelay_ = 0.f;
};

struct Voice {
    // static per-voice tolerances (unit gaussian draws, scaled by Âge at use)
    float tolPitch = 0.f, tolCut = 0.f, tolRes = 0.f, tolEnv = 0.f, tolDrift = 1.f;
    Rng rng;
    bool active = false, held = false;
    float note = 60.f, vel = 0.8f, velGain = 1.f, velOct = 0.f;
    unsigned order = 0;
    // DCO
    double baseDt = 0.0;
    float phase = 0.f, sub = 1.f;
    bool high = false;
    float prevPhaseErr = 0.f;
    BlepRing blep;
    // drift (octaves): slow random walk
    float drift = 0.f, driftTarget = 0.f, driftInc = 0.f;
    // VCF
    float s[4] = {0.f, 0.f, 0.f, 0.f};
    float T[4] = {1.f, 1.f, 1.f, 1.f};
    float Tf = 1.f;  // resonance-feedback limiter gain
    // ENV / VCA
    Env env;
    float gate = 0.f;
};

}  // namespace poly60

class Poly60 : public Instrument {
public:
    static constexpr const char* kId = "poly60";
    static constexpr const char* kName = "Poly 60";

    enum Param {
        kOctave, kSaw, kPulse, kPwAmount, kPwmSource, kSub, kNoise,                    // DCO
        kHpf, kCutoff, kResonance, kEnvAmount, kLfoVcf, kKeyFollow, kVelVcf,          // filtres
        kVcaMode, kAttack, kDecay, kSustain, kRelease,                                // enveloppe / VCA
        kLfoRate, kLfoDelay, kLfoDco,                                                 // LFO
        kChorus, kBbdNoise,                                                           // chorus
        kAge, kVoices,                                                                // global
        kNumParams
    };

    static void addParams(ParamBuilder& b);

    void prepare(double sampleRate, int maxBlock) override;
    void reset() override;
    void setParams(const float* p) override;
    void noteOn(float note, float velocity) override;
    void noteOff(float note) override;
    void allNotesOff(bool hard) override;
    void process(float* outL, float* outR, int numSamples) override;
    int oversampling(int quality) const override { return quality <= 0 ? 1 : (quality == 1 ? 2 : 4); }
    bool isSilent() const override;

    // --- inspection helpers (tests / UI meters) ---
    int activeVoices() const;
    float chorusDelayMs() const { return chorus_.currentDelayMs(); }

private:
    void renderVoice(poly60::Voice& v, int n);
    void startVoice(poly60::Voice& v, float note, float vel);
    void updateVoicePitch(poly60::Voice& v);
    void setVoiceEnv(poly60::Voice& v);

    float sr_ = 48000.f;
    int maxBlock_ = 0;
    poly60::BlepTable blep_;
    poly60::Voice voices_[poly60::kMaxVoices];
    poly60::BbdChorus chorus_;
    OnePole hpf_;
    unsigned orderCounter_ = 0;
    int nextVoice_ = 0;
    long silentSamples_ = 0;

    // raw parameter state
    float p_[kNumParams] = {};
    bool paramsSeen_ = false;
    bool snap_ = true;
    int numVoices_ = 6;
    float octaveShift_ = 0.f;
    int pwmSource_ = 0;
    bool gateMode_ = false;
    float age_ = 0.25f;
    float lastAge_ = -1.f, lastA_ = -1.f, lastD_ = -1.f, lastS_ = -1.f, lastR_ = -1.f;
    int hpfPos_ = -1;

    // block-smoothed globals (current values)
    float sSaw_ = 1.f, sPulse_ = 0.f, sSub_ = 0.f, sNoise_ = 0.f, sPw_ = 0.f;
    float sCutOct_ = 10.f, sRes_ = 0.f, sEnvOct_ = 0.f, sLfoVcf_ = 0.f, sLfoDco_ = 0.f;
    // per-sample global buffers (pre-allocated)
    std::vector<float> lfo_, cutOct_, kRes_, envOct_, gSaw_, gPulse_, gSub_, gNoise_, pw_, lfoPitch_, mono_;

    // LFO
    float lfoPhase_ = 0.f, lfoInc_ = 0.f;
    double lfoDelayClock_ = 1e9;
};

}  // namespace pnb
