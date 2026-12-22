// Penombre — the reverberation of the per-track voice effects (tN.vfx.reverb, docs/VOICE_FX.md).
//
// Seven algorithms, all written for this project from the literature:
//  * Hall, Chamber, Wood Room, Cloud, Shimmer: a 16-line feedback delay network (Jot & Chaigne 1991) with a
//    Hadamard feedback matrix made time-varying by slowly rotating Givens pairs (Schlecht & Habets 2015),
//    per-line absorption shelves fitted to the T60 at DC, 1 kHz and Nyquist, a multichannel input diffuser
//    (cascaded delay + Hadamard steps) for a fast build-up of echo density, early reflections, slow random
//    delay modulation. Shimmer adds an octave-up granular pitch shifter in the loop.
//  * Plate: the figure-eight allpass tank of Dattorro (1997), with the same absorption shelves and exact T60.
//  * Spring: two dispersive springs after Välimäki, Parker & Abel (2010) and Parker (2011): chains of stretched
//    first-order allpass filters in a feedback loop (low-frequency chirps), run at about 24 kHz.
// Every unit reports its T60 at 1 kHz exactly (Size scales the delay lengths), so `rvdecay` is a real T60.
#pragma once

#include <cstdint>
#include <vector>

#include "../../organic/Organic.h"
#include "VfxCommon.h"

