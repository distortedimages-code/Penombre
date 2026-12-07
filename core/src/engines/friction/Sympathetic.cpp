// Penombre — "Friction" engine: sympathetic strings (see Sympathetic.h).
#include "Sympathetic.h"

namespace pnb {
namespace friction {

void SympatheticBank::prepare(float fs) {
    fsInt_ = std::max(fs, 1000.f);
    div_ = fsInt_ >= 80000.f ? 2 : 1;
    fs_ = fsInt_ / (float)div_;
    glideA_ = 1.f - std::exp(-1.f / (0.06f * fs_ / 32.f));  // per 32-sample update
    reset();
    dirty_ = true;
}

void SympatheticBank::reset() {
    for (int i = 0; i < kSize; ++i) zr_[i] = zi_[i] = 0.f;
    inAcc_ = prevOut_ = lastOut_ = 0.f;
    phase_ = 0;
    energy_ = 0.f;
}

void SympatheticBank::setTuning(const float* hz, int n) {
    n = std::max(0, std::min(n, kMaxStrings));
    for (int s = 0; s < n; ++s) {
        const float f = clampf(hz[s], 20.f, 5000.f);
        if (s >= nStr_ || cur_[s] <= 0.f) cur_[s] = f;  // a new string starts in tune
        target_[s] = f;
    }
    for (int s = n; s < kMaxStrings; ++s) target_[s] = cur_[s] = 0.f;
    if (n < nStr_) {
        for (int i = n * kPartials; i < kSize; ++i) zr_[i] = zi_[i] = 0.f;
    }
    nStr_ = n;
    gliding_ = true;
    dirty_ = true;
}

void SympatheticBank::setDecay(float t60) {
    t60 = clampf(t60, 0.1f, 30.f);
    if (std::fabs(t60 - t60_) < 1e-3f * t60_) return;
    t60_ = t60;
    dirty_ = true;
}

void SympatheticBank::updateCoefs() {
    const float nyq = 0.4f * fs_;
    bool still = false;
    for (int s = 0; s < kMaxStrings; ++s) {
        if (s < nStr_ && cur_[s] > 0.f) {
            const float d = target_[s] - cur_[s];
            if (std::fabs(d) > 1e-4f * target_[s]) { cur_[s] += glideA_ * d; still = true; }
            else cur_[s] = target_[s];
        }
        for (int p = 0; p < kPartials; ++p) {
            const int i = s * kPartials + p;
            const float nn = (float)(p + 1);
            const float f = cur_[s] * nn * std::sqrt(1.f + 2e-4f * nn * nn);
            if (s >= nStr_ || cur_[s] <= 0.f || f > nyq) {
                cr_[i] = ci_[i] = b_[i] = g_[i] = 0.f;
                zr_[i] = zi_[i] = 0.f;
                continue;
            }
            // T60: t60 at 220 Hz, ~ f^-0.5 for the fundamentals, partials shorter (~1/n^0.7)
            const float t = t60_ * std::min(1.5f, std::pow(220.f / cur_[s], 0.5f)) * std::pow(nn, -0.7f);
            const float rho = std::exp(-6.9078f / (std::max(t, 0.02f) * fs_));
            const float th = kTwoPi * f / fs_;
            cr_[i] = rho * std::cos(th);
            ci_[i] = rho * std::sin(th);
            // end-driven string: forcing ~ n, radiated force ~ n; normalised by the resonance gain 1/(1-rho)
            b_[i] = (1.f - rho) * nn;
            g_[i] = 1.f / (nn * nn);
        }
    }
    gliding_ = still;
    dirty_ = false;
}

void SympatheticBank::process(const float* in, float* out, int n, float level) {
    if (nStr_ <= 0) return;
    if (dirty_ || gliding_) updateCoefs();
    const int ns = nStr_ * kPartials;
    float e = 0.f;
    for (int j = 0; j < n; ++j) {
        inAcc_ += in[j];
        if (++phase_ < div_) {
            // interpolate the output between the last two bank samples
            out[j] += level * (prevOut_ + (lastOut_ - prevOut_) * ((float)phase_ / (float)div_));
            continue;
        }
        phase_ = 0;
        const float x = inAcc_ / (float)div_;
        inAcc_ = 0.f;
        float acc[4] = {0.f, 0.f, 0.f, 0.f};
        for (int i = 0; i < ns; i += 4) {
            for (int l = 0; l < 4; ++l) {
                const int m = i + l;
                const float r = cr_[m] * zr_[m] - ci_[m] * zi_[m] + b_[m] * x;
                const float im = ci_[m] * zr_[m] + cr_[m] * zi_[m];
                zr_[m] = r;
                zi_[m] = im;
                acc[l] += g_[m] * im;
            }
        }
        prevOut_ = lastOut_;
        lastOut_ = (acc[0] + acc[2]) + (acc[1] + acc[3]);
        e = std::max(e, std::fabs(lastOut_));
        out[j] += level * (div_ == 1 ? lastOut_ : prevOut_);
    }
    energy_ = std::max(e, energy_ * 0.95f);
    for (int i = 0; i < ns; ++i) {
        if (std::fabs(zr_[i]) < 1e-25f) zr_[i] = 0.f;
        if (std::fabs(zi_[i]) < 1e-25f) zi_[i] = 0.f;
    }
}

}  // namespace friction
}  // namespace pnb
