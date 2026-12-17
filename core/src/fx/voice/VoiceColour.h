// Penombre — the colour of the per-track voice effects (tN.vfx.color, docs/VOICE_FX.md).
//
//  Tape     saturation with a hysteresis-like memory (asymmetric bias, feedback around an anti-aliased tanh),
//           record / playback emphasis, head bump, wow and flutter with drifting spectra, very low gated hiss.
//  Dust     an old record: narrowing band, warble at the rotation rate, crackles and dust ticks, surface noise.
//  Rotary   a rotating speaker: horn and drum with their own inertia between slow and fast, Doppler (modulated
//           delays), directivity (amplitude and tone), a cabinet reflection, two microphones.
//  Tremolo  harmonic tremolo: low and high bands modulated in opposite phase.
//  Halo     sympathetic resonators tuned to the chord being played, over four octaves; they bloom behind the
//           sound and are retuned (cross-faded banks) at each chord change.
//  Swell    a lush diffuse tail ducked by the attacks: it swells in behind each note.
// Amount and Rate are 0..1 (their meaning per colour is documented in docs/VOICE_FX.md).
#pragma once

#include <cstdint>
#include <vector>

#include "VfxCommon.h"

namespace pnb {
namespace vfx {

enum class ColType : int { Off = 0, Tape, Dust, Rotary, Tremolo, Halo, Swell, Count };

/// Gate of the noise sources (tape hiss, record crackle): follows the presence of the signal, with a hold.
struct NoiseGate {
    float g = 0.f, sr = 48000.f;
    int hold = 0;
    float tick(float env);
    void reset() { g = 0.f; hold = 0; }
};

class ColourUnit {
public:
    virtual ~ColourUnit() = default;
    virtual void prepare(float sr, int maxBlock) = 0;
    virtual void reset() = 0;
    /// Complete output (dry and effect) into oL / oR. amt, rate 0..1 (already smoothed per block).
    virtual void process(const float* L, const float* R, float* oL, float* oR, int n, float amt, float rate) = 0;
    /// True while the unit still sounds without input (tails, gated noise).
    virtual bool ringing() const { return false; }
};

class Tape : public ColourUnit {
public:
    void prepare(float sr, int maxBlock) override;
    void reset() override;
    void process(const float* L, const float* R, float* oL, float* oR, int n, float amt, float rate) override;
    bool ringing() const override { return gate.g > 0.f || gate.hold > 0; }

private:
    void voice(float amt);
    float sr_ = 48000.f, voiced_ = -1.f;
    Delay dl_[2];
    Ramp delay_;
    float center_ = 0.f, wowPh_ = 0.f, flutPh_ = 0.3f;
    Wander wowW_, flutW_;
    Biquad scrape_;
    Rng rng_{0x7A9Eu};
    Biquad emph_[2], deemph_[2], bump_[2];
    Lp2x hf_[2];
    AdaaTanh sat_[2];
    float mem_[2] = {0.f, 0.f};
    DcBlocker dc_[2];
    EnvFollower presence_;
    NoiseGate gate;
    float gate_ = 0.f;
    FadeIn fadeIn_;
    float drive_ = 1.f, bias_ = 0.f, makeup_ = 1.f;
};

class Dust : public ColourUnit {
public:
    void prepare(float sr, int maxBlock) override;
    void reset() override;
    void process(const float* L, const float* R, float* oL, float* oR, int n, float amt, float rate) override;
    bool ringing() const override { return gate.g > 0.f || gate.hold > 0; }

private:
    void voice(float amt);
    float sr_ = 48000.f, voiced_ = -1.f;
    Delay dl_[2];
    Ramp delay_;
    float ph_ = 0.f, depth_ = 0.f;
    Biquad hp_[2], peak_[2];
    Lp2x lp_[2];
    Biquad click_[2];
    Lp2x surfLp_;
    Rng rng_{0xD057u};
    EnvFollower presence_;
    NoiseGate gate;
    float gate_ = 0.f;
    FadeIn fadeIn_;
};

class Rotary : public ColourUnit {
public:
    void prepare(float sr, int maxBlock) override;
    void reset() override;
    void process(const float* L, const float* R, float* oL, float* oR, int n, float amt, float rate) override;
    float hornHz() const { return hornSpeed_; }
    float drumHz() const { return drumSpeed_; }

private:
    float sr_ = 48000.f;
    FadeIn fadeIn_;
    bool fresh_ = true;
    Biquad xlo_[2], xhi_[2];       // LR4 crossover
    Biquad hornEq_, hornLp_, drumEq_;
    Delay horn_, drum_;
    float hornAng_ = 0.f, drumAng_ = 0.4f, hornSpeed_ = 0.8f, drumSpeed_ = 0.67f;
    Wander wH_, wD_;
    Ramp hd_[4], hg_[4], dd_[2], dg_[2], hc_[2];  // horn: L direct, L refl, R direct, R refl; drum: L, R
    float lpS_[4] = {0.f, 0.f, 0.f, 0.f};
    Ramp dry_, wet_;
};

class Tremolo : public ColourUnit {
public:
    void prepare(float sr, int maxBlock) override;
    void reset() override;
    void process(const float* L, const float* R, float* oL, float* oR, int n, float amt, float rate) override;

private:
    float sr_ = 48000.f, ph_ = 0.f;
    Biquad lo_[2][2], hi_[2][2];
    Wander w_;
    Ramp gl_, gh_;
};

class Halo : public ColourUnit {
public:
    static constexpr int kMax = 24;
    void prepare(float sr, int maxBlock) override;
    void reset() override;
    void process(const float* L, const float* R, float* oL, float* oR, int n, float amt, float rate) override;
    bool ringing() const override { return energy_ > 1e-12f; }
    /// Chord tones (fractional MIDI pitches around the 4th register) and the period of the tuning (semitones).
    void setHarmony(const float* pitches, int count, float period);

private:
    struct Bank {
        int n = 0;
        float re[kMax] = {}, im[kMax] = {};
        float c[kMax] = {}, s[kMax] = {};    // rotation e^{iw}
        float hz[kMax] = {}, panL[kMax] = {}, panR[kMax] = {}, detune[kMax] = {};
        float in = 0.f, inTarget = 0.f;      // input fade (retuning)
        bool damped = false;                 // released bank: decays faster
        bool live = false;
    };
    void tune(Bank& b, float rate);
    float sr_ = 48000.f;
    Bank bank_[2];
    int cur_ = 0;
    float pitches_[6] = {}, period_ = 12.f;
    int count_ = 0;
    bool pending_ = false;
    Biquad hp_;
    Wander drift_;
    float lastRate_ = -1.f, energy_ = 0.f;
    Rng rng_{0xA1A0u};
};

class Swell : public ColourUnit {
public:
    void prepare(float sr, int maxBlock) override;
    void reset() override;
    void process(const float* L, const float* R, float* oL, float* oR, int n, float amt, float rate) override;
    bool ringing() const override { return energy_ > 1e-12f; }

private:
    static constexpr int N = 8;
    float sr_ = 48000.f;
    Delay line_[N];
    int len_[N] = {};
    DecayFilter absorb_[N];
    MultiDelay<N> diff_[2];
    int diffLen_[2][N] = {};
    float diffSign_[2][N] = {};
    float modPh_[N] = {};
    Ramp mod_[N];
    EnvFollower fast_, slow_;
    float gain_ = 0.f;
    float energy_ = 0.f;
};

/// The colour slot: one unit per type, cross-faded on a change.
class VoiceColour {
public:
    void prepare(double sr, int maxBlock);
    void reset();
    void setParams(int type, float amt, float rate);
    void setHarmony(const float* pitches, int count, float period) { halo_.setHarmony(pitches, count, period); }
    /// In place. Returns false when nothing was done (off).
    bool process(float* L, float* R, int n);
    bool busy() const;
    /// True while the colour sounds without input (Halo and Swell tails, gated noise closing).
    bool ringing() const;
    const Rotary& rotary() const { return rotary_; }

private:
    ColourUnit* unit(int t);
    double sr_ = 48000.0;
    Tape tape_;
    Dust dust_;
    Rotary rotary_;
    Tremolo trem_;
    Halo halo_;
    Swell swell_;
    int type_ = 0, prev_ = 0;
    float fade_ = 0.f;
    float amt_ = 0.5f, rate_ = 0.5f;
    Glide gAmt_, gRate_;
    bool first_ = true;
    std::vector<float> cl_, cr_, pl_, pr_;
};

}  // namespace vfx
}  // namespace pnb
