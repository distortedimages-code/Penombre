// Penombre — "Feutre" : piano feutré (synthèse modale). See FeltPiano.h.
#include "FeltPiano.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace pnb {
namespace feutre {
namespace {

constexpr float kLn1000 = 6.907755f;  // amplitude decay exponent for 60 dB

inline uint32_t hash32(uint32_t x) {
    x ^= x >> 16; x *= 0x7feb352du;
    x ^= x >> 15; x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}
inline float hashUni(uint32_t x) { return (float)(hash32(x) >> 8) * (1.f / 16777216.f); }

struct Pt { float x, y; };
/// Piecewise-linear interpolation in a sorted table (clamped at the ends).
template <int N>
inline float interp(const Pt (&t)[N], float x) {
    if (x <= t[0].x) return t[0].y;
    for (int i = 1; i < N; ++i)
        if (x < t[i].x) {
            const float u = (x - t[i - 1].x) / (t[i].x - t[i - 1].x);
            return t[i - 1].y + (t[i].y - t[i - 1].y) * u;
        }
    return t[N - 1].y;
}

// log10(B) inharmonicity curves (wound bass strings -> minimum in the tenor -> rising treble).
const Pt kLogBUpright[] = {{21, -2.95f}, {28, -3.25f}, {36, -3.55f}, {45, -3.75f}, {52, -3.70f},
                           {60, -3.45f}, {72, -3.00f}, {84, -2.55f}, {96, -2.10f}, {108, -1.65f}};
const Pt kLogBGrand[] = {{21, -3.50f}, {28, -3.75f}, {36, -3.95f}, {45, -4.05f}, {52, -3.95f},
                         {60, -3.65f}, {72, -3.20f}, {84, -2.75f}, {96, -2.30f}, {108, -1.85f}};
// Nominal T60 (s) of the fundamental (before the prompt/aftersound split).
const Pt kLogT60[] = {{21, 1.380f}, {36, 1.300f}, {48, 1.230f}, {60, 1.100f},
                      {72, 0.920f}, {84, 0.680f}, {96, 0.400f}, {108, 0.050f}};
// Peak-level voicing correction (dB) measured on the normalised model (flat -12 dBFS at velocity 0.8).
const Pt kLevelCorr[] = {{21, -0.4f}, {27, -0.2f}, {33, 0.8f}, {39, 2.0f}, {45, 2.6f}, {51, 4.4f}, {57, 6.4f},
                         {63, 7.3f}, {69, 7.2f}, {75, 7.2f}, {81, 7.6f}, {87, 8.2f}, {99, 8.5f}, {108, 8.6f}};
// Hammer contact time (ms) at mezzo-forte for a medium hammer, no felt.
const Pt kLogTc[] = {{21, 0.623f}, {36, 0.531f}, {48, 0.431f}, {60, 0.322f},
                     {72, 0.176f}, {84, 0.000f}, {96, -0.187f}, {108, -0.377f}};

struct ModelDef {
    float feltScale;  // how much the "Feutre" parameter acts (0 = no felt rail)
    bool grand;
    float t60;        // decay scaling
    float tc;         // hammer contact scaling
    float hScale;     // hammer non-linearity (sharp force peak) scaling
    float hfDamp;     // string high-frequency loss corner scaling
    float thump, feltNoise, clack, dthud;
    float erTime, erLevel, erLp;
    float radCorner;  // soundboard radiation corner (Hz)
    float trim;       // level trim
};
const ModelDef kModels[FeltPiano::kNumModels] = {
    // Feutre droit
    {1.00f, false, 0.85f, 1.00f, 1.00f, 1.00f, 1.00f, 1.00f, 1.00f, 1.00f, 1.00f, 1.00f, 3400.f, 95.f, 1.00f},
    // Feutre épais
    {1.75f, false, 0.78f, 1.00f, 0.85f, 0.80f, 1.10f, 1.25f, 1.00f, 1.00f, 1.00f, 1.00f, 2900.f, 95.f, 1.00f},
    // Droit (no felt)
    {0.00f, false, 0.85f, 1.00f, 1.00f, 1.00f, 0.90f, 0.75f, 1.00f, 1.00f, 1.00f, 1.00f, 4200.f, 95.f, 0.94f},
    // Queue (grand)
    {0.00f, true, 1.25f, 0.90f, 1.10f, 1.15f, 0.55f, 0.80f, 0.80f, 0.75f, 1.55f, 0.85f, 5200.f, 70.f, 0.94f},
};

struct BodyMode { float f, q, g; };
const BodyMode kBodyUpright[kBodyModes] = {
    {58, 9, 1.00f},  {82, 10, 0.90f}, {104, 12, 0.80f}, {127, 10, 0.90f}, {163, 14, 0.70f}, {197, 12, 0.75f},
    {236, 16, 0.60f}, {281, 14, 0.60f}, {331, 18, 0.50f}, {387, 16, 0.45f}, {446, 20, 0.40f}, {506, 18, 0.35f},
    {571, 22, 0.30f}, {642, 20, 0.25f}, {118, 30, 0.35f}, {310, 30, 0.30f}};
const BodyMode kBodyGrand[kBodyModes] = {
    {45, 8, 1.00f},  {66, 9, 0.90f},  {88, 11, 0.85f}, {112, 10, 0.80f}, {141, 13, 0.70f}, {173, 12, 0.70f},
    {211, 15, 0.60f}, {256, 14, 0.55f}, {306, 17, 0.50f}, {361, 16, 0.45f}, {426, 19, 0.40f}, {496, 18, 0.35f},
    {581, 22, 0.30f}, {688, 21, 0.25f}, {97, 28, 0.35f},  {233, 28, 0.30f}};

const float kErTapsL[6] = {3.1f, 5.3f, 8.9f, 12.7f, 17.3f, 23.9f};
const float kErTapsR[6] = {3.7f, 6.2f, 9.8f, 13.9f, 19.1f, 24.6f};
const float kErGainsL[6] = {0.55f, -0.46f, 0.38f, -0.31f, 0.25f, -0.19f};
const float kErGainsR[6] = {-0.52f, 0.45f, -0.39f, 0.30f, -0.24f, 0.18f};

// Magnitude envelope of the spectrum of a unit-area raised-cosine force pulse of width T, u = f*T.
// Exact low-order behaviour (1 - 0.645 u^2), -6 dB near u = 1, then the u^-3 side-lobe envelope
// without the deterministic nulls (the real felt non-linearity and hammer width smear them).
inline float rcEnv(float u) {
    const float u2 = u * u;
    return 1.f / std::sqrt(1.f + 1.29f * u2 + 2.2f * u2 * u2 * u2);
}

constexpr float kCal = 0.95f;    // global calibration (peak about -12.5 dBFS at velocity 0.8)
constexpr float kNarrow = 0.28f; // width of the sharp force peak relative to the contact time
constexpr float kTauDiv = 8.2f;  // gamma drive time constant = Tc / 8.2 (same -6 dB point)

}  // namespace

void Burst::trigger(float sr, float freq, float q, float lpHz, int shp, float attackMs, float decayMs, float g,
                    float delayMs) {
    shape = shp;
    f1.set(freq, q, sr);
    k1 = f1.k;
    if (shp == 1) f2.set(lpHz, 0.6f, sr);
    if (!active) { f1.reset(); f2.reset(); env = 0.f; }
    attLeft = std::max(1, (int)(attackMs * 0.001f * sr));
    att = (1.f - env) / (float)attLeft;
    dec = std::exp(-kLn1000 / std::max(1.f, decayMs * 0.001f * sr));
    gain = g * std::sqrt(sr / 48000.f);  // keep band-limited noise level independent of the rate
    delay = std::max(0, (int)(delayMs * 0.001f * sr));
    active = true;
}

}  // namespace feutre

