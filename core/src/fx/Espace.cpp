// Penombre — "Espace" convolution reverb and "Corps" body insert (see Espace.h).
#include "Espace.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace pnb {

namespace {
void checkIdx(int got, int want, const char* id) {
    if (got != want) {
        std::fprintf(stderr, "Espace::addParams: parameter '%s' has index %d, expected %d\n", id, got, want);
        std::abort();
    }
}
inline float quantize(float v, float step) { return std::round(v / step) * step; }
}  // namespace

// ================================================================================================ Espace
void Espace::addParams(ParamBuilder& b) {
    std::vector<std::string> rooms;
    for (int i = 0; i < kNumSpaceImpulses; ++i) rooms.push_back(kImpulses[i].name);
    b.setSection("Lieu");
    checkIdx(b.choice("ir", "Espace", rooms, 3), kIr, "ir");
    checkIdx(b.f("predelay", "Pré-délai", 0.f, kMaxPreDelayMs, 12.f, 0.5f, "ms"), kPreDelay, "predelay");
    checkIdx(b.f("size", "Taille", 50.f, 150.f, 100.f, 1.f, "%"), kSize, "size");
    checkIdx(b.f("decay", "Déclin", 25.f, 200.f, 100.f, 0.818f, "%"), kDecay, "decay");
    checkIdx(b.f("damping", "Amortiss.", 0.f, 100.f, 20.f, 1.f, "%"), kDamping, "damping");
    b.setSection("Couleur");
    checkIdx(b.f("lowcut", "Coupe-bas", 20.f, 1000.f, 110.f, 0.4f, "Hz"), kLowCut, "lowcut");
    checkIdx(b.f("highcut", "Coupe-haut", 1000.f, 20000.f, 12000.f, 0.5f, "Hz"), kHighCut, "highcut");
    checkIdx(b.f("width", "Largeur", 0.f, 150.f, 100.f, 1.f, "%"), kWidth, "width");
    checkIdx(b.f("proximity", "Proximité", -100.f, 100.f, 0.f, 1.f, "%"), kProximity, "proximity");
    checkIdx(b.f("air", "Air", 0.f, 100.f, 0.f, 1.f, "%"), kAir, "air");
    checkIdx(b.f("sympathy", "Sympathie", 0.f, 100.f, 0.f, 1.f, "%"), kSympathy, "sympathy");
}

void Espace::prepare(double sampleRate, int maxBlock) {
    sr_ = sampleRate;
    maxBlock_ = std::max(1, maxBlock);
    const int B = sampleRate > 50000.0 ? 256 : 128;
    const int maxTaps = (int)std::ceil(kMaxSeconds * sampleRate);
    plan_ = ConvPlan::make(B, maxTaps, false, 64 * B);
    conv_.prepare(plan_, 2);
    for (auto& k : kernel_) k.allocate(plan_, 2);
    kernelBusy_[0] = kernelBusy_[1] = false;
    builder_.prepare(plan_);
    shaper_.prepare(maxTaps);
    stage_ = Idle;
    buildKernel_ = -1;
    built_ = building_ = Want();
    pre_.init((int)std::ceil(kMaxPreDelayMs * 0.001 * sampleRate) + 8);
    const float sr = (float)sampleRate;
    preDelay_.setTime(0.08f, sr);
    width_.setTime(0.05f, sr);
    air_.setTime(0.2f, sr);
    lowHz_.setTime(0.05f, sr / 32.f);  // ticked once per call (<= 32 samples)
    highHz_.setTime(0.05f, sr / 32.f);
    mono_.assign((size_t)maxBlock_, 0.f);
    wetL_.assign((size_t)maxBlock_, 0.f);
    wetR_.assign((size_t)maxBlock_, 0.f);
    // pink noise: three one-poles with decade-spaced corners
    const float fcs[3] = {40.f, 400.f, 4000.f};
    for (int k = 0; k < 3; ++k) pinkA_[k] = 1.f - std::exp(-kTwoPi * fcs[k] / sr);
    airModA_ = 1.f - std::exp(-1.f / (1.2f * sr));
    rng_.seed(0x51A7Eu);
    // sympathetic strings: delay lines long enough for C3 (130.8 Hz)
    const int len = nextPow2((int)std::ceil(sr / 120.f) + 4);
    strMask_ = len - 1;
    strMem_.assign((size_t)(2 * kStrings * len), 0.f);
    for (int b = 0; b < 2; ++b)
        for (int k = 0; k < kStrings; ++k) {
            str_[b][k] = String();
            str_[b][k].buf = strMem_.data() + (size_t)((b * kStrings + k) * len);
        }
    strBank_ = 0;
    symp_.setTime(0.1f, sr);
    first_ = true;
    reset();
}

