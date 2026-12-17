// Penombre — voice chorus (see VoiceChorus.h and docs/VOICE_FX.md).
#include "VoiceChorus.h"

#include <algorithm>
#include <cmath>

namespace pnb {
namespace vfx {

namespace {
constexpr int kCtl = 32;
constexpr float kRef = 0.25f;       // compander reference level (-12 dBFS)
constexpr float kFadeS = 0.05f;     // type change cross-fade

inline float tri(float p) {  // triangle in -1..1 with slightly rounded corners (the LFO of the old units)
    p -= std::floor(p);
    const float t = 1.f - 4.f * std::fabs(p - 0.5f);
    return t * (1.12f - 0.12f * t * t);
}
inline float sine(float p) { return std::sin(kTwoPi * p); }
}  // namespace

// ================================================================================================ BBD
void Bbd::prepare(float sr, float maxDelayMs, uint32_t seed) {
    sr_ = sr;
    line_.init((int)(maxDelayMs * 0.001f * sr) + 8);
    envIn_.set(0.003f, 0.03f, sr);
    envOut_.set(0.003f, 0.03f, sr);
    rng_.seed(seed);
    voice(9000.f, 512, -92.f);
    reset();
}

void Bbd::reset() {
    line_.clear();
    aa_.reset();
    rec_.reset();
    envIn_.reset();
    envOut_.reset();
    shLp_ = 0.f;
}

void Bbd::voice(float filterHz, int stages, float noiseDb) {
    aa_.set(std::min(filterHz, 0.45f * sr_), sr_, 2);
    rec_.set(std::min(filterHz, 0.45f * sr_), sr_, 2);
    stages_ = std::max(64, stages);
    noise_ = dbToGain(noiseDb);
}

void Bbd::updateClock(float delaySamples) {
    // the output is a staircase at the clock rate: its sinc roll-off approximated by a one-pole at 0.35 f_clk
    const float clk = (float)stages_ / (2.f * std::max(delaySamples, 1.f) / sr_);
    const float fc = std::min(0.35f * clk, 0.45f * sr_);
    shCoef_ = 1.f - std::exp(-kTwoPi * fc / sr_);
}

inline float Bbd::tick(float x) {
    x = aa_.tick(x);
    // 2:1 compressor before the bucket brigade
    const float e = envIn_.tick(x);
    const float gc = std::sqrt(kRef / std::max(e, 1e-5f));
    float xc = x * gc;
    xc = 1.6f * fastTanh(xc * 0.625f);  // the line overloads softly
    const float d = std::max(2.f, delay_.tick());
    float y = line_.readHermite(d);
    line_.write(xc);
    y += noise_ * rng_.bi();             // charge-transfer and clock noise, under the expander
    shLp_ += shCoef_ * (y - shLp_);
    y = rec_.tick(shLp_);
    // 1:2 expander after it (the hiss follows the signal, as in the real units)
    const float eo = envOut_.tick(y);
    return y * (eo / kRef);
}

// ================================================================================================ units
void VoiceChorus::Unit::prepare(ChType t, float sr_, uint32_t seed) {
    const float sr = sr_;
    this->sr = sr;
    type = t;
    for (int k = 0; k < 4; ++k) bbd[k].prepare(sr, 16.f, seed * 7u + (uint32_t)k + 1u);
    switch (t) {
        case ChType::ChorusI: for (auto& b : bbd) b.voice(9500.f, 256, -94.f); break;
        case ChType::ChorusII: for (auto& b : bbd) b.voice(7000.f, 512, -92.f); break;
        case ChType::Ensemble: for (auto& b : bbd) b.voice(6000.f, 1024, -92.f); break;
        case ChType::Dimension: for (auto& b : bbd) b.voice(10500.f, 512, -96.f); break;
        default: break;
    }
    vib[0].init((int)(0.016f * sr) + 8);
    vib[1].init((int)(0.016f * sr) + 8);
    wRate.init(seed * 13u + 5u, 0.15f, sr / kCtl);
    wDepth.init(seed * 17u + 9u, 0.11f, sr / kCtl);
    phase = 0.f;
    phase2 = 0.25f;
    reset();
}

void VoiceChorus::Unit::reset() {
    for (auto& b : bbd) b.reset();
    vib[0].clear();
    vib[1].clear();
    fresh = true;
    fadeIn.start(0.02f, sr);
}

void VoiceChorus::Unit::process(const float* L, const float* R, float* wl, float* wr, int n, float rate, float depth,
                                float sr) {
    const float ms = 0.001f * sr;
    int pos = 0;
    while (pos < n) {
        const int len = std::min(kCtl, n - pos);
        // a little life in the LFO: rate +-4 %, depth +-8 %
        const float r = rate * (1.f + 0.04f * wRate.tick());
        const float dp = depth * (1.f + 0.08f * wDepth.tick());
        const float dt = (float)len / sr;
        float d[4] = {0.f, 0.f, 0.f, 0.f};
        switch (type) {
            case ChType::ChorusI: {
                phase += r * dt;
                const float a = (0.2f + 1.7f * dp) * ms, base = 3.3f * ms;
                d[0] = base + a * tri(phase);
                d[1] = base + a * tri(phase + 0.5f);
            } break;
            case ChType::ChorusII: {
                phase += r * dt;
                phase2 += r * 1.17f * dt;
                const float a = (0.3f + 2.3f * dp) * ms, base = 5.2f * ms;
                d[0] = base + a * sine(phase);
                d[1] = base + a * sine(phase + 0.5f);
                d[2] = base + 0.8f * a * sine(phase2 + 0.25f);
                d[3] = base + 0.8f * a * sine(phase2 + 0.75f);
            } break;
            case ChType::Ensemble: {
                // three lines, a slow and a fast LFO each, 120 degrees apart (string-ensemble chorus)
                phase += r * dt;
                phase2 += std::clamp(r * 9.5f, 3.f, 9.f) * dt;
                const float aS = (0.2f + 1.4f * dp) * ms, aF = (0.04f + 0.16f * dp) * ms, base = 6.5f * ms;
                for (int k = 0; k < 3; ++k)
                    d[k] = base + aS * sine(phase + k / 3.f) + aF * sine(phase2 + k / 3.f);
            } break;
            case ChType::Dimension: {
                phase += 0.5f * r * dt;
                const float a = (0.06f + 0.28f * dp) * ms;
                d[0] = 3.6f * ms + a * tri(phase);
                d[1] = 5.3f * ms + a * tri(phase + 0.5f);
            } break;
            case ChType::Vibrato: {
                phase += r * dt;
                const float cents = 3.f + 47.f * dp;
                const float D = std::min((std::exp2(cents / 1200.f) - 1.f) * sr / (kTwoPi * std::max(r, 0.05f)), 12.f * ms);
                d[0] = D + 0.6f * ms + D * sine(phase);
            } break;
            default: break;
        }
        phase -= std::floor(phase);
        phase2 -= std::floor(phase2);
        if (fresh) {  // first block after a rest: start the ramps where they are
            for (int k = 0; k < 4; ++k) { bbd[k].setDelay(d[k], 1); }
            vibD.jump(d[0]);
            fresh = false;
        }
        for (int k = 0; k < 4; ++k) bbd[k].setDelay(d[k], len);
        vibD.set(d[0], len);
        for (int i = pos; i < pos + len; ++i) {
            const float fi = fadeIn.tick();
            const float xl = L[i] * fi, xr = R[i] * fi;
            switch (type) {
                case ChType::ChorusI:
                    wl[i] = bbd[0].tick(xl);
                    wr[i] = bbd[1].tick(xr);
                    break;
                case ChType::ChorusII:
                    wl[i] = 0.72f * (bbd[0].tick(xl) + 0.6f * bbd[2].tick(xl));
                    wr[i] = 0.72f * (bbd[1].tick(xr) + 0.6f * bbd[3].tick(xr));
                    break;
                case ChType::Ensemble: {
                    const float m = 0.5f * (xl + xr);
                    const float a = bbd[0].tick(m), b = bbd[1].tick(m), c = bbd[2].tick(m);
                    wl[i] = 0.62f * (a + 0.6f * b + 0.3f * c);
                    wr[i] = 0.62f * (c + 0.6f * b + 0.3f * a);
                } break;
                case ChType::Dimension: {
                    const float m = 0.5f * (xl + xr);
                    const float a = bbd[0].tick(m), b = bbd[1].tick(m);
                    wl[i] = 0.75f * (a - 0.45f * b);
                    wr[i] = 0.75f * (b - 0.45f * a);
                } break;
                case ChType::Vibrato: {
                    const float dd = std::max(2.f, vibD.tick());
                    vib[0].write(xl);
                    vib[1].write(xr);
                    wl[i] = vib[0].readHermite(dd + 1.f);
                    wr[i] = vib[1].readHermite(dd + 1.f);
                } break;
                default: wl[i] = wr[i] = 0.f; break;
            }
        }
        pos += len;
    }
}

// ================================================================================================ manager
void VoiceChorus::prepare(double sr, int maxBlock) {
    sr_ = sr;
    for (int t = 1; t < (int)ChType::Count; ++t) units_[t].prepare((ChType)t, (float)sr, 0xC40u + 31u * (uint32_t)t);
    wl_.assign((size_t)maxBlock, 0.f);
    wr_.assign((size_t)maxBlock, 0.f);
    pl_.assign((size_t)maxBlock, 0.f);
    pr_.assign((size_t)maxBlock, 0.f);
    gRate_.setTime(0.05f, (float)sr / 64.f);
    gDepth_.setTime(0.05f, (float)sr / 64.f);
    reset();
}

void VoiceChorus::reset() {
    for (int t = 1; t < (int)ChType::Count; ++t) units_[t].reset();
    type_ = prev_ = 0;
    fade_ = 0.f;
    first_ = true;
    dry_.jump(1.f);
    wet_.jump(0.f);
}

void VoiceChorus::setParams(int type, float rateHz, float depth, float mix) {
    type = std::clamp(type, 0, (int)ChType::Count - 1);
    rate_ = clampf(rateHz, 0.01f, 20.f);
    depth_ = clampf(depth, 0.f, 1.f);
    mix_ = clampf(mix, 0.f, 1.f);
    if (first_) {
        gRate_.y = rate_;
        gDepth_.y = depth_;
        const float k = 1.f / (1.f + 0.12f * std::sin(kPi * mix_));
        dry_.jump(equalPowerDry(mix_) * k);
        wet_.jump(equalPowerWet(mix_) * k);
        type_ = type;
        if (type_) units_[type_].reset();
        first_ = false;
        return;
    }
    if (type != type_) {
        prev_ = type_;
        type_ = type;
        fade_ = 1.f;
        if (type_) units_[type_].reset();
    }
}

bool VoiceChorus::process(float* L, float* R, int n) {
    if (!busy()) return false;
    const float rate = gRate_.tick(rate_), depth = gDepth_.tick(depth_);
    const float sr = (float)sr_;
    // mix: equal power, with a slight correction for the correlated low end; ramped over the block
    const float k = 1.f / (1.f + 0.12f * std::sin(kPi * mix_));
    const float dg1 = equalPowerDry(mix_) * k, wg1 = equalPowerWet(mix_) * k;
    const float dg0 = dry_.v, wg0 = wet_.v;
    dry_.jump(dg1);
    wet_.jump(wg1);
    auto output = [&](int t, float* oL, float* oR) {
        if (t == 0) {
            std::copy(L, L + n, oL);
            std::copy(R, R + n, oR);
            return;
        }
        units_[t].process(L, R, oL, oR, n, rate, depth, sr);
        if (t == (int)ChType::Vibrato) return;  // pitch only, 100 % wet
        const float inv = 1.f / (float)n;
        for (int i = 0; i < n; ++i) {
            const float u = (float)(i + 1) * inv;
            const float dg = dg0 + (dg1 - dg0) * u, wg = wg0 + (wg1 - wg0) * u;
            oL[i] = L[i] * dg + oL[i] * wg;
            oR[i] = R[i] * dg + oR[i] * wg;
        }
    };
    output(type_, wl_.data(), wr_.data());
    if (fade_ > 0.f) {
        output(prev_, pl_.data(), pr_.data());
        const float step = 1.f / (kFadeS * sr);
        for (int i = 0; i < n; ++i) {
            fade_ = std::max(0.f, fade_ - step);
            L[i] = wl_[(size_t)i] + fade_ * (pl_[(size_t)i] - wl_[(size_t)i]);
            R[i] = wr_[(size_t)i] + fade_ * (pr_[(size_t)i] - wr_[(size_t)i]);
        }
    } else {
        std::copy(wl_.begin(), wl_.begin() + n, L);
        std::copy(wr_.begin(), wr_.begin() + n, R);
    }
    return true;
}

}  // namespace vfx
}  // namespace pnb