using namespace feutre;

// ---------------------------------------------------------------------------------------------
void FeltPiano::addParams(ParamBuilder& b) {
    b.setSection("Piano");
    const int m = b.choice("model", "Modèle", {"Feutre droit", "Feutre épais", "Droit", "Queue"}, 0);
    b.setSection("Marteau");
    const int fe = b.f("felt", "Feutre", 0.f, 1.f, 0.6f);
    const int ha = b.f("hardness", "Dureté", 0.f, 1.f, 0.45f);
    const int vt = b.f("velotimbre", "Vélo→timbre", 0.f, 1.f, 0.6f);
    const int br = b.f("bright", "Brillance", -1.f, 1.f, 0.f);
    b.setSection("Cordes");
    const int de = b.f("detune", "Désaccord", 0.f, 8.f, 1.2f, 0.6f, "ct");
    const int st = b.f("stretch", "Étirement", 0.f, 1.f, 0.5f);
    const int su = b.f("sustain", "Sustain", 0.25f, 3.f, 1.f, 0.53f, "x");
    const int da = b.f("damper", "Étouffoir", 0.f, 1.f, 0.6f);
    const int pe = b.toggle("pedal", "Pédale", false);
    const int re = b.f("resonance", "Résonance", 0.f, 1.f, 0.4f);
    b.setSection("Prise");
    const int me = b.f("mech", "Mécanique", 0.f, 1.f, 0.5f);
    const int bo = b.f("body", "Caisse", 0.f, 1.f, 0.5f);
    const int wi = b.f("width", "Largeur", 0.f, 1.f, 0.6f);
    const int pr = b.f("proximity", "Proximité", 0.f, 1.f, 0.7f);
    b.setSection("Jeu");
    const int vo = b.i("voices", "Voix", 1, kMaxVoices, 10);
    (void)m; (void)fe; (void)ha; (void)vt; (void)br; (void)de; (void)st; (void)su; (void)da; (void)pe;
    (void)re; (void)me; (void)bo; (void)wi; (void)pr; (void)vo;
}
static_assert(FeltPiano::kNumParams == 16, "parameter count");

FeltPiano::FeltPiano() {
    std::memset(bRe_, 0, sizeof(bRe_)); std::memset(bIm_, 0, sizeof(bIm_));
    std::memset(bCr_, 0, sizeof(bCr_)); std::memset(bCi_, 0, sizeof(bCi_));
    std::memset(bIn_, 0, sizeof(bIn_)); std::memset(bOut_, 0, sizeof(bOut_));
    std::memset(sRe_, 0, sizeof(sRe_)); std::memset(sIm_, 0, sizeof(sIm_));
    std::memset(sCr_, 0, sizeof(sCr_)); std::memset(sCi_, 0, sizeof(sCi_));
    std::memset(sIn_, 0, sizeof(sIn_)); std::memset(sPl_, 0, sizeof(sPl_)); std::memset(sPr_, 0, sizeof(sPr_));
    std::memset(sCw_, 0, sizeof(sCw_)); std::memset(sSw_, 0, sizeof(sSw_));
    std::memset(sANat_, 0, sizeof(sANat_)); std::memset(sADamp_, 0, sizeof(sADamp_));
    std::memset(sNote_, 0, sizeof(sNote_));
    for (int i = 0; i < 6; ++i) { erTapL_[i] = erTapR_[i] = 1.f; erGainL_[i] = erGainR_[i] = 0.f; }
}

void FeltPiano::prepare(double sampleRate, int maxBlock) {
    (void)maxBlock;
    sr_ = (float)sampleRate;
    maxPartials_ = quality_ <= 0 ? 32 : kMaxPartials;
    voices_.assign(kPool, Voice());
    const int erMax = (int)(0.045f * sr_) + 8;
    erLine_.init(erMax);
    const int apMax = (int)(0.006f * sr_) + 8;
    apL1_.init(apMax); apL2_.init(apMax); apR1_.init(apMax); apR2_.init(apMax);
    dcL_.prepare(sr_, 8.f); dcR_.prepare(sr_, 8.f);
    gBody_.setTime(0.03f, sr_); gEr_.setTime(0.03f, sr_); gSymp_.setTime(0.03f, sr_); gWidth_.setTime(0.05f, sr_);
    bodyModel_ = -1; erModel_ = -1; toneProx_ = -1.f; sympStretchKey_ = -1.f;
    rebuildBody();
    rebuildSymp();
    updateTone();
    reset();
}

void FeltPiano::reset() {
    for (auto& v : voices_) {
        v.active = false; v.held = false; v.fading = false;
        v.nRes = v.nPad = 0;
        v.excPos = v.excLen = 0;
        v.thump.active = v.felt.active = v.clack.active = v.dthud.active = false;
    }
    std::memset(bRe_, 0, sizeof(bRe_)); std::memset(bIm_, 0, sizeof(bIm_));
    std::memset(sRe_, 0, sizeof(sRe_)); std::memset(sIm_, 0, sizeof(sIm_));
    sympEnergy_ = 0.f;
    erLine_.clear(); apL1_.clear(); apL2_.clear(); apR1_.clear(); apR2_.clear();
    erLpL_.reset(); erLpR_.reset();
    shelfL_.reset(); shelfR_.reset(); lowL_.reset(); lowR_.reset();
    dcL_.reset(); dcR_.reset();
    pedThump_.active = pedSwish_.active = false;
    pedalAmt_ = pedal_ ? 1.f : 0.f;
    pedalApplied_ = -1.f;
}

