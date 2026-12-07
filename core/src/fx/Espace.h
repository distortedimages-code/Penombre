// Penombre — "Espace": convolution reverb with measured rooms (assets/ir, see LICENCES.md). Send effect,
// 100 % wet, alongside the Clouds reverb.
//
//   input (L+R)/2 -> pre-delay -> [+ air] -> partitioned convolution (mono in, stereo IR out)
//                 -> low cut, high cut -> width (M/S) -> out
//
// * Espace     : the room (kImpulses spaces).
// * Pré-délai  : 0..250 ms. The convolution latency (128 samples at 48 kHz) is taken out of it, so the
//                total delay is exact as soon as the pre-delay is longer than the latency.
// * Taille     : time scale of the IR (resampling, "scale model" law: delays x s, modes / s).
// * Déclin     : decay time ratio, per band, with the measured T30 of each band (ImpulseShaper).
// * Amortiss.  : the highs decay faster (high band x (1 - 0.75 d), mid band x (1 - 0.35 d)).
// * Coupe-bas / Coupe-haut : 12 dB/oct filters on the output.
// * Largeur    : 0 = mono, 100 % = the recording, 150 % = wider (M/S).
// * Proximité  : balance between the early part (direct head + first 43 ms) and the late reverberation,
//                +-6 dB each way (positive = closer: more early reflections, less tail). Free at run time:
//                the convolution levels are mixed with separate gains.
// * Air        : the room's own tone: very quiet pink noise, slowly breathing, sent through the room
//                (so it takes the colour of the space), like the "silence" of a real recording.
// * Sympathie  : sympathetic strings in the room, like a piano with the sustain pedal down: 12 damped
//                waveguide strings tuned to the current chord (4 chord tones x 3 octaves, C3..B5), excited by
//                the send, whose ringing goes into the room. On a chord change the strings in use are damped
//                in 0.25 s while a second bank, tuned to the new chord, takes over (no retuning glitch).
//
// Taille / Déclin / Amortiss. / Espace rebuild the kernel (shape + partition FFTs, a few tens of Mflop for a
// 5 s room) in small steps inside service(), then the convolver cross-fades to it: no allocation, no click.
#pragma once

#include <vector>

#include "../Params.h"
#include "../dsp/Dsp.h"
#include "Convolver.h"
#include "ImpulseShaper.h"

namespace pnb {

class Espace {
public:
    static constexpr const char* kId = "space";
    static constexpr const char* kName = "Espace";

    enum Param {
        kIr = 0, kPreDelay, kSize, kDecay, kDamping, kLowCut, kHighCut, kWidth, kProximity, kAir, kSympathy, kNumParams
    };

    static void addParams(ParamBuilder& b);
    static constexpr float kMaxPreDelayMs = 250.f;
    static constexpr float kMaxSeconds = 6.f;  // longest shaped IR

    explicit Espace(const ImpulseBank& bank) : bank_(bank) {}
    /// Allocates; builds the first kernel at once if its IR is already loaded.
    void prepare(double sampleRate, int maxBlock);
    void reset();
    void setParams(const float* p);  // plain values, once per control block
    /// In place: input = send bus, output = 100 % wet.
    void process(float* L, float* R, int n);
    /// Kernel builds, spread over the audio blocks: about `budget` flops per call.
    void service(double budget);
    /// Current chord (absolute pitch classes, root first) for the sympathetic strings.
    void setHarmony(const int* pcs, int n);
    /// Tuned chord pitches (fractional MIDI notes) and the tuning's period in semitones (12 for octave tunings).
    void setHarmonyPitches(const float* pitches, int n, float period);

    int latencySamples() const { return conv_.latency(); }
    bool ready() const { return conv_.active() != nullptr; }
    bool building() const { return stage_ != Idle; }
    /// Runs every pending build to the end (tests, offline rendering).
    void finishBuilds() { for (int i = 0; i < 100000 && (building() || wantsBuild()); ++i) { service(1e30); } }

private:
    enum Stage { Idle, Shaping, Partitioning };
    bool wantsBuild() const;
    void startBuild();

