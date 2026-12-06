// Penombre — "Ondes" engine implementation. See Ondes.h for the overview.
#include "Ondes.h"

#include <cassert>

namespace pnb {
namespace ondes {

// ---------------------------------------------------------------------------
void SlowNoise::setup(float hz, float rate, uint32_t seed) {
    rng.seed(seed);
    a = clampf(1.f - std::exp(-kTwoPi * hz / rate), 1e-7f, 0.9f);
    // variance of two cascaded one-poles (impulse response a^2 (n+1) p^n) driven by unit white noise
    const double p = 1.0 - (double)a, q = p * p;
    const double aa = (double)a * (double)a;
    const double var = aa * aa * (1.0 + q) / ((1.0 - q) * (1.0 - q) * (1.0 - q));
    norm = (float)(1.0 / std::sqrt(std::max(var, 1e-30)));
}

// ---------------------------------------------------------------------------
// Spring tank
void SpringTank::prepare(float sr) {
    decim_ = std::max(1, std::min(8, (int)(sr / 44100.f)));
    const float srt = sr / (float)decim_;   // tank rate
    K_ = std::max(1, std::min(kSpringRing - 2, (int)std::lround(srt / 9600.f)));
    static const float aBase[kSpringLanes] = {0.62f, 0.57f, 0.66f, 0.60f};
    static const float delMs[kSpringLanes] = {52.3f, 61.9f, 71.7f, 83.1f};
    static const float fbBase[kSpringLanes] = {0.84f, 0.85f, 0.83f, 0.85f};
    for (int l = 0; l < kSpringLanes; ++l) {
        a_[l] = aBase[l];
        fb_[l] = fbBase[l];
        delay_[l] = std::max(1, (int)(delMs[l] * 0.001f * srt));
        loop_[l].init(delay_[l] + 4);
    }
    lpC_ = std::exp(-kTwoPi * 4300.f / srt);
    hpC_ = 1.f - std::exp(-kTwoPi * 70.f / srt);
    inHp_.set(Biquad::HighPass, 170.f, 0.7f, 0.f, sr);
    preLp_.set(Biquad::LowPass, std::min(7000.f, 0.2f * srt), 0.7f, 0.f, sr);
    outLpL_.set(Biquad::LowPass, 5200.f, 0.7f, 0.f, sr);
    outLpR_.set(Biquad::LowPass, 5200.f, 0.7f, 0.f, sr);
    reset();
}

void SpringTank::reset() {
    std::memset(buf_, 0, sizeof(buf_));
    for (int l = 0; l < kSpringLanes; ++l) { loop_[l].clear(); lp_[l] = hp_[l] = 0.f; }
    inHp_.reset(); preLp_.reset(); outLpL_.reset(); outLpR_.reset();
    w_ = 0;
    cnt_ = 0;
    accIn_ = holdL_ = holdR_ = 0.f;
}

void SpringTank::tick(float x, float& l, float& r) {
    float in = inHp_.tick(x);
    if (decim_ > 1) in = preLp_.tick(in);
    accIn_ += in;
    if (++cnt_ >= decim_) {
        in = accIn_ / (float)decim_;
        cnt_ = 0;
        accIn_ = 0.f;
        float s[kSpringLanes];
        for (int k = 0; k < kSpringLanes; ++k) s[k] = in + fb_[k] * loop_[k].readInt(delay_[k]);
        // dispersive chain: stretched allpass (a + z^-K) / (1 + a z^-K), lattice form with one state line
        const int wr = w_, rd = (w_ - K_) & (kSpringRing - 1);
        for (int m = 0; m < kSpringStages; ++m) {
            float* hw = buf_[m][wr];
            const float* hr = buf_[m][rd];
            for (int k = 0; k < kSpringLanes; ++k) {
                const float v = s[k] - a_[k] * hr[k];
                s[k] = a_[k] * v + hr[k];
                hw[k] = v;
            }
        }
        w_ = (w_ + 1) & (kSpringRing - 1);
        float y[kSpringLanes];
        for (int k = 0; k < kSpringLanes; ++k) {
            lp_[k] = flushDenorm(s[k] + lpC_ * (lp_[k] - s[k]));
            hp_[k] = flushDenorm(hp_[k] + hpC_ * (lp_[k] - hp_[k]));
            y[k] = lp_[k] - hp_[k];
            loop_[k].write(y[k]);
        }
        holdL_ = y[0] + 0.6f * y[2] - 0.25f * y[1];
        holdR_ = y[1] + 0.6f * y[3] - 0.25f * y[0];
    }
    l += outLpL_.tick(holdL_);
    r += outLpR_.tick(holdR_);
}

// ---------------------------------------------------------------------------
// Gong plate
namespace {
constexpr float kGongCouple = 0.75f;   // force-factor modulation depth
constexpr float kGongDrive = 30.f;     // 1 / reference plate excursion
constexpr float kGongPeak = 10.f;      // per-mode peak gain
constexpr float kGongDriveHp = 300.f;  // drive emphasis corner (Hz)
constexpr float kGongModHp = 1500.f;   // excursion high-pass: only up-conversion (stable) products
constexpr float kGongT60 = 7.f;        // decay at 300 Hz (s)
}  // namespace

void Gong::prepare(float sr) {
    Rng r(0x60A6F00Du);
    for (int i = 0; i < kGongModes; ++i) {
        // dense in the low-mid range (gong / tam-tam like), sparser towards the top
        const float u = clampf(((float)i + 0.5f + 0.35f * r.bi()) / (float)kGongModes, 0.f, 1.f);
        float f = 105.f + (11500.f - 105.f) * std::pow(u, 1.6f);
        f = std::min(f, 0.42f * sr);
        const float t60 = clampf(kGongT60 * std::pow(300.f / f, 0.3f), 1.2f, 8.f);
        const float rr = std::pow(10.f, -3.f / (t60 * sr));
        const float w = kTwoPi * f / sr;
        c1_[i] = 2.f * rr * std::cos(w);
        c2_[i] = rr * rr;
        const float amp = (0.5f + 0.5f * r.uni()) / std::sqrt(1.f + f / 4000.f);
        g_[i] = (1.f - rr) * kGongPeak * amp;
        const float pan = ((i & 1) ? 1.f : -1.f) * (0.2f + 0.7f * r.uni());
        panGains(pan, pl_[i], pr_[i]);
    }
    dcL_.prepare(sr, 20.f);
    dcR_.prepare(sr, 20.f);
    hpC_ = 1.f - std::exp(-kTwoPi * kGongDriveHp / sr);
    qHp_.set(Biquad::HighPass, kGongModHp, 0.7f, 0.f, sr);
    reset();
}

void Gong::reset() {
    for (int i = 0; i < kGongModes; ++i) y1_[i] = y2_[i] = 0.f;
    e1_ = e2_ = prevY_ = hpS_ = 0.f;
    dcL_.reset(); dcR_.reset(); qHp_.reset();
}

void Gong::flush() {
    for (int i = 0; i < kGongModes; ++i) { y1_[i] = flushDenorm(y1_[i]); y2_[i] = flushDenorm(y2_[i]); }
    e1_ = flushDenorm(e1_); e2_ = flushDenorm(e2_); prevY_ = flushDenorm(prevY_); hpS_ = flushDenorm(hpS_);
}

void Gong::tick(float x, float& l, float& r) {
    // Speaker-gong force factor depends on the plate excursion (Bl(y) non-linearity): the drive is
    // modulated by the plate's own motion -> inharmonic sidebands (harmonics +- mode frequencies) that
    // excite further modes: a bounded energy cascade (|e| <= 1.6 |x|), linear free decay after the note.
    hpS_ += hpC_ * (x - hpS_);          // the coil drives the plate's upper modes more efficiently
    const float xd = x - hpS_;
    const float q = fastTanh(kGongDrive * qHp_.tick(prevY_));
    const float e = xd * (1.f + kGongCouple * (q - 0.6f * q * q));
    const float xin = e - e2_;   // zeros at DC and Nyquist (band-pass resonators)
    e2_ = e1_;
    e1_ = e;
    float al[8] = {}, ar[8] = {};
    for (int i = 0; i < kGongModes; i += 8) {
        for (int j = 0; j < 8; ++j) {
            const int m = i + j;
            const float y = c1_[m] * y1_[m] - c2_[m] * y2_[m] + g_[m] * xin;
            y2_[m] = y1_[m];
            y1_[m] = y;
            al[j] += y * pl_[m];
            ar[j] += y * pr_[m];
        }
    }
    const float sl = ((al[0] + al[1]) + (al[2] + al[3])) + ((al[4] + al[5]) + (al[6] + al[7]));
    const float sr = ((ar[0] + ar[1]) + (ar[2] + ar[3])) + ((ar[4] + ar[5]) + (ar[6] + ar[7]));
    prevY_ = 0.7071f * (sl + sr);
    l += dcL_.tick(sl);
    r += dcR_.tick(sr);
}

// ---------------------------------------------------------------------------
// Palme: 12 sympathetic strings, chromatic from C3
void Palme::prepare(float sr) {
    Rng r(0x9A1E5u);
    c_ = std::exp(-kTwoPi * 6500.f / sr);
    for (int i = 0; i < kStrings; ++i) {
        const float f = 130.8128f * std::exp2((float)i / 12.f) * (1.f + 0.0011f * r.bi());
        const float w = kTwoPi * f / sr;
        // one-pole loop low-pass y = (1-c) x + c y1 : phase delay at f
        const float pd = std::atan2(c_ * std::sin(w), 1.f - c_ * std::cos(w)) / w;
        const float mag = (1.f - c_) / std::sqrt(1.f - 2.f * c_ * std::cos(w) + c_ * c_);
        const float L = sr / f;
        d_[i] = std::max(1.f, L - 1.f - pd);
        const float t60 = 7.5f * std::pow(130.f / f, 0.3f);
        rho_[i] = std::min(0.99995f, std::pow(10.f, -3.f / (t60 * f)) / mag);
        line_[i].init((int)d_[i] + 8);
        const float pan = -0.85f + 1.7f * (float)((i * 5) % kStrings) / (float)(kStrings - 1);
        panGains(pan, pl_[i], pr_[i]);
    }
    gin_ = 0.0042f;
    inBp_.set(Biquad::HighPass, 110.f, 0.7f, 0.f, sr);
    reset();
}

void Palme::reset() {
    for (int i = 0; i < kStrings; ++i) { line_[i].clear(); lp_[i] = 0.f; }
    inBp_.reset();
}

void Palme::tick(float x, float& l, float& r) {
    const float in = inBp_.tick(x) * gin_;
    for (int i = 0; i < kStrings; ++i) {
        const float d = line_[i].readHermite(d_[i]);
        lp_[i] = flushDenorm(d + c_ * (lp_[i] - d));
        const float y = flushDenorm(rho_[i] * lp_[i] + in);
        line_[i].write(y);
        l += y * pl_[i];
        r += y * pr_[i];
    }
}

// ---------------------------------------------------------------------------
namespace {
inline float bell(float f, float fc, float bw) {
    const float x = (f - fc) / bw;
    return 1.f / (1.f + x * x);
}
/// Frequency-dependent weight of timbre t (fixed resonances of the timbre circuits).
inline float timbreWeight(int t, float f) {
    switch (t) {
        case 2: return 0.55f + 1.3f * bell(f, 1250.f, 450.f) + 0.75f * bell(f, 2700.f, 700.f);   // Gambe
        case 3: return 0.40f + 1.5f * bell(f, 1650.f, 520.f) + 0.55f * bell(f, 3100.f, 800.f);   // Nasillard
        default: return 1.f;
    }
}
inline float brillanceCut(float br) { return 600.f * std::exp2(5.2f * br); }
inline float brillanceGain(float f, float fc) {
    const float x = f / fc;
    const float x2 = x * x;
    return 1.f / std::sqrt(1.f + x2 * x2);
}
inline float velCurve(float v) { return std::pow(clampf(v, 0.f, 1.f), 1.25f); }

constexpr float kOutLevel = 0.22f;         // source level before diffuseurs (calibration)
constexpr float kSpringGain = 0.28f;
constexpr float kGongGain = 0.6f;
constexpr float kPalmeGain = 1.6f;

void chk(int got, int want) {
    assert(got == want);
    (void)got;
    (void)want;
}
}  // namespace

}  // namespace ondes

// ===========================================================================
using namespace ondes;

void Ondes::addParams(ParamBuilder& b) {
    b.setSection("Timbres");
    chk(b.f("onde", "Onde", 0.f, 1.f, 1.f), pOnde);
    chk(b.f("creux", "Creux", 0.f, 1.f, 0.15f), pCreux);
    chk(b.f("gambe", "Gambe", 0.f, 1.f, 0.f), pGambe);
    chk(b.f("nasillard", "Nasillard", 0.f, 1.f, 0.f), pNasillard);
    chk(b.f("octaviant", "Octaviant", 0.f, 1.f, 0.f), pOctaviant);
    chk(b.f("souffle", "Souffle", 0.f, 1.f, 0.06f), pSouffle);
    chk(b.f("brillance", "Brillance", 0.f, 1.f, 0.5f), pBrillance);
    b.setSection("Jeu");
    chk(b.choice("mode", "Mode", {"Clavier", "Ruban"}, 1), pMode);
    chk(b.f("ruban", "Ruban", 0.01f, 2.f, 0.18f, 0.4f, "s"), pRuban);
    chk(b.i("octave", "Octave", -2, 2, 0), pOctave);
    b.setSection("Touche");
    chk(b.f("attack", "Attaque", 0.003f, 2.f, 0.06f, 0.35f, "s"), pAttaque);
    chk(b.f("release", "Relâche", 0.01f, 4.f, 0.35f, 0.35f, "s"), pRelache);
    chk(b.f("expression", "Expression", 0.f, 1.f, 1.f), pExpression);
    b.setSection("Vibrato");
    chk(b.f("vibrato", "Vibrato", 0.f, 1.f, 0.3f), pVibrato);
    chk(b.f("vibrate", "Vib. vitesse", 3.f, 9.f, 5.8f, 1.f, "Hz"), pVibVitesse);
    chk(b.f("vibdelay", "Vib. délai", 0.f, 2.f, 0.3f, 0.6f, "s"), pVibDelai);
    chk(b.f("irregular", "Irrégularité", 0.f, 1.f, 0.4f), pIrregularite);
    b.setSection("Diffuseurs");
    chk(b.f("principal", "Principal", 0.f, 1.f, 1.f), pPrincipal);
    chk(b.f("resonance", "Résonance", 0.f, 1.f, 0.25f), pResonance);
    chk(b.f("metal", "Métallique", 0.f, 1.f, 0.f), pMetallique);
    chk(b.f("palme", "Palme", 0.f, 1.f, 0.3f), pPalme);
}

Ondes::Ondes() {
    ParamLayout layout;
    ParamBuilder b(layout, "x.", "T", "S");
    addParams(b);
    for (int i = 0; i < kNumParams && i < layout.size(); ++i) p_[i] = layout.def(i).def;
    buildTables();
    prepare(48000.0, 512);
}

void Ondes::buildTables() {
    std::memset(tabA_, 0, sizeof(tabA_));
    std::memset(tabB_, 0, sizeof(tabB_));
    // 0 Onde: near-pure sine with the faint residue of a heterodyne mixer
    tabB_[0][0] = 1.f;
    tabA_[0][1] = 0.011f;
    tabB_[0][2] = 0.0035f;
    // 1 Creux: peak-limited triangle (odd harmonics only) — Fourier series by DFT
    {
        const int M = 4096;
        std::vector<double> w((size_t)M), cs((size_t)M), sn((size_t)M);
        for (int j = 0; j < M; ++j) {
            const double u = (double)j / M;
            const double tri = (2.0 / kPiD) * std::asin(std::sin(2.0 * kPiD * u));
            w[(size_t)j] = std::tanh(2.4 * tri) / std::tanh(2.4);
            cs[(size_t)j] = std::cos(2.0 * kPiD * u);
            sn[(size_t)j] = std::sin(2.0 * kPiD * u);
        }
        for (int k = 0; k < kMaxHarm; ++k) {
            double a = 0.0, bb = 0.0;
            for (int j = 0; j < M; ++j) {
                const size_t idx = (size_t)(((long long)(k + 1) * j) % M);
                a += w[(size_t)j] * cs[idx];
                bb += w[(size_t)j] * sn[idx];
            }
            tabA_[1][k] = (float)(2.0 * a / M);
            tabB_[1][k] = (float)(2.0 * bb / M);
        }
    }
    // 2 Gambe: Helmholtz (bowed string) sawtooth, all harmonics 1/k
    for (int k = 0; k < kMaxHarm; ++k) {
        const double ph = kPiD * (double)k * (double)(k + 1) / 24.0;   // Schroeder-like phases
        tabA_[2][k] = (float)(std::sin(ph) / (k + 1));
        tabB_[2][k] = (float)(std::cos(ph) / (k + 1));
    }
    // 3 Nasillard: narrow pulse (duty 10 %), DC removed
    {
        const double d = 0.10;
        for (int k = 0; k < kMaxHarm; ++k) {
            const double kk = (double)(k + 1);
            tabA_[3][k] = (float)(std::sin(2.0 * kPiD * kk * d) / (kPiD * kk));
            tabB_[3][k] = (float)((1.0 - std::cos(2.0 * kPiD * kk * d)) / (kPiD * kk));
        }
    }
    // 4 Octaviant: sine + rectified-sine octave series (+ a little odd distortion)
    tabB_[4][0] = 1.f;
    tabB_[4][2] = 0.05f;
    for (int m = 1; 2 * m - 1 < kMaxHarm; ++m)
        tabA_[4][2 * m - 1] = (float)(-1.6 * (4.0 / kPiD) / (4.0 * m * m - 1.0));

    // loudness normalisation at a reference pitch with the default brillance
    const float fRef = 220.f, fc = brillanceCut(0.5f);
    for (int t = 0; t < kTimbres; ++t) {
        double e = 0.0;
        for (int k = 0; k < kMaxHarm && (float)(k + 1) * fRef < 10000.f; ++k) {
            const float f = (float)(k + 1) * fRef;
            const float wgt = timbreWeight(t, f) * brillanceGain(f, fc) / brillanceGain(fRef, fc);
            e += (double)(tabA_[t][k] * tabA_[t][k] + tabB_[t][k] * tabB_[t][k]) * wgt * wgt;
        }
        float n = (float)(1.0 / std::sqrt(std::max(e, 1e-12)));
        if (t == 2) n *= 0.85f;   // bright timbres sound louder at equal RMS
        if (t == 3) n *= 0.6f;    // narrow pulse: very peaky waveform
        tabNorm_[t] = n;
    }
}

void Ondes::prepare(double sampleRate, int maxBlock) {
    (void)maxBlock;
    sr_ = (float)sampleRate;
    invSr_ = 1.f / sr_;
    fLim_ = std::min(0.45f * sr_, 18000.f);
    const float ctlRate = sr_ / (float)kSub;
    nRate_.setup(1.2f, ctlRate, 0x1111u);
    nDepth_.setup(0.9f, ctlRate, 0x2222u);
    nDrift_.setup(0.12f, ctlRate, 0x3333u);
    nTremor_.setup(std::min(9.f, 0.2f * ctlRate), ctlRate, 0x4444u);
    diffA_ = 1.f - std::exp(-1.f / (0.02f * sr_));
    exprA_ = 1.f - std::exp(-1.f / (0.015f * sr_));

    pEq_[0].set(Biquad::HighPass, 70.f, 0.71f, 0.f, sr_);
    pEq_[1].set(Biquad::Peak, 180.f, 0.9f, 1.5f, sr_);
    pEq_[2].set(Biquad::Peak, 2600.f, 1.4f, 2.5f, sr_);
    pEq_[3].set(Biquad::LowPass, 8000.f, 0.75f, 0.f, sr_);
    pDc_.prepare(sr_, 8.f);
    rEq_[0].set(Biquad::HighPass, 110.f, 0.71f, 0.f, sr_);
    rEq_[1].set(Biquad::LowPass, 5500.f, 0.71f, 0.f, sr_);
    mEq_[0].set(Biquad::HighPass, 220.f, 0.71f, 0.f, sr_);
    mEq_[1].set(Biquad::Peak, 3400.f, 2.f, 5.f, sr_);

    springs_.prepare(sr_);
    gong_.prepare(sr_);
    palme_.prepare(sr_);
    reset();
}

void Ondes::reset() {
    std::memset(ca_, 0, sizeof(ca_));
    std::memset(cb_, 0, sizeof(cb_));
    std::memset(da_, 0, sizeof(da_));
    std::memset(db_, 0, sizeof(db_));
    std::memset(ta_, 0, sizeof(ta_));
    std::memset(tb_, 0, sizeof(tb_));
    nHarm_ = nTarget_ = 0;
    phase_ = 0.0;
    inc_ = incStart_ = incEnd_ = 0.f;
    nStack_ = 0;
    keyDown_ = false;
    pitchInit_ = false;
    glideV_ = 0.f;
    intensity_ = env1_ = env2_ = 0.f;
    vibPh_ = vibTime_ = vibOnset_ = 0.f;
    vibLegatoDip_ = vibCycDepth_ = vibCycRate_ = vibDepthS_ = vibRateS_ = 1.f;
    nRate_.reset(); nDepth_.reset(); nDrift_.reset(); nTremor_.reset();
    for (int t = 0; t < kTimbres; ++t) lvl_[t] = p_[t];
    lvlS_ = p_[pSouffle];
    brill_ = p_[pBrillance];
    for (int d = 0; d < 4; ++d) { diffT_[d] = diffS_[d] = p_[pPrincipal + d]; diffActive_[d] = true; }
    exprS_ = p_[pExpression];
    sv1_.reset(); sv2_.reset(); souffleLp_.reset();
    for (auto& q : pEq_) q.reset();
    for (auto& q : rEq_) q.reset();
    for (auto& q : mEq_) q.reset();
    pDc_.reset();
    clearDiffuseurs();
    quietSamples_ = 0;
    silent_ = true;
}

void Ondes::clearDiffuseurs() {
    springs_.reset();
    gong_.reset();
    palme_.reset();
}

void Ondes::setParams(const float* p) {
    for (int i = 0; i < kNumParams; ++i) p_[i] = p[i];
    for (int d = 0; d < 4; ++d) diffT_[d] = clampf(p_[pPrincipal + d], 0.f, 1.f);
}

// ---------------------------------------------------------------------------
void Ondes::startNote(float note, float vel, bool legato) {
    const bool ruban = (int)p_[pMode] == kRubanMode;
    targetNote_ = note;
    intensity_ = velCurve(vel);
    const bool sounding = env2_ > 0.02f;
    if (!pitchInit_ || (!legato && !(ruban && sounding))) {
        glideX_ = note + 12.f * p_[pOctave];
        glideV_ = 0.f;
        pitchInit_ = true;
    }
    if (!legato) {
        if (!sounding) {
            vibTime_ = 0.f;
            vibPh_ = 0.f;
            vibLegatoDip_ = 1.f;
        } else {
            vibLegatoDip_ = std::min(vibLegatoDip_, 0.5f);
        }
    } else {
        vibLegatoDip_ = std::min(vibLegatoDip_, 0.45f);
    }
    keyDown_ = true;
    silent_ = false;
    quietSamples_ = 0;
}

void Ondes::noteOn(float note, float velocity) {
    // remove an identical held note, then push on top
    int j = 0;
    for (int i = 0; i < nStack_; ++i)
        if (stackNote_[i] != note) { stackNote_[j] = stackNote_[i]; stackVel_[j] = stackVel_[i]; ++j; }
    nStack_ = j;
    const bool legato = nStack_ > 0;
    if (nStack_ == kStack) {   // drop the oldest
        for (int i = 1; i < kStack; ++i) { stackNote_[i - 1] = stackNote_[i]; stackVel_[i - 1] = stackVel_[i]; }
        --nStack_;
    }
    stackNote_[nStack_] = note;
    stackVel_[nStack_] = velocity;
    ++nStack_;
    startNote(note, velocity, legato);
}

void Ondes::noteOff(float note) {
    int idx = -1;
    for (int i = nStack_ - 1; i >= 0; --i)
        if (stackNote_[i] == note) { idx = i; break; }
    if (idx < 0) return;
    const bool wasTop = idx == nStack_ - 1;
    for (int i = idx + 1; i < nStack_; ++i) { stackNote_[i - 1] = stackNote_[i]; stackVel_[i - 1] = stackVel_[i]; }
    --nStack_;
    if (nStack_ == 0) {
        keyDown_ = false;
    } else if (wasTop) {
        targetNote_ = stackNote_[nStack_ - 1];
        intensity_ = velCurve(stackVel_[nStack_ - 1]);
        vibLegatoDip_ = std::min(vibLegatoDip_, 0.6f);
    }
}

void Ondes::allNotesOff(bool hard) {
    nStack_ = 0;
    keyDown_ = false;
    if (hard) {
        env1_ = env2_ = 0.f;
        std::memset(ca_, 0, sizeof(ca_));
        std::memset(cb_, 0, sizeof(cb_));
        std::memset(ta_, 0, sizeof(ta_));
        std::memset(tb_, 0, sizeof(tb_));
        nHarm_ = 0;
        sv1_.reset(); sv2_.reset(); souffleLp_.reset();
        for (auto& q : pEq_) q.reset();
        for (auto& q : rEq_) q.reset();
        for (auto& q : mEq_) q.reset();
        clearDiffuseurs();
        silent_ = true;
    }
}

bool Ondes::isSilent() const { return silent_; }

// ---------------------------------------------------------------------------
void Ondes::controlUpdate(int n) {
    const float dt = (float)n * invSr_;
    // --- parameter smoothing (control rate)
    const float aL = 1.f - std::exp(-dt / 0.025f);
    for (int t = 0; t < kTimbres; ++t) lvl_[t] += aL * (clampf(p_[t], 0.f, 1.f) - lvl_[t]);
    lvlS_ += aL * (clampf(p_[pSouffle], 0.f, 1.f) - lvlS_);
    brill_ += aL * (clampf(p_[pBrillance], 0.f, 1.f) - brill_);

    // --- pitch: 2nd-order finger follower (constant settling time whatever the interval)
    const bool ruban = (int)p_[pMode] == kRubanMode;
    const float tgt = targetNote_ + 12.f * clampf(p_[pOctave], -2.f, 2.f);
    const float T = ruban ? clampf(p_[pRuban], 0.005f, 4.f) : 0.004f;
    const float w = 6.5f / T, zeta = 0.92f;   // ~1 % settling in T, overshoot < 0.1 %
    const int steps = std::max(1, (int)std::ceil(w * dt / 0.25f));
    const float h = dt / (float)steps;
    for (int s = 0; s < steps; ++s) {
        glideV_ += h * (w * w * (tgt - glideX_) - 2.f * zeta * w * glideV_);
        glideX_ += h * glideV_;
    }

    // --- vibrato (finger): delayed onset, rate/depth wander, per-cycle scatter, slight asymmetry
    const float irr = clampf(p_[pIrregularite], 0.f, 1.f);
    const float delay = clampf(p_[pVibDelai], 0.f, 4.f);
    vibTime_ += dt;
    const float fade = 0.25f + 0.5f * delay;
    float on = (vibTime_ - delay) / fade;
    on = clampf(on, 0.f, 1.f);
    on = on * on * (3.f - 2.f * on);
    vibLegatoDip_ += (1.f - vibLegatoDip_) * (1.f - std::exp(-dt / 0.3f));
    const float rate = clampf(p_[pVibVitesse], 0.5f, 15.f);
    const float cyc = 1.f - std::exp(-dt * rate * 2.f);
    vibDepthS_ += cyc * (vibCycDepth_ - vibDepthS_);
    vibRateS_ += cyc * (vibCycRate_ - vibRateS_);
    const float rNow = rate * vibRateS_ * (1.f + irr * 0.05f * nRate_.tick());
    vibPh_ += rNow * dt;
    if (vibPh_ >= 1.f) {
        vibPh_ -= std::floor(vibPh_);
        vibCycDepth_ = clampf(1.f + irr * 0.30f * rng_.gauss(), 0.4f, 1.6f);
        vibCycRate_ = clampf(1.f + irr * 0.10f * rng_.gauss(), 0.75f, 1.25f);
    }
    const float ph = kTwoPi * vibPh_;
    const float wave = std::sin(ph) + irr * 0.1f * std::sin(2.f * ph + 0.9f);
    const float depth = 80.f * clampf(p_[pVibrato], 0.f, 1.f) * on * vibLegatoDip_ * vibDepthS_ *
                        (1.f + irr * 0.12f * nDepth_.tick());
    const float tremor = irr * 1.2f * nTremor_.tick();
    const float drift = (0.3f + 0.8f * irr) * nDrift_.tick();
    const float pitch = glideX_ + (depth * wave + tremor + drift) * 0.01f;
    f0_ = clampf(midiToHz(pitch), 8.f, 0.45f * sr_);
    incStart_ = inc_;
    incEnd_ = f0_ * invSr_;
    if (!pitchInit_) incStart_ = incEnd_;

    // --- additive targets
    float L[kTimbres];
    double sumSq = (double)lvlS_ * lvlS_;
    for (int t = 0; t < kTimbres; ++t) sumSq += (double)lvl_[t] * lvl_[t];
    const float gMix = 1.f / std::max(1.f, (float)std::sqrt(sumSq));
    for (int t = 0; t < kTimbres; ++t) L[t] = lvl_[t] * tabNorm_[t] * gMix;
    const float fc = brillanceCut(brill_);
    const float invB0 = 1.f / brillanceGain(f0_, fc);
    const int N = std::min(kMaxHarm, std::max(0, (int)(fLim_ / f0_)));
    const float aaStart = 0.75f * fLim_, invAaW = 1.f / (0.25f * fLim_);
    for (int k = 0; k < N; ++k) {
        const float f = (float)(k + 1) * f0_;
        float wgt = (k == 0) ? 1.f : brillanceGain(f, fc) * invB0;
        if (f > aaStart) {
            const float c = std::cos(0.5f * kPi * clampf((f - aaStart) * invAaW, 0.f, 1.f));
            wgt *= c * c;
        }
        float A = 0.f, B = 0.f;
        for (int t = 0; t < kTimbres; ++t) {
            if (L[t] <= 0.f) continue;
            const float g = L[t] * timbreWeight(t, f);
            A += g * tabA_[t][k];
            B += g * tabB_[t][k];
        }
        ta_[k] = A * wgt;
        tb_[k] = B * wgt;
    }
    for (int k = N; k < nHarm_; ++k) ta_[k] = tb_[k] = 0.f;
    int nProc = std::max(N, nHarm_);
    nProc = std::min(kMaxHarm, (nProc + 3) & ~3);
    const float invN = 1.f / (float)n;
    for (int k = 0; k < nProc; ++k) {
        da_[k] = (ta_[k] - ca_[k]) * invN;
        db_[k] = (tb_[k] - cb_[k]) * invN;
    }
    nHarm_ = nProc;
    nTarget_ = N;

    // --- souffle: band-passes on f0 and 2 f0, gains normalised for constant noise power
    const float q1 = 7.f, q2 = 5.f;
    const float f1 = std::min(f0_, 0.4f * sr_), f2 = std::min(2.f * f0_, 0.4f * sr_);
    sv1_.set(f1, q1, sr_);
    sv2_.set(f2, q2, sr_);
    const float var1 = (1.f / 3.f) * kPi * (f1 / q1) * invSr_;
    const float var2 = (1.f / 3.f) * kPi * (f2 / q2) * invSr_;
    souffleG1_ = 0.40f / (q1 * std::sqrt(var1)) * lvlS_ * gMix;
    souffleG2_ = 0.20f / (q2 * std::sqrt(var2)) * lvlS_ * gMix;
    souffleLp_.setCutoff(std::max(1.5f * f0_, fc), sr_);
}

// ---------------------------------------------------------------------------
void Ondes::process(float* outL, float* outR, int numSamples) {
    if (silent_ && !keyDown_) return;
    const float aAtt = 1.f - std::exp(-3.9f / (clampf(p_[pAttaque], 0.001f, 10.f) * sr_));
    const float aRel = 1.f - std::exp(-3.9f / (clampf(p_[pRelache], 0.003f, 20.f) * sr_));
    int pos = 0;
    while (pos < numSamples) {
        const int n = std::min(kSub, numSamples - pos);
        controlUpdate(n);
        const float dInc = (incEnd_ - incStart_) / (float)n;
        float inc = incStart_;
        const int nH = nHarm_;
        // several diffuseurs at once: keep the overall loudness roughly constant
        const float dSum = diffS_[0] + diffS_[1] + diffS_[2] + diffS_[3];
        const float gD = dSum > 1.f ? 1.f / std::sqrt(dSum) : 1.f;
        // --- additive oscillator, vectorised across the samples of the sub-block:
        //     z_k[i] = z_1[i]^k by recurrence over k (serial in k, independent across i)
        alignas(16) float z1r[kSub], z1i[kSub], zr[kSub], zi[kSub], acc[kSub], ramp[kSub];
        for (int i = 0; i < kSub; ++i) {
            if (i < n) {
                inc += dInc;
                phase_ += (double)inc;
                if (phase_ >= 1.0) phase_ -= 1.0;
            }
            const float th = kTwoPi * (float)phase_;
            z1r[i] = zr[i] = std::cos(th);
            z1i[i] = zi[i] = std::sin(th);
            acc[i] = 0.f;
            ramp[i] = (float)i;
        }
        for (int k = 0; k < nH; ++k) {
            const float a0 = ca_[k], b0 = cb_[k], dA = da_[k], dB = db_[k];
            for (int i = 0; i < kSub; ++i) {
                acc[i] += (a0 + ramp[i] * dA) * zr[i] + (b0 + ramp[i] * dB) * zi[i];
                const float t = zr[i] * z1r[i] - zi[i] * z1i[i];
                zi[i] = zr[i] * z1i[i] + zi[i] * z1r[i];
                zr[i] = t;
            }
        }
        for (int i = 0; i < n; ++i) {
            float src = acc[i];

            // souffle
            const float nz = noise_.bi();
            const float b1 = sv1_.tick(nz).bp, b2 = sv2_.tick(nz).bp;
            src += souffleLp_.lp(souffleG1_ * b1 + souffleG2_ * b2);

            // touche
            exprS_ += exprA_ * (clampf(p_[pExpression], 0.f, 1.f) - exprS_);
            const float target = keyDown_ ? intensity_ * exprS_ * (0.35f + 0.65f * exprS_) : 0.f;
            const float a = (keyDown_ && target >= env1_) ? aAtt : aRel;
            env1_ += a * (target - env1_);
            env2_ += a * (env1_ - env2_);
            env1_ = flushDenorm(env1_);
            env2_ = flushDenorm(env2_);
            src *= env2_ * kOutLevel;

            // diffuseurs
            float l = 0.f, r = 0.f;
            for (int d = 0; d < 4; ++d) diffS_[d] += diffA_ * (diffT_[d] - diffS_[d]);
            if (diffActive_[0]) {
                float y = src;
                for (auto& q : pEq_) y = q.tick(y);
                y = pDc_.tick(fastTanh(1.3f * y) * (1.f / 1.3f));
                l += y * diffS_[0];
                r += y * diffS_[0];
            }
            if (diffActive_[1]) {
                const float dir = rEq_[1].tick(rEq_[0].tick(src)) * 0.6f;
                float sl = 0.f, sr = 0.f;
                springs_.tick(src, sl, sr);
                l += diffS_[1] * (dir + kSpringGain * sl);
                r += diffS_[1] * (dir + kSpringGain * sr);
            }
            if (diffActive_[2]) {
                const float dir = mEq_[1].tick(mEq_[0].tick(src)) * 0.3f;
                float gl = 0.f, gr = 0.f;
                gong_.tick(src, gl, gr);
                l += diffS_[2] * (dir + kGongGain * gl);
                r += diffS_[2] * (dir + kGongGain * gr);
            }
            if (diffActive_[3]) {
                float pl = 0.f, pr = 0.f;
                palme_.tick(src, pl, pr);
                const float dir = 0.45f * src;
                l += diffS_[3] * (dir + kPalmeGain * pl);
                r += diffS_[3] * (dir + kPalmeGain * pr);
            }
            l *= gD;
            r *= gD;
            outL[pos + i] += l;
            outR[pos + i] += r;
            if (std::fabs(l) > 3e-6f || std::fabs(r) > 3e-6f) quietSamples_ = 0;
            else ++quietSamples_;
        }
        for (int k = 0; k < nH; ++k) { ca_[k] = ta_[k]; cb_[k] = tb_[k]; }
        nHarm_ = std::min(kMaxHarm, (nTarget_ + 3) & ~3);   // entries above the target are now zero
        inc_ = incEnd_;
        // diffuseur activity: stop (and clear) a diffuseur once its level has faded to zero
        for (int d = 0; d < 4; ++d) {
            const bool want = diffT_[d] > 0.f || diffS_[d] > 1e-5f;
            if (!want && diffActive_[d]) {
                diffS_[d] = 0.f;
                if (d == 1) springs_.reset();
                if (d == 2) gong_.reset();
                if (d == 3) palme_.reset();
            }
            diffActive_[d] = want;
        }
        pos += n;
    }
    gong_.flush();
    if (!keyDown_ && env2_ < 1e-6f && quietSamples_ > (int)(0.35f * sr_)) {
        silent_ = true;
        env1_ = env2_ = 0.f;
        clearDiffuseurs();
    }
}

}  // namespace pnb