// ---------------------------------------------------------------------------------------------
float FeltPiano::stretchCents(float note) const {
    // Railsback-like curve: flat bass, sharp treble (amount 1 = about -30 / +35 cents at A0 / C8).
    const float d = note - 69.f;
    if (d < 0.f) { const float u = d / 48.f; return -30.f * u * u; }
    const float u = d / 39.f;
    return 35.f * u * u;
}

float FeltPiano::expectedFundamental(float note) const {
    return midiToHz(note) * std::exp2(stretch_ * stretchCents(note) * (1.f / 1200.f));
}

float FeltPiano::inharmonicity(float note) const {
    const ModelDef& md = kModels[model_];
    return std::pow(10.f, md.grand ? interp(kLogBGrand, note) : interp(kLogBUpright, note));
}

float FeltPiano::t60Fund(float note) const {
    return std::pow(10.f, interp(kLogT60, note)) * kModels[model_].t60 * sustain_;
}

void FeltPiano::pulseShape(float note, float vel, float& tcMs, float& h) const {
    const ModelDef& md = kModels[model_];
    const float feltEff = felt_ * md.feltScale;
    float tc = std::pow(10.f, interp(kLogTc, note)) * md.tc;
    tc *= std::exp2((0.5f - hardness_) * 1.6f);
    const float gamma = 0.12f + 0.45f * veloTimbre_;
    tc *= std::pow(std::max(vel, 0.02f) / 0.6f, -gamma);
    tc *= 1.f + 1.6f * feltEff;
    // the string's reflected wave throws the hammer off: soft limit around 1.5 fundamental periods
    const float per = 1000.f / std::max(8.f, expectedFundamental(note));
    tc = tc / std::sqrt(1.f + (tc / (1.5f * per)) * (tc / (1.5f * per)));
    tcMs = clampf(tc, 0.1f, 16.f);
    // Non-linear felt stiffening: louder strikes produce a sharper force peak -> brighter.
    h = (0.015f + 0.30f * veloTimbre_ * vel * vel) * (0.6f + 0.8f * hardness_) * md.hScale;
    h *= 1.f - 0.7f * std::min(feltEff, 1.f);
    h = clampf(h, 0.f, 0.6f);
}

float FeltPiano::contactTimeMs(float note, float vel) const {
    float tc, h;
    pulseShape(note, vel, tc, h);
    return tc;
}

int FeltPiano::activeVoices() const {
    int n = 0;
    for (const auto& v : voices_) n += v.active ? 1 : 0;
    return n;
}
int FeltPiano::activeResonators() const {
    int n = 0;
    for (const auto& v : voices_) if (v.active) n += v.nRes;
    return n;
}

// ---------------------------------------------------------------------------------------------
void FeltPiano::setParams(const float* p) {
    const int model = (int)clampf(p[kModel], 0.f, (float)(kNumModels - 1));
    felt_ = clampf(p[kFelt], 0.f, 1.f);
    hardness_ = clampf(p[kHardness], 0.f, 1.f);
    veloTimbre_ = clampf(p[kVeloTimbre], 0.f, 1.f);
    bright_ = clampf(p[kBright], -1.f, 1.f);
    detune_ = clampf(p[kDetune], 0.f, 8.f);
    const float stretch = clampf(p[kStretch], 0.f, 1.f);
    sustain_ = clampf(p[kSustain], 0.25f, 3.f);
    damper_ = clampf(p[kDamper], 0.f, 1.f);
    const bool pedal = p[kPedal] >= 0.5f;
    resonance_ = clampf(p[kResonance], 0.f, 1.f);
    mech_ = clampf(p[kMech], 0.f, 1.f);
    body_ = clampf(p[kBody], 0.f, 1.f);
    width_ = clampf(p[kWidth], 0.f, 1.f);
    proximity_ = clampf(p[kProximity], 0.f, 1.f);
    numVoices_ = (int)clampf(p[kVoices], 1.f, (float)kMaxVoices);
    maxPartials_ = quality_ <= 0 ? 32 : kMaxPartials;

    const bool modelChanged = model != model_;
    model_ = model;
    if (modelChanged || bodyModel_ < 0) rebuildBody();
    if (modelChanged || std::fabs(stretch - stretch_) > 1e-4f || sympStretchKey_ < 0.f) {
        stretch_ = stretch;
        rebuildSymp();
    }
    if (std::fabs(proximity_ - toneProx_) > 0.002f) updateTone();

    if (pedal != pedal_) {
        if (paramsSeen_) triggerPedalNoise(pedal);
        pedal_ = pedal;
        for (auto& v : voices_) {
            if (!v.active || v.fading) continue;
            if (pedal) v.dampTarget = 0.f;
            else if (!v.held && v.hasDamper) v.dampTarget = 1.f;
        }
    }
    paramsSeen_ = true;
}

void FeltPiano::rebuildBody() {
    const ModelDef& md = kModels[model_];
    const BodyMode* bm = md.grand ? kBodyGrand : kBodyUpright;
    for (int i = 0; i < kBodyModes; ++i) {
        const float f = std::min(bm[i].f, 0.45f * sr_);
        const float a = kPi * f / bm[i].q;  // amplitude decay rate (1/s)
        const float rad = std::exp(-a / sr_);
        const float w = kTwoPi * f / sr_;
        bCr_[i] = rad * std::cos(w);
        bCi_[i] = rad * std::sin(w);
        bIn_[i] = 2.f * (1.f - rad) * bm[i].g;
        bOut_[i] = 1.f;
    }
    // early reflections
    for (int i = 0; i < 6; ++i) {
        erTapL_[i] = kErTapsL[i] * md.erTime * 0.001f * sr_;
        erTapR_[i] = kErTapsR[i] * md.erTime * 0.001f * sr_;
        erGainL_[i] = kErGainsL[i];
        erGainR_[i] = kErGainsR[i];
    }
    const float apMs[4] = {1.31f, 3.07f, 1.73f, 2.61f};
    for (int i = 0; i < 4; ++i) apLen_[i] = std::max(1, (int)(apMs[i] * md.erTime * 0.001f * sr_));
    erLpL_.setCutoff(md.erLp, sr_);
    erLpR_.setCutoff(md.erLp * 0.92f, sr_);
    bodyModel_ = model_;
    erModel_ = model_;
}

