// Penombre — "Strings" engine: the instrument body (bridge force -> radiated sound, stereo).
//
// Two parts, as the body's response is usually described (Woodhouse 2014, "The acoustics of the violin: a review";
// Bissinger 2008; Jansson 2002; Gough 2007):
//   * the LOW, well separated modes, each a resonator with its own frequency, Q and radiation strength, from published
//     modal data (violin family: the cavity mode A0, the centre-bout rotation CBR, the corpus bending pair B1- / B1+,
//     the second cavity mode A1 ...; guitars: the coupled top / air / back modes from the measured bridge mobility
//     of the Torres and flamenco guitars of the Zenodo archive used by Corps). Every instrument (seed) shifts them a
//     little (a different piece of wood);
//   * the HIGH, dense region (modal overlap): a statistical response. The bridge force, shaped by the bridge hill (the
//     broad 2-3 kHz peak from the bridge's rocking resonance on the top plate, Jansson 2004 / Woodhouse 2005) and the
//     radiation roll-off, goes through a short, exponentially decaying sparse noise impulse response (velvet noise,
//     Jarvelainen & Karjalainen 2007; Valimaki et al.): its spectrum has the irregular peaks and dips of a dense modal
//     response (Rayleigh statistics, peak spacing ~ 1 / duration), at a few adds per sample.
// Directivity: below ~700 Hz the body is a monopole (same signal left and right); above, each mode and each noise tap
// radiates differently towards the two "microphones" (independent L / R gains and tap patterns): a vibrato moves the
// partials through different peaks on each side (the shimmer of a real string instrument in a room). Distance lowers
// the high band (off-axis, far: darker) and narrows the direct sound.
#pragma once

#include <cstdint>
#include <vector>

#include "../../dsp/Dsp.h"

namespace pnb {
namespace strings {

constexpr int kBodyModes = 16;
constexpr int kVelvetTaps = 64;

struct BodyMode {
    float f, q, g;  // frequency (Hz), Q, radiation gain (signed, relative)
};

struct BodySpec {
    int n;
    BodyMode m[kBodyModes];
    float hill, hillQ, hillDb;  // bridge hill: centre (Hz), Q, gain (dB)
    float denseLo;              // start of the statistical region (Hz)
    float roll;                 // radiation roll-off (Hz)
    float tauMs;                // decay time constant of the statistical response (ms)
    float velvet;               // its level relative to the modes
    float floor;                // smooth direct radiation (between the modes)
    float lowCut;               // radiation high-pass (Hz): below the cavity mode a body radiates poorly
};

class Body {
public:
    /// Allocates (call from prepare()).
    void prepare(float fs, int maxBlock);
    void reset();
    /// Coefficients only (real-time safe). seed: this instrument; size: frequency scale (> 1 = bigger body, lower
    /// modes); amount: 0 = bare bridge force .. 1 = fully resonant body; distance 0..1; light: section version
    /// (the six most important modes, 16 noise taps per side).
    void design(const BodySpec& s, uint32_t seed, float size, float amount, float distance, bool light);
    /// Writes the stereo radiation of the bridge force `in` into L, R (overwrites).
    void process(const float* in, float* L, float* R, int n);
    /// Decay of the last process() output (peak), for skipping silent bodies.
    float level() const { return level_; }
    bool designed() const { return designed_; }
    float modeFreq(int i) const { return i < n_ ? fr_[i] : 0.f; }
    int numModes() const { return n_; }

private:
    float fs_ = 48000.f;
    int maxBlock_ = 0;
    bool designed_ = false;
    int n_ = 0;
    alignas(16) float zr_[kBodyModes] = {}, zi_[kBodyModes] = {};
    alignas(16) float cr_[kBodyModes] = {}, ci_[kBodyModes] = {}, b_[kBodyModes] = {};
    alignas(16) float gl_[kBodyModes] = {}, gr_[kBodyModes] = {};
    float fr_[kBodyModes] = {};
    // statistical high band
    Biquad hp_, hill_, lp_, cut_;
    int nTaps_ = 0;
    int tapD_[kVelvetTaps * 2] = {};
    float tapG_[kVelvetTaps * 2] = {};
    std::vector<float> hist_;   // doubled circular history of the shaped input
    int histSize_ = 0, hw_ = 0;
    std::vector<float> shaped_, low_;
    float floorG_ = 0.f, velG_ = 0.f, dirL_ = 1.f, dirR_ = 1.f;
    float level_ = 0.f;
};

}  // namespace strings
}  // namespace pnb
