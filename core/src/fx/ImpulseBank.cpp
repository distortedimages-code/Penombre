// Penombre — impulse response bank (see ImpulseBank.h).
#include "ImpulseBank.h"

#include <algorithm>
#include <cmath>

#include "../dsp/Dsp.h"

namespace pnb {

namespace {
/// Reverberation time from the Schroeder backward integral: T30 (-5..-35 dB), else T20, else T10.
float schroederT(const std::vector<float>& x, double sr) {
    const size_t n = x.size();
    if (n < 16) return 0.f;
    std::vector<double> e(n);
    double acc = 0.0;
    for (size_t i = n; i-- > 0;) {
        acc += (double)x[i] * x[i];
        e[i] = acc;
    }
    if (acc <= 0.0) return 0.f;
    const double e0 = e[0];
    auto at = [&](double db) -> long {
        const double thr = e0 * std::pow(10.0, db / 10.0);
        for (size_t i = 0; i < n; ++i)
            if (e[i] < thr) return (long)i;
        return -1;
    };
    const long i5 = at(-5.0);
    for (const double span : {30.0, 20.0, 10.0}) {
        const long ie = at(-5.0 - span);
        if (i5 >= 0 && ie > i5) return (float)((double)(ie - i5) / sr * 60.0 / span);
    }
    return 0.f;
}
}  // namespace

ImpulseBank::ImpulseBank() {
    for (int i = 0; i < kNumImpulses; ++i) {
        cur_[i].store(nullptr, std::memory_order_relaxed);
        ver_[i].store(0u, std::memory_order_relaxed);
    }
}

ImpulseBank::~ImpulseBank() = default;  // owned_ frees every IR ever published

int ImpulseBank::loaded() const {
    int n = 0;
    for (int i = 0; i < kNumImpulses; ++i) n += get(i) ? 1 : 0;
    return n;
}

void ImpulseBank::analyse(const float* L, const float* R, int frames, double sampleRate, float t60[3]) {
    const float sr = (float)sampleRate;
    Biquad lo, hp, lp, hi;
    lo.set(Biquad::LowPass, 300.f, 0.707f, 0.f, sr);
    hp.set(Biquad::HighPass, 300.f, 0.707f, 0.f, sr);
    lp.set(Biquad::LowPass, 3000.f, 0.707f, 0.f, sr);
    hi.set(Biquad::HighPass, 3000.f, 0.707f, 0.f, sr);
    std::vector<float> b[3];
    for (auto& v : b) v.resize((size_t)frames);
    for (int i = 0; i < frames; ++i) {
        const float m = R ? 0.5f * (L[i] + R[i]) : L[i];
        b[0][(size_t)i] = lo.tick(m);
        b[1][(size_t)i] = lp.tick(hp.tick(m));
        b[2][(size_t)i] = hi.tick(m);
    }
    for (int k = 0; k < 3; ++k) t60[k] = schroederT(b[k], sampleRate);
}

bool ImpulseBank::set(int slot, const float* L, const float* R, int frames, double sampleRate) {
    if (slot < 0 || slot >= kNumImpulses || !L || frames <= 0 || !(sampleRate > 0.0)) return false;
    std::unique_ptr<ImpulseData> d(new ImpulseData());
    const float g = kImpulses[slot].gain;
    d->L.resize((size_t)frames);
    d->R.resize((size_t)frames);
    for (int i = 0; i < frames; ++i) {
        d->L[(size_t)i] = g * L[i];
        d->R[(size_t)i] = g * (R ? R[i] : L[i]);
    }
    d->frames = frames;
    d->sampleRate = sampleRate;
    if (kImpulses[slot].kind == 0) analyse(d->L.data(), d->R.data(), frames, sampleRate, d->t60);
    std::lock_guard<std::mutex> lock(writers_);
    ImpulseData* raw = d.get();
    owned_.push_back(std::move(d));
    cur_[slot].store(raw, std::memory_order_release);
    ver_[slot].fetch_add(1u, std::memory_order_acq_rel);
    return true;
}

}  // namespace pnb