void FeltPiano::rebuildSymp() {
    numUndampedSymp_ = 0;
    for (int k = 0; k < kSymp; ++k) {
        const float note = 108.f - (float)k;
        sNote_[k] = note;
        const float f = expectedFundamental(note);
        const bool ok = f < 0.45f * sr_;
        const float w = kTwoPi * std::min(f, 0.45f * sr_) / sr_;
        sCw_[k] = std::cos(w);
        sSw_[k] = std::sin(w);
        const float t60 = std::max(0.6f, std::pow(10.f, interp(kLogT60, note)) * 0.4f);
        sANat_[k] = kLn1000 / t60;
        const bool undamped = note > 89.5f;
        sADamp_[k] = undamped ? 0.f : kLn1000 / 0.15f;
        if (undamped) ++numUndampedSymp_;
        sIn_[k] = ok ? 2.f * (1.f - std::exp(-sANat_[k] / sr_)) : 0.f;
        float gl, gr;
        panGains(clampf((note - 64.f) / 42.f, -1.f, 1.f) * 0.8f, gl, gr);
        sPl_[k] = gl; sPr_[k] = gr;
    }
    sympStretchKey_ = stretch_;
    pedalApplied_ = -1.f;
}

void FeltPiano::updateSympCoefs() {
    const float inv = 1.f / sr_;
    const float pa = pedalAmt_;
    for (int k = 0; k < kSymp; ++k) {
        const float a = sANat_[k] + (1.f - pa) * sADamp_[k];
        const float rad = std::exp(-a * inv);
        sCr_[k] = rad * sCw_[k];
        sCi_[k] = rad * sSw_[k];
    }
    pedalApplied_ = pa;
}

void FeltPiano::updateTone() {
    const float p = proximity_;
    const float hiDb = lerpf(-9.f, 1.5f, p);
    const float loDb = lerpf(-1.5f, 2.0f, p);
    shelfL_.set(Biquad::HighShelf, 3200.f, 0.6f, hiDb, sr_);
    shelfR_.set(Biquad::HighShelf, 3200.f, 0.6f, hiDb, sr_);
    lowL_.set(Biquad::LowShelf, 170.f, 0.6f, loDb, sr_);
    lowR_.set(Biquad::LowShelf, 170.f, 0.6f, loDb, sr_);
    toneProx_ = p;
}

void FeltPiano::triggerPedalNoise(bool down) {
    const float lvl = mech_ * (0.45f + 0.9f * proximity_);
    if (lvl <= 0.f) return;
    if (down) {
        pedThump_.trigger(sr_, 70.f * (0.9f + 0.2f * rng_.uni()), 1.0f, 220.f, 1, 4.f, 90.f, 0.55f * lvl, 0.f);
        pedSwish_.trigger(sr_, 900.f, 0.5f, 1800.f, 1, 18.f, 140.f, 0.05f * lvl, 10.f);
    } else {
        pedThump_.trigger(sr_, 95.f * (0.9f + 0.2f * rng_.uni()), 1.0f, 260.f, 1, 3.f, 70.f, 0.45f * lvl, 0.f);
        pedSwish_.trigger(sr_, 600.f, 0.5f, 1200.f, 1, 8.f, 90.f, 0.035f * lvl, 0.f);
    }
}

