// Penombre — "Master" (bus de sortie). Voir MasterBus.h.
#include "MasterBus.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace pnb {

namespace {
void checkIdx(int got, int want, const char* id) {
    if (got != want) {
        std::fprintf(stderr, "MasterBus::addParams: parameter '%s' has index %d, expected %d\n", id, got, want);
        std::abort();
    }
}

constexpr float kTiltDb = 6.f;       // Ton: +-6 dB at the extremes
constexpr float kTiltHz = 650.f;     // pivot
constexpr float kScHpHz = 70.f;      // compressor side-chain high-pass
constexpr float kKneeDb = 12.f;
constexpr float kRefRmsDb = -16.f;   // reference programme level for the partial make-up
constexpr float kWarmHfHz = 7000.f;  // Chaleur: gentle high-frequency softening

/// Glue compressor static curve (gain change in dB, <= 0) for an RMS level `lvl` (dB).
inline float glueCurve(float lvl, float amount) {
    const float thr = -14.f - 14.f * amount;                       // -14 .. -28 dB
    const float slope = -2.5f * amount / (1.f + 2.5f * amount);    // 1/ratio - 1, ratio 1:1 .. 3.5:1
    const float over = lvl - thr;
    if (over <= -0.5f * kKneeDb) return 0.f;
    if (over >= 0.5f * kKneeDb) return slope * over;
    const float t = over + 0.5f * kKneeDb;
    return slope * t * t * (0.5f / kKneeDb);
}

/// Unity-slope asymmetric saturation: (tanh(d x + b) - tanh b) / (d sech^2 b), written without the
/// cancelling difference: tanh(d x) / (d (1 + tanh(d x) tanh b)). tb = tanh b.
inline float warmShape(float x, float d, float tb) {
    const float t = fastTanh(d * x);
    return t / (d * (1.f + t * tb));
}

/// Transparent up to `knee`, then smoothly approaches `ceil` (continuous slope).
inline float softCeil(float x, float knee, float ceil) {
    const float ax = std::fabs(x);
    if (ax <= knee) return x;
    const float w = std::max(1e-6f, ceil - knee);
    const float y = knee + w * fastTanh((ax - knee) / w);
    return x < 0.f ? -y : y;
}
}  // namespace

void MasterBus::addParams(ParamBuilder& b) {
    b.setSection("Master");
    checkIdx(b.f("tone", "Ton", -100.f, 100.f, 0.f, 1.f, "%"), kTone, "tone");
    checkIdx(b.f("glue", "Colle", 0.f, 100.f, 20.f, 1.f, "%"), kGlue, "glue");
    checkIdx(b.f("warmth", "Chaleur", 0.f, 100.f, 15.f, 1.f, "%"), kWarmth, "warmth");
    checkIdx(b.f("ceiling", "Plafond", -12.f, 0.f, -0.3f, 1.f, "dB"), kCeiling, "ceiling");
    checkIdx(b.f("volume", "Volume", -24.f, 12.f, 0.f, 1.f, "dB"), kVolume, "volume");
}

void MasterBus::prepare(double sampleRate, int maxBlock) {
    (void)maxBlock;  // processed internally in chunks of kChunk samples
    sr_ = (float)sampleRate;
    const float sr2 = 2.f * sr_;

    for (Smoother* s : {&tiltA_, &tiltG_, &glue_, &warm_, &ceil_, &vol_}) s->setTime(0.03f, sr_);
    scL_.set(kScHpHz, 0.7071f, sr_);
    scR_.set(kScHpHz, 0.7071f, sr_);
    rmsCoef_ = 1.f - std::exp(-1.f / (0.02f * sr_));
    atkCoef_ = 1.f - std::exp(-1.f / (0.015f * sr_));
    relCoef_ = 1.f - std::exp(-1.f / (0.25f * sr_));

    for (Oversampler* o : {&upOsL_, &upOsR_, &dnOsL_, &dnOsR_}) o->prepare(2, kChunk);
    osLatency_ = 53;  // 107-tap half-band, at the 2x rate
    warmLpL_.setCutoff(kWarmHfHz, sr2);
    warmLpR_.setCutoff(kWarmHfHz, sr2);
    dcL_.prepare(sr2, 5.f);
    dcR_.prepare(sr2, 5.f);

    lookahead_ = std::max(2, 2 * (int)std::lround(0.5 * kLookaheadMs * 0.001 * sr2));
    dlL_.assign((size_t)lookahead_, 0.f);
    dlR_.assign((size_t)lookahead_, 0.f);
    dqVal_.assign((size_t)lookahead_ + 1, 1.f);
    dqIdx_.assign((size_t)lookahead_ + 1, 0);
    box_.assign((size_t)lookahead_, 1.f);
    limRel_ = 1.f - std::exp(-1.f / (0.1f * sr2));
    reset();
}

