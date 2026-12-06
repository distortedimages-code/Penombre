// Penombre — "Minotaure": a monophonic bass-pedal synthesizer model after the legendary 1970s
// pedal synth with a transistor ladder filter, with the velocity response of its modern desktop
// descendant. Enormous, deep, round, punchy bass.
//
// Signal path (everything runs at the internal, oversampled rate):
//   * 2 VCOs (saw / square / triangle), VCO2 octave -1/0/+1 and "Beat" detune (slow beating),
//     equal-power mix, white noise. Free-running behaviour: phases are randomised when a note
//     starts from silence (no hard reset, no sync), slow independent analog drift per VCO.
//     Steps (saw, square) are corrected with a band-limited step (BLEP) and the triangle corners
//     with its integral (BLAMP), both from a Kaiser-windowed-sinc table that band-limits the
//     oscillators to the audio band (pass 19 kHz / stop 29 kHz) at every internal rate.
//   * Transistor ladder, 24 dB/oct: y_i' = wc (tanh y_(i-1) - tanh y_i), input tanh(u),
//     u = x - k y4 ("Emphase" up to self-oscillation). Zero-delay feedback solved exactly after
//     linearising each tanh as T*y with T from the previous sample (stable at any setting); a soft
//     limiter in the emphasis path keeps self-oscillation in tune. Bass thins out with emphasis
//     (authentic); "Compens." restores the low end.
//   * Filter contour (ADS + shared release) with amount, loudness contour (ADS + release),
//     velocity -> cutoff and contour amount, key tracking, exponential glide on the key CV,
//     last-note priority with legato.
//   * Output: "Basses" low-shelf (+0..12 dB at ~95 Hz, zero-delay SVF shelf), "Drive" warm
//     asymmetric saturation (peak-normalised), DC blocker. Mono, sent equally to L and R.
#pragma once

#include <cstdint>
#include <vector>

#include "Instrument.h"

namespace pnb {
namespace minotaure {

constexpr int kBlepPhases = 128;
constexpr int kBlepMaxHalf = 120;
constexpr int kStack = 16;

/// 2^x, |x| < 40, relative error < 2e-7.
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
/// tan(w), w in [0, 1.5] (Pade 5/4).
inline float tanPade(float w) {
    w = clampf(w, 0.f, 1.5f);
    const float w2 = w * w;
    return w * (945.f + w2 * (-105.f + w2)) / (945.f + w2 * (-420.f + w2 * 15.f));
}
/// tanh(x)/x (Pade 7/6), finite everywhere.
inline float tanhDivX(float x) {
    const float a = std::fabs(x);
    if (a > 4.97f) return 1.f / a;
    const float x2 = x * x;
    return (135135.f + x2 * (17325.f + x2 * (378.f + x2))) / (135135.f + x2 * (62370.f + x2 * (3150.f + x2 * 28.f)));
}

/// Band-limited step (BLEP) and ramp (BLAMP) residual tables, linear phase, look-ahead D.
class BlepTable {
public:
    void design(double sampleRate);
    int half() const { return D_; }
    int width() const { return 2 * D_; }
    const float* step() const { return step_.data(); }
    const float* ramp() const { return ramp_.data(); }

private:
    int D_ = 4;
    std::vector<float> step_, ramp_;  // [(kBlepPhases+1) * 2D]
};

/// Look-ahead accumulator: naive samples + corrections, output delayed by D samples.
struct BlepRing {
    static constexpr int kSize = 256, kMask = kSize - 1;
    float buf[kSize];
    int pos = 0;
    void clear() { std::memset(buf, 0, sizeof buf); pos = 0; }
    /// d = time elapsed since the event (samples, [0,1)). Step: amp = jump. Ramp: amp = slope change per sample.
    inline void add(const BlepTable& t, const float* tab, float amp, float d) {
        const int W = t.width();
        const float jf = clampf(d, 0.f, 1.f) * (float)kBlepPhases;
        int j0 = (int)jf;
        if (j0 > kBlepPhases - 1) j0 = kBlepPhases - 1;
        const float fr = jf - (float)j0;
        const float* r0 = tab + j0 * W;
        const float* r1 = r0 + W;
        const int idx = (pos - t.half() + kSize) & kMask;
        const int n1 = std::min(W, kSize - idx);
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

/// Contour generator: RC attack toward an overshoot target, exponential decay / release.
struct Contour {
    enum Stage { Idle, Attack, Decay, Sustain, Release };
    Stage stage = Idle;
    float level = 0.f, sus = 1.f;
    float aC = 0.f, dC = 0.f, rC = 0.f, susC = 0.f;
    float lastA = -1.f, lastD = -1.f, lastR = -1.f, sr = 48000.f;
    static constexpr float kTarget = 1.3f;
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
                if (level < 1e-5f) { level = 0.f; stage = Idle; }
                break;
            case Idle: default: level = 0.f; break;
        }
        return level;
    }
};

/// One VCO with BLEP/BLAMP event generation into a shared ring.
struct Vco {
    float phase = 0.f;
    int wave = 0;  // 0 saw, 1 square, 2 triangle
    float drift = 0.f, driftTarget = 0.f, driftInc = 0.f;  // semitones
    static inline float naive(int w, float ph) {
        if (w == 0) return 2.f * ph - 1.f;
        if (w == 1) return ph < 0.5f ? 1.f : -1.f;
        return ph < 0.5f ? 4.f * ph - 1.f : 3.f - 4.f * ph;
    }
    /// Advance by dt, push corrections (scaled by g) and return the naive value at the new phase.
    inline float step(float dt, float g, const BlepTable& t, BlepRing& ring) {
        const float ph0 = phase;
        float ph1 = ph0 + dt;
        if (ph0 < 0.5f && ph1 >= 0.5f) {  // mid-cycle event
            const float d = std::min(0.9999f, (ph1 - 0.5f) / dt);
            if (wave == 1) ring.add(t, t.step(), -2.f * g, d);
            else if (wave == 2) ring.add(t, t.ramp(), -8.f * dt * g, d);
        }
        if (ph1 >= 1.f) {
            ph1 -= 1.f;
            const float inv = 1.f / dt;
            const float d = std::min(0.9999f, ph1 * inv);
            if (wave == 0) ring.add(t, t.step(), -2.f * g, d);
            else if (wave == 1) ring.add(t, t.step(), 2.f * g, d);
            else ring.add(t, t.ramp(), 8.f * dt * g, d);
            if (ph1 >= 0.5f) {  // (only for dt > 0.5: not reachable with the pitch clamp)
                const float dm = std::min(0.9999f, (ph1 - 0.5f) * inv);
                if (wave == 1) ring.add(t, t.step(), -2.f * g, dm);
                else if (wave == 2) ring.add(t, t.ramp(), -8.f * dt * g, dm);
            }
        }
        phase = ph1;
        return g * naive(wave, ph1);
    }
};

}  // namespace minotaure

class Minotaure : public Instrument {
public:
    static constexpr const char* kId = "minotaure";
    static constexpr const char* kName = "Minotaure";