// ---------------------------------------------------------------------------------------------
void FeltPiano::setupVoice(Voice& v, float note, float vel, bool keepState) {
    const ModelDef& md = kModels[model_];

    // preserve the vibration of a re-struck string
    float oldRe[kMaxRes], oldIm[kMaxRes];
    short slotOf[kMaxRes];
    for (int i = 0; i < kMaxRes; ++i) slotOf[i] = -1;
    if (keepState) {
        for (int i = 0; i < v.nRes; ++i) {
            slotOf[v.rid[i]] = (short)i;
            oldRe[i] = v.re[i];
            oldIm[i] = v.im[i];
        }
    }

    const float f1 = expectedFundamental(note);
    const float B0 = inharmonicity(note);
    const int nStr = note < 32.f ? 1 : (note < 46.f ? 2 : 3);
    const int nPer = nStr < 2 ? 2 : nStr;

    // per-key deterministic unison mistuning (a given key always sounds the same)
    const uint32_t key = (uint32_t)(std::lround(note * 8.f) + 4096);
    const float r1 = hashUni(key * 3u + 1u), r2 = hashUni(key * 3u + 2u), r3 = hashUni(key * 7u + 5u);
    float cents[3] = {0.f, 0.f, 0.f}, w[3] = {1.f, 0.f, 0.f}, tS[3] = {1.f, 1.f, 1.f}, bv[3] = {1.f, 1.f, 1.f};
    if (nStr == 1) {  // two polarisations of one string
        cents[1] = detune_ * 0.15f * (r2 < 0.5f ? -1.f : 1.f) * (0.6f + 0.4f * r1);
        w[1] = 0.25f; tS[0] = 0.50f; tS[1] = 1.10f;
        bv[1] = 1.f;
    } else if (nStr == 2) {
        cents[0] = detune_ * 0.10f * (r3 - 0.5f);
        cents[1] = detune_ * (0.6f + 0.4f * r1) * (r2 < 0.5f ? -1.f : 1.f);
        w[1] = 0.30f; tS[0] = 0.46f; tS[1] = 1.10f;
        bv[1] = 1.f + 0.05f * (r3 - 0.5f);
    } else {
        cents[0] = detune_ * 0.10f * (r3 - 0.5f);
        cents[1] = detune_ * (0.55f + 0.45f * r1);
        cents[2] = -detune_ * (0.55f + 0.45f * r2);
        w[1] = w[2] = 0.21f; tS[0] = 0.43f; tS[1] = 1.10f; tS[2] = 0.95f;
        bv[1] = 1.f + 0.05f * (r3 - 0.5f);
        bv[2] = 1.f - 0.05f * (r1 - 0.5f);
    }
    float wSum = 0.f;
    for (int s = 0; s < nPer; ++s) wSum += w[s];

    const float t60_1 = t60Fund(note);
    const float fc = 700.f * md.hfDamp, fc2 = 3500.f * md.hfDamp;
    const float beta = 0.122f - 0.03f * clampf((note - 21.f) / 87.f, 0.f, 1.f);

    // dampers: less effective in the bass, absent above F6
    v.hasDamper = note < 89.5f;
    const float td = 1.4f * std::exp(-damper_ * 2.3f) * (1.f + 2.0f * clampf((50.f - note) / 29.f, 0.f, 1.f)) /
                     (1.f + 0.6f * clampf((note - 60.f) / 30.f, 0.f, 1.f));

    // hammer pulses: reference (for level normalisation) and actual
    float tcRef, hRef, tc, h;
    pulseShape(note, 0.8f, tcRef, hRef);
    pulseShape(note, vel, tc, h);
    const float T1r = tcRef * 0.001f, T2r = T1r * kNarrow;
    const float T1 = tc * 0.001f, T2 = T1 * kNarrow;
    // smooth drive pulse (its exact discrete spectrum is divided out per partial)
    const float tauS = std::max(0.35f, T1 / kTauDiv * sr_);
    const float rDrv = std::exp(-1.f / tauS);

    const float nyq = 0.45f * sr_;
    float A[kMaxPartials], G[kMaxPartials], fn[kMaxPartials];
    int nPart = 0;
    double sumA = 0.0, sumA2 = 0.0;
    const float tiltExp = 0.45f * bright_;
    for (int n = 1; n <= maxPartials_; ++n) {
        const float nf = (float)n;
        const float f = nf * f1 * std::sqrt((1.f + B0 * nf * nf) / (1.f + B0));
        if (f * 1.003f >= nyq) break;
        const float comb = std::max(0.04f, std::fabs(std::sin(kPi * nf * beta)));
        const float roll = 1.f / std::sqrt(1.f + 0.08f * (nf - 1.f));
        const float tilt = clampf(std::pow(f / 800.f, tiltExp), 0.1f, 4.f);
        const float rc = md.radCorner / f;
        const float rad = std::pow(1.f + rc * rc, -0.75f);
        const float a = comb * roll * tilt * rad;
        const float er = (1.f - hRef) * rcEnv(f * T1r) + hRef * rcEnv(f * T2r);
        const float ev = (1.f - h) * rcEnv(f * T1) + h * rcEnv(f * T2);
        // |X_drive(w)| of the normalised 3-pole gamma pulse
        const float om = kTwoPi * f / sr_;
        const float den = std::sqrt(std::max(1e-12f, 1.f - 2.f * rDrv * std::cos(om) + rDrv * rDrv));
        const float xd1 = (1.f - rDrv) / den;
        const float xd = xd1 * xd1 * xd1;
        sumA += (double)(er * a);
        sumA2 += (double)(er * a) * (double)(er * a);
        A[nPart] = a * ev;                      // target partial amplitude (before normalisation)
        G[nPart] = a * ev / std::max(xd, 1e-9f); // drive gain (compensates the drive spectrum)
        fn[nPart] = f;
        ++nPart;
    }
    // peak estimate: geometric mean of the coherent sum and an incoherent (crest x rms) estimate
    double peakEst = std::sqrt(sumA * 1.8 * std::sqrt(sumA2)) * (double)wSum;
    if (nPart == 0 || peakEst <= 0.0) peakEst = 1.0;

    const float feltEff = felt_ * md.feltScale;
    const float feltLevel = 1.f - 0.2f * std::min(feltEff, 1.2f);
    // mild register voicing: a touch more weight in the bass, slightly softer top
    const float regTrim = std::exp2(-0.35f * clampf((note - 60.f) / 36.f, -1.f, 1.f)) * dbToGain(interp(kLevelCorr, note));
    const float norm = (float)(0.25 / std::max(peakEst, 1e-9)) * kCal * md.trim * regTrim;
    const float excGain = std::pow(vel, 1.4f) / std::pow(0.8f, 1.4f) * feltLevel;

    int count = 0;
    for (int pi = 0; pi < nPart; ++pi) {
        const int n = pi + 1;
        const float nf = (float)n;
        const float level = A[pi] * norm * excGain;
        const float df = std::max(0.f, fn[pi] - f1);
        const float t60n = t60_1 / (1.f + df / fc + (df / fc2) * (df / fc2));
        const float tdn = std::max(0.02f, td / (1.f + 0.02f * (nf - 1.f)));
        for (int s = 0; s < nPer; ++s) {
            const int id = (n - 1) * kMaxStrings + s;
            const bool hasOld = keepState && slotOf[id] >= 0;
            if (!hasOld && level * w[s] < 1e-6f) continue;  // inaudible for this strike
            const float Bs = B0 * bv[s];
            float f = nf * f1 * std::sqrt((1.f + Bs * nf * nf) / (1.f + Bs)) * std::exp2(cents[s] * (1.f / 1200.f));
            if (f >= nyq) continue;
            const int k = count++;
            const float om = kTwoPi * f / sr_;
            v.cw[k] = std::cos(om);
            v.sw[k] = std::sin(om);
            v.aNat[k] = kLn1000 / (t60n * tS[s]);
            v.aDamp[k] = kLn1000 / tdn;
            const float g = G[pi] * w[s] * norm;
            v.bin[k] = g * std::cos(0.5f * om);
            v.binI[k] = g * std::sin(0.5f * om);
            v.side[k] = 2.f * hashUni(key * 131u + (uint32_t)id * 17u + 7u) - 1.f;
            v.rid[k] = (short)id;
            if (hasOld) { v.re[k] = oldRe[slotOf[id]]; v.im[k] = oldIm[slotOf[id]]; }
            else { v.re[k] = 0.f; v.im[k] = 0.f; }
        }
    }
    v.nRes = count;
    v.nPad = (count + 7) & ~7;
    for (int k = count; k < v.nPad; ++k) {
        v.re[k] = v.im[k] = v.cr[k] = v.ci[k] = v.bin[k] = v.binI[k] = v.side[k] = 0.f;
        v.cw[k] = 1.f; v.sw[k] = 0.f; v.aNat[k] = v.aDamp[k] = 0.f; v.rid[k] = 0;
    }

    // hammer drive pulse
    // no two hammers land at exactly the same time: 0..2 ms of action jitter (decorrelates chord onsets)
    v.excPos = -(int)(jitRng_.uni() * 0.002f * sr_);
    v.excR = rDrv;
    v.excLen = (int)std::ceil(26.f * tauS) + 2;
    const float omr = 1.f - rDrv;
    v.excAmp = excGain * omr * omr * omr;
    v.excY1 = v.excY2 = v.excY3 = 0.f;

    v.note = note;
    v.vel = vel;
    v.active = true;
    v.held = true;
    v.fading = false;
    v.fadeAlpha = 0.f;
    v.damp = 0.f;
    v.dampTarget = 0.f;
    v.dampStep = 1.f / (0.018f * sr_);
    v.dampApplied = -1.f;
    v.pan = clampf((note - 64.f) / 42.f, -1.f, 1.f);
    v.cullTick = 0;
    v.level = 0.25f * excGain;
    updateVoiceCoefs(v);
}