void Espace::reset() {
    conv_.reset();
    pre_.clear();
    lowL_.reset(); lowR_.reset(); highL_.reset(); highR_.reset();
    for (float& v : pink_) v = 0.f;
    airMod_ = airModT_ = 0.f;
    airCount_ = 0;
    std::fill(strMem_.begin(), strMem_.end(), 0.f);
    for (auto& bank : str_)
        for (auto& st : bank) st.lp = 0.f;
    sympLp_ = 0.f;
}

void Espace::tuneBank(int b, const float* pcs, int n, float period) {
    const float sr = (float)sr_;
    int k = 0;
    for (int oct = 0; oct < 3; ++oct)
        for (int i = 0; i < 4; ++i, ++k) {
            String& st = str_[b][k];
            std::fill(st.buf, st.buf + strMask_ + 1, 0.f);
            st.lp = 0.f;
            st.damped = false;
            st.on = n > 0;
            if (!st.on) continue;
            // the chord's pitch classes in the period above C3 (any period: octave, tritave…), stacked by period
            const float pc = pcs[i % n] - period * std::floor(pcs[i % n] / period);
            const float f = midiToHz(48.f + period * (float)oct + pc);
            // loop = read delay (d + 1) + one-pole low-pass (group delay (1 - 0.55) / 0.55 at low frequencies)
            st.delay = std::min((float)strMask_ - 2.f, sr / f - 1.f - 0.818f);
            const float t60 = 4.f / std::sqrt(f / 130.f);                // higher strings ring shorter
            st.fb = std::pow(10.f, -3.f * (sr / f) / (t60 * sr));         // loop gain per period
            st.fbDamped = std::pow(10.f, -3.f * (sr / f) / (0.25f * sr)); // pedal lifted: T60 0.25 s
        }
}

void Espace::setHarmony(const int* pcs, int n) {
    float p[6];
    n = std::min(n, 6);
    for (int i = 0; i < n; ++i) p[i] = (float)pcs[i];
    setHarmonyPitches(p, n, 12.f);
}

void Espace::setHarmonyPitches(const float* pitches, int n, float period) {
    if (strMem_.empty()) return;
    if (!(period > 1.f && period < 48.f)) period = 12.f;
    // the strings of the old chord are damped (pedal lifted), the other bank takes the new chord
    for (auto& st : str_[strBank_]) st.damped = true;
    strBank_ ^= 1;
    tuneBank(strBank_, pitches, std::min(n, 6), period);
}

void Espace::setParams(const float* p) {
    for (int i = 0; i < kNumParams; ++i) prm_[i] = p[i];
    Want w;
    w.slot = std::clamp((int)std::lround(p[kIr]), 0, kNumSpaceImpulses - 1);
    w.version = bank_.version(w.slot);
    w.shape.size = quantize(clampf(p[kSize], 50.f, 150.f), 0.5f) * 0.01;
    w.shape.decay = quantize(clampf(p[kDecay], 25.f, 200.f), 1.f) * 0.01f;
    w.shape.damping = quantize(clampf(p[kDamping], 0.f, 100.f), 1.f) * 0.01f;
    w.shape.envelope = w.shape.decay != 1.f || w.shape.damping != 0.f;
    want_ = w;
    const float prox = clampf(p[kProximity] * 0.01f, -1.f, 1.f);
    conv_.setEarlyLate(dbToGain(6.f * prox), dbToGain(-6.f * prox));
    if (first_) {
        preDelay_.reset(std::max(0.f, clampf(p[kPreDelay], 0.f, kMaxPreDelayMs) * 0.001f * (float)sr_ - (float)latencySamples()));
        width_.reset(clampf(p[kWidth] * 0.01f, 0.f, 1.5f));
        lowHz_.reset(p[kLowCut]);
        highHz_.reset(p[kHighCut]);
        const float a = clampf(p[kAir] * 0.01f, 0.f, 1.f);
        air_.reset(a);
        first_ = false;
    }
}

bool Espace::wantsBuild() const { return !(want_ == built_) && bank_.get(want_.slot) != nullptr; }

void Espace::startBuild() {
    int k = -1;
    for (int i = 0; i < 2; ++i)
        if (!kernelBusy_[i]) { k = i; break; }
    if (k < 0) return;  // both kernels are in use until the current cross-fade ends
    building_ = want_;
    buildKernel_ = k;
    kernelBusy_[k] = true;
    shaper_.begin(bank_.get(building_.slot), sr_, building_.shape);
    stage_ = Shaping;
}

