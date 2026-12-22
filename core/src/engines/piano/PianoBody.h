// Penombre — Piano: soundboard, case and microphones (docs/piano/README.md §5).
//
// The strings push the bridge; the bridge force of every key enters the soundboard at its place along the bridge
// (four zones, bass .. treble). What the listener hears is the sum of:
//  * the direct radiation of the board near the bridge: the bridge force through the radiation high-pass, the
//    resonances of the case / back cavity (upright) or rim (grand), the lid (brilliance) and the air between the
//    instrument and the microphones (high-frequency loss with distance), panned along the keyboard;
//  * the low modes of the soundboard (a bank of resonators from about 45 Hz, the spacing of a ribbed orthotropic
//    plate, each instrument instance with its own modes), with input weights per bridge zone (mode shapes) and
//    output weights per microphone (two different points: natural stereo);
//  * the high-frequency board response: a small feedback delay network with short, frequency-dependent decay
//    (the dense, overlapping modes above ~1 kHz), decorrelated left / right;
//  * the hammer impact radiated directly (force derivative, band-limited) and the action noises.
// The microphone distance moves the balance from direct / mechanical (close, inside) to board / case (far).
#pragma once

#include <cstdint>

#include "../../dsp/Dsp.h"
#include "PianoVoice.h"
#include "Simd4.h"

namespace pnb {
namespace piano {

/// Modulation-safe equaliser section (Simper's TPT state-variable filter, Cytomic 2013): low / high pass, bell,
/// high shelf. Coefficients can move every block without transients (unlike direct-form biquads).
struct SvfEq {
    enum Type { LowPass, HighPass, Bell, HighShelf };
    float a1 = 1.f, a2 = 0.f, a3 = 0.f, m0 = 1.f, m1 = 0.f, m2 = 0.f, ic1 = 0.f, ic2 = 0.f;
    void set(Type t, float hz, float q, float db, float sr) {
        const float A = std::pow(10.f, db / 40.f);
        float g = std::tan(kPi * clampf(hz, 5.f, 0.49f * sr) / sr), k = 1.f / std::max(q, 0.05f);
        switch (t) {
            case LowPass: m0 = 0.f; m1 = 0.f; m2 = 1.f; break;
            case HighPass: m0 = 1.f; m1 = -k; m2 = -1.f; break;
            case Bell: k = 1.f / (std::max(q, 0.05f) * A); m0 = 1.f; m1 = k * (A * A - 1.f); m2 = 0.f; break;
            case HighShelf: default: g *= std::sqrt(A); m0 = A * A; m1 = k * (1.f - A) * A; m2 = 1.f - A * A; break;
        }
        a1 = 1.f / (1.f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }
    inline float tick(float v0) {
        const float v3 = v0 - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.f * v1 - ic1;
        ic2 = 2.f * v2 - ic2;
        return m0 * v0 + m1 * v1 + m2 * v2;
    }
    void reset() { ic1 = ic2 = 0.f; }
};

struct BodySettings {
    float soundboard = 0.5f;  ///< level of the board's own resonance (modes + high-frequency response)
    float lid = 0.7f;         ///< lid / front panel: 0 closed (dark) .. 1 open (bright)
    float distance = 0.35f;   ///< 0 = inside / close .. 1 = far
    float width = 0.7f;       ///< stereo width
    float mech = 1.f;         ///< level of the hammer impact and action noises
    float moderator = 0.f;    ///< felt strip (colours the hammer impact)
};

class Body {
public:
    static constexpr int kMaxModes = 32;
    static constexpr int kLines = 6;

    void prepare(float sampleRate);
    void setModel(int model, uint32_t seed, int quality);
    void setSettings(const BodySettings& s) { target_ = s; }
    void reset();
    /// zones: kZones buses (bridge force), thock: hammer impacts, mech: action noises (mono, already shaped).
    /// Adds stereo output to L, R.
    void process(float* const* zones, const float* thock, const float* mechL, const float* mechR, int n, float* L,
                 float* R);
    bool silent() const { return silent_; }
    int model() const { return model_; }

private:
    void design();
    void updateFilters();

    float fs_ = 48000.f;
    int model_ = -1, pendingModel_ = -1, quality_ = 1;
    uint32_t seed_ = 1u, pendingSeed_ = 1u;
    float swapFade_ = 1.f;
    int swapState_ = 0;  // 0 = steady, 1 = fading out before the swap, 2 = fading in
    BodySettings target_, cur_;
    bool first_ = true;

    // modal bank (groups of 4)
    int nModes_ = 32;
    F4 cr_[kMaxModes / 4], ci_[kMaxModes / 4], re_[kMaxModes / 4], im_[kMaxModes / 4];
    F4 win_[kMaxModes / 4][kZones];
    F4 oL_[kMaxModes / 4], oR_[kMaxModes / 4];
    // direct path (per channel)
    SvfEq hp_[2], peak_[3][2], shelf_[2], lp_[2], lp2_[2];
    float zonePan_[kZones][2];
    // high-frequency board response (FDN)
    std::vector<float> fdnBuf_[kLines];
    int fdnLen_[kLines] = {};
    int fdnPos_[kLines] = {};
    float fdnG_[kLines] = {}, fdnLp_[kLines] = {}, fdnState_[kLines] = {};
    OnePole fdnHp_;
    // hammer impact
    Svf thockBp_;
    OnePole thockLp_;
    // smoothed gains
    float gDirect_ = 1.f, gModes_ = 0.5f, gFdn_ = 0.3f, gThock_ = 0.5f, gMech_ = 1.f, widthNow_ = 0.7f;
    float filtKey_[5] = {-1.f, -1.f, -1.f, -1.f, -1.f};
    float energy_ = 0.f;
    bool silent_ = true;
    int quietBlocks_ = 0;
    DcBlocker dcL_, dcR_;
};

}  // namespace piano
}  // namespace pnb