void FeltPiano::updateVoiceCoefs(Voice& v) {
    const float inv = 1.f / sr_;
    const float d = v.damp, fa = v.fadeAlpha;
    for (int k = 0; k < v.nRes; ++k) {
        const float a = v.aNat[k] + d * v.aDamp[k] + fa;
        const float rad = std::exp(-a * inv);
        v.cr[k] = rad * v.cw[k];
        v.ci[k] = rad * v.sw[k];
    }
    v.dampApplied = d;
}

void FeltPiano::cullVoice(Voice& v) {
    const bool exciting = v.excPos < v.excLen;
    const float thr2 = 1.0e-10f;  // -100 dBFS per resonator (about -90 dB below a note peak)
    float energy = 0.f;
    int n = v.nRes;
    if (!exciting) {
        int k = 0;
        while (k < n) {
            const float e = v.re[k] * v.re[k] + v.im[k] * v.im[k];
            if (e < thr2) {
                const int last = n - 1;
                if (k != last) {
                    v.re[k] = v.re[last]; v.im[k] = v.im[last];
                    v.cr[k] = v.cr[last]; v.ci[k] = v.ci[last];
                    v.bin[k] = v.bin[last]; v.binI[k] = v.binI[last]; v.side[k] = v.side[last];
                    v.cw[k] = v.cw[last]; v.sw[k] = v.sw[last];
                    v.aNat[k] = v.aNat[last]; v.aDamp[k] = v.aDamp[last];
                    v.rid[k] = v.rid[last];
                }
                v.re[last] = v.im[last] = v.cr[last] = v.ci[last] = v.bin[last] = v.binI[last] = v.side[last] = 0.f;
                --n;
            } else {
                energy += e;
                ++k;
            }
        }
        v.nRes = n;
        v.nPad = (n + 7) & ~7;
    } else {
        for (int k = 0; k < n; ++k) energy += v.re[k] * v.re[k] + v.im[k] * v.im[k];
    }
    v.level = std::sqrt(energy);
    const bool noise = v.thump.active || v.felt.active || v.clack.active || v.dthud.active;
    if (n == 0 && !exciting && !noise) { v.active = false; v.fading = false; }
}

void FeltPiano::releaseVoice(Voice& v, bool withNoise) {
    const bool damps = v.hasDamper && !pedal_;
    if (damps) v.dampTarget = 1.f;
    if (!withNoise) return;
    const float lvl = mech_ * (0.45f + 0.9f * proximity_);
    if (lvl <= 0.f) return;
    const ModelDef& md = kModels[model_];
    const float rv = 0.85f + 0.3f * rng_.uni();
    v.clack.trigger(sr_, (520.f + 380.f * rng_.uni()), 1.4f, 2600.f, 1, 0.6f, 22.f + 8.f * rng_.uni(),
                    0.26f * lvl * md.clack * rv * (0.6f + 0.4f * v.vel), 0.f);
    if (damps)
        v.dthud.trigger(sr_, 85.f + 50.f * rng_.uni(), 1.0f, 260.f, 1, 3.f, 45.f + 15.f * rng_.uni(),
                        0.36f * lvl * md.dthud * rv, 5.f + 9.f * rng_.uni());
    v.active = true;
}

int FeltPiano::pickVoice(float note) {
    // 1) same key still sounding: re-strike the vibrating strings
    for (int i = 0; i < kPool; ++i) {
        const Voice& v = voices_[(size_t)i];
        if (v.active && !v.fading && v.note == note) return i;
    }
    // 2) polyphony limit: fade the quietest released voice, else the oldest
    int used = 0;
    for (const auto& v : voices_) used += (v.active && !v.fading) ? 1 : 0;
    if (used >= numVoices_) {
        int best = -1;
        float bestL = 1e30f;
        for (int i = 0; i < kPool; ++i) {
            const Voice& v = voices_[(size_t)i];
            if (v.active && !v.fading && !v.held && v.level < bestL) { bestL = v.level; best = i; }
        }
        if (best < 0) {
            unsigned oldest = ~0u;
            for (int i = 0; i < kPool; ++i) {
                const Voice& v = voices_[(size_t)i];
                if (v.active && !v.fading && v.age < oldest) { oldest = v.age; best = i; }
            }
        }
        if (best >= 0) {
            Voice& v = voices_[(size_t)best];
            v.fading = true;
            v.held = false;
            v.fadeAlpha = kLn1000 / 0.03f;
            updateVoiceCoefs(v);
        }
    }
    // 3) a free physical voice
    for (int i = 0; i < kPool; ++i)
        if (!voices_[(size_t)i].active) return i;
    // 4) all busy (many fades): hard-steal the quietest
    int best = 0;
    float bestL = 1e30f;
    for (int i = 0; i < kPool; ++i)
        if (voices_[(size_t)i].level < bestL) { bestL = voices_[(size_t)i].level; best = i; }
    Voice& v = voices_[(size_t)best];
    v.active = false; v.nRes = v.nPad = 0;
    return best;
}

void FeltPiano::noteOn(float note, float velocity) {
    if (voices_.empty()) return;
    const float vel = clampf(velocity, 0.001f, 1.f);
    const int idx = pickVoice(note);
    Voice& v = voices_[(size_t)idx];
    const bool keep = v.active && !v.fading && v.note == note;
    if (!keep) {
        v.thump.active = v.felt.active = v.clack.active = v.dthud.active = false;
        v.nRes = v.nPad = 0;
    }
    setupVoice(v, note, vel, keep);
    if (pedal_) v.dampTarget = 0.f;
    v.age = ++ageCounter_;

    // mechanical noises of the action
    const float lvl = mech_ * (0.45f + 0.9f * proximity_);
    if (lvl > 0.f) {
        const ModelDef& md = kModels[model_];
        const float feltEff = std::min(felt_ * md.feltScale, 1.2f);
        const float rv = 0.8f + 0.4f * rng_.uni();
        const float thumpHz = (95.f + 110.f * rng_.uni()) * (1.f + 0.15f * clampf((note - 60.f) / 40.f, -1.f, 1.f));
        v.thump.trigger(sr_, thumpHz, 1.1f, 320.f, 1, 1.5f + rng_.uni(), 38.f + 22.f * rng_.uni(),
                        1.6f * lvl * md.thump * rv * (0.15f + 0.85f * std::pow(vel, 1.6f)), 1.f + 3.f * rng_.uni());
        const float feltHz = lerpf(2300.f, 1000.f, std::min(feltEff, 1.f)) * (0.85f + 0.3f * rng_.uni()) *
                             (0.8f + 0.4f * clampf((note - 21.f) / 87.f, 0.f, 1.f));
        v.felt.trigger(sr_, feltHz, 0.8f, 6000.f, 0, 0.4f + 0.6f * feltEff, 9.f + 10.f * feltEff,
                       0.07f * lvl * md.feltNoise * rv * std::pow(vel, 1.5f), 0.f);
    }
}

