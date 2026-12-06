// Penombre — "Réverbe" (Clouds). Voir CloudsReverb.h.
#include "CloudsReverb.h"

#include <cstdio>
#include <cstdlib>

namespace pnb {

namespace {
/// Transparent below -6 dBFS, smooth ceiling at ~0 dBFS.
inline float safety(float x) {
    const float ax = std::fabs(x);
    if (ax <= 0.5f) return x;
    const float y = 0.5f + 0.49f * fastTanh((ax - 0.5f) * (1.f / 0.49f));
    return x < 0.f ? -y : y;
}
void checkIdx(int got, int want, const char* id) {
    if (got != want) {
        std::fprintf(stderr, "CloudsReverb::addParams: parameter '%s' has index %d, expected %d\n", id, got, want);
        std::abort();
    }
}
}  // namespace

float CloudsReverb::levelComp(float krt) {
    // a longer decay stores more energy: compensate half of it (in dB) so long tails stay usable
    const float e = (1.f - kKrtDefault * kKrtDefault) / std::max(1e-3f, 1.f - krt * krt);
    return std::pow(e, -0.25f);
}

void CloudsReverb::addParams(ParamBuilder& b) {
    b.setSection("Espace");
    checkIdx(b.f("predelay", "Pré-délai", 0.f, kMaxPreDelayMs, 0.f, 0.5f, "ms"), kPreDelay, "predelay");
    checkIdx(b.f("time", "Temps", 0.f, 100.f, 50.f, 1.f, "%"), kTime, "time");
    checkIdx(b.f("diffusion", "Diffusion", 0.f, 100.f, 80.f, 1.f, "%"), kDiffusion, "diffusion");
    checkIdx(b.f("damping", "Amortiss.", 0.f, 100.f, 50.f, 1.f, "%"), kDamping, "damping");
    checkIdx(b.f("width", "Largeur", 0.f, 150.f, 100.f, 1.f, "%"), kWidth, "width");
    b.setSection("Texture");
    checkIdx(b.f("mod", "Modulation", 0.f, 200.f, 100.f, 1.f, "%"), kModulation, "mod");
    checkIdx(b.f("shimmer", "Shimmer", 0.f, 100.f, 0.f, 1.f, "%"), kShimmer, "shimmer");
    checkIdx(b.toggle("freeze", "Gel", false), kFreeze, "freeze");
    checkIdx(b.f("color", "Couleur", -100.f, 100.f, 0.f, 1.f, "%"), kColor, "color");
}

void CloudsReverb::prepare(double sampleRate, int maxBlock) {
    (void)maxBlock;
    sr_ = (float)sampleRate;
    reverb_.Init(sr_);
    shifter_.Init(sr_);
    shifter_.set_ratio(2.0f);
    for (int i = 0; i < 300; ++i) shifter_.set_size(0.8f);  // settle the grain window (~35 ms)
    pre_.init((int)std::ceil(kMaxPreDelayMs * 0.001f * sr_) + 4);
    preDelay_.setTime(0.08f, sr_);
    shimGain_.setTime(0.05f, sr_);
    krt_.setTime(0.05f, sr_);
    kap_.setTime(0.05f, sr_);
    freeze_.setTime(0.08f, sr_);
    width_.setTime(0.05f, sr_);
    mod_.setTime(0.05f, sr_);
    lpc_.setTime(0.05f, sr_);
    level_.setTime(0.1f, sr_);
    shimAtk_ = 1.f - std::exp(-1.f / (0.01f * sr_));
    shimRel_ = 1.f - std::exp(-1.f / (0.3f * sr_));
    shHp_.set(250.f, 0.6f, sr_);
    shLp_.set(std::min(7000.f, 0.45f * sr_), 0.6f, sr_);
    reset();
}

void CloudsReverb::reset() {
    reverb_.Clear();
    shifter_.Clear();
    pre_.clear();
    colLp_.reset();
    colHp_.reset();
    shHp_.reset();
    shLp_.reset();
    shimFb_ = shimEnv_ = 0.f;
    first_ = true;
}

void CloudsReverb::updateFilters() {
    const float c = clampf(prm_[kColor] * 0.01f, -1.f, 1.f);
    const float lpHz = std::min(20000.f * std::exp2(-4.5f * std::max(0.f, -c)), 0.45f * sr_);
    const float hpHz = 20.f * std::exp2(5.f * std::max(0.f, c));
    colLp_.set(lpHz, 0.707f, sr_);
    colHp_.set(hpHz, 0.707f, sr_);
    lastColor_ = prm_[kColor];
}

void CloudsReverb::setParams(const float* p) {
    for (int i = 0; i < kNumParams; ++i) prm_[i] = p[i];
    if (p[kColor] != lastColor_) updateFilters();
    if (first_) {
        preDelay_.reset(clampf(p[kPreDelay], 0.f, kMaxPreDelayMs) * 0.001f * sr_);
        krt_.reset(timeToKrt(p[kTime]));
        kap_.reset(0.875f * clampf(p[kDiffusion] * 0.01f, 0.f, 1.f));
        freeze_.reset(p[kFreeze] > 0.5f ? 1.f : 0.f);
        width_.reset(clampf(p[kWidth] * 0.01f, 0.f, 1.5f));
        mod_.reset(clampf(p[kModulation] * 0.01f, 0.f, 2.f));
        lpc_.reset(0.98f - 0.76f * clampf(p[kDamping] * 0.01f, 0.f, 1.f));
        shimGain_.reset(clampf(p[kShimmer] * 0.01f, 0.f, 1.f));
        level_.reset(levelComp(timeToKrt(p[kTime])));
        first_ = false;
    }
}

void CloudsReverb::process(float* L, float* R, int numSamples) {
    const float preT = clampf(prm_[kPreDelay], 0.f, kMaxPreDelayMs) * 0.001f * sr_;
    const float krtT = timeToKrt(prm_[kTime]);
    const float kapT = 0.875f * clampf(prm_[kDiffusion] * 0.01f, 0.f, 1.f);
    const float fzT = prm_[kFreeze] > 0.5f ? 1.f : 0.f;
    const float wT = clampf(prm_[kWidth] * 0.01f, 0.f, 1.5f);
    const float mT = clampf(prm_[kModulation] * 0.01f, 0.f, 2.f);
    const float lT = 0.98f - 0.76f * clampf(prm_[kDamping] * 0.01f, 0.f, 1.f);
    const float sT = clampf(prm_[kShimmer] * 0.01f, 0.f, 1.f);
    const float gT = levelComp(krtT);

    for (int i = 0; i < numSamples; ++i) {
        // ---- control: smoothed per sample, pushed to the reverb every 16 samples
        const float fz = freeze_.tick(fzT);
        const float krt = krt_.tick(krtT);
        const float kap = kap_.tick(kapT);
        const float w = width_.tick(wT);
        const float md = mod_.tick(mT);
        const float lp = lpc_.tick(lT);
        if (--ctrlCount_ <= 0) {
            ctrlCount_ = 16;
            // Gel: loop gain -> 1, damping off, input muted (all crossfaded)
            reverb_.set_time(krt + (1.f - krt) * fz);
            reverb_.set_diffusion(kap);
            reverb_.set_lp(lp + (1.f - lp) * fz);
            reverb_.set_modulation(md);
        }
        // ---- input: pre-delay, colour, shimmer feed
        const float inSum = L[i] + R[i];  // Clouds sums l + r
        pre_.write(inSum);
        const float d = preDelay_.tick(preT);
        float x = d < 1.f ? inSum : pre_.readLinear(d);
        x = colHp_.tick(x).hp;
        x = colLp_.tick(x).lp;
        const float sg = shimGain_.tick(sT);
        x += shimFb_;
        x *= (1.f - fz);
        float wl, wr;
        reverb_.Process(x, &wl, &wr);
        // ---- shimmer: octave-up of the tail, band-limited, soft-limited, back into the input
        // (always running, so turning shimmer up never replays stale memory). The regeneration is
        // held back by an AGC on the tail level so that long decays cannot build up without bound.
        const float m = 0.5f * (wl + wr);
        float s = shifter_.Process(m);
        s = shHp_.tick(s).hp;
        s = shLp_.tick(s).lp;
        const float am = std::fabs(m);
        shimEnv_ = flushDenorm(shimEnv_ + (am > shimEnv_ ? shimAtk_ : shimRel_) * (am - shimEnv_));
        const float agc = shimEnv_ > 0.18f ? 0.18f / shimEnv_ : 1.f;
        shimFb_ = flushDenorm(0.9f * fastTanh(1.3f * sg * agc * s));
        // ---- output: width (M/S), level vs decay compensation, safety soft limit; 100 % wet
        const float g = kOutGain * level_.tick(gT);
        const float sd = 0.5f * (wl - wr) * w;
        L[i] = safety(g * (m + sd));
        R[i] = safety(g * (m - sd));
    }
}

}  // namespace pnb