void MasterBus::reset() {
    toneL_.reset();
    toneR_.reset();
    scL_.reset();
    scR_.reset();
    ms_ = 0.f;
    grEnv_ = 0.f;
    for (Oversampler* o : {&upOsL_, &upOsR_, &dnOsL_, &dnOsR_}) o->reset();
    warmLpL_.reset();
    warmLpR_.reset();
    dcL_.reset();
    dcR_.reset();
    std::fill(dlL_.begin(), dlL_.end(), 0.f);
    std::fill(dlR_.begin(), dlR_.end(), 0.f);
    dlPos_ = 0;
    dqHead_ = dqCount_ = 0;
    n2_ = 0;
    std::fill(box_.begin(), box_.end(), 1.f);
    boxSum_ = (double)box_.size();
    boxPos_ = 0;
    limEnv_ = limGain_ = 1.f;
    first_ = true;
}

void MasterBus::setParams(const float* p) {
    tiltAT_ = dbToGain(clampf(p[kTone] * 0.01f, -1.f, 1.f) * kTiltDb);
    tiltGT_ = tiltCoef(tiltAT_);
    glueT_ = clampf(p[kGlue] * 0.01f, 0.f, 1.f);
    warmT_ = clampf(p[kWarmth] * 0.01f, 0.f, 1.f);
    ceilT_ = dbToGain(clampf(p[kCeiling], -12.f, 0.f));
    volT_ = dbToGain(clampf(p[kVolume], -24.f, 12.f));
    if (first_) {
        tiltA_.reset(tiltAT_);
        tiltG_.reset(tiltGT_);
        glue_.reset(glueT_);
        warm_.reset(warmT_);
        ceil_.reset(ceilT_);
        vol_.reset(volT_);
        first_ = false;
    }
}

float MasterBus::tiltCoef(float A) const {
    const float w = std::tan(kPi * clampf(kTiltHz * A, 10.f, 0.45f * sr_) / sr_);
    return w / (1.f + w);
}

inline float MasterBus::slidingMin(float v) {
    // monotonic deque over the last `lookahead_` samples (values increasing from front to back)
    const int cap = (int)dqVal_.size();
    while (dqCount_ > 0) {
        const int back = (dqHead_ + dqCount_ - 1) % cap;
        if (dqVal_[(size_t)back] < v) break;
        --dqCount_;
    }
    const int slot = (dqHead_ + dqCount_) % cap;
    dqVal_[(size_t)slot] = v;
    dqIdx_[(size_t)slot] = n2_;
    ++dqCount_;
    while (dqIdx_[(size_t)dqHead_] + (uint64_t)lookahead_ <= n2_) {
        dqHead_ = (dqHead_ + 1) % cap;
        --dqCount_;
    }
    ++n2_;
    return dqVal_[(size_t)dqHead_];
}

inline float MasterBus::boxAverage(float v) {
    boxSum_ += (double)v - (double)box_[(size_t)boxPos_];
    box_[(size_t)boxPos_] = v;
    if (++boxPos_ >= lookahead_) boxPos_ = 0;
    return (float)(boxSum_ / (double)lookahead_);
}

