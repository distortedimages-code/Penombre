// Penombre — "Bande" : écho à bande physique. Voir TapeEcho.h pour la description du modèle.
#include "TapeEcho.h"

#include <cstdio>
#include <cstdlib>

namespace pnb {

namespace {

constexpr double kRefCps = 80000.0;  // tape speed (cells / s) of the "reference" machine (unit time 300 ms)

// Division choices (length in beats), in the order of the "Division" choice list.
constexpr float kDivBeats[] = {1.f / 12.f, 0.125f, 0.1875f, 1.f / 6.f, 0.25f, 0.375f, 1.f / 3.f, 0.5f, 0.75f,
                               2.f / 3.f,  1.f,    1.5f,    4.f / 3.f, 2.f,   3.f,    8.f / 3.f, 4.f};
constexpr int kNumDiv = (int)(sizeof(kDivBeats) / sizeof(kDivBeats[0]));
constexpr float kLoopBeats[] = {0.25f, 0.5f, 1.f, 2.f, 3.f, 4.f, 6.f, 8.f, 12.f, 16.f};
constexpr int kNumLoop = (int)(sizeof(kLoopBeats) / sizeof(kLoopBeats[0]));
// Head selections as bit masks: "1","2","3","1+2","2+3","1+3","1+2+3"
constexpr int kHeadMask[] = {1, 2, 4, 3, 6, 5, 7};

void checkIdx(int got, int want, const char* id) {
    if (got != want) {
        std::fprintf(stderr, "TapeEcho::addParams: parameter '%s' has index %d, expected %d\n", id, got, want);
        std::abort();
    }
}

inline float hermite4(float p0, float p1, float p2, float p3, float t) {
    const float c1 = 0.5f * (p2 - p0);
    const float c2 = p0 - 2.5f * p1 + 2.f * p2 - 0.5f * p3;
    const float c3 = 0.5f * (p3 - p0) + 1.5f * (p1 - p2);
    return ((c3 * t + c2) * t + c1) * t + p1;
}

/// Identity below the knee, smooth saturation to `cap` above (tape magnetisation limit).
inline float softSat(float x, float cap) {
    const float knee = 0.75f * cap;
    const float ax = std::fabs(x);
    if (ax <= knee) return x;
    const float r = cap - knee;
    const float y = knee + r * fastTanh((ax - knee) / r);
    return x < 0.f ? -y : y;
}

/// Output soft limiter: transparent below 0.6, smooth ceiling at 0.98.
inline float softOut(float x) {
    const float ax = std::fabs(x);
    if (ax <= 0.6f) return x;
    const float y = 0.6f + 0.38f * fastTanh((ax - 0.6f) * (1.f / 0.38f));
    return x < 0.f ? -y : y;
}

inline void copyCoefs(Biquad& d, const Biquad& s) {
    d.b0 = s.b0; d.b1 = s.b1; d.b2 = s.b2; d.a1 = s.a1; d.a2 = s.a2;
}
inline void copyCoefs(Svf& d, const Svf& s) {
    d.g = s.g; d.k = s.k; d.a1 = s.a1; d.a2 = s.a2; d.a3 = s.a3;
}

inline double wrapLen(double x, int len) {
    if (x >= (double)len) x -= (double)len;
    else if (x < 0.0) x += (double)len;
    return x;
}

double besselI0(double x) {
    double sum = 1.0, term = 1.0, k = 1.0;
    while (term > 1e-12 * sum) { term *= (x / (2.0 * k)) * (x / (2.0 * k)); sum += term; k += 1.0; }
    return sum;
}

}  // namespace

// ============================================================================
namespace bande {

void SincInterp::build() {
    table_.assign((size_t)(kPhases + 1) * kTaps, 0.f);
    const double fc = 0.45;    // cycles per cell
    const double beta = 7.0;
    const double half = (double)kTaps * 0.5;
    const double i0b = besselI0(beta);
    for (int p = 0; p <= kPhases; ++p) {
        const double f = (double)p / (double)kPhases;
        double sum = 0.0;
        double h[kTaps];
        for (int j = 0; j < kTaps; ++j) {
            const double x = (double)(j - kHalf) - f;  // distance tap -> read point
            const double s = (std::fabs(x) < 1e-12) ? 2.0 * fc : std::sin(2.0 * kPiD * fc * x) / (kPiD * x);
            const double r = x / half;
            const double w = (std::fabs(r) < 1.0) ? besselI0(beta * std::sqrt(1.0 - r * r)) / i0b : 0.0;
            h[j] = s * w;
            sum += h[j];
        }
        for (int j = 0; j < kTaps; ++j) table_[(size_t)p * kTaps + (size_t)j] = (float)(h[j] / sum);
    }
}

namespace {
inline void langevin(float q, float& L, float& dL) {
    const float aq = std::fabs(q);
    if (aq < 0.3f) {
        const float q2 = q * q;
        L = q * (1.f / 3.f - q2 * (1.f / 45.f - q2 * (2.f / 945.f - q2 * (1.f / 4725.f))));
        dL = 1.f / 3.f - q2 * (1.f / 15.f - q2 * (2.f / 189.f - q2 * (1.f / 675.f)));
    } else {
        const float e = std::exp(-2.f * aq);
        const float coth = (1.f + e) / (1.f - e);
        const float iq = 1.f / aq;
        L = coth - iq;
        if (q < 0.f) L = -L;
        dL = iq * iq - coth * coth + 1.f;
        if (dL < 0.f) dL = 0.f;
    }
}
}  // namespace

inline float JilesAtherton::chi(float h, float mm, float delta) const {
    float Lq, dLq;
    langevin(h + alpha * mm, Lq, dLq);
    const float dm = Lq - mm;  // anhysteretic - m
    float irr = 0.f;
    if (delta * dm > 0.f) {
        const float kk = (1.f - c) * k;
        const float den = std::max(kk - alpha * std::fabs(dm), 0.2f * kk);
        irr = (1.f - c) * std::fabs(dm) / den;
    }
    const float rev = c * dLq;
    float x = (irr + rev) / (1.f - c * alpha * dLq);
    return x < 0.f ? 0.f : x;
}

inline float JilesAtherton::process(float h) {
    const float dh = h - hPrev;
    const float adh = std::fabs(dh);
    if (adh < 1e-9f) { hPrev = h; return m; }
    // the irreversible term relaxes towards the anhysteretic curve with a "time constant" ~k in h:
    // keep |step| < ~0.8 k so explicit RK4 stays accurate and stable.
    int nsub = 1 + (int)(adh * 1.25f / k);
    if (nsub > 16) nsub = 16;
    const float step = dh / (float)nsub;
    const float delta = dh > 0.f ? 1.f : -1.f;
    float hh = hPrev, mm = m;
    for (int s = 0; s < nsub; ++s) {
        const float k1 = chi(hh, mm, delta);
        const float k2 = chi(hh + 0.5f * step, mm + 0.5f * step * k1, delta);
        const float k3 = chi(hh + 0.5f * step, mm + 0.5f * step * k2, delta);
        const float k4 = chi(hh + step, mm + step * k3, delta);
        mm += step * (k1 + 2.f * k2 + 2.f * k3 + k4) * (1.f / 6.f);
        mm = clampf(mm, -1.f, 1.f);
        hh += step;
    }
    m = flushDenorm(mm);
    hPrev = h;
    return m;
}

void PinkNoise::prepare(float sr) {
    a1 = 1.f - std::exp(-kTwoPi * 50.f / sr);
    a2 = 1.f - std::exp(-kTwoPi * 500.f / sr);
    a3 = 1.f - std::exp(-kTwoPi * 5000.f / sr);
}

}  // namespace bande

// ============================================================================
void TapeEcho::addParams(ParamBuilder& b) {
    b.setSection("Temps");
    checkIdx(b.f("time", "Temps", 20.f, 2000.f, 350.f, 0.35f, "ms"), kTime, "time");
    checkIdx(b.toggle("sync", "Sync", true), kSync, "sync");
    checkIdx(b.choice("division", "Division",
                      {"1/32t", "1/32", "1/32.", "1/16t", "1/16", "1/16.", "1/8t", "1/8", "1/8.", "1/4t", "1/4", "1/4.",
                       "1/2t", "1/2", "1/2.", "1/1t", "1/1"},
                      8),
             kDivision, "division");
    checkIdx(b.choice("heads", "Têtes", {"1", "2", "3", "1+2", "2+3", "1+3", "1+2+3"}, 0), kHeads, "heads");
    b.setSection("Bande");
    checkIdx(b.f("feedback", "Feedback", 0.f, 110.f, 40.f, 1.f, "%"), kFeedback, "feedback");
    checkIdx(b.f("drive", "Saturation", 0.f, 100.f, 35.f, 1.f, "%"), kDrive, "drive");
    checkIdx(b.f("bias", "Biais", 0.f, 100.f, 50.f, 1.f, "%"), kBias, "bias");
    checkIdx(b.f("bass", "Basses", -12.f, 12.f, 0.f, 1.f, "dB"), kBass, "bass");
    checkIdx(b.f("treble", "Aigus", -12.f, 12.f, 0.f, 1.f, "dB"), kTreble, "treble");
    checkIdx(b.f("erase", "Effacement", 0.f, 100.f, 100.f, 1.f, "%"), kErase, "erase");
    b.setSection("Mécanique");
    checkIdx(b.f("wow", "Wow", 0.f, 100.f, 30.f, 1.f, "%"), kWow, "wow");
    checkIdx(b.f("flutter", "Flutter", 0.f, 100.f, 30.f, 1.f, "%"), kFlutter, "flutter");
    checkIdx(b.f("wear", "Usure", 0.f, 100.f, 25.f, 1.f, "%"), kWear, "wear");
    checkIdx(b.f("hiss", "Souffle", 0.f, 100.f, 20.f, 1.f, "%"), kHiss, "hiss");
    b.setSection("Stéréo");
    checkIdx(b.f("width", "Largeur", 0.f, 100.f, 50.f, 1.f, "%"), kWidth, "width");
    b.setSection("Moteur");
    checkIdx(b.toggle("motor", "Moteur", true), kMotor, "motor");
    checkIdx(b.f("inertia", "Inertie", 0.f, 100.f, 35.f, 1.f, "%"), kInertia, "inertia");
    checkIdx(b.f("varispeed", "Varispeed", -12.f, 12.f, 0.f, 1.f, "st"), kVarispeed, "varispeed");
    b.setSection("Boucle");
    checkIdx(b.toggle("loop", "Boucle", false), kLoop, "loop");
    checkIdx(b.choice("looplen", "Long. boucle", {"1/4", "1/2", "1", "2", "3", "4", "6", "8", "12", "16"}, 5), kLoopLen,
             "looplen");
    checkIdx(b.f("overdub", "Overdub", 0.f, 100.f, 70.f, 1.f, "%"), kOverdub, "overdub");
    checkIdx(b.toggle("freeze", "Gel", false), kFreeze, "freeze");
    checkIdx(b.toggle("reverse", "Inverse", false), kReverse, "reverse");
    checkIdx(b.f("degrade", "Dégradation", 0.f, 100.f, 20.f, 1.f, "%"), kDegrade, "degrade");
}

// ============================================================================
void TapeEcho::prepare(double sampleRate, int maxBlock) {
    sr_ = (float)sampleRate;
    maxBlock_ = std::max(1, maxBlock);
    tapeA_.assign((size_t)kTapeCells, 0.f);
    tapeB_.assign((size_t)kTapeCells, 0.f);
    sinc_.build();
    upA_.prepare(2, kSub); upB_.prepare(2, kSub);
    dnA_.prepare(2, kSub); dnB_.prepare(2, kSub);
    recA_.assign((size_t)kSub, 0.f); recB_.assign((size_t)kSub, 0.f);
    osA_.assign((size_t)(2 * kSub), 0.f); osB_.assign((size_t)(2 * kSub), 0.f);
    magA_.assign((size_t)kSub, 0.f); magB_.assign((size_t)kSub, 0.f);
    posA_.assign((size_t)(kSub + 1), 0.0);
    pinkA_.prepare(sr_); pinkB_.prepare(sr_);
    dropLpA_.setCutoff(1800.f, sr_); dropLpB_.setCutoff(1800.f, sr_);
    coefSmooth_ = 1.f - std::exp(-1.f / (0.02f * sr_));
    fbGain_.setTime(0.03f, sr_);
    inGain_.setTime(0.02f, sr_);
    keep_.setTime(0.02f, sr_);
    degAmt_.setTime(0.05f, sr_);
    ppAmt_.setTime(0.05f, sr_);
    stIn_.setTime(0.05f, sr_);
    hissGain_.setTime(0.05f, sr_);
    outGain_.setTime(0.02f, sr_);
    wrGain_.setTime(0.004f, sr_);
    xfInc_ = 1.f / (0.03f * sr_);
    // wow/flutter drift random walk: one-pole on white noise, std ~0.35
    const float dtc = (float)kWfRate / sr_;
    const float aDrift = dtc / 2.5f;
    driftA_ = aDrift;
    driftScale_ = 0.35f / std::sqrt(aDrift * 0.5f);
    wowNA_ = 1.f - std::exp(-kTwoPi * 0.9f * dtc);
    wowNorm_ = 2.f / std::sqrt(wowNA_);
    flutNA1_ = 1.f - std::exp(-kTwoPi * 45.f * dtc);
    flutNA2_ = 1.f - std::exp(-kTwoPi * 7.f * dtc);
    flutNorm_ = 1.f / std::sqrt(0.5f * flutNA1_);
    modA_ = 1.f - std::exp(-kTwoPi * 300.f / sr_);
    modHpA_ = 1.f - std::exp(-kTwoPi * 30.f / sr_);
    reset();
}

void TapeEcho::reset() {
    std::fill(tapeA_.begin(), tapeA_.end(), 0.f);
    std::fill(tapeB_.begin(), tapeB_.end(), 0.f);
    cur_ = bande::TapeMap();
    cur_.base = 0; cur_.len = kTapeCells; cur_.head = 0.0; cur_.loop = false;
    prev_ = cur_;
    xf_ = 1.f;
    loopActive_ = false;
    frozen_ = false;
    dvMotor_ = 0.0;
    jaA_.reset(); jaB_.reset();
    upA_.reset(); upB_.reset(); dnA_.reset(); dnB_.reset();
    preA_.reset(); preB_.reset(); deA_.reset(); deB_.reset();
    aa1A_.reset(); aa2A_.reset(); aa1B_.reset(); aa2B_.reset();
    dropLpA_.reset(); dropLpB_.reset();
    pinkA_.reset(); pinkB_.reset();
    for (auto& c : ch_) c.reset();
    for (int i = 0; i < 3; ++i) { histA_[i] = histB_[i] = 0.f; }
    degLpA_ = degLpB_ = 0.f;
    dropLeft_ = 0; dropEnv_ = dropTarget_ = 0.f;
    for (int i = 0; i < 6; ++i) { wfPh_[i] = 0.37 * i; wfDrift_[i] = 0.f; }
    wowN1_ = wowN2_ = flutN1_ = flutN2_ = 0.f;
    wfVal_ = wfStep_ = 0.f; wfCount_ = 0;
    modNoise_ = modNoiseHp_ = 0.f;
    speedRatioCoef_ = -1.f;
    first_ = true;
}

void TapeEcho::setTempo(double bpm) { bpm_ = std::max(20.0, std::min(400.0, bpm)); }

// ============================================================================
void TapeEcho::computeHeadTargets() {
    const int sel = std::max(0, std::min(6, (int)prm_[kHeads]));
    const int mask = kHeadMask[sel];
    int n = 0;
    for (int k = 0; k < 3; ++k) n += (mask >> k) & 1;
    const float gOut = 1.f / std::sqrt((float)n);
    const float gFb = 1.f / (float)n;
    const float wd = prm_[kWidth] * 0.01f;
    const float st = std::min(1.f, 2.f * wd), pp = std::max(0.f, 2.f * wd - 1.f);
    const float spread = 0.75f * st * (1.f - pp);
    static const float pans2[2] = {-1.f, 1.f};
    static const float pans3[3] = {-1.f, 1.f, 0.f};
    int idx = 0;
    for (int k = 0; k < 3; ++k) {
        if (!((mask >> k) & 1)) { tLA_[k] = tLB_[k] = tRA_[k] = tRB_[k] = tF_[k] = 0.f; continue; }
        const float base = (n == 1) ? 0.f : (n == 2 ? pans2[idx] : pans3[idx]);
        ++idx;
        const float p = spread * base;
        const float a = (p + 1.f) * (kPi * 0.25f);
        const float gl = std::cos(a) * 1.41421356f, gr = std::sin(a) * 1.41421356f;
        tLA_[k] = gOut * 0.5f * (gl + 1.f);
        tLB_[k] = gOut * 0.5f * (gl - 1.f);
        tRA_[k] = gOut * 0.5f * (gr - 1.f);
        tRB_[k] = gOut * 0.5f * (gr + 1.f);
        tF_[k] = gFb;
    }
}

void TapeEcho::updateToneCoeffs() {
    Biquad ls, hs;
    ls.set(Biquad::LowShelf, 120.f, 0.7f, toneBass_, sr_);
    hs.set(Biquad::HighShelf, 3500.f, 0.7f, toneTreble_, sr_);
    for (auto& c : ch_) { copyCoefs(c.lowShelf, ls); copyCoefs(c.highShelf, hs); }
    toneDirty_ = false;
}

void TapeEcho::updateSpeedCoeffs(float sigma) {
    speedRatioCoef_ = sigma;
    const float s = clampf(sigma, 0.01f, 60.f);
    const float rs = std::sqrt(s);
    const float wear = prm_[kWear] * 0.01f;
    const float bias = prm_[kBias] * 0.01f;
    const float nyq = 0.45f * sr_;
    // ---- record side: cell-grid anti-alias + recording (bias / self-demagnetisation) loss
    const float cellsPerSample = (float)(s * kRefCps / sr_);
    const float aaCell = 0.36f * cellsPerSample * sr_;  // interpolation kernel limit when the tape is slow
    // material recorded slower than the nominal speed will be played back faster: band-limit it so
    // that it cannot exceed the output Nyquist at nominal playback speed (spin-up, reversal, brake)
    const float vNom = (float)std::max(std::fabs(vNominal_), (double)cellsPerSample);
    const float aaPlay = 0.42f * sr_ * cellsPerSample / std::max(vNom, 1e-6f);
    const float recBw = 15000.f * rs * (1.25f - 0.5f * bias) * (1.f - 0.3f * wear);
    const float fcRec = std::min(std::min(std::min(aaCell, aaPlay), recBw), nyq);
    // TPT structures throughout: these coefficients move continuously with the tape speed
    aa1A_.set(fcRec, 0.5412f, sr_);
    aa2A_.set(fcRec, 1.3066f, sr_);
    copyCoefs(aa1B_, aa1A_);
    copyCoefs(aa2B_, aa2A_);
    // pre / de-emphasis (first-order shelves, exact inverses; the tape EQ standard follows speed)
    const float fe = clampf(2500.f * rs, 400.f, 0.4f * sr_);
    preA_.setCutoff(fe, sr_);
    deA_.setCutoff(fe / kEmph, sr_);
    preB_.g = preA_.g;
    deB_.g = deA_.g;
    // ---- playback: low cut, head bump, gap/spacing loss, azimuth smear
    Svf hp, bump, gap;
    hp.set(clampf(30.f * rs, 12.f, 150.f), 0.6f, sr_);
    bump.set(clampf(95.f * std::pow(s, 0.6f), 25.f, 500.f), 1.1f, sr_);
    gap.set(clampf(10000.f * rs * (1.f - 0.5f * wear), 500.f, nyq), 0.62f, sr_);
    const float faz = clampf(7000.f * rs, 300.f, 0.4f * sr_);
    for (int c = 0; c < 4; ++c) {
        copyCoefs(ch_[c].hp, hp);
        copyCoefs(ch_[c].bump, bump);
        copyCoefs(ch_[c].gap, gap);
        const float f = faz * (c == 1 || c == 3 ? 1.08f : 1.f);
        const float t = std::tan(kPi * clampf(f, 20.f, 0.45f * sr_) / sr_);
        ch_[c].az.a = (t - 1.f) / (t + 1.f);
    }
}

// ============================================================================
void TapeEcho::setParams(const float* p) {
    for (int i = 0; i < kNumParams; ++i) prm_[i] = p[i];
    // ---- time / speed
    const int div = std::max(0, std::min(kNumDiv - 1, (int)p[kDivision]));
    const bool sync = p[kSync] > 0.5f;
    unitTime_ = sync ? (double)kDivBeats[div] * 60.0 / bpm_ : (double)p[kTime] * 0.001;
    unitTime_ = std::max(0.02, std::min(3.0, unitTime_));
    vNominal_ = (double)kUnitCells / (unitTime_ * (double)sr_) * std::exp2((double)p[kVarispeed] / 12.0);
    motorOn_ = p[kMotor] > 0.5f;

    // ---- loop state machine (changes wait for the running map crossfade to finish)
    const bool loopWanted = p[kLoop] > 0.5f || p[kFreeze] > 0.5f;
    if (xf_ >= 1.f && !first_) {
        if (loopWanted && !loopActive_) captureLoop();
        else if (!loopWanted && loopActive_) exitLoop();
    }
    frozen_ = loopActive_ && p[kFreeze] > 0.5f;
    const double dir = (loopActive_ && p[kReverse] > 0.5f) ? -1.0 : 1.0;
    vTarget_ = motorOn_ ? dir * vNominal_ : 0.0;

    // ---- motor dynamics
    const float inertia = clampf(p[kInertia] * 0.01f, 0.f, 1.f);
    servoW_ = kTwoPi * 6.f * std::pow(0.06f, inertia);
    const float tUp = 0.2f + 1.2f * inertia;
    accelMax_ = (float)(std::max(vNominal_, 0.05) / tUp);
    const double tStop = 0.5 + 1.5 * inertia;
    brakeTau_ = 0.6 * tStop;
    if (!motorOn_ && wasMotorOn_) brakeC_ = std::fabs(vMotor_) / (4.29 * brakeTau_);
    wasMotorOn_ = motorOn_;

    // ---- record chain
    const float sat = clampf(p[kDrive] * 0.01f, 0.f, 1.f);
    const float bias = clampf(p[kBias] * 0.01f, 0.f, 1.f);
    drive_ = 1.5f * std::exp2(4.f * sat);
    const float c = 0.55f + 0.42f * bias;
    jaA_.c = jaB_.c = c;
    // small/medium-signal slope of the JA curve (fit of measured fundamental gain)
    const float s0 = (0.68f * c + 0.30f) / 3.f;
    makeup_ = 1.f / (drive_ * s0);
    satCap_ = 1.1f * makeup_;
    const float wear = clampf(p[kWear] * 0.01f, 0.f, 1.f);
    dropRate_ = 0.05f + 2.5f * wear * wear;
    modAmt_ = 0.002f + 0.012f * wear;

    // ---- gains
    const float fb = clampf(p[kFeedback] * 0.01f, 0.f, 1.1f);
    fbTarget_ = loopActive_ ? 0.f : fb * kFbNorm;
    const float inTarget = loopActive_ ? (frozen_ ? 0.f : p[kOverdub] * 0.01f) : 1.f;
    keepTarget_ = loopActive_ ? 1.f : 1.f - clampf(p[kErase] * 0.01f, 0.f, 1.f);
    const float deg = clampf(p[kDegrade] * 0.01f, 0.f, 1.f);
    const float degTarget = (loopActive_ && !frozen_) ? deg : 0.f;
    const float wd = clampf(p[kWidth] * 0.01f, 0.f, 1.f);
    const float stTarget = std::min(1.f, 2.f * wd), ppTarget = std::max(0.f, 2.f * wd - 1.f);
    const float hs = clampf(p[kHiss] * 0.01f, 0.f, 1.f);
    float hissLvl = hs > 0.f ? dbToGain(-90.f + 50.f * std::sqrt(hs)) : 0.f;
    if (loopActive_) hissLvl *= frozen_ ? 0.f : deg;
    wowDepth_ = clampf(p[kWow] * 0.01f, 0.f, 1.f) * kWowScale * (1.f + 0.5f * wear);
    flutDepth_ = clampf(p[kFlutter] * 0.01f, 0.f, 1.f) * kFlutScale * (1.f + 0.3f * wear);
    inTarget_ = inTarget; degTarget_ = degTarget; stTarget_ = stTarget; ppTarget_ = ppTarget; hissTarget_ = hissLvl;

    // ---- tone
    if (p[kBass] != toneBass_ || p[kTreble] != toneTreble_) {
        toneBass_ = p[kBass];
        toneTreble_ = p[kTreble];
        toneDirty_ = true;
    }
    if (p[kWear] != lastWear_ || p[kBias] != lastBias_) {
        lastWear_ = p[kWear];
        lastBias_ = p[kBias];
        speedRatioCoef_ = -1.f;  // force a coefficient update
    }
    computeHeadTargets();

    if (first_) {
        vMotor_ = vTarget_;
        dvMotor_ = 0.0;
        fbGain_.reset(fbTarget_);
        inGain_.reset(inTarget);
        keep_.reset(keepTarget_);
        degAmt_.reset(degTarget);
        ppAmt_.reset(ppTarget);
        stIn_.reset(stTarget);
        hissGain_.reset(hissLvl);
        outGain_.reset(kOutGain);
        wrGain_.reset(1.f);
        driveCur_ = drive_;
        makeupCur_ = makeup_;
        satCapCur_ = satCap_;
        for (int k = 0; k < 3; ++k) {
            sLA_[k] = tLA_[k]; sLB_[k] = tLB_[k]; sRA_[k] = tRA_[k]; sRB_[k] = tRB_[k]; sF_[k] = tF_[k];
        }
        updateSpeedCoeffs((float)(std::fabs(vMotor_) * sr_ / kRefCps));
        first_ = false;
    }
}

// ============================================================================
void TapeEcho::captureLoop() {
    const int li = std::max(0, std::min(kNumLoop - 1, (int)prm_[kLoopLen]));
    const double secs = (double)kLoopBeats[li] * 60.0 / bpm_;
    const double vref = std::max(std::fabs(vNominal_), 1e-3);
    double lc = std::round(secs * (double)sr_ * vref);
    const double lmin = std::max(256.0, 0.03 * (double)sr_ * vref);
    const double lmax = (double)(kTapeCells - 5 * kUnitCells);
    lc = std::max(lmin, std::min(lmax, lc));
    const int L = (int)lc;
    int X = (int)std::min(std::min(0.025 * (double)sr_ * vref, (double)L * 0.25), (double)kUnitCells * 0.25);
    X = std::max(X, 4);
    // the loop is made of the last L cells recorded (up to the cell under the record head)
    const long hc = (long)std::floor(cur_.head);
    auto wrapN = [](long c) {
        c %= (long)kTapeCells;
        return c < 0 ? c + (long)kTapeCells : c;
    };
    const long s = wrapN(hc + 1 - L);
    // splice: crossfade the end of the loop into the tape that preceded its start
    float* A = tapeA_.data();
    float* B = tapeB_.data();
    for (int j = 0; j < X; ++j) {
        const float w = 0.5f - 0.5f * std::cos(kPi * ((float)j + 0.5f) / (float)X);
        const size_t e = (size_t)wrapN(s + L - X + j);
        const size_t q = (size_t)wrapN(s - X + j);
        A[e] = A[e] * (1.f - w) + A[q] * w;
        B[e] = B[e] * (1.f - w) + B[q] * w;
    }
    prev_ = cur_;
    const double frac = cur_.head - std::floor(cur_.head);
    cur_.base = (int)s;
    cur_.len = L;
    cur_.loop = true;
    cur_.head = frac + (double)(L - 1);
    xf_ = 0.f;
    loopActive_ = true;
    keep_.reset(1.f);   // erase off immediately: the splice is handled above
    wrGain_.reset(0.f); // the first overdub layer fades in from the loop start (no step at the splice)
    degLpA_ = A[(size_t)s];
    degLpB_ = B[(size_t)s];
}

void TapeEcho::exitLoop() {
    // Unroll the loop onto the long tape behind (and just ahead of) the record head, so that the heads
    // keep reading the loop content seamlessly until freshly recorded tape reaches them.
    {
        const long L = cur_.len, s = cur_.base;
        const long rc = (long)std::floor(cur_.head);
        const double vmax = std::max(std::fabs(vMotor_), std::fabs(vNominal_));
        const long U = 3L * kUnitCells + (long)(vmax * kLatency) + 64;
        const long F = (long)(0.03 * (double)sr_ * vmax) + 64;
        float* A = tapeA_.data();
        float* B = tapeB_.data();
        auto wrapN = [](long c) {
            c %= (long)kTapeCells;
            return c < 0 ? c + (long)kTapeCells : c;
        };
        auto modL = [L](long o) {
            o %= L;
            return o < 0 ? o + L : o;
        };
        for (long o = rc - U; o < 0; ++o) {
            const size_t dst = (size_t)wrapN(s + o), src = (size_t)wrapN(s + modL(o));
            A[dst] = A[src];
            B[dst] = B[src];
        }
        for (long o = L; o <= rc + F; ++o) {
            const size_t dst = (size_t)wrapN(s + o), src = (size_t)wrapN(s + modL(o));
            A[dst] = A[src];
            B[dst] = B[src];
        }
    }
    prev_ = cur_;
    double absHead = (double)cur_.base + cur_.head;
    while (absHead >= (double)kTapeCells) absHead -= (double)kTapeCells;
    cur_.base = 0;
    cur_.len = kTapeCells;
    cur_.loop = false;
    cur_.head = absHead;
    xf_ = 0.f;
    loopActive_ = false;
    // keep_ ramps from 1 to (1 - erase): the end of the loop crossfades into fresh recording
}

// ============================================================================
inline void TapeEcho::readHead(const bande::TapeMap& mp, double off, float& a, float& b) const {
    constexpr int T = bande::SincInterp::kTaps, H = bande::SincInterp::kHalf;
    const double len = (double)mp.len;
    const double o = off - len * std::floor(off / len);
    int i = (int)o;
    const float f = (float)(o - (double)i);
    if (i >= mp.len) i -= mp.len;
    float c[T];
    sinc_.coeffs(f, c);
    const int start = i - H;
    const float* A = tapeA_.data();
    const float* B = tapeB_.data();
    float sa = 0.f, sb = 0.f;
    if (start >= 0 && start + T <= mp.len && mp.base + start + T <= kTapeCells) {
        const float* pa = A + mp.base + start;
        const float* pb = B + mp.base + start;
        for (int j = 0; j < T; ++j) { sa += c[j] * pa[j]; sb += c[j] * pb[j]; }
    } else {
        for (int j = 0; j < T; ++j) {
            int idx = start + j;
            if (idx < 0) idx += mp.len;
            else if (idx >= mp.len) idx -= mp.len;
            int cell = mp.base + idx;
            if (cell >= kTapeCells) cell -= kTapeCells;
            sa += c[j] * A[cell];
            sb += c[j] * B[cell];
        }
    }
    a = sa;
    b = sb;
}

inline void TapeEcho::stepMotor() {
    const double dt = 1.0 / (double)sr_;
    if (motorOn_) {
        const double w = servoW_;
        const double err = vTarget_ - vMotor_;
        const double acc = w * w * err - 2.0 * (double)servoZeta_ * w * dvMotor_;
        dvMotor_ += acc * dt;
        const double am = accelMax_;
        if (dvMotor_ > am) dvMotor_ = am;
        else if (dvMotor_ < -am) dvMotor_ = -am;
        vMotor_ += dvMotor_ * dt;
    } else if (vMotor_ != 0.0) {
        const double sgn = vMotor_ > 0.0 ? 1.0 : -1.0;
        const double dec = vMotor_ / brakeTau_ + brakeC_ * sgn;
        double nv = vMotor_ - dec * dt;
        if (nv * vMotor_ <= 0.0) nv = 0.0;
        dvMotor_ = (nv - vMotor_) * (double)sr_;
        vMotor_ = nv;
    } else {
        dvMotor_ = 0.0;
    }
}

void TapeEcho::wfControl() {
    const float dtc = (float)kWfRate / sr_;
    const float sigma = (float)(std::fabs(vMotor_) * sr_ / kRefCps);
    const float rot = clampf(std::sqrt(sigma), 0.25f, 2.5f);
    for (int i = 0; i < 6; ++i) wfDrift_[i] += driftA_ * (rng_.bi() * 1.7320508f * driftScale_ - wfDrift_[i]);
    const float wowRot = 0.75f + 0.25f * rot;
    const float f[6] = {0.53f * wowRot * (1.f + 0.15f * wfDrift_[0]), 1.31f * wowRot * (1.f + 0.15f * wfDrift_[1]),
                        6.7f * rot * (1.f + 0.02f * wfDrift_[2]),    11.3f * rot * (1.f + 0.02f * wfDrift_[3]),
                        17.9f * rot * (1.f + 0.02f * wfDrift_[4]),   2.7f};
    for (int i = 0; i < 6; ++i) {
        wfPh_[i] += (double)(kTwoPi * f[i] * dtc);
        if (wfPh_[i] > 6.283185307179586) wfPh_[i] -= 6.283185307179586;
    }
    // band-limited noises
    wowN1_ += wowNA_ * (rng_.bi() * 1.7320508f - wowN1_);
    wowN2_ += wowNA_ * (wowN1_ - wowN2_);
    const float xn = rng_.bi() * 1.7320508f;
    flutN1_ += flutNA1_ * (xn - flutN1_);
    flutN2_ += flutNA2_ * (flutN1_ - flutN2_);
    const float wowNoise = wowN2_ * wowNorm_;
    const float flutNoise = (flutN1_ - flutN2_) * flutNorm_;
    const float wow = ((float)std::sin(wfPh_[0]) * (1.f + 0.4f * wfDrift_[0]) +
                       0.55f * (float)std::sin(wfPh_[1]) * (1.f + 0.4f * wfDrift_[1]) + 0.9f * wowNoise) *
                      (1.f / 1.25f);
    const float flut = ((float)std::sin(wfPh_[2]) * (1.f + 0.3f * wfDrift_[2]) +
                        0.6f * (float)std::sin(wfPh_[3]) * (1.f + 0.3f * wfDrift_[3]) +
                        0.35f * (float)std::sin(wfPh_[4]) * (1.f + 0.3f * wfDrift_[4]) + 0.8f * flutNoise) *
                       (1.f / 1.3f);
    // motor not settled (spin-up / speed change): extra wobble
    float settle = 0.f;
    if (motorOn_) settle = (float)std::min(1.0, std::fabs(vTarget_ - vMotor_) / std::max(std::fabs(vNominal_), 1e-3));
    const float spin = settle * (0.012f * (float)std::sin(wfPh_[5]) + 0.004f * wowNoise);
    float v = wowDepth_ * wow + flutDepth_ * flut + spin;
    v = clampf(v, -0.05f, 0.05f);
    wfStep_ = (v - wfVal_) * (1.f / (float)kWfRate);
}

inline float TapeEcho::wfSample() {
    if (wfCount_ <= 0) {
        wfControl();
        wfCount_ = kWfRate;
    }
    --wfCount_;
    wfVal_ += wfStep_;
    return wfVal_;
}

// ============================================================================
void TapeEcho::process(float* L, float* R, int numSamples) {
    int done = 0;
    while (done < numSamples) {
        const int n = std::min(kSub, numSamples - done);
        processSub(L + done, R + done, n);
        done += n;
    }
}

void TapeEcho::processSub(float* L, float* R, int n) {
    {
        const float sigma = (float)(std::fabs(vMotor_) * sr_ / kRefCps);
        if (speedRatioCoef_ < 0.f || std::fabs(sigma - speedRatioCoef_) > 0.003f * std::max(sigma, 0.02f))
            updateSpeedCoeffs(sigma);
    }
    if (toneDirty_) updateToneCoeffs();

    // ------------------------------------------------------------------ pass 1
    // motion, playback heads, output, feedback, record signal
    double* pos = posA_.data();
    pos[0] = cur_.head;
    const float cs = coefSmooth_;
    for (int i = 0; i < n; ++i) {
        stepMotor();
        const float wf = wfSample();
        const double v = vMotor_ * (1.0 + (double)wf);
        pos[i + 1] = pos[i] + v;
        cur_.head = wrapLen(cur_.head + v, cur_.len);
        const bool xfading = xf_ < 1.f;
        if (xfading) prev_.head = wrapLen(prev_.head + v, prev_.len);

        for (int k = 0; k < 3; ++k) {
            sLA_[k] += cs * (tLA_[k] - sLA_[k]);
            sLB_[k] += cs * (tLB_[k] - sLB_[k]);
            sRA_[k] += cs * (tRA_[k] - sRA_[k]);
            sRB_[k] += cs * (tRB_[k] - sRB_[k]);
            sF_[k] += cs * (tF_[k] - sF_[k]);
        }

        const double latOff = v * (double)kLatency;
        float oL = 0.f, oR = 0.f, fA = 0.f, fB = 0.f;
        for (int k = 0; k < 3; ++k) {
            const float act = std::fabs(sLA_[k]) + std::fabs(sLB_[k]) + std::fabs(sRA_[k]) + std::fabs(sRB_[k]) +
                              std::fabs(sF_[k]);
            if (act < 1e-6f) continue;
            const double d = (double)((k + 1) * kUnitCells);
            float a, b;
            readHead(cur_, cur_.head - d + latOff, a, b);
            if (xfading) {
                float pa, pb;
                readHead(prev_, prev_.head - d + latOff, pa, pb);
                a = pa + (a - pa) * xf_;
                b = pb + (b - pb) * xf_;
            }
            oL += sLA_[k] * a + sLB_[k] * b;
            oR += sRA_[k] * a + sRB_[k] * b;
            fA += sF_[k] * a;
            fB += sF_[k] * b;
        }
        if (xfading) {
            xf_ += xfInc_;
            if (xf_ > 1.f) xf_ = 1.f;
        }
        oL = ch_[0].tick(oL);
        oR = ch_[1].tick(oR);
        fA = ch_[2].tick(fA);
        fB = ch_[3].tick(fB);

        const float inL = L[i], inR = R[i];
        const float og = outGain_.tick(kOutGain);
        L[i] = softOut(oL * og);
        R[i] = softOut(oR * og);

        const float pp = ppAmt_.tick(ppTarget_);
        const float fbg = fbGain_.tick(fbTarget_);
        // feedback (intensity) preamp: soft saturation keeps runaway (> 100 %) musical
        const float fbA = kFbSat * fastTanh(fbg * ((1.f - pp) * fA + pp * fB) * (1.f / kFbSat));
        const float fbB = kFbSat * fastTanh(fbg * ((1.f - pp) * fB + pp * fA) * (1.f / kFbSat));
        const float M = 0.5f * (inL + inR), S = 0.5f * (inL - inR);
        const float st = stIn_.tick(stTarget_);
        const float ig = inGain_.tick(inTarget_);
        const float inA = M + (1.f - pp) * st * S;
        const float inB = (1.f - pp) * (M - st * S);
        // record amplifier: slight asymmetry (low even harmonics; the DC it creates is blocked at playback)
        float ra = ig * inA + fbA, rb = ig * inB + fbB;
        ra += 0.02f * ra * ra;
        rb += 0.02f * rb * rb;
        recA_[(size_t)i] = flushDenorm(ra + (kEmph - 1.f) * preA_.hp(ra));
        recB_[(size_t)i] = flushDenorm(rb + (kEmph - 1.f) * preB_.hp(rb));
    }

    // ------------------------------------------------------------------ pass 2
    // magnetic recording: Jiles–Atherton hysteresis at 2x
    upA_.upsample(recA_.data(), osA_.data(), n);
    upB_.upsample(recB_.data(), osB_.data(), n);
    // drive / makeup glide (no zipper when "Saturation" or "Biais" move)
    const float blk = 1.f - std::exp(-(float)n / (0.03f * sr_));
    const float d0 = driveCur_, d1 = driveCur_ + (drive_ - driveCur_) * blk;
    const float m0 = makeupCur_, m1 = makeupCur_ + (makeup_ - makeupCur_) * blk;
    driveCur_ = d1;
    makeupCur_ = m1;
    satCapCur_ = 1.1f * m1;
    const float dStep = (d1 - d0) / (float)(2 * n);
    for (int j = 0; j < 2 * n; ++j) {
        const float dr = d0 + dStep * (float)(j + 1);
        osA_[(size_t)j] = jaA_.process(osA_[(size_t)j] * dr);
        osB_[(size_t)j] = jaB_.process(osB_[(size_t)j] * dr);
    }
    dnA_.downsample(osA_.data(), magA_.data(), n);
    dnB_.downsample(osB_.data(), magB_.data(), n);

    // ------------------------------------------------------------------ pass 3
    // recording losses, dropouts, modulation noise, hiss  ->  w[3 + i]
    float wA[kSub + 3], wB[kSub + 3];
    for (int j = 0; j < 3; ++j) { wA[j] = histA_[j]; wB[j] = histB_[j]; }
    const float mStep = (m1 - m0) / (float)n;
    for (int i = 0; i < n; ++i) {
        const float mk = m0 + mStep * (float)(i + 1);
        float a = magA_[(size_t)i] * mk;
        float b = magB_[(size_t)i] * mk;
        a += (1.f / kEmph - 1.f) * deA_.hp(a);
        b += (1.f / kEmph - 1.f) * deB_.hp(b);
        a = aa2A_.tick(aa1A_.tick(a).lp).lp;
        b = aa2B_.tick(aa1B_.tick(b).lp).lp;
        // modulation noise (tape granularity): amplitude modulation by band-limited noise
        modNoise_ += modA_ * (rng_.bi() * 1.7320508f - modNoise_);
        modNoiseHp_ += modHpA_ * (modNoise_ - modNoiseHp_);
        const float mn = 1.f + modAmt_ * 4.f * (modNoise_ - modNoiseHp_);
        a *= mn;
        b *= mn;
        // dropouts (shared by both tracks, slightly different depth)
        if (dropLeft_ > 0) {
            if (--dropLeft_ == 0) dropTarget_ = 0.f;
        } else if (rng_.uni() < dropRate_ / sr_) {
            const float wear = prm_[kWear] * 0.01f;
            const float dur = 0.008f + 0.06f * rng_.uni();
            dropLeft_ = std::max(1, (int)(dur * sr_));
            dropTarget_ = 1.f;
            dropCoef_ = 1.f - std::exp(-1.f / (0.3f * dur * sr_));
            dropAll_ = (0.1f + 0.4f * rng_.uni()) * (0.3f + 0.7f * wear);
            dropHf_ = (0.3f + 0.6f * rng_.uni()) * (0.4f + 0.6f * wear);
            dropB_ = 0.6f + 0.8f * rng_.uni();
        }
        dropEnv_ = flushDenorm(dropEnv_ + dropCoef_ * (dropTarget_ - dropEnv_));
        {
            const float eA = dropEnv_, eB = std::min(1.f, dropEnv_ * dropB_);
            const float la = dropLpA_.lp(a), lb = dropLpB_.lp(b);
            a = a * (1.f - dropAll_ * eA) - (a - la) * dropHf_ * eA;
            b = b * (1.f - dropAll_ * eB) - (b - lb) * dropHf_ * eB;
        }
        // tape hiss (recorded with the signal: it follows tape speed, stops with the tape)
        const float hg = hissGain_.tick(hissTarget_);
        a += hg * pinkA_.tick(rng_.bi() * 1.7320508f);
        b += hg * pinkB_.tick(rng_.bi() * 1.7320508f);
        wA[3 + i] = flushDenorm(a);
        wB[3 + i] = flushDenorm(b);
    }
    for (int j = 0; j < 3; ++j) { histA_[j] = wA[n + j]; histB_[j] = wB[n + j]; }

    // ------------------------------------------------------------------ pass 4
    // record head: write every cell crossed since the previous sample
    float* A = tapeA_.data();
    float* B = tapeB_.data();
    const int len = cur_.len, base = cur_.base;
    const bool loop = cur_.loop;
    const float cap = satCapCur_;
    for (int i = 0; i < n; ++i) {
        // writer gains are interpolated across the sub-sample position of each cell: a per-sample
        // staircase would otherwise be printed on the tape (cells are finer than samples at speed > 1)
        const float keepP = keep_.y, dgP = degAmt_.y, wgP = wrGain_.y;
        const float keepN = keep_.tick(keepTarget_);
        const float dgN = degAmt_.tick(degTarget_);
        const float wgN = wrGain_.tick(1.f);
        const double x0 = pos[i], x1 = pos[i + 1];
        if (x1 == x0) continue;
        if (loop && frozen_ && dgN < 1e-5f && inGain_.y < 1e-5f) continue;  // Gel: tape untouched
        const float a0 = wA[i], a1 = wA[i + 1], a2 = wA[i + 2], a3 = wA[i + 3];
        const float b0 = wB[i], b1 = wB[i + 1], b2 = wB[i + 2], b3 = wB[i + 3];
        const double inv = 1.0 / (x1 - x0);
        long c0, c1, step;
        if (x1 > x0) { c0 = (long)std::floor(x0) + 1; c1 = (long)std::floor(x1); step = 1; }
        else { c0 = (long)std::floor(x0); c1 = (long)std::floor(x1) + 1; step = -1; }
        if ((c1 - c0) * step < 0) continue;
        for (long c = c0;; c += step) {
            const float t = (float)(((double)c - x0) * inv);
            const float keep = keepP + (keepN - keepP) * t;
            const float dg = dgP + (dgN - dgP) * t;
            const float wg = wgP + (wgN - wgP) * t;
            const float gDeg = 1.f - 0.04f * dg, mixDeg = 0.3f * dg;
            const float va = wg * hermite4(a0, a1, a2, a3, t);
            const float vb = wg * hermite4(b0, b1, b2, b3, t);
            long idx = c;
            if (idx < 0) idx += len;
            else if (idx >= len) idx -= len;
            long cell = base + idx;
            if (cell >= kTapeCells) cell -= kTapeCells;
            float& ta = A[cell];
            float& tb = B[cell];
            // generation loss of what is already on tape (loop passes): spatial low-pass + level loss;
            // erase (keep < 1) in normal mode; then the new recording
            float oa = ta, ob = tb;
            degLpA_ += 0.5f * (oa - degLpA_);
            degLpB_ += 0.5f * (ob - degLpB_);
            if (mixDeg > 0.f) {
                oa = (oa + mixDeg * (degLpA_ - oa)) * gDeg;
                ob = (ob + mixDeg * (degLpB_ - ob)) * gDeg;
            }
            ta = softSat(oa * keep + va, cap);
            tb = softSat(ob * keep + vb, cap);
            if (c == c1) break;
        }
    }
}

}  // namespace pnb