namespace pnb {
namespace vfx {

enum class RevType : int { Off = 0, Plate, Hall, Chamber, Wood, Cloud, Shimmer, Spring, Count };

/// Settings shared by every reverberation unit (plain values, already smoothed).
struct RevSettings {
    float size = 0.5f;   ///< 0..1
    float t60 = 2.5f;    ///< seconds at 1 kHz
    float damp = 0.4f;   ///< 0..1: high-frequency decay
    float low = 0.5f;    ///< 0..1: low-frequency decay (0.5 = same as 1 kHz)
    float mod = 0.3f;    ///< 0..1
    bool operator==(const RevSettings& o) const {
        return size == o.size && t60 == o.t60 && damp == o.damp && low == o.low && mod == o.mod;
    }
};

/// T60 ratios (low / mid, high / mid) and shelf crossovers from Damping and Low decay.
struct DecayShape {
    float lowRatio = 1.f, highRatio = 1.f, fLow = 220.f, fHigh = 6000.f;
    static DecayShape from(float damp, float low, float dampScale = 1.f);
};

/// Interface of a reverberation unit: adds its wet output (unscaled by the mix) to outL / outR.
class RevUnit {
public:
    virtual ~RevUnit() = default;
    virtual void prepare(double sr, int maxBlock) = 0;
    virtual void clear() = 0;
    virtual void update(const RevSettings& s) = 0;  ///< control rate (cheap when nothing changed)
    virtual void process(const float* inL, const float* inR, float* outL, float* outR, int n) = 0;
};

// ------------------------------------------------------------------------------------------------ FDN
struct FdnConfig {
    float lineMinMs, lineMaxMs;   ///< 16 line lengths, geometric, at Size 50 %
    int diffSteps;                ///< multichannel diffuser steps (0..5)
    float diffMs[5];              ///< range of each step
    int erTaps;                   ///< early reflections (0..16)
    float erFirstMs, erLastMs, erLevel;
    float modSamples;             ///< delay modulation depth at 48 kHz (Modulation 100 %)
    float modRateLo, modRateHi;   ///< Hz
    float rotDepth;               ///< rad (Modulation 100 %)
    float rotRateLo, rotRateHi;   ///< Hz
    float dampScale;              ///< multiplies Damping (brighter < 1 < darker)
    float shimmer;                ///< octave-up feedback gain (0: none)
    float eqLowHz, eqLowDb, eqLowQ, eqHighHz, eqHighDb;  ///< output colour (wood)
    float sizeSpan;               ///< size scale = 2^((size - 0.5) * sizeSpan)
    float norm;                   ///< output calibration
    float apMinMs, apMaxMs, apG;  ///< lossy allpass after each line (more modal and echo density); apG 0: none
};
const FdnConfig& fdnConfig(RevType t);

class Fdn : public RevUnit {
public:
    static constexpr int N = 16, ND = 8;
    void prepare(double sr, int maxBlock) override;
    void clear() override;
    /// Chooses the room (clears the state). Not on the audio thread's hot path but allocation-free.
    void configure(RevType t, uint32_t seed);
    RevType type() const { return type_; }
    void update(const RevSettings& s) override;
    void process(const float* inL, const float* inR, float* outL, float* outR, int n) override;

private:
    static constexpr int kMaxChunk = 32;  // samples processed at once (also the control block)
    void setTargets(bool jump);
    void readLine(int i, bool intRead, int intLen, int n, float* y);
    void processChunk(const float* inL, const float* inR, float* outL, float* outR, int n, const bool* intRead,
                      const int* intLen);
    float sizeScale(float size) const;
    double sr_ = 48000.0;
    float fsr_ = 48000.f;
    RevType type_ = RevType::Hall;
    const FdnConfig* cfg_ = nullptr;
    // lines
    Delay line_[N];
    float base_[N] = {};          // line lengths at scale 1, samples
    Ramp len_[N];                 // current read length (size glide + modulation)
    float lenTarget_[N] = {};     // integer (prime) length for the current size
    float lenCur_[N] = {};        // glided integer length (without modulation)
    DecayFilter absorb_[N];
    struct LossyAp {  // Schroeder allpass whose delayed paths lose what a distributed absorber would
        Delay d;
        int len = 1;
        float g = 0.f, loss = 1.f;
    };
    LossyAp ap_[N];
    bool apOn_ = false;
    float outL_[N] = {}, outR_[N] = {};
    float inSign_[N] = {};
    // modulation
    bool modulated_[N] = {};
    float modPhase_[N] = {}, modInc_[N] = {};
    Wander modWander_[N];
    float rotPhase_[N / 2] = {}, rotInc_[N / 2] = {};
    Ramp rotC_[N / 2], rotS_[N / 2];
    // diffuser
    Delay diff_[5][ND];
    int diffLen_[5][ND] = {};
    float diffSign_[5][ND] = {};
    // early reflections
    Delay er_;
    float erBase_[16] = {}, erGainL_[16] = {}, erGainR_[16] = {};
    // shimmer
    Delay shift_;
    float shiftPhase_ = 0.f, shiftLen_ = 2400.f;
    Biquad shHp_, shLp_;
    float shimmerFb_ = 0.f;
    // output eq
    Biquad eqL_[2], eqR_[2];
    bool eqOn_ = false;
    // settings
    RevSettings set_;
    bool haveSet_ = false;
    float scale_ = 1.f, scaleGlide_ = 1.f;
    float modAmt_ = 0.3f;
    float norm_ = 1.f;
    Ramp normRamp_;
    int ctrl_ = 0;
    uint32_t seed_ = 1u;
    int maxBlock_ = 512;
};

// ------------------------------------------------------------------------------------------------ plate
class Plate : public RevUnit {
public:
    void prepare(double sr, int maxBlock) override;
    void clear() override;
    void update(const RevSettings& s) override;
    void process(const float* inL, const float* inR, float* outL, float* outR, int n) override;

private:
    struct Ap {  // Schroeder allpass with a fractional (Hermite) delay; `loss` attenuates what crossed the delay
        Delay d;
        float g = 0.5f, loss = 1.f;
        inline float tick(float x, float len) {
            const float v = d.readHermite(len) * loss;
            const float u = x + g * v;
            d.write(u);
            return v - g * u;
        }
        inline float tickInt(float x, int len) {
            const float v = d.read(len);
            const float u = x + g * v;
            d.write(u);
            return v - g * u;
        }
    };
    double sr_ = 48000.0;
    float k_ = 1.f;  // sr / 29761
    float bwState_ = 0.f, bwCoef_ = 0.f;
    Ap inAp_[4];
    int inLen_[4] = {};
    Ap tankAp1_[2], tankAp2_[2];
    Delay tankD1_[2], tankD2_[2];
    DecayFilter absorb_[2], absorb2_[2];  // two losses per half tank (after each delay)
    // 4-channel diffuser after the input allpasses: tank inputs and an immediate dense onset
    MultiDelay<4> pdiff_[3];
    int pdiffLen_[3][4] = {};
    float pdiffSign_[3][4] = {};
    float fb_[2] = {0.f, 0.f};
    // lengths at scale 1 (samples at sr)
    float ap1Base_[2] = {}, d1Base_[2] = {}, ap2Base_[2] = {}, d2Base_[2] = {};
    Ramp scale_;
    float scaleGlide_ = 1.f, scaleTarget_ = 1.f;
    float modPhase_[2] = {0.f, 0.25f}, modInc_ = 0.f;
    Ramp mod_[2];
    RevSettings set_;
    bool haveSet_ = false;
    float norm_ = 1.f;
    Ramp normRamp_;
    Wander wander_[2];
    float tapG_[2][7] = {};  // output tap gains: the loss a distributed absorber would have applied at the tap
};

// ------------------------------------------------------------------------------------------------ spring
class Spring : public RevUnit {
public:
    void prepare(double sr, int maxBlock) override;
    void clear() override;
    void update(const RevSettings& s) override;
    void process(const float* inL, const float* inR, float* outL, float* outR, int n) override;

private:
    static constexpr int kSprings = 2, kMaxSections = 40, kMaxK = 8;
    struct Chirp {  // cascade of M stretched allpasses H(z) = (a + z^-K) / (1 + a z^-K)
        float x[kMaxSections][kMaxK] = {}, y[kMaxSections][kMaxK] = {};
        int M = 32;
        inline float tick(float in, float a, int pos) {
            for (int m = 0; m < M; ++m) {
                const float xk = x[m][pos], yk = y[m][pos];
                const float out = a * (in - yk) + xk;
                x[m][pos] = in;
                y[m][pos] = out;
                in = out;
            }
            return in;
        }
    };
    struct Tank {
        Chirp half[2];
        Delay dl[2];
        Biquad lp;
        DecayFilter absorb;
        Ramp len;
        float fb = 0.f;
        float dlBase = 0.f;
        float a = 0.6f;
        Wander wander;
    };
    double sr_ = 48000.0, srInt_ = 24000.0;
    int dec_ = 2, phase_ = 0, K_ = 3, pos_ = 0;
    Tank tank_[kSprings];
    Biquad down_[3], up_[kSprings][3];
    Biquad inHp_, outLp_[kSprings], outPeak_[kSprings];
    float held_[kSprings] = {0.f, 0.f};
    RevSettings set_;
    bool haveSet_ = false;
    float norm_ = 1.f;
    Ramp normRamp_;
    float scale_ = 1.f;
    float decayLoop(int s, float scale) const;
};

// ------------------------------------------------------------------------------------------------ manager
/// Pre-delay, the units, type changes (the old tail rings out while the new room starts), wet/dry mix, width.
class VoiceReverb {
public:
    void prepare(double sr, int maxBlock);
    void reset();
    /// type: RevType; predelay in ms; width, mix 0..1. Call once per block (any length up to maxBlock).
    void setParams(int type, const RevSettings& s, float predelayMs, float width, float mix);
    /// In place. dry/wet mixed. Returns false when nothing was done (off and silent).
    bool process(float* L, float* R, int n);
    /// True while a tail or a fade is still audible.
    bool busy() const;
    int type() const { return type_; }
    /// Units still processed (receiving input or ringing); 0 once every tail has died.
    int activeUnits() const { int c = 0; for (const auto& u : units_) c += u.active ? 1 : 0; return c; }

private:
    enum { kFdnA = 0, kFdnB, kPlate, kSpring, kUnits };
    struct Unit {
        RevUnit* u = nullptr;
        float in = 0.f, inTarget = 0.f;  // input gain (fades on type changes)
        float out = 1.f, outTarget = 1.f;
        bool active = false;             // processed (receiving input or ringing)
        float energy = 0.f;              // output energy follower (idle detection)
        int quiet = 0;                   // blocks below the threshold
    };
    int unitFor(int type);
    void startUnit(int k, int type);
    double sr_ = 48000.0;
    int maxBlock_ = 512;
    Fdn fdn_[2];
    Plate plate_;
    Spring spring_;
    Unit units_[kUnits];
    int type_ = 0, current_ = -1;
    int pendingType_ = -1;  // waits for an FDN unit to fade out before reconfiguring it
    RevSettings set_;
    Glide gSize_, gDecay_, gDamp_, gLow_, gMod_;
    bool first_ = true;
    // pre-delay (stereo, crossfaded jumps)
    Delay preL_, preR_;
    int preCur_ = 0, preNext_ = 0, preFade_ = 0, preFadeLen_ = 960;
    float preTargetMs_ = 12.f;
    // mix
    Ramp dry_, wet_, width_;
    float mix_ = 0.25f, widthTarget_ = 1.f;
    std::vector<float> inL_, inR_, wL_, wR_;
    uint32_t seed_ = 7u;
    long preQuiet_ = 0;  // samples of silent input (the pre-delay is empty once it exceeds its length)
    bool preStale_ = true;  // the pre-delay was not written (the reverberation was off): cleared before use
    int preMute_ = 0;       // samples before the pre-delay output is valid again
    FadeIn preFadeIn_;
};

}  // namespace vfx
}  // namespace pnb
