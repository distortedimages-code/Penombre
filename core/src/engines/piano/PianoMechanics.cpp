// Penombre — Piano: action and pedal noises. See PianoMechanics.h.
#include "PianoMechanics.h"

#include <algorithm>
#include <cmath>

#include "PianoModels.h"

namespace pnb {
namespace piano {

namespace {
// per kind: pulse length (ms), weight of the low (thump) and high (knock) wooden modes, noise level, noise length (ms)
struct KindSpec { float ms, thump, knock, noise, noiseMs; };
const KindSpec kKinds[Mechanics::kNumKinds] = {
    {3.0f, 1.0f, 0.45f, 0.00f, 0.f},    // key bottom
    {1.4f, 0.3f, 1.00f, 0.00f, 0.f},    // hammer back check
    {4.5f, 0.8f, 0.30f, 0.05f, 25.f},   // key returning to the rest rail
    {2.0f, 0.2f, 0.60f, 0.35f, 22.f},   // damper felt landing on the strings
    {7.0f, 1.0f, 0.50f, 0.30f, 140.f},  // pedal pressed: thump, the damper rail lifts (swish)
    {5.0f, 1.0f, 0.70f, 0.25f, 45.f},   // pedal released: thump, dampers land
};
}  // namespace

void Mechanics::prepare(float sampleRate) {
    fs_ = sampleRate;
    setModel(model_);
    reset();
}

void Mechanics::setModel(int model) {
    model_ = model;
    const ModelSpec& S = modelSpec(model);
    for (int m = 0; m < kModes; ++m) {
        const float q = m < 3 ? 4.f + 1.5f * (float)m : 7.f + 1.f * (float)m;
        modeL_[m].set(Biquad::BandPass, std::min(S.mechF[m], 0.45f * fs_), q, 0.f, fs_);
        modeR_[m].set(Biquad::BandPass, std::min(S.mechF[m] * 1.04f, 0.45f * fs_), q, 0.f, fs_);
        modeGain_[m] = m < 3 ? 1.f / (1.f + 0.3f * (float)m) : 0.55f / (1.f + 0.4f * (float)(m - 3));
    }
    noiseL_.set(1400.f, 0.8f, fs_);
    noiseR_.set(1600.f, 0.8f, fs_);
    noiseLpL_.setCutoff(3500.f, fs_);
    noiseLpR_.setCutoff(3500.f, fs_);
}

void Mechanics::reset() {
    for (auto& e : ev_) e.on = false;
    for (auto& b : modeL_) b.reset();
    for (auto& b : modeR_) b.reset();
    noiseL_.reset();
    noiseR_.reset();
    noiseLpL_.reset();
    noiseLpR_.reset();
    silent_ = true;
    quiet_ = 0;
}

void Mechanics::trigger(Kind k, float amp, float pan, int delay, uint32_t seed) {
    if (amp <= 1e-6f) return;
    int slot = -1;
    for (int i = 0; i < kMaxEvents; ++i)
        if (!ev_[i].on) { slot = i; break; }
    if (slot < 0) {  // all busy: replace the quietest
        float lo = 1e9f;
        for (int i = 0; i < kMaxEvents; ++i)
            if (ev_[i].amp < lo) { lo = ev_[i].amp; slot = i; }
    }
    Event& e = ev_[slot];
    const KindSpec& K = kKinds[k];
    e.on = true;
    e.kind = k;
    e.delay = std::max(0, delay);
    e.pos = 0;
    e.rng.seed(seed | 1u);
    const float var = 0.85f + 0.3f * e.rng.uni();  // each felt / key a little different
    e.len = std::max(2, (int)(K.ms * 1e-3f * fs_ * var));
    e.noiseLen = (int)(K.noiseMs * 1e-3f * fs_ * var);
    e.amp = amp;
    e.thump = K.thump * (0.8f + 0.4f * e.rng.uni());
    e.knock = K.knock * (0.7f + 0.6f * e.rng.uni());
    e.noise = K.noise;
    panGains(clampf(pan, -1.f, 1.f), e.gl, e.gr);
    silent_ = false;
    quiet_ = 0;
}

void Mechanics::process(int n, float* L, float* R) {
    if (silent_) return;
    bool any = false;
    float peak = 0.f;
    for (int t = 0; t < n; ++t) {
        float thL = 0.f, thR = 0.f, knL = 0.f, knR = 0.f, nzL = 0.f, nzR = 0.f;
        for (auto& e : ev_) {
            if (!e.on) continue;
            any = true;
            if (e.delay > 0) { --e.delay; continue; }
            float f = 0.f;
            if (e.pos < e.len) f = 0.5f - 0.5f * std::cos(kTwoPi * (float)e.pos / (float)e.len);  // contact pulse
            float nz = 0.f;
            if (e.noise > 0.f && e.pos < e.noiseLen) {
                const float x = (float)e.pos / (float)e.noiseLen;
                nz = e.noise * (x < 0.1f ? x * 10.f : (1.f - x) * (1.f - x) / 0.81f) * e.rng.bi();
            }
            const float a = e.amp;
            thL += a * e.thump * f * e.gl; thR += a * e.thump * f * e.gr;
            knL += a * e.knock * f * e.gl; knR += a * e.knock * f * e.gr;
            nzL += a * nz * e.gl; nzR += a * nz * e.gr;
            if (++e.pos >= std::max(e.len, e.noiseLen)) e.on = false;
        }
        float l = 0.f, r = 0.f;
        for (int m = 0; m < 3; ++m) { l += modeGain_[m] * modeL_[m].tick(thL); r += modeGain_[m] * modeR_[m].tick(thR); }
        for (int m = 3; m < kModes; ++m) { l += modeGain_[m] * modeL_[m].tick(knL); r += modeGain_[m] * modeR_[m].tick(knR); }
        l += noiseLpL_.lp(noiseL_.tick(nzL).bp);  // cloth and felt: a dark swish
        r += noiseLpR_.lp(noiseR_.tick(nzR).bp);
        L[t] += l;
        R[t] += r;
        peak = std::max(peak, std::fabs(l) + std::fabs(r));
    }
    if (!any && peak < 1e-7f) {
        if (++quiet_ > 64) silent_ = true;
    } else {
        quiet_ = 0;
    }
}

}  // namespace piano
}  // namespace pnb
