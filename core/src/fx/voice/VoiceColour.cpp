// Penombre — voice colour (see VoiceColour.h and docs/VOICE_FX.md).
#include "VoiceColour.h"

#include <algorithm>
#include <cmath>

namespace pnb {
namespace vfx {

namespace {
constexpr int kCtl = 32;
constexpr float kFadeS = 0.04f;

}  // namespace

/// Gate of the noise sources: opens (50 ms) while the track sounds, holds 1 s after it, then closes in 1.5 s:
/// no endless hiss on a silent track, and the effect may rest.
float NoiseGate::tick(float env) {
    if (env > 2e-4f) {
        hold = (int)(1.0f * sr);
        g = std::min(1.f, g + 1.f / (0.05f * sr));
    } else if (hold > 0) {
        --hold;
    } else if (g > 0.f) {
        g = std::max(0.f, g - 1.f / (1.5f * sr));
    }
    return g;
}

namespace {
}  // namespace

// ================================================================================================ tape
void Tape::prepare(float sr, int) {
    sr_ = sr;
    for (auto& d : dl_) d.init((int)(0.012f * sr) + 8);
    wowW_.init(0x7A11u, 0.25f, sr / kCtl);
    flutW_.init(0x7A12u, 1.3f, sr / kCtl);
    scrape_.set(Biquad::BandPass, 55.f, 0.8f, 0.f, sr);
    presence_.set(0.01f, 0.3f, sr);
    gate.sr = sr;
    for (auto& d : dc_) d.prepare(sr, 6.f);
    voiced_ = -1.f;
    reset();
}

void Tape::reset() {
    for (auto& d : dl_) d.clear();
    for (int c = 0; c < 2; ++c) {
        emph_[c].reset(); deemph_[c].reset(); bump_[c].reset(); hf_[c].reset(); sat_[c].reset(); dc_[c].reset();
        mem_[c] = 0.f;
    }
    scrape_.reset();
    presence_.reset();
    gate.reset();
    gate_ = 0.f;
    center_ = 2.f;
    delay_.jump(2.f);
    fadeIn_.start(0.01f, sr_);
}

void Tape::voice(float amt) {
    if (std::fabs(amt - voiced_) < 0.002f) return;
    voiced_ = amt;
    for (int c = 0; c < 2; ++c) {
        emph_[c].set(Biquad::HighShelf, 2800.f, 0.707f, 5.f * amt, sr_);     // record pre-emphasis
        deemph_[c].set(Biquad::HighShelf, 2800.f, 0.707f, -5.f * amt, sr_);  // playback de-emphasis
        bump_[c].set(Biquad::Peak, 75.f, 1.f, 2.f * amt, sr_);              // head bump
        hf_[c].set(std::min(19500.f - 9000.f * amt, 0.45f * sr_), sr_, 1);
    }
    drive_ = 1.f + 3.f * amt;
    bias_ = 0.12f * amt;  // asymmetry: even harmonics
    const float tb = std::tanh(bias_);
    makeup_ = 1.f / (drive_ * (1.f - tb * tb));
}

void Tape::process(const float* L, const float* R, float* oL, float* oR, int n, float amt, float rate) {
    voice(amt);
    const float rs = std::exp2((rate - 0.5f) * 2.f);
    const float fw = 0.55f * rs, ff = 6.5f * rs;
    const float Dw = 0.0024f * amt * sr_ / (kTwoPi * fw), Df = 0.0007f * amt * sr_ / (kTwoPi * ff);
    const float hissLevel = dbToGain(-80.f) * 1.7f * amt;
    const float tb = std::tanh(bias_);
    int pos = 0;
    while (pos < n) {
        const int len = std::min(kCtl, n - pos);
        // the delay is never negative: its centre follows the depth slowly (no latency when the tape is clean)
        const float want = Dw + 1.3f * Df + 2.f + 1.f;
        center_ += (1.f - std::exp(-(float)len / (0.4f * sr_))) * (want - center_);
        wowPh_ += fw * (float)len / sr_;
        flutPh_ += ff * (float)len / sr_;
        wowPh_ -= std::floor(wowPh_);
        flutPh_ -= std::floor(flutPh_);
        const float dev = Dw * (0.75f * std::sin(kTwoPi * wowPh_) + 0.25f * wowW_.tick()) +
                          Df * std::sin(kTwoPi * flutPh_) * (1.f + 0.3f * flutW_.tick());
        delay_.set(std::max(2.f, center_ + dev), len);
        for (int i = pos; i < pos + len; ++i) {
            gate_ = gate.tick(presence_.tick(0.5f * (std::fabs(L[i]) + std::fabs(R[i]))));
            const float d = std::max(2.f, delay_.tick() + 0.6f * amt * scrape_.tick(rng_.bi()));
            const float fi = fadeIn_.tick();
            const float in[2] = {L[i] * fi, R[i] * fi};
            float out[2];
            for (int c = 0; c < 2; ++c) {
                // magnetisation: tanh with a bias, and a little memory of its own state (hysteresis-like loop)
                const float u = emph_[c].tick(in[c]) * drive_ + 0.1f * amt * mem_[c];
                const float m = sat_[c].tick(u + bias_) - tb;
                mem_[c] = m;
                const float y = deemph_[c].tick(m * makeup_);
                dl_[c].write(y);
                float v = dl_[c].readHermite(d + 1.f);
                v = hf_[c].tick(bump_[c].tick(v) + hissLevel * gate_ * rng_.bi());
                out[c] = dc_[c].tick(v);
            }
            oL[i] = out[0];
            oR[i] = out[1];
        }
        pos += len;
    }
}

// ================================================================================================ dust
void Dust::prepare(float sr, int) {
    sr_ = sr;
    for (auto& d : dl_) d.init((int)(0.03f * sr) + 8);
    presence_.set(0.01f, 0.3f, sr);
    gate.sr = sr;
    surfLp_.set(2600.f, sr, 1);
    voiced_ = -1.f;
    reset();
}

void Dust::reset() {
    for (auto& d : dl_) d.clear();
    for (int c = 0; c < 2; ++c) { hp_[c].reset(); peak_[c].reset(); lp_[c].reset(); click_[c].reset(); }
    surfLp_.reset();
    presence_.reset();
    gate.reset();
    gate_ = 0.f;
    delay_.jump(2.f);
    depth_ = 0.f;
    fadeIn_.start(0.01f, sr_);
}

void Dust::voice(float amt) {
    if (std::fabs(amt - voiced_) < 0.002f) return;
    voiced_ = amt;
    for (int c = 0; c < 2; ++c) {
        hp_[c].set(Biquad::HighPass, 60.f + 200.f * amt, 0.707f, 0.f, sr_);
        peak_[c].set(Biquad::Peak, 1600.f, 0.8f, 2.5f * amt, sr_);
        lp_[c].set(std::min(15000.f * (1.f - 0.72f * amt), 0.45f * sr_), sr_, 2);
    }
}

void Dust::process(const float* L, const float* R, float* oL, float* oR, int n, float amt, float rate) {
    voice(amt);
    const float f = 0.55f * std::exp2(rate * 1.25f);  // 33 1/3 .. about 78 rpm
    const float D = 0.0035f * amt * sr_ / (kTwoPi * f);
    const float width = 1.f - 0.65f * amt;
    const float pCrackle = (1.f + 11.f * amt) / sr_, pTick = (15.f + 110.f * amt) / sr_;
    const float surf = dbToGain(-72.f) * amt;
    int pos = 0;
    while (pos < n) {
        const int len = std::min(kCtl, n - pos);
        ph_ += f * (float)len / sr_;
        ph_ -= std::floor(ph_);
        depth_ += (1.f - std::exp(-(float)len / (0.4f * sr_))) * (D - depth_);  // never a jump of the delay
        const float w = depth_ * (1.f + 0.8f * std::sin(kTwoPi * ph_) + 0.2f * std::sin(2.f * kTwoPi * ph_));
        delay_.set(2.f + w, len);
        const float swish = 0.6f + 0.4f * std::fabs(std::sin(kPi * ph_));
        for (int i = pos; i < pos + len; ++i) {
            gate_ = gate.tick(presence_.tick(0.5f * (std::fabs(L[i]) + std::fabs(R[i]))));
            const float d = std::max(2.f, delay_.tick());
            // crackles (rare, louder, resonant) and dust ticks (frequent, faint), only while the record plays
            float imp[2] = {0.f, 0.f};
            if (gate_ > 0.01f) {
                if (rng_.uni() < pCrackle * gate_) {
                    const float u = rng_.uni();
                    const float amp = amt * dbToGain(-52.f + 28.f * u * u * u) * (rng_.uni() < 0.5f ? -1.f : 1.f);
                    const float fc = 1200.f + 5000.f * rng_.uni(), p = 0.6f * rng_.bi();
                    for (int c = 0; c < 2; ++c) click_[c].set(Biquad::BandPass, fc, 1.4f, 0.f, sr_);
                    imp[0] += amp * (1.f - p) * 3.f;
                    imp[1] += amp * (1.f + p) * 3.f;
                }
                if (rng_.uni() < pTick * gate_) {
                    const float amp = amt * dbToGain(-70.f + 14.f * rng_.uni()) * (rng_.uni() < 0.5f ? -1.f : 1.f);
                    imp[0] += amp;
                    imp[1] += amp * (0.7f + 0.3f * rng_.uni());
                }
            }
            const float noise = surfLp_.tick(rng_.bi()) * surf * swish * gate_;
            const float fi = fadeIn_.tick();
            const float in[2] = {L[i] * fi, R[i] * fi};
            float out[2];
            for (int c = 0; c < 2; ++c) {
                const float x = peak_[c].tick(hp_[c].tick(in[c]));
                dl_[c].write(x);
                const float v = dl_[c].readHermite(d + 1.f) + click_[c].tick(imp[c]) + noise;
                out[c] = lp_[c].tick(v);
            }
            const float m = 0.5f * (out[0] + out[1]), s = 0.5f * (out[0] - out[1]) * width;
            oL[i] = softClip(m + s);
            oR[i] = softClip(m - s);
        }
        pos += len;
    }
}

// ================================================================================================ rotary
void Rotary::prepare(float sr, int) {
    sr_ = sr;
    for (int k = 0; k < 2; ++k) {
        xlo_[k].set(Biquad::LowPass, 800.f, 0.7071f, 0.f, sr);
        xhi_[k].set(Biquad::HighPass, 800.f, 0.7071f, 0.f, sr);
    }
    hornEq_.set(Biquad::Peak, 1800.f, 1.2f, 3.f, sr);
    hornLp_.set(Biquad::LowPass, std::min(7500.f, 0.45f * sr), 0.707f, 0.f, sr);
    drumEq_.set(Biquad::Peak, 95.f, 1.f, 2.5f, sr);
    horn_.init((int)(0.008f * sr) + 8);
    drum_.init((int)(0.004f * sr) + 8);
    wH_.init(0x4E5Fu, 0.2f, sr / kCtl);
    wD_.init(0x4E60u, 0.15f, sr / kCtl);
    reset();
}

void Rotary::reset() {
    for (auto& b : xlo_) b.reset();
    for (auto& b : xhi_) b.reset();
    hornEq_.reset(); hornLp_.reset(); drumEq_.reset();
    horn_.clear();
    drum_.clear();
    for (float& s : lpS_) s = 0.f;
    const float kH = 0.15f / 343.f * sr_, kD = 0.12f / 343.f * sr_;
    for (auto& r : hd_) r.jump(kH + 3.f);
    for (auto& r : hg_) r.jump(0.5f);
    for (auto& r : dd_) r.jump(kD + 3.f);
    for (auto& r : dg_) r.jump(0.8f);
    for (auto& r : hc_) r.jump(0.5f);
    dry_.jump(1.f);
    wet_.jump(0.f);
    fadeIn_.start(0.01f, sr_);
    fresh_ = true;
}

void Rotary::process(const float* L, const float* R, float* oL, float* oR, int n, float amt, float rate) {
    // slow (chorale) below 50 %, fast (tremolo) above; each rotor has its own inertia
    float hornT, drumT;
    if (rate < 0.5f) { const float s = 0.7f + 0.6f * rate / 0.5f; hornT = 0.8f * s; drumT = 0.67f * s; }
    else { const float s = 0.85f + 0.3f * (rate - 0.5f) / 0.5f; hornT = 6.8f * s; drumT = 5.9f * s; }
    const float kH = 0.15f / 343.f * sr_, kD = 0.12f / 343.f * sr_;  // rotor radius / speed of sound, samples
    const float refl = 0.0022f * sr_;
    const float drive = 1.f + 2.5f * std::max(0.f, amt - 0.65f) / 0.35f;
    const float invDrive = 1.f / drive;
    static const float kMic[2] = {-1.f, 1.f};  // microphone angles (rad)
    int pos = 0;
    while (pos < n) {
        const int len = std::min(kCtl, n - pos);
        const float dt = (float)len / sr_;
        const float ht = hornT * (1.f + 0.015f * wH_.tick()), dtg = drumT * (1.f + 0.015f * wD_.tick());
        hornSpeed_ += (1.f - std::exp(-dt / (ht > hornSpeed_ ? 0.7f : 1.0f))) * (ht - hornSpeed_);
        drumSpeed_ += (1.f - std::exp(-dt / (dtg > drumSpeed_ ? 3.5f : 4.5f))) * (dtg - drumSpeed_);
        hornAng_ += kTwoPi * hornSpeed_ * dt;
        drumAng_ += kTwoPi * drumSpeed_ * dt;
        if (hornAng_ > kTwoPi) hornAng_ -= kTwoPi;
        if (drumAng_ > kTwoPi) drumAng_ -= kTwoPi;
        for (int m = 0; m < 2; ++m) {
            const float c = std::cos(hornAng_ - kMic[m]);
            const float face = 0.5f * (1.f + c), back = 0.5f * (1.f - c);
            hd_[2 * m].set(kH + 3.f - kH * c, len);                      // direct: closer when facing the mic
            hg_[2 * m].set(0.25f + 0.75f * face * std::sqrt(face), len);  // horn directivity
            hd_[2 * m + 1].set(kH + 3.f + refl + kH * c, len);          // cabinet reflection, opposite phase
            hg_[2 * m + 1].set(0.35f * (0.25f + 0.75f * back * std::sqrt(back)), len);
            hc_[m].set(1.f - std::exp(-kTwoPi * (2500.f + 10000.f * face * face) / sr_), len);
            const float cd = std::cos(drumAng_ - kMic[m]);
            dd_[m].set(kD + 3.f - kD * cd, len);
            dg_[m].set(0.62f + 0.38f * 0.5f * (1.f + cd), len);
        }
        dry_.set(equalPowerDry(amt), len);
        wet_.set(equalPowerWet(amt), len);
        if (fresh_) {  // first block after a reset: start the rotors' delays where they are (no Doppler jump)
            for (int k = 0; k < 4; ++k) { hd_[k].jump(hd_[k].v + hd_[k].step * (float)len); hg_[k].jump(hg_[k].v + hg_[k].step * (float)len); }
            for (int k = 0; k < 2; ++k) {
                dd_[k].jump(dd_[k].v + dd_[k].step * (float)len);
                dg_[k].jump(dg_[k].v + dg_[k].step * (float)len);
                hc_[k].jump(hc_[k].v + hc_[k].step * (float)len);
            }
            fresh_ = false;
        }
        for (int i = pos; i < pos + len; ++i) {
            float x = 0.5f * (L[i] + R[i]) * fadeIn_.tick();
            if (drive > 1.f) x = fastTanh(x * drive) * invDrive;
            const float lo = drumEq_.tick(xlo_[1].tick(xlo_[0].tick(x)));
            const float hi = hornLp_.tick(hornEq_.tick(xhi_[1].tick(xhi_[0].tick(x))));
            float hv[4], dv[2];
            for (int k = 0; k < 4; ++k) hv[k] = horn_.readHermite(std::max(2.f, hd_[k].tick())) * hg_[k].tick();
            for (int k = 0; k < 2; ++k) dv[k] = drum_.readHermite(std::max(2.f, dd_[k].tick())) * dg_[k].tick();
            horn_.write(hi);
            drum_.write(lo);
            float o[2];
            for (int m = 0; m < 2; ++m) {
                lpS_[m] += hc_[m].tick() * (hv[2 * m] - lpS_[m]);  // the horn sounds duller turned away
                o[m] = 0.95f * (lpS_[m] + hv[2 * m + 1] + dv[m]);
            }
            const float dg = dry_.tick(), wg = wet_.tick();
            oL[i] = L[i] * dg + o[0] * wg;
            oR[i] = R[i] * dg + o[1] * wg;
        }
        pos += len;
    }
}

// ================================================================================================ tremolo
void Tremolo::prepare(float sr, int) {
    sr_ = sr;
    for (int c = 0; c < 2; ++c)
        for (int k = 0; k < 2; ++k) {
            lo_[c][k].set(Biquad::LowPass, 650.f, 0.7071f, 0.f, sr);
            hi_[c][k].set(Biquad::HighPass, 650.f, 0.7071f, 0.f, sr);
        }
    w_.init(0x7E30u, 0.2f, sr / kCtl);
    reset();
}

void Tremolo::reset() {
    for (auto& a : lo_) for (auto& b : a) b.reset();
    for (auto& a : hi_) for (auto& b : a) b.reset();
    gl_.jump(1.f);
    gh_.jump(1.f);
}

void Tremolo::process(const float* L, const float* R, float* oL, float* oR, int n, float amt, float rate) {
    const float f = 0.4f * std::exp2(rate * 5.f);  // 0.4 .. 12.8 Hz
    const float d = clampf(amt, 0.f, 1.f), norm = 1.f / (1.f - 0.35f * d);
    int pos = 0;
    while (pos < n) {
        const int len = std::min(kCtl, n - pos);
        ph_ += f * (1.f + 0.03f * w_.tick()) * (float)len / sr_;
        ph_ -= std::floor(ph_);
        float lfo = std::sin(kTwoPi * ph_);
        lfo = lfo * (1.15f - 0.15f * lfo * lfo);  // a lamp-and-cell LFO is a little flatter at its peaks
        gl_.set((1.f - d * (0.5f + 0.5f * lfo)) * norm, len);
        gh_.set((1.f - d * (0.5f - 0.5f * lfo)) * norm, len);
        for (int i = pos; i < pos + len; ++i) {
            const float a = gl_.tick(), b = gh_.tick();
            const float in[2] = {L[i], R[i]};
            float out[2];
            for (int c = 0; c < 2; ++c) {
                const float lo = lo_[c][1].tick(lo_[c][0].tick(in[c]));
                const float hi = hi_[c][1].tick(hi_[c][0].tick(in[c]));
                out[c] = lo * a + hi * b;
            }
            oL[i] = out[0];
            oR[i] = out[1];
        }
        pos += len;
    }
}

// ================================================================================================ halo
void Halo::prepare(float sr, int) {
    sr_ = sr;
    hp_.set(Biquad::HighPass, 70.f, 0.707f, 0.f, sr);
    reset();
}

void Halo::reset() {
    for (auto& b : bank_) b = Bank{};
    hp_.reset();
    energy_ = 0.f;
    lastRate_ = -1.f;
    pending_ = count_ > 0;
}

void Halo::setHarmony(const float* p, int count, float period) {
    count_ = std::clamp(count, 0, 6);
    for (int k = 0; k < count_; ++k) pitches_[k] = p[k];
    period_ = period > 1.f ? period : 12.f;
    pending_ = true;
}

void Halo::tune(Bank& b, float) {
    // a bank still fading out (fast chord changes) keeps its state: its strings change pitch while they die away,
    // rather than being cut (a click)
    const bool keep = b.live;
    const int before = b.n;
    b.n = 0;
    for (int o = -2; o <= 1; ++o)
        for (int k = 0; k < count_ && b.n < kMax; ++k) {
            const float det = 1.5f * rng_.bi();  // cents: no two strings exactly alike
            const float hz = 440.f * std::exp2((pitches_[k] + (float)o * period_ - 69.f) / 12.f + det / 1200.f);
            if (hz < 40.f || hz > 3500.f || hz > 0.4f * sr_) continue;
            const int i = b.n++;
            b.hz[i] = hz;
            b.c[i] = std::cos(kTwoPi * hz / sr_);
            b.s[i] = std::sin(kTwoPi * hz / sr_);
            if (!keep || i >= before) b.re[i] = b.im[i] = 0.f;
            const float pan = 0.75f * (((i * 5) % 7) / 3.f - 1.f);  // spread over the stereo field
            b.panL[i] = std::cos((pan + 1.f) * kPi * 0.25f);
            b.panR[i] = std::sin((pan + 1.f) * kPi * 0.25f);
        }
    for (int i = b.n; i < before; ++i) b.re[i] = b.im[i] = 0.f;  // strings no longer used (they were nearly silent)
}

void Halo::process(const float* L, const float* R, float* oL, float* oR, int n, float amt, float rate) {
    if (pending_ && count_ > 0) {  // a new chord: the old strings are damped, a new set starts to listen
        pending_ = false;
        Bank& old = bank_[cur_];
        if (old.live) { old.inTarget = 0.f; old.damped = true; }
        cur_ ^= 1;
        Bank& b = bank_[cur_];
        tune(b, rate);
        b.in = 0.f;
        b.inTarget = 1.f;
        b.damped = false;
        b.live = b.n > 0;
    }
    const float T = 1.5f * std::exp2(rate * 3.f);  // 1.5 .. 12 s
    const float rLive = std::pow(10.f, -3.f / (sr_ * T)), rDamped = std::pow(10.f, -3.f / (sr_ * 0.6f));
    const float fade = 1.f / (0.04f * sr_);
    const float wetGain = 1.4f * amt;
    float e = 0.f;
    for (int i = 0; i < n; ++i) {
        const float x = hp_.tick(0.5f * (L[i] + R[i]));
        float wl = 0.f, wr = 0.f;
        for (Bank& b : bank_) {
            if (!b.live) continue;
            if (b.in < b.inTarget) b.in = std::min(b.inTarget, b.in + fade);
            else if (b.in > b.inTarget) b.in = std::max(b.inTarget, b.in - fade);
            const float r = b.damped ? rDamped : rLive;
            const float xin = x * b.in * (1.f - r);
            const float rc = r;
            for (int k = 0; k < b.n; ++k) {
                const float re = b.re[k] * b.c[k] - b.im[k] * b.s[k];
                const float im = b.re[k] * b.s[k] + b.im[k] * b.c[k];
                b.re[k] = re * rc + xin;
                b.im[k] = im * rc;
                wl += b.re[k] * b.panL[k];
                wr += b.re[k] * b.panR[k];
            }
        }
        oL[i] = L[i] + wetGain * wl;
        oR[i] = R[i] + wetGain * wr;
        e += wl * wl + wr * wr;
    }
    // a released bank rests once inaudible
    for (Bank& b : bank_) {
        if (!b.live || !b.damped) continue;
        float be = 0.f;
        for (int k = 0; k < b.n; ++k) be += b.re[k] * b.re[k] + b.im[k] * b.im[k];
        if (be < 1e-14f) b.live = false;
    }
    energy_ = e / (float)std::max(1, n);
    if (energy_ < 1e-13f) {
        bool any = false;
        for (const Bank& b : bank_) any |= b.live && b.in > 0.f;
        if (!any) energy_ = 0.f;
    }
}

// ================================================================================================ swell
void Swell::prepare(float sr, int) {
    sr_ = sr;
    Rng rng(0x5BE11u);
    for (int i = 0; i < N; ++i) {
        const float ms = 23.f * std::pow(71.f / 23.f, (float)i / (N - 1)) * (0.97f + 0.06f * rng.uni());
        len_[i] = (int)std::lround(ms * 0.001f * sr);
        line_[i].init(len_[i] + 64);
        modPh_[i] = rng.uni();
        absorb_[i].design((float)len_[i], 6.f, 5.f, 1.8f, 220.f, 3500.f, sr);
    }
    static const float kStep[2] = {5.f, 13.f};
    for (int s = 0; s < 2; ++s) {
        for (int k = 0; k < N; ++k) {
            const float lo = kStep[s] * k / N, hi = kStep[s] * (k + 1) / N;
            diffLen_[s][k] = std::max(1, (int)std::lround((lo + (hi - lo) * rng.uni()) * 0.001f * sr));
            diffSign_[s][k] = rng.uni() < 0.5f ? -1.f : 1.f;
        }
        diff_[s].init((int)(kStep[s] * 0.001f * sr) + 4);
    }
    fast_.set(0.001f, 0.08f, sr);
    slow_.set(0.25f, 0.4f, sr);
    reset();
}

void Swell::reset() {
    for (auto& l : line_) l.clear();
    for (auto& a : absorb_) a.reset();
    for (auto& d : diff_) d.clear();
    for (int i = 0; i < N; ++i) mod_[i].jump(0.f);
    fast_.reset();
    slow_.reset();
    gain_ = 0.f;
    energy_ = 0.f;
}

void Swell::process(const float* L, const float* R, float* oL, float* oR, int n, float amt, float rate) {
    const float swellS = 0.15f * std::exp2((1.f - rate) * 3.4f);  // the bloom: 1.6 s (0 %) .. 0.15 s (100 %)
    const float aSwell = 1.f - std::exp(-1.f / (swellS * sr_)), aDuck = 1.f - std::exp(-1.f / (0.015f * sr_));
    const float wetGain = 1.5f * amt;
    float e = 0.f;
    int pos = 0;
    while (pos < n) {
        const int len = std::min(kCtl, n - pos);
        for (int k = 0; k < N; k += 2) {  // slow modulation on half of the lines
            modPh_[k] += (0.11f + 0.05f * k) * (float)len / sr_;
            modPh_[k] -= std::floor(modPh_[k]);
            mod_[k].set(6.f * sr_ / 48000.f * std::sin(kTwoPi * modPh_[k]), len);
        }
        for (int i = pos; i < pos + len; ++i) {
            const float m = 0.5f * (L[i] + R[i]);
            const float ef = fast_.tick(m), es = slow_.tick(m);
            // an attack (the fast envelope well above the slow one) ducks the tail; it then swells back
            const float onset = clampf(3.f * (ef - es) / (ef + 1e-5f), 0.f, 1.f);
            const float target = 1.f - onset;
            gain_ += (target < gain_ ? aDuck : aSwell) * (target - gain_);
            float a[N];
            for (int k = 0; k < N; ++k) a[k] = (k & 1 ? R[i] : L[i]) * 0.5f;
            for (int s = 0; s < 2; ++s) {
                diff_[s].tick(a, a, diffLen_[s]);
                for (int k = 0; k < N; ++k) a[k] *= diffSign_[s][k];
                hadamard8(a);
            }
            float y[N];
            for (int k = 0; k < N; ++k) {
                const float d = (float)len_[k] + 8.f + ((k & 1) ? 0.f : mod_[k].tick());
                y[k] = absorb_[k].tick(line_[k].readHermite(d));
            }
            const float tl = 0.354f * (y[0] - y[1] + y[2] + y[3] - y[4] + y[5] - y[6] - y[7]);
            const float tr = 0.354f * (y[0] + y[1] - y[2] + y[3] + y[4] + y[5] - y[6] + y[7]);
            hadamard8(y);
            for (int k = 0; k < N; ++k) line_[k].write(y[(k + 3) & 7] + a[k]);
            const float g = wetGain * gain_;
            oL[i] = L[i] + g * tl;
            oR[i] = R[i] + g * tr;
            e += tl * tl + tr * tr;
        }
        pos += len;
    }
    energy_ = e / (float)std::max(1, n);
}

// ================================================================================================ manager
void VoiceColour::prepare(double sr, int maxBlock) {
    sr_ = sr;
    for (int t = 1; t < (int)ColType::Count; ++t) unit(t)->prepare((float)sr, maxBlock);
    cl_.assign((size_t)maxBlock, 0.f);
    cr_.assign((size_t)maxBlock, 0.f);
    pl_.assign((size_t)maxBlock, 0.f);
    pr_.assign((size_t)maxBlock, 0.f);
    gAmt_.setTime(0.03f, (float)sr / 128.f);
    gRate_.setTime(0.03f, (float)sr / 128.f);
    reset();
}

void VoiceColour::reset() {
    for (int t = 1; t < (int)ColType::Count; ++t) unit(t)->reset();
    type_ = prev_ = 0;
    fade_ = 0.f;
    first_ = true;
}

ColourUnit* VoiceColour::unit(int t) {
    switch ((ColType)t) {
        case ColType::Tape: return &tape_;
        case ColType::Dust: return &dust_;
        case ColType::Rotary: return &rotary_;
        case ColType::Tremolo: return &trem_;
        case ColType::Halo: return &halo_;
        case ColType::Swell: return &swell_;
        default: return nullptr;
    }
}

void VoiceColour::setParams(int type, float amt, float rate) {
    type = std::clamp(type, 0, (int)ColType::Count - 1);
    amt_ = clampf(amt, 0.f, 1.f);
    rate_ = clampf(rate, 0.f, 1.f);
    if (first_) {
        gAmt_.y = amt_;
        gRate_.y = rate_;
        type_ = type;
        if (type_) unit(type_)->reset();
        first_ = false;
        return;
    }
    if (type != type_) {
        if (fade_ > 0.f && prev_ != 0 && prev_ != type) unit(prev_)->reset();  // a third type: drop the oldest
        prev_ = type_;
        type_ = type;
        fade_ = 1.f;
        if (type_) unit(type_)->reset();
    }
}

bool VoiceColour::busy() const { return type_ != 0 || fade_ > 0.f; }

bool VoiceColour::ringing() const {
    auto ring = [&](int t) { return t != 0 && const_cast<VoiceColour*>(this)->unit(t)->ringing(); };
    return ring(type_) || (fade_ > 0.f && ring(prev_));
}

bool VoiceColour::process(float* L, float* R, int n) {
    if (!busy()) return false;
    const float a = gAmt_.tick(amt_), r = gRate_.tick(rate_);
    auto output = [&](int t, float* oL, float* oR) {
        if (t == 0) {
            std::copy(L, L + n, oL);
            std::copy(R, R + n, oR);
        } else {
            unit(t)->process(L, R, oL, oR, n, a, r);
        }
    };
    output(type_, cl_.data(), cr_.data());
    if (fade_ > 0.f) {
        output(prev_, pl_.data(), pr_.data());
        const float step = 1.f / (kFadeS * (float)sr_);
        for (int i = 0; i < n; ++i) {
            fade_ = std::max(0.f, fade_ - step);
            L[i] = cl_[(size_t)i] + fade_ * (pl_[(size_t)i] - cl_[(size_t)i]);
            R[i] = cr_[(size_t)i] + fade_ * (pr_[(size_t)i] - cr_[(size_t)i]);
        }
    } else {
        std::copy(cl_.begin(), cl_.begin() + n, L);
        std::copy(cr_.begin(), cr_.begin() + n, R);
    }
    return true;
}

}  // namespace vfx
}  // namespace pnb
