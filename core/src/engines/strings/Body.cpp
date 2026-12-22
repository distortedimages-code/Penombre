// Penombre — "Strings" engine: instrument body (see Body.h).
#include "Body.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace pnb {
namespace strings {

namespace {
inline uint32_t hmix(uint32_t x) {
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
    return x;
}
inline float uni(uint32_t seed, uint32_t i) { return (float)(hmix(seed * 0x9E3779B1u + i * 0x85ebca6bu + 0x165667b1u) >> 8) * (1.f / 16777216.f); }
inline float gau(uint32_t seed, uint32_t i) {
    const float u1 = 1.f - uni(seed, 2 * i + 1), u2 = uni(seed, 2 * i + 2);
    return clampf(std::sqrt(-2.f * std::log(u1)) * std::cos(kTwoPi * u2), -2.5f, 2.5f);
}
}  // namespace

void Body::prepare(float fs, int maxBlock) {
    fs_ = fs;
    maxBlock_ = std::max(1, maxBlock);
    histSize_ = nextPow2((int)(fs * 0.12f) + maxBlock_ + 8);
    hist_.assign((size_t)histSize_ * 2, 0.f);
    shaped_.assign((size_t)maxBlock_, 0.f);
    low_.assign((size_t)maxBlock_, 0.f);
    designed_ = false;
    reset();
}

void Body::reset() {
    for (int k = 0; k < kBodyModes; ++k) zr_[k] = zi_[k] = 0.f;
    hp_.reset(); hill_.reset(); lp_.reset(); cut_.reset();
    std::fill(hist_.begin(), hist_.end(), 0.f);
    hw_ = 0;
    level_ = 0.f;
}

void Body::design(const BodySpec& s, uint32_t seed, float size, float amount, float distance, bool light) {
    size = clampf(size, 0.5f, 2.f);
    amount = clampf(amount, 0.f, 1.f);
    distance = clampf(distance, 0.f, 1.f);
    const float nyq = 0.45f * fs_;
    const int nm = light ? std::min(s.n, 6) : s.n;
    const int old = n_;
    n_ = std::min(nm, kBodyModes);
    const float qMul = 0.5f + 0.75f * amount;
    const float gMul = 0.35f + 0.65f * amount;
    for (int k = 0; k < kBodyModes; ++k) {
        if (k >= n_) { cr_[k] = ci_[k] = b_[k] = gl_[k] = gr_[k] = 0.f; zr_[k] = zi_[k] = 0.f; fr_[k] = 0.f; continue; }
        const BodyMode& m = s.m[k];
        // this instrument: the wood and the arching move every mode a little (a few %), the Qs and strengths more
        float f = m.f / size * (1.f + 0.022f * gau(seed, (uint32_t)k));
        f = std::min(f, nyq);
        const float q = std::max(2.f, m.q * qMul * std::exp(0.15f * gau(seed, 40u + (uint32_t)k)));
        float g = m.g * gMul * std::exp(0.18f * gau(seed, 80u + (uint32_t)k));
        if (f > 800.f) g *= 1.f - 0.45f * distance;
        // directivity: monopole below ~700 Hz, increasingly different towards the two sides above
        const float dir = clampf((f - 650.f) / 1400.f, 0.f, 0.85f);
        const float a1 = clampf(gau(seed, 120u + (uint32_t)k), -1.6f, 1.6f), a2 = clampf(gau(seed, 160u + (uint32_t)k), -1.6f, 1.6f);
        gl_[k] = g * (1.f - dir + dir * a1);
        gr_[k] = g * (1.f - dir + dir * a2);
        const float rho = std::exp(-kPi * f / (q * fs_));
        const float th = kTwoPi * f / fs_;
        cr_[k] = rho * std::cos(th);
        ci_[k] = rho * std::sin(th);
        b_[k] = 2.f * (1.f - rho);
        fr_[k] = f;
        if (k >= old) { zr_[k] = zi_[k] = 0.f; }
    }
    // smooth radiation and statistical high band
    cut_.set(Biquad::HighPass, s.lowCut / size, 0.6f, 0.f, fs_);
    hill_.set(Biquad::Peak, std::min(s.hill / size, nyq), s.hillQ, s.hillDb * (0.4f + 0.6f * amount), fs_);
    lp_.set(Biquad::LowPass, std::min(s.roll * (1.f - 0.45f * distance), nyq), 0.65f, 0.f, fs_);
    hp_.set(Biquad::HighPass, std::min(s.denseLo / size, nyq), 0.7f, 0.f, fs_);
    floorG_ = s.floor * (1.3f - 0.8f * amount) * (1.f - 0.35f * distance);
    velG_ = s.velvet * std::pow(amount, 0.7f) * (1.f - 0.55f * distance);
    // velvet-noise statistical response, independent towards the two sides
    nTaps_ = light ? 16 : kVelvetTaps;
    const float tau = std::max(0.5f, s.tauMs * size) * 0.001f;
    const float dur = 4.2f * tau;
    const float cell = dur / (float)nTaps_;
    const int maxD = histSize_ - maxBlock_ - 2;
    for (int c = 0; c < 2; ++c) {
        double e = 0.0;
        for (int t = 0; t < nTaps_; ++t) {
            const uint32_t i = 1000u + (uint32_t)(c * 400 + t * 3);
            const float tt = ((float)t + uni(seed, i)) * cell + 0.0002f;
            int d = (int)std::lround(tt * fs_);
            d = std::max(1, std::min(d, maxD));
            float g = std::exp(-tt / tau) * (0.55f + 0.45f * uni(seed, i + 1));
            if (uni(seed, i + 2) < 0.5f) g = -g;
            tapD_[c * kVelvetTaps + t] = d;
            tapG_[c * kVelvetTaps + t] = g;
            e += (double)g * g;
        }
        const float norm = e > 0.0 ? (float)(1.0 / std::sqrt(e)) : 0.f;
        for (int t = 0; t < nTaps_; ++t) tapG_[c * kVelvetTaps + t] *= norm * velG_;
    }
    designed_ = true;
}

void Body::process(const float* in, float* L, float* R, int n) {
    // smooth radiation + statistical band input
    float* sh = shaped_.data();
    float* lo = low_.data();
    for (int i = 0; i < n; ++i) {
        const float s3 = lp_.tick(hill_.tick(cut_.tick(in[i])));
        lo[i] = s3 * floorG_;
        sh[i] = hp_.tick(s3);
    }
    for (Biquad* f : {&cut_, &hill_, &lp_, &hp_}) f->flush();
    // low modes
    const int nm = (n_ + 3) & ~3;
    float* __restrict zr = zr_;
    float* __restrict zi = zi_;
    const float* __restrict cr = cr_;
    const float* __restrict ci = ci_;
    const float* __restrict b = b_;
    const float* __restrict gl = gl_;
    const float* __restrict gr = gr_;
    alignas(16) float im[kBodyModes];
    for (int i = 0; i < n; ++i) {
        const float x = in[i];
        for (int k = 0; k < nm; ++k) {
            const float r = cr[k] * zr[k] - ci[k] * zi[k] + b[k] * x;
            const float m = cr[k] * zi[k] + ci[k] * zr[k];
            zr[k] = r;
            zi[k] = m;
            im[k] = m;
        }
        float l0 = 0.f, l1 = 0.f, r0 = 0.f, r1 = 0.f;
        for (int k = 0; k < nm; k += 2) {
            l0 += gl[k] * im[k]; l1 += gl[k + 1] * im[k + 1];
            r0 += gr[k] * im[k]; r1 += gr[k + 1] * im[k + 1];
        }
        L[i] = l0 + l1 + lo[i];
        R[i] = r0 + r1 + lo[i];
    }
    for (int k = 0; k < nm; ++k) { zr[k] = flushDenorm(zr[k]); zi[k] = flushDenorm(zi[k]); }
    // statistical band: write the block into the doubled history, then one vector MAC per tap
    const int H = histSize_, mask = H - 1;
    float* hist = hist_.data();
    for (int i = 0; i < n; ++i) {
        const int j = (hw_ + i) & mask;
        hist[j] = sh[i];
        hist[j + H] = sh[i];
    }
    for (int c = 0; c < 2; ++c) {
        float* __restrict out = c == 0 ? L : R;
        const int* td = tapD_ + c * kVelvetTaps;
        const float* tg = tapG_ + c * kVelvetTaps;
        for (int t = 0; t < nTaps_; ++t) {
            const float g = tg[t];
            const float* __restrict src = hist + ((hw_ - td[t]) & mask);
            for (int i = 0; i < n; ++i) out[i] += g * src[i];
        }
    }
    hw_ = (hw_ + n) & mask;
    float pk = 0.f;
    for (int i = 0; i < n; i += 4) pk = std::max(pk, std::max(std::fabs(L[i]), std::fabs(R[i])));
    level_ = pk + std::fabs(zi[0]) + std::fabs(zi[1]);
}

}  // namespace strings
}  // namespace pnb