    enum Param {
        kWave1, kWave2, kOctave2, kBeat, kMix, kNoise,                 // oscillateurs
        kCutoff, kEmphasis, kContour, kFAttack, kFDecay, kFSustain,    // filtre
        kAAttack, kADecay, kASustain, kRelease,                        // ampli
        kGlide, kLegato, kKeyTrack, kVelVcf,                           // jeu
        kDrive, kBass, kCompensate,                                    // sortie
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

    /// Test hooks: scale the analog drift (1 = normal, 0 = none); mute the VCOs (filter alone).
    void setDriftScale(float s) { driftScale_ = s; }
    void setVcoMute(bool m) { vcoScale_ = m ? 0.f : 1.f; }

private:
    void trigger(float vel, bool fromSilence);
    void setBassShelf(float db);

    float sr_ = 48000.f;
    int maxBlock_ = 1;
    minotaure::BlepTable blep_;
    minotaure::BlepRing ring_;
    minotaure::Vco vco1_, vco2_;
    minotaure::Contour envF_, envA_;
    Rng rng_{0x7A0F05u};

    // ladder
    float s_[4] = {0.f, 0.f, 0.f, 0.f};
    float T_[5] = {1.f, 1.f, 1.f, 1.f, 1.f};  // input, stages 1..4
    float Tf_ = 1.f;
    float gCur_ = -1.f, gInc_ = 0.f;  // interpolated cutoff coefficient
    int gCount_ = 0;
    // output stage
    float shG_ = 0.f, shK_ = 1.4142f, shIc1_ = 0.f, shIc2_ = 0.f, shM1_ = 0.f, shM2_ = 0.f;
    float lastBassDb_ = -1.f;
    DcBlocker dc_;

    // note handling
    float stack_[minotaure::kStack];
    float stackVel_[minotaure::kStack];
    int stackSize_ = 0;
    float cv_ = 36.f, targetCv_ = 36.f, vel_ = 0.8f;
    bool gate_ = false;
    long silentSamples_ = 1 << 30;

    // parameters
    float p_[kNumParams] = {};
    bool paramsSeen_ = false;
    bool snap_ = true;
    float driftScale_ = 1.f, vcoScale_ = 1.f;
    float sG1_ = 0.707f, sG2_ = 0.707f, sNoise_ = 0.f, sCutOct_ = 9.f, sK_ = 0.f, sContour_ = 0.f, sDrive_ = 0.f;
    float sBeat_ = 0.f, sOct2_ = 0.f;
};

}  // namespace pnb