void MasterBus::process(float* L, float* R, int numSamples) {
    if (first_) {
        const float def[kNumParams] = {0.f, 20.f, 15.f, -0.3f, 0.f};
        setParams(def);
    }
    for (int start = 0; start < numSamples; start += kChunk) {
        const int n = std::min(kChunk, numSamples - start);
        float* l = L + start;
        float* r = R + start;

        // ---- host rate: Ton -> Colle, and per-sample smoothed parameters for the 2x section
        for (int i = 0; i < n; ++i) {
            const float A = tiltA_.tick(tiltAT_), iA = 1.f / A;
            toneL_.g = toneR_.g = tiltG_.tick(tiltGT_);
            const float lo1 = toneL_.lp(l[i]), lo2 = toneR_.lp(r[i]);
            const float xl = A * (l[i] - lo1) + iA * lo1;
            const float xr = A * (r[i] - lo2) + iA * lo2;

            const float a = glue_.tick(glueT_);
            const float sl = scL_.tick(xl).hp, sr = scR_.tick(xr).hp;
            ms_ = flushDenorm(ms_ + rmsCoef_ * (0.5f * (sl * sl + sr * sr) - ms_));
            const float lvl = 10.f * std::log10(ms_ + 1e-12f);
            const float gr = glueCurve(lvl, a);
            grEnv_ = flushDenorm(grEnv_ + (gr < grEnv_ ? atkCoef_ : relCoef_) * (gr - grEnv_));
            makeupDb_ = -0.5f * glueCurve(kRefRmsDb, a);
            const float gc = dbToGain(grEnv_ + makeupDb_);
            bufL_[i] = xl * gc;
            bufR_[i] = xr * gc;

            const float w = warm_.tick(warmT_);
            pD_[i] = 0.05f + 2.45f * w * (0.3f + 0.7f * w);  // saturation drive (unity small-signal gain)
            pTb_[i] = 0.245f * w;                             // asymmetry (even harmonics)
            pHf_[i] = 0.15f * w;                              // high-frequency softening
            pVol_[i] = vol_.tick(volT_);
            pCeil_[i] = ceil_.tick(ceilT_);
        }

        // ---- 2x: Chaleur -> Volume -> look-ahead limiter -> soft ceiling
        upOsL_.upsample(bufL_, upL_, n);
        upOsR_.upsample(bufR_, upR_, n);
        for (int j = 0; j < 2 * n; ++j) {
            const int i = j >> 1;
            const float d = pD_[i], tb = pTb_[i], hf = pHf_[i];
            float xl = warmShape(upL_[j], d, tb);
            float xr = warmShape(upR_[j], d, tb);
            xl -= hf * (xl - warmLpL_.lp(xl));
            xr -= hf * (xr - warmLpR_.lp(xr));
            xl = dcL_.tick(xl) * pVol_[i];
            xr = dcR_.tick(xr) * pVol_[i];

            const float c = pCeil_[i], thr = kLimThr * c;
            const float pk = std::max(std::fabs(xl), std::fabs(xr));
            const float gt = pk > thr ? thr / pk : 1.f;
            const float hold = slidingMin(gt);
            limEnv_ = hold < limEnv_ ? hold : flushDenorm(limEnv_ + limRel_ * (hold - limEnv_));
            limGain_ = boxAverage(limEnv_);

            // audio delayed by lookahead - 1 samples so the averaged gain has reached the peak's target
            const int rd = dlPos_;  // oldest sample in the ring = written lookahead - 1 samples ago
            const float yl = dlL_[(size_t)rd], yr = dlR_[(size_t)rd];
            dlL_[(size_t)rd] = xl;
            dlR_[(size_t)rd] = xr;
            if (++dlPos_ >= lookahead_ - 1) dlPos_ = 0;
            upL_[j] = softCeil(yl * limGain_, thr, c);
            upR_[j] = softCeil(yr * limGain_, thr, c);
        }
        dnOsL_.downsample(upL_, l, n);
        dnOsR_.downsample(upR_, r, n);

        // ---- host rate: hard ceiling (decimation overshoot is rare and tiny)
        for (int i = 0; i < n; ++i) {
            const float c = pCeil_[i];
            l[i] = clampf(l[i], -c, c);
            r[i] = clampf(r[i], -c, c);
        }
    }
}

}  // namespace pnb