void Espace::service(double budget) {
    if (const ConvKernel* r = conv_.takeRetired())
        for (int i = 0; i < 2; ++i)
            if (r == &kernel_[i]) kernelBusy_[i] = false;
    if (stage_ == Idle) {
        if (!wantsBuild()) return;
        startBuild();
        if (stage_ == Idle) return;
    }
    if (stage_ == Shaping) {
        if (!shaper_.step(budget)) return;
        builder_.begin(&kernel_[buildKernel_], shaper_.channels(), 2, shaper_.taps(), shaper_.gain());
        stage_ = Partitioning;
        return;
    }
    if (builder_.busy() && !builder_.step(budget)) return;
    // installed with a cross-fade (refused while the previous change is still fading: try again next block)
    if (conv_.setKernel(&kernel_[buildKernel_], (int)(0.12 * sr_))) {
        built_ = building_;
        stage_ = Idle;
        buildKernel_ = -1;
    }
}

void Espace::process(float* L, float* R, int n) {
    const float sr = (float)sr_;
    const float preT = std::max(0.f, clampf(prm_[kPreDelay], 0.f, kMaxPreDelayMs) * 0.001f * sr - (float)latencySamples());
    const float wT = clampf(prm_[kWidth] * 0.01f, 0.f, 1.5f);
    const float airPct = clampf(prm_[kAir] * 0.01f, 0.f, 1.f);
    const float airT = airPct;
    const float sy = clampf(prm_[kSympathy] * 0.01f, 0.f, 1.f);
    const float syT = sy;
    // ---- filters (control rate)
    const float lo = lowHz_.tick(clampf(prm_[kLowCut], 20.f, 1000.f));
    const float hi = highHz_.tick(clampf(prm_[kHighCut], 1000.f, 20000.f));
    if (std::fabs(lo - lowSet_) > 0.002f * lo) {
        lowL_.set(Biquad::HighPass, lo, 0.707f, 0.f, sr);
        lowR_.set(Biquad::HighPass, lo, 0.707f, 0.f, sr);
        lowSet_ = lo;
    }
    if (std::fabs(hi - highSet_) > 0.002f * hi) {
        const float h = std::min(hi, 0.45f * sr);
        highL_.set(Biquad::LowPass, h, 0.707f, 0.f, sr);
        highR_.set(Biquad::LowPass, h, 0.707f, 0.f, sr);
        highSet_ = hi;
    }
    for (int off = 0; off < n; off += maxBlock_) {
        const int k = std::min(maxBlock_, n - off);
        float* l = L + off;
        float* r = R + off;
        // ---- input: mono, pre-delay, air
        for (int i = 0; i < k; ++i) {
            pre_.write(0.5f * (l[i] + r[i]));
            float x = pre_.readLinear(preDelay_.tick(preT));
            const float a = air_.tick(airT);
            if (a > 1e-6f) {
                if (--airCount_ <= 0) {  // a new breathing target every ~0.7 s
                    airCount_ = (int)(0.7f * sr);
                    airModT_ = 0.45f * rng_.bi();
                }
                airMod_ += airModA_ * (airModT_ - airMod_);
                const float w = rng_.bi();
                for (int b = 0; b < 3; ++b) pink_[b] += pinkA_[b] * (w - pink_[b]);
                const float pinkS = 2.2f * pink_[0] + 1.1f * pink_[1] + 0.55f * pink_[2] + 0.1f * w;
                x += 0.014f * a * std::exp(airMod_) * pinkS;  // full scale: about -40 dBFS rms
            }
            // sympathetic strings, excited by the dry send, ringing into the room
            const float sg = symp_.tick(syT);
            if (sg > 1e-6f || sympLp_ != 0.f) {
                const float ex = 0.03f * sg * 0.5f * (l[i] + r[i]);
                float sum = 0.f;
                for (auto& bank : str_)
                    for (auto& st : bank) {
                        if (!st.on) continue;
                        const float d = st.delay;
                        const int di = (int)d;
                        const float fr = d - (float)di;
                        const float s0 = st.buf[(st.w - di) & strMask_], s1 = st.buf[(st.w - di - 1) & strMask_];
                        const float y = s0 + fr * (s1 - s0);
                        st.lp += 0.55f * (y - st.lp);
                        st.w = (st.w + 1) & strMask_;
                        st.buf[st.w] = flushDenorm((st.damped ? 0.f : ex) + (st.damped ? st.fbDamped : st.fb) * st.lp);
                        sum += y;
                    }
                sympLp_ = flushDenorm(sum);
                x += 0.5f * sum;
            }
            mono_[(size_t)i] = x;
        }
        float* outs[2] = {wetL_.data(), wetR_.data()};
        conv_.process(mono_.data(), outs, k);
        // ---- output: filters, width (filter states flushed: no flush-to-zero in WebAssembly)
        for (Biquad* f : {&lowL_, &lowR_, &highL_, &highR_}) {
            f->z1 = flushDenorm(f->z1);
            f->z2 = flushDenorm(f->z2);
        }
        for (int i = 0; i < k; ++i) {
            const float yl = highL_.tick(lowL_.tick(wetL_[(size_t)i]));
            const float yr = highR_.tick(lowR_.tick(wetR_[(size_t)i]));
            const float w = width_.tick(wT);
            const float m = 0.5f * (yl + yr), s = 0.5f * (yl - yr) * w;
            l[i] = m + s;
            r[i] = m - s;
        }
    }
}