    const ImpulseBank& bank_;
    double sr_ = 48000.0;
    int maxBlock_ = 512;
    float prm_[kNumParams] = {};
    bool first_ = true;

    ConvPlan plan_;
    Convolver conv_;
    ConvKernel kernel_[2];
    bool kernelBusy_[2] = {false, false};
    ImpulseShaper shaper_;
    KernelBuilder builder_;
    Stage stage_ = Idle;
    int buildKernel_ = -1;
    // what is built / being built
    struct Want {
        int slot = -1;
        uint32_t version = 0;
        ShapeParams shape;
        bool operator==(const Want& o) const { return slot == o.slot && version == o.version && shape == o.shape; }
    };
    Want want_, building_, built_;

    DelayLine pre_;
    Smoother preDelay_, width_, lowHz_, highHz_;
    Biquad lowL_, lowR_, highL_, highR_;
    float lowSet_ = -1.f, highSet_ = -1.f;
    std::vector<float> mono_, wetL_, wetR_;
    // air
    Rng rng_;
    float pink_[3] = {0.f, 0.f, 0.f}, pinkA_[3] = {0.f, 0.f, 0.f};
    float airMod_ = 0.f, airModT_ = 0.f, airModA_ = 0.f;
    Smoother air_;
    int airCount_ = 0;
    // sympathetic strings: two banks (current chord / previous chord, damping)
    static constexpr int kStrings = 12;
    struct String {
        float* buf = nullptr;
        int w = 0;
        float delay = 0.f, fb = 0.f, fbDamped = 0.f, lp = 0.f;
        bool on = false, damped = false;
    };
    String str_[2][kStrings];
    std::vector<float> strMem_;
    int strMask_ = 0, strBank_ = 0;
    float sympLp_ = 0.f;
    Smoother symp_;
    void tuneBank(int b, const float* pcs, int n, float period);
};

/// "Corps": an instrument body (short measured IR) as a per-track insert, zero latency.
/// Mono in (the track's L+R), stereo body out, mixed with the dry signal.
class Corps {
public:
    explicit Corps(const ImpulseBank& bank) : bank_(bank) {}
    static constexpr float kMaxSeconds = 0.5f;
    void prepare(double sampleRate, int maxBlock);
    void reset();
    /// body: 0 = none, 1.. = kImpulses[kNumSpaceImpulses + body - 1]; mix 0..1; size 0.5..1.6.
    void setParams(int body, float mix, float size);
    /// In place (insert). Does nothing when inactive.
    void process(float* L, float* R, int n);
    void service(double budget);
    /// True while the insert is audible (a body is chosen, or its mix is still fading out).
    bool active() const { return on_ || mixS_.y > 1e-4f; }
    bool building() const { return shaping_ || builder_.busy(); }
    void finishBuilds() { for (int i = 0; i < 100000 && (building() || wantsBuild()); ++i) service(1e30); }

private:
    bool wantsBuild() const;
    const ImpulseBank& bank_;
    double sr_ = 48000.0;
    ConvPlan plan_;
    Convolver conv_;
    ConvKernel kernel_[2];
    bool kernelBusy_[2] = {false, false};
    ImpulseShaper shaper_;
    KernelBuilder builder_;
    bool shaping_ = false;
    int buildKernel_ = -1;
    int body_ = 0;
    float mix_ = 0.f, size_ = 1.f;
    bool on_ = false;
    struct Want {
        int slot = -1;
        uint32_t version = 0;
        double size = 1.0;
        bool operator==(const Want& o) const { return slot == o.slot && version == o.version && size == o.size; }
    };
    Want want_, building_, built_;
    Smoother mixS_;
    std::vector<float> mono_, wetL_, wetR_;
};

}  // namespace pnb