void FeltPiano::noteOff(float note) {
    for (auto& v : voices_) {
        if (v.held && v.note == note && !v.fading) {
            v.held = false;
            releaseVoice(v, true);
        }
    }
}

void FeltPiano::allNotesOff(bool hard) {
    if (hard) { reset(); return; }
    for (auto& v : voices_)
        if (v.held) { v.held = false; releaseVoice(v, false); }
}

bool FeltPiano::isSilent() const {
    for (const auto& v : voices_) if (v.active) return false;
    if (pedThump_.active || pedSwish_.active) return false;
    if (sympEnergy_ > 1e-12f) return false;
    return true;
}

// ---------------------------------------------------------------------------------------------
namespace {
template <bool kExc>
inline void runBank(float* __restrict re, float* __restrict im, const float* __restrict cr,
                    const float* __restrict ci, const float* __restrict br, const float* __restrict bi,
                    const float* __restrict sd, int np,
                    const float* __restrict x, float* __restrict M, float* __restrict S, int n) {
    for (int t = 0; t < n; ++t) {
        const float xt = kExc ? x[t] : 0.f;
        float am[8] = {0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f};
        float as[8] = {0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f};
        for (int g = 0; g < np; g += 8) {
            for (int j = 0; j < 8; ++j) {
                const int k = g + j;
                const float r0 = re[k], i0 = im[k];
                float r1 = r0 * cr[k] - i0 * ci[k];
                float i1 = r0 * ci[k] + i0 * cr[k];
                if (kExc) { r1 += br[k] * xt; i1 += bi[k] * xt; }
                re[k] = r1;
                im[k] = i1;
                am[j] += r1;
                as[j] += r1 * sd[k];
            }
        }
        M[t] += ((am[0] + am[1]) + (am[2] + am[3])) + ((am[4] + am[5]) + (am[6] + am[7]));
        S[t] += ((as[0] + as[1]) + (as[2] + as[3])) + ((as[4] + as[5]) + (as[6] + as[7]));
    }
}
}  // namespace

void FeltPiano::renderVoice(Voice& v, float* M, float* S, float* N, int n) {
    // damper motion (felt pressing on / lifting from the strings)
    if (v.damp != v.dampTarget) {
        const float step = v.dampStep * (float)n;
        if (v.damp < v.dampTarget) v.damp = std::min(v.dampTarget, v.damp + step);
        else v.damp = std::max(v.dampTarget, v.damp - step * 0.5f);
    }
    if (v.damp != v.dampApplied) updateVoiceCoefs(v);

    if (v.nPad > 0) {
        if (v.excPos < v.excLen) {
            float x[kChunk];
            const float r = v.excR;
            float y1 = v.excY1, y2 = v.excY2, y3 = v.excY3;
            for (int t = 0; t < n; ++t) {
                y1 = r * y1 + ((v.excPos + t) == 0 ? 1.f : 0.f);
                y2 = r * y2 + y1;
                y3 = r * y3 + y2;
                x[t] = v.excAmp * y3;
            }
            v.excY1 = y1; v.excY2 = y2; v.excY3 = y3;
            v.excPos += n;
            runBank<true>(v.re, v.im, v.cr, v.ci, v.bin, v.binI, v.side, v.nPad, x, M, S, n);
        } else {
            runBank<false>(v.re, v.im, v.cr, v.ci, v.bin, v.binI, v.side, v.nPad, nullptr, M, S, n);
        }
    } else if (v.excPos < v.excLen) {
        v.excPos += n;
    }

    // mechanical noises
    Burst* bursts[4] = {&v.thump, &v.felt, &v.clack, &v.dthud};
    for (Burst* b : bursts) {
        if (!b->active) continue;
        for (int t = 0; t < n; ++t) {
            N[t] += b->tick(noiseRng_);
            if (!b->active) break;
        }
    }

    if (++v.cullTick >= 2) { v.cullTick = 0; cullVoice(v); }
}

void FeltPiano::process(float* outL, float* outR, int numSamples) {
    if (voices_.empty()) return;
    int done = 0;
    while (done < numSamples) {
        const int n = std::min(kChunk, numSamples - done);
        processChunk(outL + done, outR + done, n);
        done += n;
    }
}