// ================================================================================================ Corps
void Corps::prepare(double sampleRate, int maxBlock) {
    sr_ = sampleRate;
    const int B = sampleRate > 50000.0 ? 64 : 32;
    const int maxTaps = (int)std::ceil(kMaxSeconds * sampleRate);
    plan_ = ConvPlan::make(B, maxTaps, true, 64 * B);
    conv_.prepare(plan_, 2);
    for (auto& k : kernel_) k.allocate(plan_, 2);
    kernelBusy_[0] = kernelBusy_[1] = false;
    builder_.prepare(plan_);
    shaper_.prepare(maxTaps);
    shaping_ = false;
    buildKernel_ = -1;
    built_ = building_ = Want();
    mixS_.setTime(0.03f, (float)sampleRate);
    mixS_.reset(0.f);
    const size_t mb = (size_t)std::max(1, maxBlock);
    mono_.assign(mb, 0.f);
    wetL_.assign(mb, 0.f);
    wetR_.assign(mb, 0.f);
}

void Corps::reset() {
    conv_.reset();
    mixS_.reset(0.f);
}

void Corps::setParams(int body, float mix, float size) {
    body_ = std::clamp(body, 0, kNumBodyImpulses);
    on_ = body_ > 0;
    mix_ = clampf(mix, 0.f, 1.f);
    size_ = quantize(clampf(size, 0.5f, 1.6f), 0.01f);
    if (on_) {
        want_.slot = kNumSpaceImpulses + body_ - 1;
        want_.version = bank_.version(want_.slot);
        want_.size = size_;
    }
}

bool Corps::wantsBuild() const { return on_ && !(want_ == built_) && bank_.get(want_.slot) != nullptr; }

void Corps::service(double budget) {
    if (const ConvKernel* r = conv_.takeRetired())
        for (int i = 0; i < 2; ++i)
            if (r == &kernel_[i]) kernelBusy_[i] = false;
    if (!shaping_ && !builder_.busy() && buildKernel_ < 0) {
        if (!wantsBuild()) return;
        int k = -1;
        for (int i = 0; i < 2; ++i)
            if (!kernelBusy_[i]) { k = i; break; }
        if (k < 0) return;
        building_ = want_;
        buildKernel_ = k;
        kernelBusy_[k] = true;
        ShapeParams sp;
        sp.size = building_.size;
        shaper_.begin(bank_.get(building_.slot), sr_, sp);
        shaping_ = true;
    }
    if (shaping_) {
        if (!shaper_.step(budget)) return;
        shaping_ = false;
        builder_.begin(&kernel_[buildKernel_], shaper_.channels(), 2, shaper_.taps(), shaper_.gain());
        return;
    }
    if (builder_.busy() && !builder_.step(budget)) return;
    if (buildKernel_ >= 0 && conv_.setKernel(&kernel_[buildKernel_], (int)(0.03 * sr_))) {
        built_ = building_;
        buildKernel_ = -1;
    }
}

void Corps::process(float* L, float* R, int n) {
    if (!active()) return;
    const float target = on_ && conv_.active() ? mix_ : 0.f;
    const int cap = (int)mono_.size();
    for (int off = 0; off < n; off += cap) {
        const int k = std::min(cap, n - off);
        float* l = L + off;
        float* r = R + off;
        for (int i = 0; i < k; ++i) mono_[(size_t)i] = 0.5f * (l[i] + r[i]);
        float* outs[2] = {wetL_.data(), wetR_.data()};
        conv_.process(mono_.data(), outs, k);
        for (int i = 0; i < k; ++i) {
            const float m = mixS_.tick(target);
            l[i] += m * (wetL_[(size_t)i] - l[i]);
            r[i] += m * (wetR_[(size_t)i] - r[i]);
        }
    }
    if (!on_ && mixS_.y <= 1e-4f) {  // faded out: stop, the next body starts from silence
        mixS_.reset(0.f);
        conv_.reset();
    }
}

}  // namespace pnb
