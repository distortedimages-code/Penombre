// Penombre — impulse response shaping (see ImpulseShaper.h).
#include "ImpulseShaper.h"

#include <algorithm>
#include <cmath>

namespace pnb {

namespace {
double besselI0(double x) {
    double s = 1.0, t = 1.0;
    for (int k = 1; k < 40; ++k) {
        t *= (x / (2.0 * k)) * (x / (2.0 * k));
        s += t;
    }
    return s;
}
constexpr int kChunk = 1024;
}  // namespace

void ImpulseShaper::prepare(int maxTaps) {
    maxTaps_ = std::max(1, maxTaps);
    for (int c = 0; c < 2; ++c) {
        buf_[c].assign((size_t)maxTaps_, 0.f);
        out_[c] = buf_[c].data();
    }
    const int n = kZeros * kRes + 2;
    table_.resize((size_t)n);
    const double beta = 8.0, i0b = besselI0(beta);
    for (int i = 0; i < n; ++i) {
        const double x = (double)i / kRes;
        const double r = x / kZeros;
        const double win = r < 1.0 ? besselI0(beta * std::sqrt(1.0 - r * r)) / i0b : 0.0;
        const double s = x == 0.0 ? 1.0 : std::sin(3.14159265358979323846 * x) / (3.14159265358979323846 * x);
        table_[(size_t)i] = (float)(s * win);
    }
    src_ = nullptr;
    taps_ = 0;
}

float ImpulseShaper::sincAt(float x) const {
    const float a = std::fabs(x) * (float)kRes;
    const int i = (int)a;
    if (i >= kZeros * kRes) return 0.f;
    const float f = a - (float)i;
    return table_[(size_t)i] + f * (table_[(size_t)i + 1] - table_[(size_t)i]);
}

void ImpulseShaper::begin(const ImpulseData* src, double engineRate, const ShapeParams& p) {
    src_ = src;
    p_ = p;
    rate_ = engineRate;
    if (!src || src->frames <= 0) {
        src_ = nullptr;
        taps_ = 0;
        gain_ = 1.f;
        return;
    }
    q_ = engineRate / src->sampleRate * p.size;
    fc_ = (float)std::min(1.0, q_);
    const double want = std::ceil((double)src->frames * q_);
    truncated_ = want > (double)maxTaps_;
    taps_ = (int)std::min<double>(want, (double)maxTaps_);
    pos_ = 0;
    phase_ = 0;
    e0_ = e1_ = 0.0;
    gain_ = 1.f;
    // envelope (decay / damping)
    const float sr = (float)engineRate;
    float T[3];
    for (int b = 0; b < 3; ++b) {
        float t = src->t60[b] > 0.f ? src->t60[b] : (src->t60[1] > 0.f ? src->t60[1] : 1.f);
        T[b] = t * (float)p.size;
    }
    const float d = std::clamp(p.damping, 0.f, 1.f);
    const float damp[3] = {1.f, 1.f - 0.35f * d, 1.f - 0.75f * d};
    for (int b = 0; b < 3; ++b) {
        const float target = std::max(0.02f, T[b] * std::max(0.05f, p.decay) * damp[b]);
        kappa_[b] = 6.9078f * (1.f / target - 1.f / T[b]);
        envMul_[b] = std::exp(-kappa_[b] / sr);
        env_[b] = 1.f;
    }
    const float w1 = std::tan(3.14159265f * std::min(300.f, 0.45f * sr) / sr);
    const float w2 = std::tan(3.14159265f * std::min(3000.f, 0.45f * sr) / sr);
    g1_ = w1 / (1.f + w1);
    g2_ = w2 / (1.f + w2);
    lp1s_[0] = lp1s_[1] = lp2s_[0] = lp2s_[1] = 0.f;
    t0_ = (int)(0.04 * engineRate);
}

bool ImpulseShaper::step(double budget) {
    if (!src_) return true;
    const ImpulseData& s = *src_;
    const float* in[2] = {s.L.data(), s.R.data()};
    do {
        if (phase_ == 0) {
            // ---- resampling (size and sample rate)
            const int end = std::min(taps_, pos_ + kChunk);
            if (std::fabs(q_ - 1.0) < 1e-9) {
                for (int c = 0; c < 2; ++c)
                    for (int j = pos_; j < end; ++j) out_[c][j] = j < s.frames ? in[c][j] : 0.f;
                budget -= 4.0 * (end - pos_);
            } else {
                const float fc = fc_;
                const int K = (int)std::ceil((float)kZeros / fc);
                for (int j = pos_; j < end; ++j) {
                    const double u = (double)j / q_;
                    const int k0 = (int)std::floor(u);
                    const float frac = (float)(u - (double)k0);
                    float a0 = 0.f, a1 = 0.f;
                    const int lo = std::max(0, k0 - K + 1), hi = std::min(s.frames - 1, k0 + K);
                    for (int k = lo; k <= hi; ++k) {
                        const float w = fc * sincAt(fc * ((float)(k0 - k) + frac));
                        a0 += w * in[0][k];
                        a1 += w * in[1][k];
                    }
                    out_[0][j] = a0;
                    out_[1][j] = a1;
                }
                budget -= 10.0 * K * (end - pos_);
            }
            for (int j = pos_; j < end; ++j) e0_ += (double)out_[0][j] * out_[0][j] + (double)out_[1][j] * out_[1][j];
            pos_ = end;
            if (pos_ >= taps_) {
                if (truncated_) {  // the cap cut the tail: fade it out
                    const int f = std::max(1, std::min(taps_ / 4, (int)(0.05 * rate_)));
                    for (int j = 0; j < f; ++j) {
                        const float g = 0.5f + 0.5f * std::cos(3.14159265f * (float)(j + 1) / (float)f);
                        out_[0][taps_ - f + j] *= g;
                        out_[1][taps_ - f + j] *= g;
                    }
                }
                if (!p_.envelope) {
                    src_ = nullptr;
                    return true;
                }
                phase_ = 1;
                pos_ = 0;
            }
        } else {
            // ---- decay / damping envelopes on three complementary bands
            const int end = std::min(taps_, pos_ + kChunk);
            for (int j = pos_; j < end; ++j) {
                for (int c = 0; c < 2; ++c) {
                    const float x = out_[c][j];
                    float v = (x - lp1s_[c]) * g1_;
                    const float low = v + lp1s_[c];
                    lp1s_[c] = low + v;
                    const float rest = x - low;
                    v = (rest - lp2s_[c]) * g2_;
                    const float mid = v + lp2s_[c];
                    lp2s_[c] = mid + v;
                    const float high = rest - mid;
                    const float y = env_[0] * low + env_[1] * mid + env_[2] * high;
                    out_[c][j] = y;
                    e1_ += (double)y * y;
                }
                if (j >= t0_)
                    for (int b = 0; b < 3; ++b) env_[b] = std::min(16.f, env_[b] * envMul_[b]);
            }
            budget -= 40.0 * (end - pos_);
            pos_ = end;
            if (pos_ >= taps_) {
                gain_ = e1_ > 0.0 ? (float)std::pow(e0_ / e1_, 0.25) : 1.f;
                src_ = nullptr;
                return true;
            }
        }
    } while (budget > 0.0);
    return false;
}

}  // namespace pnb
