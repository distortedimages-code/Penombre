// Penombre — voice reverberation (see VoiceReverb.h and docs/VOICE_FX.md).
#include "VoiceReverb.h"

#include "../../dsp/Simd4.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstring>

namespace pnb {
namespace vfx {

namespace {
constexpr int kCtl = 32;            // control block (samples)
constexpr int kDesignEvery = 8;     // absorption filters are redesigned at most every 8 control blocks

bool isPrime(int n) {
    if (n < 2) return false;
    if (n % 2 == 0) return n == 2;
    for (int d = 3; d * d <= n; d += 2)
        if (n % d == 0) return false;
    return true;
}
int nearestPrime(int n, const int* taken, int numTaken) {
    for (int k = 0; k < 4000; ++k)
        for (int s : {n + k, n - k}) {
            if (s < 3 || !isPrime(s)) continue;
            bool used = false;
            for (int j = 0; j < numTaken; ++j) used |= taken[j] == s;
            if (!used) return s;
        }
    return n;
}

// The five rooms of the network. Lengths in ms at Size 50 % (48 kHz samples for the delay modulation).
FdnConfig room(RevType t) {
    FdnConfig c{};
    c.diffSteps = 4;
    c.sizeSpan = 1.8f;
    c.dampScale = 1.f;
    c.eqLowQ = 1.f;
    switch (t) {
        case RevType::Hall:  // a concert hall: sparse early reflections, then a long smooth tail
            c.lineMinMs = 29.f; c.lineMaxMs = 97.f;
            c.diffMs[0] = 4.3f; c.diffMs[1] = 9.1f; c.diffMs[2] = 17.7f; c.diffMs[3] = 31.f;
            c.erTaps = 10; c.erFirstMs = 7.f; c.erLastMs = 68.f; c.erLevel = 0.45f;
            c.modSamples = 9.f; c.modRateLo = 0.13f; c.modRateHi = 0.53f;
            c.rotDepth = 0.55f; c.rotRateLo = 0.04f; c.rotRateHi = 0.17f;
            c.sizeSpan = 2.f; c.norm = 2.03f;
            break;
        case RevType::Chamber:  // an echo chamber: hard walls, bright, dense from the start
            c.lineMinMs = 13.f; c.lineMaxMs = 47.f;
            c.diffSteps = 3; c.diffMs[0] = 2.1f; c.diffMs[1] = 4.7f; c.diffMs[2] = 9.8f;
            c.erTaps = 8; c.erFirstMs = 2.5f; c.erLastMs = 24.f; c.erLevel = 0.55f;
            c.modSamples = 6.f; c.modRateLo = 0.17f; c.modRateHi = 0.61f;
            c.rotDepth = 0.5f; c.rotRateLo = 0.05f; c.rotRateHi = 0.21f;
            c.dampScale = 0.75f; c.apMinMs = 2.f; c.apMaxMs = 6.f; c.apG = 0.55f; c.norm = 1.79f;
            break;
        case RevType::Wood:  // a small wooden room: strong close reflections, warm, soft highs
            c.lineMinMs = 7.f; c.lineMaxMs = 29.f;
            c.diffSteps = 3; c.diffMs[0] = 1.3f; c.diffMs[1] = 3.1f; c.diffMs[2] = 6.9f;
            c.erTaps = 12; c.erFirstMs = 1.4f; c.erLastMs = 17.f; c.erLevel = 0.8f;
            c.modSamples = 5.f; c.modRateLo = 0.19f; c.modRateHi = 0.67f;
            c.rotDepth = 0.5f; c.rotRateLo = 0.06f; c.rotRateHi = 0.23f;
            c.dampScale = 1.45f; c.apMinMs = 1.5f; c.apMaxMs = 5.f; c.apG = 0.6f;
            c.eqLowHz = 260.f; c.eqLowDb = 2.5f; c.eqLowQ = 0.9f; c.eqHighHz = 4200.f; c.eqHighDb = -2.f;
            c.sizeSpan = 1.6f; c.norm = 1.75f;
            break;
        case RevType::Cloud:  // very long, very diffuse: long diffusion (a soft bloom), slowly turning network
            c.lineMinMs = 63.f; c.lineMaxMs = 181.f;
            c.diffMs[0] = 13.f; c.diffMs[1] = 29.f; c.diffMs[2] = 61.f; c.diffMs[3] = 113.f;
            c.modSamples = 18.f; c.modRateLo = 0.05f; c.modRateHi = 0.23f;
            c.rotDepth = 0.95f; c.rotRateLo = 0.02f; c.rotRateHi = 0.09f;
            c.dampScale = 1.15f; c.sizeSpan = 1.4f; c.norm = 2.38f;
            break;
        default:  // Shimmer: a hall whose loop also sings an octave higher
            c.lineMinMs = 37.f; c.lineMaxMs = 113.f;
            c.diffMs[0] = 5.f; c.diffMs[1] = 11.f; c.diffMs[2] = 23.f; c.diffMs[3] = 41.f;
            c.modSamples = 12.f; c.modRateLo = 0.1f; c.modRateHi = 0.4f;
            c.rotDepth = 0.6f; c.rotRateLo = 0.03f; c.rotRateHi = 0.13f;
            c.shimmer = 0.42f; c.norm = 2.23f;
            break;
    }
    return c;
}
const FdnConfig kHall = room(RevType::Hall), kChamber = room(RevType::Chamber), kWood = room(RevType::Wood),
                kCloud = room(RevType::Cloud), kShimmer = room(RevType::Shimmer);

// output calibration of the other units, and of the early reflections
constexpr float kPlateNorm = 0.72f, kSpringNorm = 1.19f, kErGain = 0.5f, kPlateOnset = 0.6f;

/// Energy a recirculating path of `len` samples contributes per unit of input: g^2 / (1 - g^2) when the output
/// is read after the first loss, 1 / (1 - g^2) otherwise (g = gain per pass at 1 kHz).
float loopEnergy(float len, float t60, float sr, bool afterLoss) {
    const float g2 = std::min(std::pow(10.f, -6.f * len / (sr * std::max(t60, 0.05f))), 0.99999f);
    return (afterLoss ? g2 : 1.f) / (1.f - g2);
}
}  // namespace

namespace {
// i -> (5 i + 3) mod 16 and pseudo-random signs (see the feedback matrix in Fdn::process)
const int kMixPerm[16] = {3, 8, 13, 2, 7, 12, 1, 6, 11, 0, 5, 10, 15, 4, 9, 14};
const float kMixSign[16] = {1.f, -1.f, 1.f, 1.f, -1.f, 1.f, -1.f, -1.f, 1.f, 1.f, -1.f, 1.f, -1.f, 1.f, 1.f, -1.f};

using namespace simd;
/// Walsh-Hadamard butterflies (not normalised) on C channels of four samples each.
template <int C>
inline void hadamardRows(F4* x) {
    for (int h = 1; h < C; h <<= 1)
        for (int i = 0; i < C; i += h << 1)
            for (int j = i; j < i + h; ++j) {
                const F4 a = x[j], b = x[j + h];
                x[j] = a + b;
                x[j + h] = a - b;
            }
}
}  // namespace

const FdnConfig& fdnConfig(RevType t) {
    switch (t) {
        case RevType::Chamber: return kChamber;
        case RevType::Wood: return kWood;
        case RevType::Cloud: return kCloud;
        case RevType::Shimmer: return kShimmer;
        default: return kHall;
    }
}

DecayShape DecayShape::from(float damp, float low, float dampScale) {
    DecayShape s;
    const float d = clampf(damp * dampScale, 0.f, 1.f);
    s.highRatio = std::exp2(-3.3f * d);             // 0 %: flat, 40 %: 0.4, 100 %: 0.1 (T60 at Nyquist / at 1 kHz)
    s.fHigh = 7000.f * std::exp2(-1.4f * d);        // the HF loss starts lower when damping is stronger
    s.lowRatio = std::exp2((clampf(low, 0.f, 1.f) - 0.5f) * 2.f);  // 0.5 .. 2
    s.fLow = 380.f;  // the low shelf acts on the 125 and 250 Hz octaves (the "bass ratio" of halls)
    return s;
}

/// loopEnergy averaged over the spectrum of a white input (low, mid, upper-mid and high bands of the decay shape).
float bandEnergy(float len, float t60, const DecayShape& sh, float sr, bool afterLoss = true) {
    return 0.15f * loopEnergy(len, t60 * sh.lowRatio, sr, afterLoss) + 0.3f * loopEnergy(len, t60, sr, afterLoss) +
           0.3f * loopEnergy(len, t60 * std::sqrt(sh.highRatio), sr, afterLoss) +
           0.25f * loopEnergy(len, t60 * sh.highRatio, sr, afterLoss);
}

// ================================================================================================ FDN
void Fdn::prepare(double sr, int maxBlock) {
    sr_ = sr;
    fsr_ = (float)sr;
    maxBlock_ = maxBlock;
    const float k = fsr_ / 1000.f;
    // every line must hold the longest room (Cloud) at the largest size, plus the modulation
    const FdnConfig* all[5] = {&kHall, &kChamber, &kWood, &kCloud, &kShimmer};
    float mx = 0.f;  // configure() permutes the lengths: every line can hold the longest one
    for (const FdnConfig* c : all)
        mx = std::max(mx, c->lineMaxMs * std::exp2(0.5f * c->sizeSpan) * k * 1.06f + c->modSamples * fsr_ / 48000.f + 16.f);
    for (int i = 0; i < N; ++i) line_[i].init((int)mx + 8);
    float apMax = 4.f;
    for (const FdnConfig* c : all) apMax = std::max(apMax, c->apMaxMs * k * 1.05f + 4.f);
    for (int i = 0; i < N; ++i) ap_[i].d.init((int)apMax + 4);
    for (int s = 0; s < 5; ++s) {
        float mx = 4.f;
        for (const FdnConfig* cf : all)
            if (s < cf->diffSteps) mx = std::max(mx, cf->diffMs[s] * k + 4.f);
        for (auto& d : diff_[s]) d.init((int)mx + kMaxChunk);
    }
    float erMax = 0.f;
    for (const FdnConfig* c : all) erMax = std::max(erMax, c->erLastMs * std::exp2(0.5f * c->sizeSpan) * 1.1f * k);
    er_.init((int)erMax + 8 + kMaxChunk);
    shiftLen_ = 0.05f * fsr_;
    shift_.init((int)shiftLen_ + 16);
    shHp_.set(Biquad::HighPass, 300.f, 0.707f, 0.f, fsr_);
    shLp_.set(Biquad::LowPass, 5000.f, 0.707f, 0.f, fsr_);
    configure(type_, seed_);
}

void Fdn::clear() {
    for (auto& l : line_) l.clear();
    for (auto& a : ap_) a.d.clear();
    for (auto& step : diff_)
        for (auto& d : step) d.clear();
    er_.clear();
    shift_.clear();
    for (auto& a : absorb_) a.reset();
    shHp_.reset(); shLp_.reset();
    for (auto& b : eqL_) b.reset();
    for (auto& b : eqR_) b.reset();
    shimmerFb_ = 0.f;
}

float Fdn::sizeScale(float size) const { return std::exp2((clampf(size, 0.f, 1.f) - 0.5f) * cfg_->sizeSpan); }

void Fdn::configure(RevType t, uint32_t seed) {
    type_ = t;
    seed_ = seed;
    cfg_ = &fdnConfig(t);
    const FdnConfig& c = *cfg_;
    Rng rng(seed * 747796405u + 2891336453u);
    // line lengths: geometric between min and max, interleaved so that rotated pairs differ, slight jitter
    static const int kPerm[N] = {0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15};
    for (int i = 0; i < N; ++i) {
        const int r = kPerm[i];
        const float ms = c.lineMinMs * std::pow(c.lineMaxMs / c.lineMinMs, ((float)r + 0.3f * rng.bi()) / (N - 1));
        base_[i] = ms * fsr_ / 1000.f;
    }
    apOn_ = c.apG > 0.f;
    for (int i = 0; i < N; ++i) {
        const float ms = c.apMinMs + (c.apMaxMs - c.apMinMs) * (((float)((i * 7) % N) + rng.uni()) / N);
        ap_[i].len = std::max(1, (int)std::lround(ms * fsr_ / 1000.f));
        ap_[i].g = (i & 1) ? c.apG : -c.apG;
        ap_[i].loss = 1.f;
    }
    // output vectors: a bent sign pattern v (f = x1 x2 + x3 x4: its Walsh-Hadamard transform is flat) for the left,
    // v times a Hadamard row for the right (also bent, orthogonal: decorrelated left / right). NOT Hadamard rows:
    // the feedback matrix would map such an output combination onto a single line, which then reappears at the
    // output after that line's delay (a flutter echo); a bent vector spreads it evenly over all the lines.
    for (int i = 0; i < N; ++i) {
        const int bent = ((i & 1) & ((i >> 1) & 1)) ^ (((i >> 2) & 1) & ((i >> 3) & 1));
        const float v = bent ? -0.25f : 0.25f;
        outL_[i] = v;
        outR_[i] = v * hadamardSign(11, i);
        inSign_[i] = rng.uni() < 0.5f ? -0.70710678f : 0.70710678f;
        modulated_[i] = (i & 1) == 0;  // half of the lines
        modPhase_[i] = rng.uni();
        const float rate = c.modRateLo + (c.modRateHi - c.modRateLo) * rng.uni();
        modInc_[i] = rate * kCtl / fsr_;
        modWander_[i].init(seed * 31u + (uint32_t)i, rate * 0.7f, fsr_ / kCtl);
    }
    for (int p = 0; p < N / 2; ++p) {
        rotPhase_[p] = rng.uni();
        rotInc_[p] = (c.rotRateLo + (c.rotRateHi - c.rotRateLo) * rng.uni()) * kCtl / fsr_;
        rotC_[p].jump(1.f);
        rotS_[p].jump(0.f);
    }
    // diffuser: each channel's delay in its own slice of the step's range, random polarity
    for (int s = 0; s < 5; ++s)
        for (int k = 0; k < ND; ++k) {
            const float lo = c.diffMs[s] * (float)k / ND, hi = c.diffMs[s] * (float)(k + 1) / ND;
            diffLen_[s][k] = std::max(1, (int)std::lround((lo + (hi - lo) * rng.uni()) * fsr_ / 1000.f));
            diffSign_[s][k] = rng.uni() < 0.5f ? -1.f : 1.f;
        }
    // early reflections: denser and weaker with time, alternating sides
    for (int j = 0; j < c.erTaps; ++j) {
        const float u = c.erTaps > 1 ? (float)j / (c.erTaps - 1) : 0.f;
        const float ms = c.erFirstMs + (c.erLastMs - c.erFirstMs) * std::pow(u, 1.5f) * (0.9f + 0.2f * rng.uni());
        erBase_[j] = std::max(2.f, ms * fsr_ / 1000.f);
        const float g = c.erLevel * (0.55f + 0.45f * rng.uni()) / (1.f + 2.5f * u) * (rng.uni() < 0.3f ? -1.f : 1.f);
        const bool left = (j & 1) == 0;
        erGainL_[j] = g * (left ? 1.f : 0.3f);
        erGainR_[j] = g * (left ? 0.3f : 1.f);
    }
    eqOn_ = c.eqLowDb != 0.f || c.eqHighDb != 0.f;
    if (eqOn_)
        for (Biquad* e : {eqL_, eqR_}) {
            e[0].set(Biquad::Peak, c.eqLowHz, c.eqLowQ, c.eqLowDb, fsr_);
            e[1].set(Biquad::HighShelf, c.eqHighHz, 0.707f, c.eqHighDb, fsr_);
        }
    shimmerFb_ = 0.f;
    shiftPhase_ = 0.f;
    haveSet_ = false;
    ctrl_ = 0;
    scale_ = scaleGlide_ = sizeScale(set_.size);
    setTargets(true);
    update(set_);
    normRamp_.jump(norm_);
    for (int i = 0; i < N; ++i) len_[i].jump(lenCur_[i]);
}

void Fdn::setTargets(bool jump) {
    int taken[N] = {};
    for (int i = 0; i < N; ++i) {
        lenTarget_[i] = (float)nearestPrime((int)std::lround(base_[i] * scale_), taken, i);
        taken[i] = (int)lenTarget_[i];
        if (jump) lenCur_[i] = lenTarget_[i];
    }
}

void Fdn::update(const RevSettings& s) {
    const bool changed = !haveSet_ || !(s == set_);
    if (!changed) return;
    if (haveSet_ && (ctrl_ % kDesignEvery) != 0) return;  // rate-limited redesign
    const float newScale = sizeScale(s.size);
    if (!haveSet_ || std::fabs(newScale - scale_) > 1e-5f * scale_) {
        scale_ = newScale;
        setTargets(!haveSet_);
    }
    set_ = s;
    haveSet_ = true;
    modAmt_ = clampf(s.mod, 0.f, 1.f);
    const DecayShape sh = DecayShape::from(s.damp, s.low, cfg_->dampScale);
    const float t = clampf(s.t60, 0.05f, 60.f);
    float e = 0.f;
    for (int i = 0; i < N; ++i) {
        absorb_[i].design(lenTarget_[i], std::min(t * sh.lowRatio, 120.f), t, t * sh.highRatio, sh.fLow, sh.fHigh, fsr_);
        if (apOn_) ap_[i].loss = std::pow(10.f, -3.f * (float)ap_[i].len / (fsr_ * t));
        const float L = lenTarget_[i] + (apOn_ ? (float)ap_[i].len : 0.f);
        e += bandEnergy(L, t, sh, fsr_);
    }
    // the wet energy of the network grows like sum g^2 / (1 - g^2); keep a gentler growth (T60^0.5) so that
    // long rooms stay in scale with the dry sound and short ones are not lost
    norm_ = cfg_->norm / std::sqrt(e / (float)N) * std::pow(t / 2.5f, 0.25f);
}

void Fdn::process(const float* inL, const float* inR, float* outL, float* outR, int n) {
    const FdnConfig& c = *cfg_;
    const float modDepth = c.modSamples * fsr_ / 48000.f * modAmt_;
    const float rotDepth = c.rotDepth * modAmt_;
    int pos = 0;
    while (pos < n) {
        const int len = std::min(kCtl, n - pos);
        ++ctrl_;
        // size glide (0.3 s), modulation, rotation targets for this control block
        const float ga = 1.f - std::exp(-(float)len / (0.3f * fsr_));
        scaleGlide_ += ga * (scale_ - scaleGlide_);
        if (std::fabs(scaleGlide_ - scale_) < 1e-6f * scale_) scaleGlide_ = scale_;
        const float glideRatio = scaleGlide_ / scale_;
        bool intRead[N];
        int intLen[N];
        for (int i = 0; i < N; ++i) {
            lenCur_[i] = lenTarget_[i] * glideRatio;
            float target = lenCur_[i];
            if (modulated_[i] && modDepth > 0.f) {
                modPhase_[i] += modInc_[i];
                if (modPhase_[i] >= 1.f) modPhase_[i] -= 1.f;
                const float m = 0.6f * std::sin(kTwoPi * modPhase_[i]) + 0.4f * modWander_[i].tick();
                target += modDepth * m;
            }
            target = std::max(target, 3.f);
            intRead[i] = target == lenTarget_[i] && len_[i].v == target;
            intLen[i] = (int)lenTarget_[i];
            len_[i].set(target, len);
        }
        for (int p = 0; p < N / 2; ++p) {
            rotPhase_[p] += rotInc_[p] * (float)len / kCtl;
            if (rotPhase_[p] >= 1.f) rotPhase_[p] -= 1.f;
            const float a = rotDepth * std::sin(kTwoPi * rotPhase_[p]);
            rotC_[p].set(std::cos(a), len);
            rotS_[p].set(std::sin(a), len);
        }
        normRamp_.set(norm_, len);
        // The delay lines are longer than a control block: the network runs by chunks no longer than its shortest
        // path, each stage over the whole chunk (vectorised; the arithmetic is that of a per-sample loop).
        float reach = (float)len;
        for (int i = 0; i < N; ++i) {
            reach = std::min(reach, intRead[i] ? (float)intLen[i] : std::min(len_[i].v, len_[i].v + len_[i].step * (float)len) - 2.f);
            if (apOn_) reach = std::min(reach, (float)ap_[i].len);
        }
        const int chunk = std::max(1, (int)reach);
        for (int q = 0; q < len; q += chunk)
            processChunk(inL + pos + q, inR + pos + q, outL + pos + q, outR + pos + q, std::min(chunk, len - q), intRead, intLen);
        pos += len;
    }
}

/// n samples of line i (before this chunk is written). A gliding or modulated length is read with a cubic Hermite.
void Fdn::readLine(int i, bool intRead, int intLen, int n, float* y) {
    const int n4 = (n + 3) & ~3;
    if (intRead) {
        for (int j = 0; j < n; ++j) len_[i].tick();
        float tmp[kMaxChunk];
        const float* p = line_[i].span(intLen, n4, tmp);
        for (int j = 0; j < n4; j += 4) store4(y + j, load4(p + j));
        return;
    }
    alignas(16) float t[kMaxChunk];
    int k[kMaxChunk + 1];
    int lo = 1 << 30, hi = 0;
    for (int j = 0; j < n; ++j) {
        const float d = len_[i].tick();
        k[j] = (int)d;
        t[j] = d - (float)k[j];
        lo = std::min(lo, k[j]);
        hi = std::max(hi, k[j]);
    }
    k[n] = -1;
    for (int j = n; j < n4; ++j) y[j] = 0.f;
    float tmp[256];
    const int D = hi + 2, count = n4 + D - lo + 2;
    if (count > 256) {  // the length is sweeping very fast (never in practice): sample by sample
        for (int j = 0; j < n; ++j) {
            const int c = k[j] - j;
            const float ym1 = line_[i].read(c - 1), y0 = line_[i].read(c), y1 = line_[i].read(c + 1), y2 = line_[i].read(c + 2);
            const float c1 = 0.5f * (y1 - ym1), c2 = ym1 - 2.5f * y0 + 2.f * y1 - 0.5f * y2, c3 = 0.5f * (y2 - ym1) + 1.5f * (y0 - y1);
            y[j] = ((c3 * t[j] + c2) * t[j] + c1) * t[j] + y0;
        }
        return;
    }
    const float* p = line_[i].span(D, count, tmp);
    const F4 half = splat(0.5f), two = splat(2.f), h25 = splat(2.5f), h15 = splat(1.5f);
    for (int j = 0; j < n;) {  // runs of samples that share the integer part of the length
        int e = j + 1;
        while (k[e] == k[j]) ++e;
        const float* q = p + D - k[j] - 2;  // q[j] = y2, q[j + 1] = y1, q[j + 2] = y0, q[j + 3] = ym1
        for (; j + 4 <= e; j += 4) {
            const F4 y2 = load4(q + j), y1 = load4(q + j + 1), y0 = load4(q + j + 2), ym1 = load4(q + j + 3), tt = load4(t + j);
            const F4 c1 = half * (y1 - ym1);
            const F4 c2 = ym1 - h25 * y0 + two * y1 - half * y2;
            const F4 c3 = half * (y2 - ym1) + h15 * (y0 - y1);
            store4(y + j, ((c3 * tt + c2) * tt + c1) * tt + y0);
        }
        for (; j < e; ++j) {
            const float y2 = q[j], y1 = q[j + 1], y0 = q[j + 2], ym1 = q[j + 3];
            const float c1 = 0.5f * (y1 - ym1), c2 = ym1 - 2.5f * y0 + 2.f * y1 - 0.5f * y2, c3 = 0.5f * (y2 - ym1) + 1.5f * (y0 - y1);
            y[j] = ((c3 * t[j] + c2) * t[j] + c1) * t[j] + y0;
        }
    }
}

void Fdn::processChunk(const float* inL, const float* inR, float* outL, float* outR, int n, const bool* intRead,
                       const int* intLen) {
    const FdnConfig& c = *cfg_;
    const int n4 = (n + 3) & ~3;  // vectors may run up to 3 samples past the chunk (ignored: only n are kept)
    alignas(16) float a[ND][kMaxChunk], y[N][kMaxChunk], z[N][kMaxChunk];
    float tmp[kMaxChunk + 4];
    // ---- input diffusion (8 channels)
    for (int j = 0; j < n; ++j) { a[0][j] = inL[j] * 0.5f; a[1][j] = inR[j] * 0.5f; }
    for (int j = n; j < n4; ++j) a[0][j] = a[1][j] = 0.f;
    for (int k = 2; k < ND; ++k) std::memcpy(a[k], a[k & 1], sizeof(float) * (size_t)n4);
    for (int s = 0; s < c.diffSteps; ++s) {
        const float* p[ND];
        float wrap[ND][kMaxChunk];
        for (int k = 0; k < ND; ++k) {
            diff_[s][k].writeBlock(a[k], n);
            p[k] = diff_[s][k].span(diffLen_[s][k] + n, n4, wrap[k]);
        }
        const F4 g = splat(0.35355339f);
        for (int j = 0; j < n4; j += 4) {
            F4 x[ND];
            for (int k = 0; k < ND; ++k) x[k] = load4(p[k] + j) * splat(diffSign_[s][k]);
            hadamardRows<ND>(x);
            for (int k = 0; k < ND; ++k) store4(a[k] + j, x[k] * g);
        }
    }
    // ---- early reflections
    alignas(16) float erL[kMaxChunk] = {}, erR[kMaxChunk] = {};
    if (c.erTaps > 0) {
        alignas(16) float m[kMaxChunk];
        for (int j = 0; j < n; ++j) m[j] = 0.5f * (inL[j] + inR[j]);
        er_.writeBlock(m, n);
        for (int t = 0; t < c.erTaps; ++t) {
            const float d = erBase_[t] * scaleGlide_;
            const int i = (int)d;
            const float* p = er_.span(i + n, n4 + 1, tmp);
            const F4 fr = splat(d - (float)i), gl = splat(erGainL_[t]), gr = splat(erGainR_[t]);
            for (int j = 0; j < n4; j += 4) {
                const F4 v0 = load4(p + j + 1), v1 = load4(p + j);
                const F4 v = v0 + (v1 - v0) * fr;
                store4(erL + j, load4(erL + j) + gl * v);
                store4(erR + j, load4(erR + j) + gr * v);
            }
        }
    }
    // ---- network: the lines, their absorption (four at a time), the allpasses
    for (int i = 0; i < N; ++i) readLine(i, intRead[i], intLen[i], n, y[i]);
    for (int i = 0; i < N; i += 4) {
        DecayFilter* f = absorb_ + i;
        const auto gather = [f](float Shelf1::*m, Shelf1 DecayFilter::*s) { return F4{f[0].*s.*m, f[1].*s.*m, f[2].*s.*m, f[3].*s.*m}; };
        const auto scatter = [f](F4 v, float Shelf1::*m, Shelf1 DecayFilter::*s) { for (int k = 0; k < 4; ++k) f[k].*s.*m = v[k]; };
        const F4 lb0 = gather(&Shelf1::b0, &DecayFilter::lo), lb1 = gather(&Shelf1::b1, &DecayFilter::lo), la1 = gather(&Shelf1::a1, &DecayFilter::lo);
        const F4 hb0 = gather(&Shelf1::b0, &DecayFilter::hi), hb1 = gather(&Shelf1::b1, &DecayFilter::hi), ha1 = gather(&Shelf1::a1, &DecayFilter::hi);
        F4 lx = gather(&Shelf1::x1, &DecayFilter::lo), ly = gather(&Shelf1::y1, &DecayFilter::lo);
        F4 hx = gather(&Shelf1::x1, &DecayFilter::hi), hy = gather(&Shelf1::y1, &DecayFilter::hi);
        const F4 g = F4{f[0].g, f[1].g, f[2].g, f[3].g};
        const auto tick = [&](F4 x) {
            const F4 l = lb0 * x + lb1 * lx - la1 * ly;
            lx = x;
            ly = l;
            const F4 h = hb0 * l + hb1 * hx - ha1 * hy;
            hx = l;
            hy = h;
            return g * h;
        };
        int j = 0;
        for (; j + 4 <= n; j += 4) {
            F4 r0 = load4(y[i] + j), r1 = load4(y[i + 1] + j), r2 = load4(y[i + 2] + j), r3 = load4(y[i + 3] + j);
            transpose4(r0, r1, r2, r3);
            r0 = tick(r0); r1 = tick(r1); r2 = tick(r2); r3 = tick(r3);
            transpose4(r0, r1, r2, r3);
            store4(y[i] + j, r0); store4(y[i + 1] + j, r1); store4(y[i + 2] + j, r2); store4(y[i + 3] + j, r3);
        }
        for (; j < n; ++j) {
            const F4 r = tick(F4{y[i][j], y[i + 1][j], y[i + 2][j], y[i + 3][j]});
            for (int k = 0; k < 4; ++k) y[i + k][j] = r[k];
        }
        scatter(lx, &Shelf1::x1, &DecayFilter::lo); scatter(ly, &Shelf1::y1, &DecayFilter::lo);
        scatter(hx, &Shelf1::x1, &DecayFilter::hi); scatter(hy, &Shelf1::y1, &DecayFilter::hi);
    }
    if (apOn_)
        for (int i = 0; i < N; ++i) {
            const float* p = ap_[i].d.span(ap_[i].len, n4, tmp);
            const F4 g = splat(ap_[i].g), loss = splat(ap_[i].loss);
            alignas(16) float u[kMaxChunk];
            for (int j = 0; j < n4; j += 4) {
                const F4 v = load4(p + j) * loss, w = load4(y[i] + j) + g * v;
                store4(u + j, w);
                store4(y[i] + j, v - g * w);
            }
            ap_[i].d.writeBlock(u, n);
        }
    // ---- outputs of the network
    alignas(16) float oL[kMaxChunk], oR[kMaxChunk], sh[kMaxChunk] = {};
    for (int j = 0; j < n4; j += 4) {
        F4 l = splat(0.f), r = splat(0.f);
        for (int i = 0; i < N; ++i) {
            const F4 v = load4(y[i] + j);
            l += splat(outL_[i]) * v;
            r += splat(outR_[i]) * v;
        }
        store4(oL + j, l);
        store4(oR + j, r);
    }
    if (c.shimmer > 0.f)
        for (int j = 0; j < n; ++j) {
            // octave up: two crossfaded read heads sweeping a 50 ms window (Hann windows summing to one)
            const float m = 0.3f * (y[0][j] - y[3][j] + y[5][j] + y[6][j] - y[9][j] + y[10][j] + y[12][j] - y[15][j]);
            shift_.write(shLp_.tick(shHp_.tick(m)));
            shiftPhase_ -= 1.f / shiftLen_;
            if (shiftPhase_ < 0.f) shiftPhase_ += 1.f;
            const float p0 = shiftPhase_, p1 = p0 >= 0.5f ? p0 - 0.5f : p0 + 0.5f;
            const float w0 = 0.5f - 0.5f * std::cos(kTwoPi * p0);
            const float v = w0 * shift_.readHermite(4.f + p0 * shiftLen_) + (1.f - w0) * shift_.readHermite(4.f + p1 * shiftLen_);
            shimmerFb_ = fastTanh(v * c.shimmer * 1.6f) * 0.625f;
            sh[j] = shimmerFb_ * 0.35f;
        }
    // ---- feedback: slowly rotating pairs of lines, then the Hadamard matrix
    alignas(16) float cs[N / 2][kMaxChunk], sn[N / 2][kMaxChunk];
    for (int p = 0; p < N / 2; ++p) {
        for (int j = 0; j < n; ++j) { cs[p][j] = rotC_[p].tick(); sn[p][j] = rotS_[p].tick(); }
        for (int j = n; j < n4; ++j) cs[p][j] = sn[p][j] = 0.f;
    }
    const F4 quarter = splat(0.25f);
    for (int j = 0; j < n4; j += 4) {
        F4 x[N];
        for (int p = 0; p < N / 2; ++p) {
            const F4 co = load4(cs[p] + j), si = load4(sn[p] + j), a0 = load4(y[2 * p] + j), a1 = load4(y[2 * p + 1] + j);
            x[2 * p] = co * a0 - si * a1;
            x[2 * p + 1] = si * a0 + co * a1;
        }
        hadamardRows<N>(x);
        // feedback matrix = P D H R: the Hadamard matrix is an involution (H H = I), so after two passes a
        // signal would come back to the line it left; a fixed permutation with sign flips breaks that symmetry
        const F4 s = load4(sh + j);
        for (int i = 0; i < N; ++i)
            store4(z[i] + j, x[kMixPerm[i]] * quarter * splat(kMixSign[i]) + splat(inSign_[i]) * (load4(a[i & (ND - 1)] + j) + s));
    }
    for (int i = 0; i < N; ++i) line_[i].writeBlock(z[i], n);
    for (int j = 0; j < n; ++j) {
        const float g = normRamp_.tick();
        float wl = oL[j] * g + erL[j] * kErGain, wr = oR[j] * g + erR[j] * kErGain;
        if (eqOn_) {
            wl = eqL_[1].tick(eqL_[0].tick(wl));
            wr = eqR_[1].tick(eqR_[0].tick(wr));
        }
        outL[j] += wl;
        outR[j] += wr;
    }
}

// ================================================================================================ plate
void Plate::prepare(double sr, int) {
    sr_ = sr;
    k_ = (float)(sr / 29761.0);
    static const float kIn[4] = {142.f, 107.f, 379.f, 277.f};
    static const float kG[4] = {0.75f, 0.75f, 0.625f, 0.625f};
    for (int i = 0; i < 4; ++i) {
        inLen_[i] = std::max(1, (int)std::lround(kIn[i] * k_));
        inAp_[i].d.init(inLen_[i] + 4);
        inAp_[i].g = kG[i];
    }
    const float ap1[2] = {672.f, 908.f}, d1[2] = {4453.f, 4217.f}, ap2[2] = {1800.f, 2656.f}, d2[2] = {3720.f, 3163.f};
    const float maxScale = std::exp2(0.6f) * 1.02f, exc = 14.f * k_;  // largest Size
    for (int h = 0; h < 2; ++h) {
        ap1Base_[h] = ap1[h] * k_; d1Base_[h] = d1[h] * k_; ap2Base_[h] = ap2[h] * k_; d2Base_[h] = d2[h] * k_;
        tankAp1_[h].d.init((int)(ap1Base_[h] * maxScale + exc) + 8);
        tankAp1_[h].g = -0.7f;  // "decay diffusion 1" (note the sign)
        tankAp2_[h].d.init((int)(ap2Base_[h] * maxScale) + 8);
        tankAp2_[h].g = 0.5f;
        tankD1_[h].init((int)(d1Base_[h] * maxScale) + 8);
        tankD2_[h].init((int)(d2Base_[h] * maxScale) + 8);
        wander_[h].init(0x91u + (uint32_t)h, 0.35f, (float)sr / kCtl);
    }
    {
        static const float kStepMs[3] = {2.3f, 5.1f, 9.7f};
        Rng rng(0x51A7Eu);
        for (int st = 0; st < 3; ++st)
            for (int c = 0; c < 4; ++c) {
                const float lo = kStepMs[st] * c / 4.f, hi = kStepMs[st] * (c + 1) / 4.f;
                pdiffLen_[st][c] = std::max(1, (int)std::lround((lo + (hi - lo) * rng.uni()) * 0.001f * (float)sr));
                pdiffSign_[st][c] = rng.uni() < 0.5f ? -1.f : 1.f;
            }
        for (int st = 0; st < 3; ++st) pdiff_[st].init((int)(kStepMs[st] * 0.001f * (float)sr) + 4);
    }
    bwCoef_ = 1.f - std::exp(-kTwoPi * 13000.f / (float)sr);
    modInc_ = 0.62f * kCtl / (float)sr;
    haveSet_ = false;
    clear();
    update(set_);
    scale_.jump(scaleGlide_);
    normRamp_.jump(norm_);
    mod_[0].jump(0.f);
    mod_[1].jump(0.f);
}

void Plate::clear() {
    for (auto& a : inAp_) a.d.clear();
    for (auto& d : pdiff_) d.clear();
    for (int h = 0; h < 2; ++h) {
        tankAp1_[h].d.clear(); tankAp2_[h].d.clear(); tankD1_[h].clear(); tankD2_[h].clear();
        absorb_[h].reset();
        absorb2_[h].reset();
        fb_[h] = 0.f;
    }
    bwState_ = 0.f;
}

namespace {
// output taps of Dattorro (1997), Table 2, in samples at 29761 Hz
const float kTapL[7] = {266.f, 2974.f, 1913.f, 1996.f, 1990.f, 187.f, 1066.f};
const float kTapR[7] = {353.f, 3627.f, 1228.f, 2673.f, 2111.f, 335.f, 121.f};
const float kTapSign[7] = {1.f, 1.f, -1.f, 1.f, -1.f, -1.f, -1.f};
}  // namespace

void Plate::update(const RevSettings& s) {
    if (haveSet_ && s == set_) return;
    const bool first = !haveSet_;
    set_ = s;
    haveSet_ = true;
    scaleTarget_ = std::exp2((clampf(s.size, 0.f, 1.f) - 0.5f) * 1.2f);
    if (first) scaleGlide_ = scaleTarget_;
    DecayShape sh = DecayShape::from(s.damp, s.low, 0.8f);
    // the allpass losses below are broadband: the lumped shelves carry the whole low-frequency difference
    sh.lowRatio = std::pow(sh.lowRatio, 1.35f);
    const float t = clampf(s.t60, 0.05f, 60.f);
    float mean = 0.f;
    // The tank allpasses recirculate on their own (gain g every m samples): a lossless allpass would keep that
    // energy longer than the T60 asked for (most audible on short plates). Every path through an allpass delay is
    // attenuated as a distributed absorber would (gain per sample at 1 kHz), and the lumped losses only cover the
    // plain delays.
    for (int h = 0; h < 2; ++h) {
        tankAp1_[h].loss = std::pow(10.f, -3.f * ap1Base_[h] * scaleTarget_ / ((float)sr_ * t));
        tankAp2_[h].loss = std::pow(10.f, -3.f * ap2Base_[h] * scaleTarget_ / ((float)sr_ * t));
    }
    for (int h = 0; h < 2; ++h) {
        const float La = d1Base_[h] * scaleTarget_, Lb = d2Base_[h] * scaleTarget_ + 1.f;
        absorb_[h].design(La, std::min(t * sh.lowRatio, 120.f), t, t * sh.highRatio, sh.fLow, sh.fHigh, (float)sr_);
        absorb2_[h].design(Lb, std::min(t * sh.lowRatio, 120.f), t, t * sh.highRatio, sh.fLow, sh.fHigh, (float)sr_);
        mean += 0.5f * (La + Lb + (ap1Base_[h] + ap2Base_[h]) * scaleTarget_);
    }
    // measured: the raw wet energy of this tank grows like T60^0.7 (taps before and after the losses, onset);
    // the calibration keeps the same T60^0.5 law as the other rooms
    norm_ = kPlateNorm * std::pow(t / 2.5f, -0.1f);
    (void)mean;
    // The losses are lumped at the end of each delay; a tap d samples into a delay reads a signal that a
    // distributed absorber would already have attenuated by 10^(-3 d / (fs T60)): without it the taps, spread over
    // the first ~120 ms, make a plateau before the decay (most audible on short plates).
    for (int k = 0; k < 7; ++k) {
        tapG_[0][k] = kTapSign[k] * std::pow(10.f, -3.f * kTapL[k] * k_ * scaleTarget_ / ((float)sr_ * t));
        tapG_[1][k] = kTapSign[k] * std::pow(10.f, -3.f * kTapR[k] * k_ * scaleTarget_ / ((float)sr_ * t));
    }
}

void Plate::process(const float* inL, const float* inR, float* outL, float* outR, int n) {
    const float exc = 12.f * k_ * clampf(set_.mod, 0.f, 1.f);
    int pos = 0;
    while (pos < n) {
        const int len = std::min(kCtl, n - pos);
        const float ga = 1.f - std::exp(-(float)len / (0.3f * (float)sr_));
        scaleGlide_ += ga * (scaleTarget_ - scaleGlide_);
        if (std::fabs(scaleGlide_ - scaleTarget_) < 1e-6f) scaleGlide_ = scaleTarget_;
        scale_.set(scaleGlide_, len);
        // modulation of the first tank allpasses (slow sine + wander)
        for (int h = 0; h < 2; ++h) {
            modPhase_[h] += modInc_ * (float)len / kCtl * (h ? 1.13f : 1.f);
            if (modPhase_[h] >= 1.f) modPhase_[h] -= 1.f;
            mod_[h].set(exc * (0.65f * std::sin(kTwoPi * modPhase_[h]) + 0.35f * wander_[h].tick()), len);
        }
        normRamp_.set(norm_, len);
        for (int j = pos; j < pos + len; ++j) {
            const float sc = scale_.tick();
            bwState_ += bwCoef_ * (0.5f * (inL[j] + inR[j]) - bwState_);
            float x = bwState_;
            for (int i = 0; i < 4; ++i) x = inAp_[i].tickInt(x, inLen_[i]);
            float d4[4] = {x, -x, x, x};
            for (int st = 0; st < 3; ++st) {
                pdiff_[st].tick(d4, d4, pdiffLen_[st]);
                for (int c = 0; c < 4; ++c) d4[c] *= pdiffSign_[st][c];
                hadamard4(d4);
            }
            float half[2];
            const float in[2] = {d4[0] + fb_[1], d4[1] + fb_[0]};
            for (int h = 0; h < 2; ++h) {
                const float m = mod_[h].tick();
                const float u = tankAp1_[h].tick(in[h], std::max(2.f, ap1Base_[h] * sc + m));
                const float w = tankD1_[h].readHermite(std::max(2.f, d1Base_[h] * sc));
                tankD1_[h].write(u);
                const float z = tankAp2_[h].tick(absorb_[h].tick(w), std::max(2.f, ap2Base_[h] * sc));
                const float q = tankD2_[h].readHermite(std::max(2.f, d2Base_[h] * sc));
                tankD2_[h].write(z);
                half[h] = absorb2_[h].tick(q);
            }
            fb_[0] = half[0];
            fb_[1] = half[1];
            const float ks = k_ * sc;
            auto tapD1 = [&](int h, float t) { return tankD1_[h].readLinear(std::max(1.f, t * ks)); };
            auto tapD2 = [&](int h, float t) { return tankD2_[h].readLinear(std::max(1.f, t * ks)); };
            auto tapAp = [&](int h, float t) { return tankAp2_[h].d.readLinear(std::max(1.f, t * ks)); };
            const float* gl = tapG_[0];
            const float* gr = tapG_[1];
            const float yl = gl[0] * tapD1(1, kTapL[0]) + gl[1] * tapD1(1, kTapL[1]) + gl[2] * tapAp(1, kTapL[2])
                             + gl[3] * tapD2(1, kTapL[3]) + gl[4] * tapD1(0, kTapL[4]) + gl[5] * tapAp(0, kTapL[5])
                             + gl[6] * tapD2(0, kTapL[6]);
            const float yr = gr[0] * tapD1(0, kTapR[0]) + gr[1] * tapD1(0, kTapR[1]) + gr[2] * tapAp(0, kTapR[2])
                             + gr[3] * tapD2(0, kTapR[3]) + gr[4] * tapD1(1, kTapR[4]) + gr[5] * tapAp(1, kTapR[5])
                             + gr[6] * tapD2(1, kTapR[6]);
            const float g = normRamp_.tick() * 0.6f;
            outL[j] += (yl + kPlateOnset * d4[2]) * g;
            outR[j] += (yr + kPlateOnset * d4[3]) * g;
        }
        pos += len;
    }
}

// ================================================================================================ spring
namespace {
float biquadMag(const Biquad& b, float w) {
    const std::complex<float> z1 = std::polar(1.f, -w), z2 = z1 * z1;
    return std::abs((b.b0 + b.b1 * z1 + b.b2 * z2) / (1.f + b.a1 * z1 + b.a2 * z2));
}
// group delay (samples) of H(z) = (a + z^-K) / (1 + a z^-K) at w (radians / sample)
float stretchedApDelay(float a, int K, float w) {
    return (float)K * (1.f - a * a) / (1.f + 2.f * a * std::cos((float)K * w) + a * a);
}
}  // namespace

void Spring::prepare(double sr, int) {
    sr_ = sr;
    dec_ = std::max(1, (int)std::lround(sr / 24000.0));
    srInt_ = sr / dec_;
    K_ = std::clamp((int)std::lround(srInt_ / 8000.0), 1, kMaxK);  // transition frequency fC = srInt / 2K, about 4 kHz
    const float fint = (float)srInt_, fC = fint / (2.f * (float)K_);
    const float maxScale = std::exp2(0.7f) * 1.02f;
    static const float kMs[kSprings] = {21.f, 26.5f};
    static const float kA[kSprings] = {0.62f, 0.585f};
    static const int kM[kSprings] = {32, 30};
    for (int s = 0; s < kSprings; ++s) {
        Tank& T = tank_[s];
        T.dlBase = kMs[s] * 0.001f * fint;
        for (int h = 0; h < 2; ++h) {
            T.dl[h].init((int)(T.dlBase * maxScale + 0.0006f * fint) + 16);
            T.half[h].M = kM[s];
        }
        T.a = kA[s];
        T.lp.set(Biquad::LowPass, 0.97f * fC, 0.707f, 0.f, fint);
        T.wander.init(0x5157u + 101u * (uint32_t)s, 0.6f, (float)sr / kCtl);
        outLp_[s].set(Biquad::LowPass, std::min(4800.f, 0.45f * fint), 0.707f, 0.f, fint);
        outPeak_[s].set(Biquad::Peak, 1700.f, 0.8f, 3.f, fint);
    }
    // 6th-order Butterworth decimation / interpolation filters at the host rate
    static const float kQ[3] = {0.5176f, 0.7071f, 1.9319f};
    const float fAA = std::min(0.21f * fint, 0.45f * (float)sr);
    for (int k = 0; k < 3; ++k) {
        down_[k].set(Biquad::LowPass, fAA, kQ[k], 0.f, (float)sr);
        for (int s = 0; s < kSprings; ++s) up_[s][k].set(Biquad::LowPass, fAA, kQ[k], 0.f, (float)sr);
    }
    inHp_.set(Biquad::HighPass, 150.f, 0.707f, 0.f, (float)sr);
    haveSet_ = false;
    clear();
    update(set_);
    for (auto& T : tank_) T.len.jump(T.dlBase * scale_);
    normRamp_.jump(norm_);
}

void Spring::clear() {
    for (auto& T : tank_) {
        for (int h = 0; h < 2; ++h) {
            T.dl[h].clear();
            std::memset(T.half[h].x, 0, sizeof T.half[h].x);
            std::memset(T.half[h].y, 0, sizeof T.half[h].y);
        }
        T.lp.reset();
        T.absorb.reset();
        T.fb = 0.f;
    }
    for (auto& b : down_) b.reset();
    for (auto& u : up_) for (auto& b : u) b.reset();
    inHp_.reset();
    for (int s = 0; s < kSprings; ++s) { outLp_[s].reset(); outPeak_[s].reset(); held_[s] = 0.f; }
    phase_ = 0;
    pos_ = 0;
}

float Spring::decayLoop(int s, float scale) const {
    const Tank& T = tank_[s];
    const float w = kTwoPi * 1000.f / (float)srInt_;
    const float fC = (float)srInt_ / (2.f * (float)K_);
    const float lpDelay = 1.4142f / (kTwoPi * 0.97f * fC) * (float)srInt_;
    return 2.f * (T.dlBase * scale + (float)T.half[0].M * stretchedApDelay(T.a, K_, w)) + lpDelay;
}

void Spring::update(const RevSettings& s) {
    if (haveSet_ && s == set_) return;
    set_ = s;
    haveSet_ = true;
    scale_ = std::exp2((clampf(s.size, 0.f, 1.f) - 0.5f) * 1.4f);
    const DecayShape sh = DecayShape::from(s.damp, s.low, 0.7f);
    const float t = clampf(s.t60, 0.05f, 60.f);
    const float w = kTwoPi * 1000.f / (float)srInt_;
    float mean = 0.f;
    for (int k = 0; k < kSprings; ++k) {
        Tank& T = tank_[k];
        const float L = decayLoop(k, scale_);
        T.absorb.design(L, std::min(t * sh.lowRatio, 120.f), t, t * sh.highRatio, sh.fLow, std::min(sh.fHigh, 3000.f), (float)srInt_);
        T.absorb.g /= std::max(0.5f, biquadMag(T.lp, w));  // the loop low-pass is part of the 1 kHz loss
        T.absorb.g = std::min(T.absorb.g, 0.9999f);
        mean += 0.5f * L;
    }
    norm_ = kSpringNorm / std::sqrt(bandEnergy(mean, t, sh, (float)srInt_, false)) * std::pow(t / 2.5f, 0.25f);
}

void Spring::process(const float* inL, const float* inR, float* outL, float* outR, int n) {
    const float modDepth = 0.00025f * (float)srInt_ * clampf(set_.mod, 0.f, 1.f);
    int pos = 0;
    while (pos < n) {
        const int len = std::min(kCtl, n - pos);
        for (auto& T : tank_) T.len.set(std::max(3.f, T.dlBase * scale_ + modDepth * T.wander.tick()), len);
        normRamp_.set(norm_, len);
        for (int j = pos; j < pos + len; ++j) {
            float x = inHp_.tick(0.5f * (inL[j] + inR[j]));
            if (dec_ > 1) for (auto& b : down_) x = b.tick(x);
            float lenNow[kSprings];
            for (int s = 0; s < kSprings; ++s) lenNow[s] = tank_[s].len.tick();
            if (++phase_ >= dec_) {
                phase_ = 0;
                for (int s = 0; s < kSprings; ++s) {
                    Tank& T = tank_[s];
                    const float u = T.half[0].tick(x + T.fb, T.a, pos_);
                    const float tap = T.dl[0].readHermite(lenNow[s]);
                    T.dl[0].write(u);
                    const float w = T.half[1].tick(tap, T.a, pos_);
                    const float q = T.dl[1].readHermite(lenNow[s]);
                    T.dl[1].write(w);
                    T.fb = T.absorb.tick(T.lp.tick(q));
                    held_[s] = outPeak_[s].tick(outLp_[s].tick(tap)) * (float)dec_;
                }
                if (++pos_ >= K_) pos_ = 0;
            } else {
                held_[0] = held_[1] = 0.f;  // zero stuffing
            }
            float y[kSprings];
            for (int s = 0; s < kSprings; ++s) {
                float v = held_[s];
                if (dec_ > 1) for (auto& b : up_[s]) v = b.tick(v);
                y[s] = v;
            }
            const float g = normRamp_.tick();
            outL[j] += y[0] * g;
            outR[j] += y[1] * g;
        }
        pos += len;
    }
}

// ================================================================================================ manager
void VoiceReverb::prepare(double sr, int maxBlock) {
    sr_ = sr;
    maxBlock_ = maxBlock;
    fdn_[0].prepare(sr, maxBlock);
    fdn_[1].prepare(sr, maxBlock);
    plate_.prepare(sr, maxBlock);
    spring_.prepare(sr, maxBlock);
    units_[kFdnA].u = &fdn_[0];
    units_[kFdnB].u = &fdn_[1];
    units_[kPlate].u = &plate_;
    units_[kSpring].u = &spring_;
    const int pre = (int)(0.25 * sr) + 8;
    preL_.init(pre + 4);
    preR_.init(pre + 4);
    preFadeLen_ = std::max(1, (int)(0.02 * sr));
    const float ups = (float)sr / kCtl;
    gSize_.setTime(0.15f, ups);
    gDecay_.setTime(0.08f, ups);
    gDamp_.setTime(0.06f, ups);
    gLow_.setTime(0.06f, ups);
    gMod_.setTime(0.06f, ups);
    inL_.assign((size_t)maxBlock, 0.f);
    inR_.assign((size_t)maxBlock, 0.f);
    wL_.assign((size_t)maxBlock, 0.f);
    wR_.assign((size_t)maxBlock, 0.f);
    reset();
}

void VoiceReverb::reset() {
    for (auto& u : units_) {
        if (u.u) u.u->clear();
        u.in = u.inTarget = 0.f;
        u.out = u.outTarget = 1.f;
        u.active = false;
        u.energy = 0.f;
        u.quiet = 0;
    }
    preL_.clear();
    preR_.clear();
    preFade_ = 0;
    preQuiet_ = 0;
    preStale_ = false;  // just cleared
    preMute_ = 0;
    preFadeIn_.g = 1.f;
    type_ = 0;
    current_ = -1;
    pendingType_ = -1;
    first_ = true;
    dry_.jump(1.f);
    wet_.jump(0.f);
    width_.jump(1.f);
}

int VoiceReverb::unitFor(int type) {
    if (type == (int)RevType::Plate) return kPlate;
    if (type == (int)RevType::Spring) return kSpring;
    // an FDN room: the one not in use, preferably silent
    if (current_ == kFdnA) return kFdnB;
    if (current_ == kFdnB) return kFdnA;
    if (!units_[kFdnA].active) return kFdnA;
    if (!units_[kFdnB].active) return kFdnB;
    return units_[kFdnA].energy <= units_[kFdnB].energy ? kFdnA : kFdnB;
}

void VoiceReverb::startUnit(int k, int type) {
    Unit& U = units_[k];
    current_ = k;
    if (k == kFdnA || k == kFdnB) {
        Fdn& f = fdn_[k];
        if (U.active && f.type() != (RevType)type) {  // still ringing another room: fade it out first
            U.outTarget = 0.f;
            U.inTarget = 0.f;
            pendingType_ = type;
            return;
        }
        if (f.type() != (RevType)type) f.configure((RevType)type, seed_ += 0x9E37u);
    }
    U.inTarget = 1.f;
    U.outTarget = 1.f;
    U.out = 1.f;
    U.active = true;
    U.quiet = 0;
}

void VoiceReverb::setParams(int type, const RevSettings& s, float predelayMs, float width, float mix) {
    type = std::clamp(type, 0, (int)RevType::Count - 1);
    set_ = s;
    preTargetMs_ = clampf(predelayMs, 0.f, 250.f);
    widthTarget_ = clampf(width, 0.f, 1.f);
    mix_ = clampf(mix, 0.f, 1.f);
    const bool init = first_;
    if (first_) {
        gSize_.y = s.size; gDecay_.y = std::log(std::max(0.05f, s.t60)); gDamp_.y = s.damp; gLow_.y = s.low; gMod_.y = s.mod;
        preCur_ = preNext_ = (int)std::lround(preTargetMs_ * 0.001 * sr_);
        dry_.jump(type ? equalPowerDry(mix_) : 1.f);
        wet_.jump(equalPowerWet(mix_));
        width_.jump(widthTarget_);
        first_ = false;
    }
    if (type != type_) {
        if (current_ >= 0) units_[current_].inTarget = 0.f;
        pendingType_ = -1;
        if (type == 0) current_ = -1;
        else {
            startUnit(unitFor(type), type);
            if (init && current_ >= 0) units_[current_].in = units_[current_].inTarget;  // first setting: no fade
        }
        type_ = type;
    }
}

bool VoiceReverb::busy() const {
    if (type_ != 0) return true;
    if (std::fabs(dry_.v - 1.f) > 1e-6f) return true;
    for (const auto& u : units_) if (u.active) return true;
    return false;
}

bool VoiceReverb::process(float* L, float* R, int n) {
    const float dryT = type_ ? equalPowerDry(mix_) : 1.f;
    if (!busy() && dryT == 1.f) {
        preStale_ = true;
        return false;
    }
    if (preStale_) {  // back from off: what the pre-delay holds is old; it is silent until refilled, then fades in
        preL_.clear();
        preR_.clear();
        preStale_ = false;
        preMute_ = (int)std::lround(preTargetMs_ * 0.001 * sr_) + 1;
        preCur_ = preNext_ = preMute_ - 1;
        preFade_ = 0;
        preFadeIn_.start(0.01f, (float)sr_);
        preFadeIn_.g = 0.f;
    }
    // ---- input silence (the current unit may rest once its tail has died)
    float peak = 0.f;
    for (int i = 0; i < n; ++i) peak = std::max(peak, std::max(std::fabs(L[i]), std::fabs(R[i])));
    const bool silentIn = peak < 1e-9f;
    if (current_ >= 0 && !silentIn && pendingType_ < 0) units_[current_].active = true;
    preQuiet_ = silentIn ? preQuiet_ + n : 0;
    if (silentIn && preQuiet_ > (long)(0.26 * sr_) + n && std::fabs(dry_.v - dryT) < 1e-6f) {
        bool any = false;
        for (const auto& u : units_) any |= u.active;
        if (!any) {  // nothing in the pre-delay, no tail: the output is the (silent) dry input
            for (int i = 0; i < n; ++i) { L[i] *= dryT; R[i] *= dryT; }
            wet_.jump(equalPowerWet(mix_));
            width_.jump(widthTarget_);
            return true;
        }
    }
    // ---- pre-delay (integer, crossfaded jumps)
    const int want = (int)std::lround(preTargetMs_ * 0.001 * sr_);
    for (int i = 0; i < n; ++i) {
        preL_.write(L[i]);
        preR_.write(R[i]);
        if (preFade_ == 0 && want != preCur_) { preNext_ = want; preFade_ = preFadeLen_; }
        float l = preL_.read(preCur_ + 1), r = preR_.read(preCur_ + 1);
        if (preFade_ > 0) {
            const float t = 1.f - (float)preFade_ / (float)preFadeLen_;
            l += t * (preL_.read(preNext_ + 1) - l);
            r += t * (preR_.read(preNext_ + 1) - r);
            if (--preFade_ == 0) preCur_ = preNext_;
        }
        float g = 1.f;
        if (preMute_ > 0) { --preMute_; g = 0.f; }
        else if (preFadeIn_.g < 1.f) g = preFadeIn_.tick();
        inL_[(size_t)i] = l * g;
        inR_[(size_t)i] = r * g;
    }
    std::fill(wL_.begin(), wL_.begin() + n, 0.f);
    std::fill(wR_.begin(), wR_.begin() + n, 0.f);
    // ---- units, by control blocks
    const float fadeIn = 1.f / (0.02f * (float)sr_), fadeOut = 1.f / (0.03f * (float)sr_);
    float tL[kCtl], tR[kCtl], oL[kCtl], oR[kCtl];
    for (int pos = 0; pos < n; pos += kCtl) {
        const int len = std::min(kCtl, n - pos);
        RevSettings s;
        s.size = gSize_.tick(set_.size);
        s.t60 = std::exp(gDecay_.tick(std::log(std::max(0.05f, set_.t60))));
        s.damp = gDamp_.tick(set_.damp);
        s.low = gLow_.tick(set_.low);
        s.mod = gMod_.tick(set_.mod);
        for (int k = 0; k < kUnits; ++k) {
            Unit& U = units_[k];
            if (!U.active) continue;
            U.u->update(s);
            const bool feeding = U.in > 0.f || U.inTarget > 0.f;
            for (int i = 0; i < len; ++i) {
                if (U.in < U.inTarget) U.in = std::min(U.inTarget, U.in + fadeIn);
                else if (U.in > U.inTarget) U.in = std::max(U.inTarget, U.in - fadeIn);
                tL[i] = feeding ? inL_[(size_t)(pos + i)] * U.in : 0.f;
                tR[i] = feeding ? inR_[(size_t)(pos + i)] * U.in : 0.f;
                oL[i] = oR[i] = 0.f;
            }
            U.u->process(tL, tR, oL, oR, len);
            float e = 0.f;
            for (int i = 0; i < len; ++i) {
                if (U.out < U.outTarget) U.out = std::min(U.outTarget, U.out + fadeOut);
                else if (U.out > U.outTarget) U.out = std::max(U.outTarget, U.out - fadeOut);
                wL_[(size_t)(pos + i)] += oL[i] * U.out;
                wR_[(size_t)(pos + i)] += oR[i] * U.out;
                e += oL[i] * oL[i] + oR[i] * oR[i];
            }
            if (!std::isfinite(e)) {  // never happens with sane input; recover instead of ringing NaN forever
                U.u->clear();
                for (int i = 0; i < len; ++i) { wL_[(size_t)(pos + i)] = 0.f; wR_[(size_t)(pos + i)] = 0.f; }
                e = 0.f;
            }
            U.energy = e / (float)len;
            // a faded-out FDN waits to be reconfigured for the new room
            if (U.outTarget == 0.f && U.out == 0.f) {
                U.u->clear();
                U.active = false;
                U.outTarget = 1.f;
                if (pendingType_ >= 0 && current_ == k) {
                    const int t = pendingType_;
                    pendingType_ = -1;
                    startUnit(k, t);
                }
                continue;
            }
            // idle: nothing fed and the tail is below -130 dBFS for 0.2 s
            const bool fed = U.in > 0.f && !silentIn;
            if (!fed && U.energy < 1e-13f) {
                if (++U.quiet * kCtl > (int)(0.2 * sr_)) { U.active = false; U.quiet = 0; }
            } else {
                U.quiet = 0;
            }
        }
    }
    // ---- width and mix
    dry_.set(dryT, n);
    wet_.set(equalPowerWet(mix_), n);
    width_.set(widthTarget_, n);
    for (int i = 0; i < n; ++i) {
        const float d = dry_.tick(), w = wet_.tick(), wd = width_.tick();
        const float m = 0.5f * (wL_[(size_t)i] + wR_[(size_t)i]), sd = 0.5f * (wL_[(size_t)i] - wR_[(size_t)i]) * wd;
        L[i] = L[i] * d + (m + sd) * w;
        R[i] = R[i] * d + (m - sd) * w;
    }
    return true;
}

}  // namespace vfx
}  // namespace pnb