void FeltPiano::processChunk(float* outL, float* outR, int n) {
    float dryL[kChunk], dryR[kChunk], mono[kChunk], nmono[kChunk];
    float M[kChunk], S[kChunk], N[kChunk];
    std::fill(dryL, dryL + n, 0.f);
    std::fill(dryR, dryR + n, 0.f);
    std::fill(mono, mono + n, 0.f);
    std::fill(nmono, nmono + n, 0.f);

    const ModelDef& md = kModels[model_];
    const float widthNow = gWidth_.y;
    bool any = false;
    for (auto& v : voices_) {
        if (!v.active) continue;
        any = true;
        std::fill(M, M + n, 0.f);
        std::fill(S, S + n, 0.f);
        std::fill(N, N + n, 0.f);
        renderVoice(v, M, S, N, n);
        float gl, gr, nl, nr;
        panGains(v.pan * widthNow * 0.8f, gl, gr);
        panGains(v.pan * widthNow * 0.45f, nl, nr);
        const float gs = 0.35f * widthNow;
        for (int t = 0; t < n; ++t) {
            dryL[t] += gl * M[t] + gs * S[t] + nl * N[t];
            dryR[t] += gr * M[t] - gs * S[t] + nr * N[t];
            mono[t] += M[t];
            nmono[t] += N[t];
        }
    }
    // pedal mechanism
    if (pedThump_.active || pedSwish_.active) {
        any = true;
        for (int t = 0; t < n; ++t) {
            float x = 0.f;
            if (pedThump_.active) x += pedThump_.tick(noiseRng_);
            if (pedSwish_.active) x += pedSwish_.tick(noiseRng_);
            dryL[t] += 0.7f * x;
            dryR[t] += 0.7f * x;
            nmono[t] += x;
        }
    }

    // pedal (damper lift) motion for the sympathetic bank
    const float pedTarget = pedal_ ? 1.f : 0.f;
    if (pedalAmt_ != pedTarget) {
        const float step = (float)n / (0.04f * sr_);
        pedalAmt_ = pedTarget > pedalAmt_ ? std::min(pedTarget, pedalAmt_ + step) : std::max(pedTarget, pedalAmt_ - step);
    }
    if (pedalAmt_ != pedalApplied_) updateSympCoefs();

    const float p = proximity_;
    const float bodyT = body_ * lerpf(1.0f, 0.45f, p) * 0.9f;
    const float erT = body_ * lerpf(0.9f, 0.25f, p) * md.erLevel * 0.55f;
    const float sympT = resonance_ * 0.8f;
    const float widthT = width_;

    float bodyOut[kChunk];
    float sL[kChunk], sR[kChunk];
    std::fill(sL, sL + n, 0.f);
    std::fill(sR, sR + n, 0.f);

    // soundboard / cabinet modes
    {
        float u[kChunk];
        for (int t = 0; t < n; ++t) u[t] = mono[t] + 1.5f * nmono[t];
        for (int t = 0; t < n; ++t) {
            const float x = u[t];
            float acc[8] = {0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f};
            for (int g = 0; g < kBodyModes; g += 8) {
                for (int j = 0; j < 8; ++j) {
                    const int k = g + j;
                    const float r0 = bRe_[k], i0 = bIm_[k];
                    const float r1 = r0 * bCr_[k] - i0 * bCi_[k] + bIn_[k] * x;
                    const float i1 = r0 * bCi_[k] + i0 * bCr_[k];
                    bRe_[k] = r1; bIm_[k] = i1;
                    acc[j] += r1;
                }
            }
            bodyOut[t] = ((acc[0] + acc[1]) + (acc[2] + acc[3])) + ((acc[4] + acc[5]) + (acc[6] + acc[7]));
        }
        for (int k = 0; k < kBodyModes; ++k) { bRe_[k] = flushDenorm(bRe_[k]); bIm_[k] = flushDenorm(bIm_[k]); }
    }

    // sympathetic strings (always the undamped treble; the whole bank while the pedal is down)
    {
        const bool full = pedalAmt_ > 0.f || sympEnergy_ > 1e-12f;
        const int nk = full ? kSymp : ((numUndampedSymp_ + 7) & ~7);
        const float couple = resonance_ * 0.6f;
        if (couple > 0.f || sympEnergy_ > 1e-12f) {
            float u[kChunk];
            for (int t = 0; t < n; ++t) u[t] = (mono[t] + 0.5f * nmono[t]) * couple;
            const float pa = pedalAmt_;
            float gin[kSymp];
            for (int k = 0; k < nk; ++k) gin[k] = sIn_[k] * (sNote_[k] > 89.5f ? 1.f : pa);
            for (int t = 0; t < n; ++t) {
                const float x = u[t];
                float al[8] = {0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f};
                float ar[8] = {0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f};
                for (int g = 0; g < nk; g += 8) {
                    for (int j = 0; j < 8; ++j) {
                        const int k = g + j;
                        const float r0 = sRe_[k], i0 = sIm_[k];
                        const float r1 = r0 * sCr_[k] - i0 * sCi_[k] + gin[k] * x;
                        const float i1 = r0 * sCi_[k] + i0 * sCr_[k];
                        sRe_[k] = r1; sIm_[k] = i1;
                        al[j] += r1 * sPl_[k];
                        ar[j] += r1 * sPr_[k];
                    }
                }
                sL[t] = ((al[0] + al[1]) + (al[2] + al[3])) + ((al[4] + al[5]) + (al[6] + al[7]));
                sR[t] = ((ar[0] + ar[1]) + (ar[2] + ar[3])) + ((ar[4] + ar[5]) + (ar[6] + ar[7]));
            }
            float eLow = 0.f;
            for (int k = 0; k < kSymp; ++k) {
                sRe_[k] = flushDenorm(sRe_[k]);
                sIm_[k] = flushDenorm(sIm_[k]);
                if (k >= nk) continue;
                const float e = sRe_[k] * sRe_[k] + sIm_[k] * sIm_[k];
                if (sNote_[k] <= 89.5f) eLow += e;
            }
            sympEnergy_ = eLow;
            if (!full) sympEnergy_ = 0.f;
            if (eLow < 1e-12f && pa <= 0.f) {
                // low bank fully decayed: clear it so it can be skipped
                for (int k = 0; k < kSymp; ++k) if (sNote_[k] <= 89.5f) { sRe_[k] = 0.f; sIm_[k] = 0.f; }
                sympEnergy_ = 0.f;
            }
        }
    }

    // cabinet early reflections + mix
    for (int t = 0; t < n; ++t) {
        const float gb = gBody_.tick(bodyT);
        const float ge = gEr_.tick(erT);
        const float gsy = gSymp_.tick(sympT);
        gWidth_.tick(widthT);
        const float b = bodyOut[t] * gb;
        const float erIn = (mono[t] + 0.7f * bodyOut[t] + 0.5f * nmono[t]) * ge;
        erLine_.write(erIn);
        float l = 0.f, r = 0.f;
        for (int i = 0; i < 6; ++i) {
            l += erGainL_[i] * erLine_.readLinear(erTapL_[i]);
            r += erGainR_[i] * erLine_.readLinear(erTapR_[i]);
        }
        // two Schroeder allpasses per side for diffusion
        auto ap = [](DelayLine& d, int len, float x) {
            const float dv = d.readInt(len - 1);
            const float vin = x + 0.55f * dv;
            d.write(vin);
            return dv - 0.55f * vin;
        };
        l = ap(apL2_, apLen_[1], ap(apL1_, apLen_[0], l));
        r = ap(apR2_, apLen_[3], ap(apR1_, apLen_[2], r));
        l = erLpL_.lp(l);
        r = erLpR_.lp(r);
        float L = dryL[t] + b + l + gsy * sL[t];
        float R = dryR[t] + b + r + gsy * sR[t];
        L = shelfL_.tick(lowL_.tick(L));
        R = shelfR_.tick(lowR_.tick(R));
        outL[t] += dcL_.tick(L);
        outR[t] += dcR_.tick(R);
    }
    (void)any;
}

}  // namespace pnb
