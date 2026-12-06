// Penombre — "Archet" bowed-string engine implementation. See BowedString.h for the overview.
#include "BowedString.h"

namespace pnb {
namespace archet {

// ---------------------------------------------------------------------------
void designLoss(float f0, float fs, float t0, float th, float fh, float& g, float& a) {
    t0 = std::max(t0, 0.02f);
    th = clampf(th, 0.004f, t0);
    const float G0 = std::pow(10.f, -3.f / (t0 * f0));
    const float Gh = std::pow(10.f, -3.f / (th * f0));
    const float w0 = kTwoPi * f0 / fs;
    const float wh = kTwoPi * std::min(fh, 0.42f * fs) / fs;
    if (wh < 1.5f * w0 || Gh >= G0) {
        a = 0.f;
        g = std::min(G0, 0.99995f);
        return;
    }
    const float r = Gh / G0, r2 = r * r;
    // |H|^2 of (1-a)/(1-a z^-1) is (1-a)^2 / ((1-a)^2 + 4a sin^2(w/2)); solving r^2 = |H(wh)|^2 / |H(w0)|^2
    // for a gives a = B - sqrt(B^2 - 1) with B = 1 + eps (eps written without cancellation)
    const float s0 = std::sin(0.5f * w0), sh = std::sin(0.5f * wh);
    const float eps = 2.f * (r2 * sh * sh - s0 * s0) / std::max(1.f - r2, 1e-9f);
    a = eps > 0.f ? 1.f + eps - std::sqrt(eps * (2.f + eps)) : 0.95f;
    a = clampf(a, 0.f, 0.95f);
    g = G0 * std::sqrt((1.f - a) * (1.f - a) + 4.f * a * s0 * s0) / (1.f - a);
    g = clampf(g, 0.f, 0.99995f);
}

float designDispersion(float B, float f0, float fs, float L) {
    if (B <= 1e-8f) return 0.f;
    int n = (int)(std::min(4000.f, 0.2f * fs) / f0);
    n = std::max(2, std::min(n, 40));
    const float ratio = std::sqrt(1.f + B * (float)(n * n));
    const float target = L * (1.f - 1.f / ratio);
    const float w0 = kTwoPi * f0 / fs;
    const float wn = std::min(w0 * (float)n * ratio, 0.9f * kPi);
    if (wn <= w0 * 1.2f) return 0.f;
    auto deficit = [&](float a) {
        return (float)kDispStages * (allpassPhaseDelay(a, w0) - allpassPhaseDelay(a, wn));
    };
    float lo = -0.92f, hi = 0.f;
    float a;
    if (deficit(lo) <= target) {
        a = lo;
    } else {
        for (int it = 0; it < 22; ++it) {
            const float mid = 0.5f * (lo + hi);
            if (deficit(mid) > target) lo = mid; else hi = mid;
        }
        a = 0.5f * (lo + hi);
    }
    // keep the chain's delay within a fraction of the loop (high notes / low rates)
    for (int it = 0; it < 40 && (float)kDispStages * allpassPhaseDelay(a, w0) > 0.28f * L; ++it) a *= 0.8f;
    if ((float)kDispStages * allpassPhaseDelay(a, w0) > 0.28f * L) a = 0.f;
    return a;
}

float stiffnessB(const ModelDef& md, float stiff) { return 1e-6f * std::pow(1000.f, clampf(stiff, 0.f, 1.f)) * md.stiffB; }

float bowForce(const ModelDef& md, float vs, float beta, float relF) {
    return relF * vs * (1.f + md.rho) / (beta * (md.mus - md.mud)) * std::sqrt(0.09f / beta);
}

void configureString(StringCore& s, const ModelDef& md, float f0, float fs, float damp, float dispA, float& beta,
                     float& Db, float& Dn) {
    // frequency-dependent losses from T60 targets (fundamental / ~4 kHz)
    const float t0 = std::min(md.t0 * std::pow(0.06f, damp - 0.4f) * std::pow(220.f / f0, 0.4f), 6.f);
    const float th = t0 * md.hf * std::pow(0.35f, damp - 0.4f);
    float g, a;
    designLoss(f0, fs, t0, th, 4000.f, g, a);
    const float w0 = kTwoPi * f0 / fs;
    s.dcR = 1.f - kTwoPi * std::min(3.f, 0.1f * f0) / fs;
    s.lossG = s.dcOn ? std::min(g / dcBlockMag(s.dcR, w0), 0.99995f) : g;
    s.lossA = a;
    s.rho = md.rho;
    s.mus = md.mus;
    s.mud = md.mud;
    s.v0 = md.v0;
    s.tG = 0.78f;
    s.tA = 0.45f;
    // loop length minus the phase delays of the loss filter and of the dispersion chain at f0
    const float L = fs / f0;
    const float tl = onePolePhaseDelay(a, w0);
    const float td = (float)kDispStages * allpassPhaseDelay(dispA, w0) + (s.dcOn ? dcBlockPhaseDelay(s.dcR, w0) : 0.f);
    const float avail = std::max(L - tl - td, 5.f);
    beta = clampf(beta, 0.012f, 0.45f);
    // the bow->bridge->bow round trip includes the loss filter's delay
    Db = clampf(beta * L - tl, 2.2f, avail - 2.5f);
    beta = (Db + tl) / L;
    Dn = avail - Db;
    const float Lt = L / md.torsRatio;
    s.tDb = std::max(1, std::min((int)(beta * Lt + 0.5f), s.tbL.size() - 8));
    s.tDn = std::max(1, std::min((int)((1.f - beta) * Lt + 0.5f), s.tnL.size() - 8));
}

// ---------------------------------------------------------------------------
// Models. Values are approximate, tuned by ear-less measurement (see tests/engines/test_archet.cpp).
static const ModelDef kModels[kNumModels] = {
    // body, t0, hf, stiffB, rho, torsRatio, mus, mud, v0, speed, press, noise, prox, mute, human, gain
    {kBodyViolin, 1.10f, 0.11f, 1.0f, 0.22f, 5.5f, 0.80f, 0.34f, 0.10f, 1.00f, 1.00f, 1.0f, 0.00f, 0.00f, 0.00f, 0.443f},
    {kBodyViola, 1.20f, 0.10f, 1.4f, 0.24f, 5.2f, 0.80f, 0.35f, 0.10f, 0.95f, 1.00f, 1.0f, 0.00f, 0.00f, 0.00f, 0.604f},
    {kBodyCello, 1.60f, 0.09f, 2.2f, 0.26f, 5.0f, 0.80f, 0.36f, 0.10f, 0.95f, 1.00f, 1.0f, 0.00f, 0.00f, 0.00f, 0.602f},
    {kBodyBass, 2.00f, 0.08f, 4.5f, 0.30f, 4.6f, 0.80f, 0.38f, 0.10f, 0.90f, 1.05f, 1.1f, -0.05f, 0.00f, 0.00f, 0.670f},
    {kBodyViolin, 1.00f, 0.10f, 1.0f, 0.22f, 5.5f, 0.80f, 0.34f, 0.10f, 0.80f, 0.95f, 2.0f, 0.30f, 0.40f, 0.15f, 0.602f},
    {kBodyViol, 1.40f, 0.07f, 0.4f, 0.20f, 6.0f, 0.75f, 0.36f, 0.12f, 0.85f, 0.85f, 1.2f, 0.00f, 0.00f, 0.05f, 0.623f},
};
const ModelDef& modelDef(int m) { return kModels[std::max(0, std::min(m, kNumModels - 1))]; }

// ---------------------------------------------------------------------------
namespace {
struct BodySpec {
    float a0, cbr, a1, b1m, b1p;  // signature modes (Hz)
    float denseLo, denseHi;       // dense modal region
    int nDense;
    float bh, bhQ, bhAmp;         // bridge hill
    float f2, q2, amp2;           // secondary broad formant (nasal / 2nd bridge resonance), amp 0 = none
    float hfCut;                  // radiation roll-off
    float hp;                     // direct path high-pass (Hz)
    float gain;                   // normalisation
};
// Approximate published values (Jansson, Bissinger, Askenfelt...), scaled by size.
const BodySpec kBodies[kNumBodies] = {
    // a0    cbr    a1     b1m    b1p    dLo    dHi    n   bh      bhQ   bhA   f2      q2    a2    hfCut   hp     gain
    {275.f, 405.f, 480.f, 470.f, 545.f, 610.f, 6800.f, 19, 2600.f, 1.5f, 0.95f, 0.f, 1.f, 0.f, 5500.f, 450.f, 1.00f},  // violin
    {228.f, 345.f, 400.f, 385.f, 462.f, 510.f, 6000.f, 19, 2150.f, 1.3f, 0.80f, 0.f, 1.f, 0.f, 4700.f, 380.f, 1.00f},  // viola
    {102.f, 150.f, 180.f, 176.f, 218.f, 255.f, 4600.f, 19, 1350.f, 1.1f, 0.62f, 2450.f, 2.0f, 0.32f, 3600.f, 180.f, 1.00f},  // cello
    {58.f,  84.f,  100.f, 102.f, 128.f, 150.f, 3300.f, 19, 760.f,  1.0f, 0.55f, 1700.f, 2.0f, 0.25f, 2500.f, 95.f, 1.00f},  // bass
    {112.f, 160.f, 195.f, 205.f, 270.f, 300.f, 5000.f, 19, 1850.f, 1.4f, 0.35f, 1100.f, 2.6f, 0.75f, 3800.f, 220.f, 1.00f},  // viol (gamba)
};

inline uint32_t hash32(uint32_t x) {
    x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16;
    return x;
}
inline float hashUni(uint32_t a, uint32_t b) { return (float)(hash32(a * 0x9E3779B1u + b * 0x85EBCA77u + 0x1234567u) >> 8) * (1.f / 16777216.f); }
inline float hashBi(uint32_t a, uint32_t b) { return hashUni(a, b) * 2.f - 1.f; }
inline float smoothstep01(float x) { x = clampf(x, 0.f, 1.f); return x * x * (3.f - 2.f * x); }
}  // namespace

void Body::reset() {
    for (int i = 0; i < kMaxModes; ++i) y1_[i] = y2_[i] = 0.f;
    x1_ = x2_ = 0.f;
    muteS_ = dirS_ = 0.f;
    level_ = 0.f;
}

void Body::design(int type, int slot, float corps, float mute) {
    const BodySpec& s = kBodies[std::max(0, std::min(type, kNumBodies - 1))];
    const uint32_t seed = (uint32_t)(type * 131 + slot * 7919 + 17);
    // section players play slightly different instruments
    const float glob = slot == 0 ? 1.f : 1.f + 0.035f * hashBi(seed, 999);
    const float jit = slot == 0 ? 0.f : 0.03f;
    const float qm = 0.55f + 0.9f * corps;
    const float mg = 0.55f + 0.75f * corps;

    float f[kMaxModes], q[kMaxModes], amp[kMaxModes];
    int n = 0;
    auto add = [&](float fr, float qq, float aa) {
        if (n >= kMaxModes) return;
        f[n] = fr; q[n] = qq; amp[n] = aa; ++n;
    };
    add(s.a0, 16.f, 0.55f);
    add(s.cbr, 30.f, 0.14f);
    add(s.a1, 25.f, 0.10f);
    add(s.b1m, 38.f, 0.85f);
    add(s.b1p, 42.f, 1.00f);
    for (int i = 0; i < s.nDense; ++i) {
        const float x = ((float)i + 0.5f + 0.4f * hashBi(seed, (uint32_t)i)) / (float)s.nDense;
        const float fr = s.denseLo * std::pow(s.denseHi / s.denseLo, x);
        const float qq = (42.f - 24.f * x) * (0.8f + 0.4f * hashUni(seed, (uint32_t)(i + 100)));
        const float roll = 1.f / (1.f + (fr / s.hfCut) * (fr / s.hfCut));
        float aa = (0.30f + 0.5f * hashUni(seed, (uint32_t)(i + 200))) * roll;
        if (hashUni(seed, (uint32_t)(i + 300)) < 0.35f) aa = -aa;
        add(fr, qq, aa);
    }
    // broad resonances
    const float bhF = s.bh * (1.f - 0.3f * mute);
    add(bhF, s.bhQ, s.bhAmp * (1.f - 0.55f * mute));
    if (s.amp2 > 0.f) add(s.f2 * (1.f - 0.15f * mute), s.q2, s.amp2 * (1.f - 0.35f * mute));

    const int oldN = n_;
    n_ = n;
    const float nyq = 0.45f * fs_;
    for (int i = 0; i < n; ++i) {
        const bool broad = q[i] < 4.f;
        float fr = f[i] * glob * (1.f + jit * hashBi(seed, (uint32_t)(i + 400)));
        fr = std::min(fr, nyq);
        const float qq = broad ? q[i] : q[i] * qm;
        float aa = amp[i] * (broad ? 1.f : mg);
        if (slot != 0) aa *= 1.f + 0.2f * hashBi(seed, (uint32_t)(i + 500));
        if (!broad && fr > 1500.f) aa *= 1.f - 0.5f * mute * std::min(1.f, (fr - 1500.f) / 1500.f);
        const float r = std::exp(-kPi * fr / (qq * fs_));
        const float wn = kTwoPi * fr / fs_;
        // a ringing mode keeps its amplitude and phase when retuned (model / corps / mute changes): the raw
        // two-sample state reinterpreted at a much lower frequency would otherwise burst
        if (i < oldN && c2_[i] < 0.f) {
            const float ro = std::sqrt(-c2_[i]);
            const float cw = clampf(c1_[i] / (2.f * ro), -1.f, 1.f);
            const float sw = std::sqrt(std::max(1.f - cw * cw, 1e-12f));
            const float u = y1_[i];
            const float qd = (ro * y2_[i] - u * cw) / sw;
            y2_[i] = (u * std::cos(wn) + qd * std::sin(wn)) / r;
        }
        c1_[i] = 2.f * r * std::cos(wn);
        c2_[i] = -r * r;
        b_[i] = (1.f - r) * s.gain;
        // stereo: low modes centred, higher modes radiate differently towards the two mics
        const float w = clampf((fr - 300.f) / 1500.f, 0.f, 0.6f);
        const float sp = hashBi(seed, (uint32_t)(i + 600));
        gL_[i] = aa * (1.f + w * sp);
        gR_[i] = aa * (1.f - w * sp);
    }
    for (int i = n; i < kMaxModes; ++i) { c1_[i] = c2_[i] = b_[i] = gL_[i] = gR_[i] = 0.f; y1_[i] = y2_[i] = 0.f; }
    // mute: low-pass on the bridge force
    const float mc = 20000.f * std::pow(0.2f, clampf(mute, 0.f, 1.f));
    muteA_ = mute <= 0.001f ? 0.f : std::exp(-kTwoPi * std::min(mc, nyq) / fs_);
    dirG_ = 0.16f * (1.25f - corps) * s.gain;
    dirA_ = std::exp(-kTwoPi * s.hp / fs_);
}

void Body::process(const float* in, float* L, float* R, int n) {
    const int nm = n_;
    float* y1 = y1_;
    float* y2 = y2_;
    const float* c1 = c1_;
    const float* c2 = c2_;
    const float* bb = b_;
    const float* gl = gL_;
    const float* gr = gR_;
    float peak = 0.f;
    for (int j = 0; j < n; ++j) {
        float x = in[j];
        muteS_ += (1.f - muteA_) * (x - muteS_);
        x = muteS_ + ((j & 1) ? 1e-15f : -1e-15f);  // anti-denormal (inaudible)
        const float xd = x - x2_;
        x2_ = x1_;
        x1_ = x;
        float sl = 0.f, sr = 0.f;
        for (int i = 0; i < nm; ++i) {
            const float y = c1[i] * y1[i] + c2[i] * y2[i] + bb[i] * xd;
            y2[i] = y1[i];
            y1[i] = y;
            sl += gl[i] * y;
            sr += gr[i] * y;
        }
        dirS_ += (1.f - dirA_) * (x - dirS_);
        const float d = dirG_ * (x - dirS_);
        sl += d;
        sr += d;
        L[j] += sl;
        R[j] += sr;
        peak = std::max(peak, std::fabs(sl) + std::fabs(sr));
    }
    level_ = std::max(peak, level_ * 0.9f);
}

// ---------------------------------------------------------------------------
void Diffuser::prepare(float fs) {
    static const float msL[3] = {4.3f, 7.9f, 11.3f};
    static const float msR[3] = {5.1f, 8.7f, 12.1f};
    for (int i = 0; i < 3; ++i) {
        nL_[i] = std::max(1, (int)(msL[i] * 0.001f * fs));
        nR_[i] = std::max(1, (int)(msR[i] * 0.001f * fs));
        dL_[i].init(nL_[i] + 2);
        dR_[i].init(nR_[i] + 2);
    }
    g_ = 0.5f;
}
void Diffuser::reset() {
    for (int i = 0; i < 3; ++i) { dL_[i].clear(); dR_[i].clear(); }
}

}  // namespace archet

// ===========================================================================
using namespace archet;

void BowedString::addParams(ParamBuilder& b) {
    // Indices are checked against the Param enum (see tests).
    b.setSection("Modèle");
    b.choice("model", "Modèle", {"Violon", "Alto", "Violoncelle", "Contrebasse", "Violon intime", "Viole"}, 0);
    b.setSection("Archet");
    b.f("pressure", "Pression", 0.f, 1.f, 0.5f);
    b.f("speed", "Vitesse", 0.f, 1.f, 0.5f);
    b.f("position", "Position", 0.f, 1.f, 0.55f);
    b.f("rosin", "Bruit", 0.f, 1.f, 0.35f);
    b.f("attack", "Attaque", 5.f, 1500.f, 90.f, 0.35f, "ms");
    b.f("release", "Relâche", 20.f, 3000.f, 220.f, 0.35f, "ms");
    b.setSection("Main gauche");
    b.f("vibrato", "Vibrato", 0.f, 1.f, 0.45f);
    b.f("vibrate", "Vib. vitesse", 4.f, 8.f, 5.6f, 1.f, "Hz");
    b.f("vibdelay", "Vib. délai", 0.f, 1500.f, 350.f, 0.5f, "ms");
    b.f("human", "Humain", 0.f, 1.f, 0.35f);
    b.f("intonation", "Justesse", 0.f, 1.f, 0.8f);
    b.f("glide", "Glissando", 0.f, 1000.f, 90.f, 0.4f, "ms");
    b.setSection("Corps");
    b.f("body", "Corps", 0.f, 1.f, 0.6f);
    b.f("mute", "Sourdine", 0.f, 1.f, 0.f);
    b.f("stiffness", "Raideur", 0.f, 1.f, 0.3f);
    b.f("damping", "Amorti", 0.f, 1.f, 0.4f);
    b.f("proximity", "Proximité", 0.f, 1.f, 0.6f);
    b.setSection("Jeu");
    b.i("section", "Pupitre", 1, 4, 1);
    b.choice("mode", "Mode", {"Poly", "Mono legato"}, 0);
    b.i("voices", "Voix", 1, kMaxVoices, 6);
}

BowedString::BowedString() {
    p_[kModel] = 0.f; p_[kPressure] = 0.5f; p_[kSpeed] = 0.5f; p_[kPosition] = 0.55f; p_[kNoise] = 0.35f;
    p_[kAttack] = 90.f; p_[kRelease] = 220.f; p_[kVibrato] = 0.45f; p_[kVibRate] = 5.6f; p_[kVibDelay] = 350.f;
    p_[kHuman] = 0.35f; p_[kIntonation] = 0.8f; p_[kGlide] = 90.f; p_[kBody] = 0.6f; p_[kMute] = 0.f;
    p_[kStiffness] = 0.3f; p_[kDamping] = 0.4f; p_[kProximity] = 0.6f; p_[kSection] = 1.f; p_[kMode] = 0.f;
    p_[kVoices] = 6.f;
}

void BowedString::prepare(double sampleRate, int maxBlock) {
    fs_ = sampleRate;
    fsf_ = (float)sampleRate;
    maxBlock_ = std::max(1, maxBlock);
    const int maxLoop = (int)(fsf_ / kMinF0) + 16;
    uint32_t seed = 0xA5C3u;
    for (int v = 0; v < kMaxVoices; ++v) {
        for (int p = 0; p < kMaxPlayers; ++p) {
            Player& pl = voices_[v].pl[p];
            pl.s.init(maxLoop);
            pl.rng.seed(hash32(seed += 0x9E37u));
            const float cr = fsf_ / (float)kSub;
            pl.nF.setup(0.6f, cr);
            pl.nV.setup(0.9f, cr);
            pl.nP.setup(0.35f, cr);
            pl.nVR.setup(0.7f, cr);
            pl.nVD.setup(0.5f, cr);
            pl.nDrift.setup(0.25f, cr);
            pl.nBreath.setup(0.15f, cr);
        }
    }
    for (int p = 0; p < kMaxPlayers; ++p) {
        bodies_[p].prepare(fsf_);
        bodyIn_[p].assign((size_t)maxBlock_, 0.f);
        hairIn_[p].assign((size_t)maxBlock_, 0.f);
    }
    mixL_.assign((size_t)maxBlock_, 0.f);
    mixR_.assign((size_t)maxBlock_, 0.f);
    tmpL_.assign((size_t)maxBlock_, 0.f);
    tmpR_.assign((size_t)maxBlock_, 0.f);
    diff_.prepare(fsf_);
    dcL_.prepare(fsf_, 8.f);
    dcR_.prepare(fsf_, 8.f);
    prepared_ = true;
    bodyDesignModel_ = -1;
    proxDesign_ = -1.f;
    reset();
}

void BowedString::reset() {
    for (int v = 0; v < kMaxVoices; ++v) {
        Voice& vo = voices_[v];
        vo.active = vo.gate = false;
        vo.stealState = 0;
        for (int p = 0; p < kMaxPlayers; ++p) {
            Player& pl = vo.pl[p];
            if (prepared_) pl.s.clear();
            pl.stage = 0; pl.active = false; pl.pending = false;
            pl.fm = pl.speed = 0.f; pl.level = 0.f; pl.rampInit = false; pl.sub = 1;
            pl.nzHp = pl.nzLp = pl.nzLp2 = pl.hairLp = pl.hairHp = 0.f;
            pl.dispF0 = -1.f;
        }
    }
    alloc_ = VoiceAllocator<kMaxVoices>();
    stackN_ = 0;
    for (auto& b : bodies_) b.reset();
    if (prepared_) diff_.reset();
    for (int i = 0; i < 2; ++i) { toneL_[i].reset(); toneR_[i].reset(); }
    dcL_.reset(); dcR_.reset();
    wetLpL_ = wetLpR_ = 0.f;
    tail_ = 100.f;
    outLevel_ = 0.f;
    sPress_ = p_[kPressure]; sSpeed_ = p_[kSpeed]; sPos_ = p_[kPosition]; sNoise_ = p_[kNoise];
    sBody_ = p_[kBody]; sMute_ = p_[kMute]; sProx_ = p_[kProximity]; sStiff_ = p_[kStiffness]; sDamp_ = p_[kDamping];
}

void BowedString::setParams(const float* p) {
    for (int i = 0; i < kNumParams; ++i) p_[i] = p[i];
    model_ = std::max(0, std::min((int)(p_[kModel] + 0.5f), kNumModels - 1));
    players_ = std::max(1, std::min((int)(p_[kSection] + 0.5f), kMaxPlayers));
    maxVoices_ = std::max(1, std::min((int)(p_[kVoices] + 0.5f), kMaxVoices));
    const bool mono = p_[kMode] >= 0.5f;
    if (mono != mono_) {
        mono_ = mono;
        allNotesOff(false);
    }
}

// ---------------------------------------------------------------------------
float BowedString::voiceLevel(int i) const {
    const Voice& v = voices_[i];
    float l = 0.f;
    for (int p = 0; p < v.players; ++p) l += v.pl[p].level * v.pl[p].curG;
    return l;
}

int BowedString::activeVoices() const {
    int n = 0;
    for (const auto& v : voices_) n += v.active ? 1 : 0;
    return n;
}

bool BowedString::isSilent() const {
    for (const auto& v : voices_) if (v.active) return false;
    return tail_ > 2.5f || (tail_ > 0.3f && outLevel_ < 2e-7f);
}

void BowedString::startStroke(Player& p, float vel, bool bowChange) {
    const float A = std::max(p_[kAttack] * 0.001f, 0.004f);
    if (bowChange && (p.stage == 1 || p.stage == 2)) {
        p.prevSpeed = p.speed;
        p.dir = p.speed >= 0.f ? -1 : 1;
        p.bcDur = clampf(0.35f * A, 0.02f, 0.09f);
    } else {
        p.prevSpeed = 0.f;
        p.bcDur = 0.f;
        p.dir = (p.stage == 0) ? 1 : -p.dir;  // fresh note: down-bow; re-bowing a ringing string: alternate
        p.speed = 0.f;
        p.fm = 0.f;
    }
    p.stage = 1;
    p.t = 0.f;
    p.active = true;
    p.pending = false;
    p.compG = -1.f;  // recomputed at the next control update
    const float v2 = vel * vel;
    p.acc = (0.08f + 0.75f * v2) * std::sqrt(clampf(0.12f / A, 0.15f, 1.f)) * (bowChange ? 0.6f : 1.f);
    p.accTau = clampf(0.05f + 0.2f * A, 0.05f, 0.3f);
    p.vel = vel;
}

void BowedString::startNote(int vi, float note, float vel, bool fresh) {
    Voice& v = voices_[vi];
    const bool wasActive = v.active;
    v.active = true;
    v.gate = true;
    v.note = note;
    v.vel = vel;
    v.pitchCur = v.pitchFrom = v.pitchTo = note;
    v.glideT = 1.f;
    v.glideDur = 0.f;
    v.players = players_;
    v.stealState = 0;
    v.stealGain = 1.f;
    v.t = 0.f;
    ++noteCounter_;
    const float hum = clampf(p_[kHuman] + modelDef(model_).human, 0.f, 1.f);
    const float drift = 1.f - clampf(p_[kIntonation], 0.f, 1.f);
    static const float slotDetune[kMaxPlayers] = {0.f, 4.5f, -5.5f, 7.f};
    static const float slotDelay[kMaxPlayers] = {0.f, 0.017f, 0.009f, 0.028f};
    const float f0 = clampf(midiToHz(note), kMinF0, fsf_ / 7.f);
    const int sub = fsf_ / f0 < 42.f ? 2 : 1;
    const int loop = (int)(fsf_ * (float)sub / f0) + 64;
    for (int pi = 0; pi < kMaxPlayers; ++pi) {
        Player& p = v.pl[pi];
        if (pi >= v.players) {
            if (!wasActive) { p.active = false; p.pending = false; p.stage = 0; }
            else if (p.stage == 1) { p.stage = 2; p.tRel = 0.f; p.relSpeed0 = p.speed; }
            continue;
        }
        if (fresh) {
            if (wasActive) p.s.clear(); else p.s.clearRecent(2 * loop);
            p.stage = 0;
            p.fm = p.speed = 0.f;
            p.rampInit = false;
            p.sub = sub;
            p.level = 0.f;
            p.dcx = 0.f;
            p.tiltLp = 0.f;
            p.quiet = 0.f;
            p.dispF0 = -1.f;
            p.nF.reset(); p.nV.reset(); p.nP.reset();
            p.earR1 = p.earI1 = p.earR2 = p.earI2 = p.earP1 = p.earP2 = p.earPr = p.earPi = 0.f;
            p.earC = 1.f; p.earS = 0.f;
            p.earCorr = 0.f;
        }
        Rng& r = p.rng;
        const bool sec = pi > 0;
        p.detune = sec ? slotDetune[pi] + 1.5f * r.bi() : 0.f;
        p.varF = sec ? 1.f + 0.08f * r.bi() : 1.f;
        p.varV = sec ? 1.f + 0.07f * r.bi() : 1.f;
        p.varP = sec ? 1.f + 0.12f * r.bi() : 1.f;
        p.vibRateVar = 1.f + (sec ? 0.07f : 0.025f) * r.bi();
        p.vibPhase = sec ? kTwoPi * r.uni() : 0.f;
        p.vibT = 0.f;
        p.inton0 = 7.f * drift * r.gauss();
        p.intonT = 0.f;
        p.startDelay = sec ? slotDelay[pi] + 0.02f * r.uni() : 0.006f * hum * r.uni();
        p.pending = true;
        p.pendVel = clampf(vel * (sec ? 0.92f + 0.08f * r.uni() : 1.f), 0.f, 1.f);
        p.pendBowChange = false;
    }
}

void BowedString::restrikeVoice(Voice& v, float note, float vel, bool legato) {
    const float drift = 1.f - clampf(p_[kIntonation], 0.f, 1.f);
    v.gate = true;
    v.pitchFrom = v.pitchCur;
    v.pitchTo = note;
    v.glideT = 0.f;
    const float minGlide = 0.012f;
    v.glideDur = legato ? std::max(p_[kGlide] * 0.001f, minGlide) : (std::fabs(note - v.pitchCur) > 0.01f ? minGlide : 0.f);
    v.note = note;
    v.stealState = 0;
    v.stealGain = 1.f;
    const float vd = p_[kVibDelay] * 0.001f;
    for (int pi = 0; pi < v.players; ++pi) {
        Player& p = v.pl[pi];
        Rng& r = p.rng;
        if (std::fabs(note - v.pitchFrom) > 0.01f) {
            p.inton0 = 6.f * drift * r.gauss();
            p.intonT = 0.f;
        }
        if (legato) {
            if (p.stage == 0 || (!p.active && !p.pending)) {
                p.pending = true; p.startDelay = 0.f; p.pendVel = vel; p.pendBowChange = false;
            }
            // vibrato settles again on the new note
            p.vibT = std::min(p.vibT, 0.5f * vd);
        } else {
            const bool bowOn = p.stage == 1 || p.stage == 2;
            if (std::fabs(note - v.pitchFrom) > 0.01f) p.vibT = 0.f;
            p.pending = true;
            p.pendBowChange = bowOn;
            p.pendVel = clampf(vel * (pi > 0 ? 0.92f + 0.08f * r.uni() : 1.f), 0.f, 1.f);
            p.startDelay = pi > 0 ? 0.004f + 0.02f * r.uni() : 0.f;
        }
    }
    v.vel = legato ? v.vel : vel;
}

void BowedString::releaseVoice(Voice& v) {
    v.gate = false;
    for (int pi = 0; pi < kMaxPlayers; ++pi) {
        Player& p = v.pl[pi];
        if (p.pending) {
            p.pending = false;
            if (p.stage == 0) p.active = false;
        }
        if (p.stage == 1) {
            p.stage = 2;
            p.tRel = 0.f;
            p.relSpeed0 = p.speed;
        }
    }
}

void BowedString::noteOn(float note, float velocity) {
    if (!prepared_) return;
    velocity = clampf(velocity, 0.f, 1.f);
    if (mono_) {
        // last-note priority stack
        int j = 0;
        for (int i = 0; i < stackN_; ++i) if (stack_[i] != note) stack_[j++] = stack_[i];
        stackN_ = j;
        if (stackN_ >= 16) { for (int i = 1; i < 16; ++i) stack_[i - 1] = stack_[i]; stackN_ = 15; }
        stack_[stackN_++] = note;
        Voice& v = voices_[0];
        if (v.active && v.gate) restrikeVoice(v, note, velocity, true);      // legato slide, no re-bow
        else if (v.active) restrikeVoice(v, note, velocity, false);          // re-bow the ringing string
        else startNote(0, note, velocity, true);
        return;
    }
    auto isActive = [this](int i) { return voices_[i].active; };
    auto level = [this](int i) { return voiceLevel(i); };
    const int vi = alloc_.allocate(note, maxVoices_, isActive, level);
    if (vi < 0) return;
    Voice& v = voices_[vi];
    if (!v.active) {
        startNote(vi, note, velocity, true);
    } else if (std::fabs(v.note - note) < 1e-4f) {
        restrikeVoice(v, note, velocity, false);  // same note: bow change
    } else if (voiceLevel(vi) < 1e-4f) {
        startNote(vi, note, velocity, true);
    } else {
        v.stealState = 1;  // fade out, then restart
        v.pendNote = note;
        v.pendVel = velocity;
        v.gate = true;
    }
}

void BowedString::noteOff(float note) {
    if (!prepared_) return;
    if (mono_) {
        int j = 0;
        for (int i = 0; i < stackN_; ++i) if (stack_[i] != note) stack_[j++] = stack_[i];
        const bool wasTop = stackN_ > 0 && stack_[stackN_ - 1] == note;
        stackN_ = j;
        Voice& v = voices_[0];
        if (!v.active) return;
        if (stackN_ > 0) {
            if (wasTop || std::fabs(v.note - note) < 1e-4f) restrikeVoice(v, stack_[stackN_ - 1], v.vel, true);
        } else {
            releaseVoice(v);
        }
        return;
    }
    const int vi = alloc_.release(note);
    if (vi < 0) return;
    Voice& v = voices_[vi];
    if (v.stealState == 1 && std::fabs(v.pendNote - note) < 1e-4f) {
        // released before the steal completed: start then release immediately
        v.gate = false;
        return;
    }
    if (std::fabs(v.note - note) < 1e-4f) releaseVoice(v);
}

void BowedString::allNotesOff(bool hard) {
    stackN_ = 0;
    alloc_.releaseAll();
    for (auto& v : voices_) {
        if (hard) {
            v.active = false;
            v.gate = false;
            v.stealState = 0;
            for (auto& p : v.pl) { p.active = false; p.pending = false; p.stage = 0; p.fm = 0.f; p.speed = 0.f; p.level = 0.f; }
        } else if (v.active) {
            if (v.stealState == 1) { v.stealState = 0; }
            releaseVoice(v);
        }
    }
    if (hard) {
        for (auto& b : bodies_) b.reset();
        if (prepared_) diff_.reset();
        for (auto& v : voices_) for (auto& p : v.pl) if (prepared_) p.s.clear();
    }
}

// ---------------------------------------------------------------------------
void BowedString::updateBodies(bool force) {
    const float corps = clampf(sBody_, 0.f, 1.f);
    const float mute = clampf(sMute_ + modelDef(model_).mute, 0.f, 1.f);
    if (!force && bodyDesignModel_ == model_ && std::fabs(corps - bodyDesignCorps_) < 0.004f &&
        std::fabs(mute - bodyDesignMute_) < 0.004f)
        return;
    const int type = modelDef(model_).body;
    for (int p = 0; p < kMaxPlayers; ++p) bodies_[p].design(type, p, corps, mute);
    bodyDesignModel_ = model_;
    bodyDesignCorps_ = corps;
    bodyDesignMute_ = mute;
}

void BowedString::earUpdate(Player& p, int m, float dt) {
    // boxcar-decimated demodulator output -> 2-pole low-pass at the control rate; the bandwidth follows the
    // pitch (5 %, i.e. about +-85 cents of capture) while rejecting the other harmonics
    const float inv = 1.f / (float)m;
    const float zr = p.earZr * inv, zi = p.earZi * inv, pw = p.earPw * inv;
    p.earZr = p.earZi = p.earPw = 0.f;
    const float wT = std::atan2(p.earSw, p.earCw);
    const float fT = std::max(wT * fsf_ / kTwoPi, 1.f);
    const float a = 1.f - std::exp(-kTwoPi * clampf(0.05f * fT, 8.f, 150.f) * dt);
    p.earR1 += a * (zr - p.earR1); p.earI1 += a * (zi - p.earI1); p.earP1 += a * (pw - p.earP1);
    p.earR2 += a * (p.earR1 - p.earR2); p.earI2 += a * (p.earI1 - p.earI2); p.earP2 += a * (p.earP1 - p.earP2);
    const float r = p.earR2, i = p.earI2;
    const float mag2 = r * r + i * i;
    const float pm2 = p.earPr * p.earPr + p.earPi * p.earPi;
    if (mag2 > 1e-14f && pm2 > 1e-14f && p.earP2 > 1e-12f) {
        const float dphi = std::atan2(i * p.earPr - r * p.earPi, r * p.earPr + i * p.earPi);
        const float errHz = dphi / (kTwoPi * dt);
        const float errC = clampf(1731.2f * errHz / fT, -50.f, 50.f);
        // confidence: share of the signal power carried by the intended fundamental (0.5 = pure sine)
        const float share = mag2 / p.earP2;
        const float conf = clampf((share - 0.04f) * 8.f, 0.f, 1.f);
        p.earCorr = clampf(p.earCorr - 7.f * conf * errC * dt, -30.f, 30.f);
    }
    p.earPr = r;
    p.earPi = i;
    // renormalise the oscillator
    const float n = 1.f / std::sqrt(std::max(p.earC * p.earC + p.earS * p.earS, 1e-12f));
    p.earC *= n;
    p.earS *= n;
}

void BowedString::controlPlayer(Voice& v, Player& p, float dt, float& targV, float& targK, float& targDb,
                                float& targDn, float& targG, float& targHi) {
    const ModelDef& md = modelDef(model_);
    const float hum = clampf(p_[kHuman] + md.human, 0.f, 1.f);
    const float A = std::max(p_[kAttack] * 0.001f, 0.004f);
    const float R = std::max(p_[kRelease] * 0.001f, 0.015f);

    // ---- bow envelope
    if (p.stage == 1) {
        p.t += dt;
        const float x = p.t / A;
        const float e = x < 1.f ? 1.f - (1.f - x) * (1.f - x) : 1.f;
        float sp = (float)p.dir * e;
        if (p.bcDur > 0.f && p.t < p.bcDur) {
            const float r = 1.f - p.t / p.bcDur;
            sp += p.prevSpeed * r * r;
        }
        p.speed = sp;
        const float tf = clampf(0.25f * A, 0.003f, 0.04f);
        float target = 1.f + p.acc * std::exp(-p.t / p.accTau);
        if (p.bcDur > 0.f && p.t < p.bcDur) target *= 1.f - 0.2f * std::sin(kPi * p.t / p.bcDur);
        p.fm += (target - p.fm) * (1.f - std::exp(-dt / tf));
    } else if (p.stage == 2) {
        p.tRel += dt;
        p.speed = p.relSpeed0 * std::exp(-p.tRel / (0.8f * R));
        p.fm *= std::exp(-dt / (0.28f * R));
        if (p.fm < 0.01f) { p.fm = 0.f; p.stage = 3; }
    } else {
        p.fm = 0.f;
        p.speed = std::fabs(p.speed) > 1e-5f ? p.speed * 0.9f : 0.f;
    }

    // ---- humanisation (slow random bow force / speed / position, breathing)
    const float nF = p.nF.tick(p.rng), nV = p.nV.tick(p.rng), nP = p.nP.tick(p.rng);
    const float nB = p.nBreath.tick(p.rng);
    const float hF = 1.f + hum * (0.10f * nF + 0.05f * nB);
    const float hV = 1.f + hum * (0.06f * nV + 0.06f * nB);
    const float hP = 1.f + hum * 0.07f * nP;

    // ---- pitch: glide + detune + vibrato + intonation
    const float vibDelay = p_[kVibDelay] * 0.001f;
    p.vibT += dt;
    const float venv = smoothstep01((p.vibT - vibDelay) / 0.4f);
    const float irr = 0.35f + 0.65f * hum;
    const float rate = clampf(p_[kVibRate], 3.f, 9.f) * p.vibRateVar * (1.f + 0.05f * irr * p.nVR.tick(p.rng));
    p.vibPhase += kTwoPi * rate * dt;
    if (p.vibPhase > kTwoPi) p.vibPhase -= kTwoPi;
    const float depthPP = 40.f * clampf(p_[kVibrato], 0.f, 1.f) * (1.f + 0.18f * irr * p.nVD.tick(p.rng));
    // mostly below the pitch: excursion from -0.7 to +0.3 of the peak-to-peak extent
    const float vibC = depthPP * venv * (0.5f * std::sin(p.vibPhase) - 0.2f);
    const float drift = 1.f - clampf(p_[kIntonation], 0.f, 1.f);
    p.intonT += dt;
    const float intC = p.inton0 * (0.3f + 0.7f * std::exp(-p.intonT / 0.25f)) + 4.f * drift * p.nDrift.tick(p.rng);
    const float pitch = v.pitchCur + 0.01f * (p.detune + vibC + intC);
    const float fT = clampf(midiToHz(pitch), kMinF0, fsf_ / 7.f);  // intended pitch
    const float wT = kTwoPi * fT / fsf_;
    p.earCw = std::cos(wT);
    p.earSw = std::sin(wT);
    const float f0 = clampf(fT * std::exp2(p.earCorr * (1.f / 1200.f)), kMinF0, fsf_ / 6.5f);  // played pitch

    // Short loops run at twice the rate: with ~20 samples per period the stick-slip cycle mode-locks to the
    // sample grid (the period jumps between rational sample counts, +-5 cents around the target).
    const float spp = fsf_ / f0;
    const int wantSub = p.sub == 1 ? (spp < 36.f ? 2 : 1) : (spp > 48.f ? 1 : 2);
    if (wantSub != p.sub) {
        p.s.resample((int)spp + 8, wantSub == 2);
        const float r = wantSub == 2 ? 2.f : 0.5f;
        p.curDb *= r;
        p.curDn *= r;
        p.sub = wantSub;
        p.dispF0 = -1.f;
    }
    const float fsS = fsf_ * (float)p.sub;

    // ---- string: losses, friction, stiffness, tuned delays
    const float damp = clampf(sDamp_, 0.f, 1.f);
    const float stiff = clampf(sStiff_, 0.f, 1.f);
    if (p.dispF0 < 0.f || std::fabs(std::log(f0 / p.dispF0)) > 0.06f || std::fabs(stiff - p.dispStiff) > 0.01f) {
        p.dispA = designDispersion(stiffnessB(md, stiff), f0, fsS, fsS / f0);
        p.s.setDispersion(p.dispA);
        p.dispF0 = f0;
        p.dispStiff = stiff;
    }
    float beta = positionToBeta(sPos_) * hP * p.varP;
    p.s.setDcBlock(p.stage == 3);
    configureString(p.s, md, f0, fsS, damp, p.dispA, beta, targDb, targDn);

    // ---- bow velocity and force
    const float vel = p.vel;
    const float velSp = 0.22f + 0.78f * std::pow(vel, 1.3f);
    const float velF = 0.85f + 0.3f * vel;
    const float vParam = speedToVelocity(sSpeed_) * md.speed;
    const float vs = vParam * velSp * hV * p.varV;
    targV = vs * p.speed;
    const float relF = pressureToRelForce(sPress_) * md.press * velF * hF * p.varF;
    targK = std::max(0.f, p.fm * bowForce(md, vs, beta, relF));

    // ---- output gain: partial compensation of the v/beta amplitude law and of the force-dependent amplitude
    // (raucous strokes are louder, flautando softer, but not by the +13 / -19 dB of the raw string).
    // The beta compensation is a tilt: the low band gets it fully, the high band only partly, so the sound gets
    // brighter / glassier towards the bridge and darker over the fingerboard at a similar loudness.
    const float secG = std::pow((float)v.players, -0.55f);
    const float rf = pressureToRelForce(sPress_) * md.press;
    const float pComp = rf > 0.4f ? std::pow(0.4f / rf, 0.3f) : std::pow(0.4f / std::max(rf, 1e-3f), 0.15f);
    const float br = beta / 0.09f;
    // While the bow lifts, the compensation follows the settings only in proportion to the remaining bow force
    // and freezes once the string rings freely: a ringing string must not get louder because Position / Pression
    // / Vitesse / Modèle move afterwards.
    const float liveG = md.gain * 0.5f * std::pow(br, 0.8f) * std::pow(0.155f / vParam, 0.5f) * pComp;
    const float liveHi = std::pow(br, -0.36f) - 1.f;  // extra high-band gain relative to targG (0 at the default)
    if (p.stage == 1 || p.compG < 0.f) {
        p.compG = liveG;
        p.compHi = liveHi;
    } else {
        const float a = clampf(p.fm, 0.f, 1.f) * (1.f - std::exp(-dt / 0.02f));
        p.compG += a * (liveG - p.compG);
        p.compHi += a * (liveHi - p.compHi);
    }
    targG = p.compG * secG;
    targHi = p.compHi;
}

void BowedString::renderVoice(Voice& v, int n) {
    const ModelDef& md = modelDef(model_);
    const float fs = fsf_;
    const float noiseAmt = clampf(sNoise_, 0.f, 1.f) * md.noise;
    const float sigma = 0.075f * noiseAmt;
    const float prox = clampf(sProx_ + md.prox, 0.f, 1.f);
    const float hairBase = 0.05f * noiseAmt * (0.25f + 1.6f * prox * prox);
    // noise filter coefficients (rosin: 150 Hz .. 6 kHz band; hair: 2..12 kHz band)
    const float aHp = std::exp(-kTwoPi * 150.f / fs);
    const float aLp = 1.f - std::exp(-kTwoPi * std::min(6000.f, 0.4f * fs) / fs);
    const float hHp = std::exp(-kTwoPi * 2000.f / fs);
    const float hLp = 1.f - std::exp(-kTwoPi * std::min(12000.f, 0.4f * fs) / fs);
    const float dcC = 1.f - std::exp(-kTwoPi * 8.f / fs);
    const float tiltA = 1.f - std::exp(-kTwoPi * 1400.f / fs);

    int off = 0;
    while (off < n) {
        const int m = std::min(kSub, n - off);
        const float dt = (float)m / fs;
        v.t += dt;
        // glide
        if (v.glideT < 1.f && v.glideDur > 0.f) {
            v.glideT = std::min(1.f, v.glideT + dt / v.glideDur);
            v.pitchCur = v.pitchFrom + (v.pitchTo - v.pitchFrom) * smoothstep01(v.glideT);
        } else {
            v.pitchCur = v.pitchTo;
            v.glideT = 1.f;
        }
        // steal fade
        float gEnd = v.stealGain;
        if (v.stealState == 1) gEnd = std::max(0.f, v.stealGain - dt / 0.005f);

        bool any = false;
        for (int pi = 0; pi < kMaxPlayers; ++pi) {
            Player& p = v.pl[pi];
            if (p.pending) {
                p.startDelay -= dt;
                if (p.startDelay <= 0.f) startStroke(p, p.pendVel, p.pendBowChange);
            }
            if (!p.active) { any = any || p.pending; continue; }
            float tV, tK, tDb, tDn, tG, tH;
            controlPlayer(v, p, dt, tV, tK, tDb, tDn, tG, tH);
            tG *= gEnd;
            if (!p.rampInit) {
                p.curV = tV; p.curK = tK; p.curDb = tDb; p.curDn = tDn; p.curG = tG; p.curHi = tH;
                p.rampInit = true;
            }
            const float inv = 1.f / (float)m;
            const float dV = (tV - p.curV) * inv, dK = (tK - p.curK) * inv;
            const float dDb = (tDb - p.curDb) * inv, dDn = (tDn - p.curDn) * inv, dG = (tG - p.curG) * inv;
            const float dH = (tH - p.curHi) * inv;
            float cV = p.curV, cK = p.curK, cDb = p.curDb, cDn = p.curDn, cG = p.curG, cH = p.curHi;
            float tlp = p.tiltLp;
            float* bin = bodyIn_[pi].data() + off;
            float* hin = hairIn_[pi].data() + off;
            const float hairAmp = hairBase * std::sqrt(std::max(p.fm, 0.f)) * std::fabs(tV) / std::max(tDb / (tDb + tDn), 0.01f);
            float peak = 0.f;
            float nzHp = p.nzHp, nzLp = p.nzLp, nzLp2 = p.nzLp2, hairLp = p.hairLp, hairHp = p.hairHp;
            float ec = p.earC, es = p.earS, ezr = 0.f, ezi = 0.f, epw = 0.f, dcx = p.dcx;
            const float ecw = p.earCw, esw = p.earSw;
            const bool sub2 = p.sub == 2;
            Rng& r = p.rng;
            for (int j = 0; j < m; ++j) {
                cV += dV; cK += dK; cDb += dDb; cDn += dDn; cG += dG; cH += dH;
                // rosin noise -> friction coefficient
                const float w = r.bi();
                nzLp += aLp * (w - nzLp);
                const float hp = nzLp - nzHp;
                nzHp = nzLp + aHp * (nzHp - nzLp);
                nzLp2 += 0.5f * (hp - nzLp2);
                const float nzIn = sigma * 2.2f * nzLp2;
                float x = p.s.tick(cV, cK, nzIn, cDb, cDn);
                if (sub2) x = 0.5f * (x + p.s.tick(cV, cK, nzIn, cDb, cDn));
                tlp += tiltA * (x - tlp);
                bin[j] += (x + cH * (x - tlp)) * cG;
                dcx += dcC * (x - dcx);
                const float xa = x - dcx;
                peak = std::max(peak, std::fabs(xa));
                ezr += x * ec;
                ezi -= x * es;
                epw += xa * xa;
                const float nc = ec * ecw - es * esw;
                es = es * ecw + ec * esw;
                ec = nc;
                // bow-hair hiss radiated directly (louder while slipping)
                const float w2 = r.bi();
                hairLp += hLp * (w2 - hairLp);
                const float hh = hairLp - hairHp;
                hairHp = hairLp + hHp * (hairHp - hairLp);
                hin[j] += hh * hairAmp * cG * (p.s.slip ? 1.f : 0.45f);
            }
            p.nzHp = nzHp; p.nzLp = nzLp; p.nzLp2 = nzLp2; p.hairLp = hairLp; p.hairHp = hairHp;
            p.earC = ec; p.earS = es; p.earZr = ezr; p.earZi = ezi; p.earPw = epw; p.dcx = dcx;
            earUpdate(p, m, dt);
            p.curV = cV; p.curK = cK; p.curDb = cDb; p.curDn = cDn; p.curG = cG; p.curHi = cH;
            p.tiltLp = tlp;
            // safety: never let a pathological state propagate
            if (!(peak < 1e3f)) {
                p.s.clear();
                p.stage = 0; p.active = false; p.fm = 0.f; p.speed = 0.f;
                peak = 0.f;
            }
            p.level = std::max(peak, p.level * 0.97f);
            if (p.stage == 3 && p.level * std::max(p.curG, 1e-3f) < 1e-5f) {
                p.quiet += dt;
                if (p.quiet > 0.05f) { p.active = false; p.stage = 0; }
            } else {
                p.quiet = 0.f;
            }
            any = any || p.active || p.pending;
        }
        v.stealGain = gEnd;
        off += m;
        if (v.stealState == 1 && gEnd <= 0.f) {
            // restart the stolen voice with the pending note
            const int vi = (int)(&v - voices_);
            const bool gate = v.gate;
            const float pn = v.pendNote, pv = v.pendVel;
            v.active = false;
            startNote(vi, pn, pv, true);
            for (auto& p : v.pl) p.s.clear();
            if (!gate) releaseVoice(v);
            any = true;
        }
        if (!any) { v.active = false; break; }
    }
}

void BowedString::process(float* outL, float* outR, int numSamples) {
    if (!prepared_ || numSamples <= 0) return;
    if (numSamples > maxBlock_) {
        int off = 0;
        while (off < numSamples) {
            const int m = std::min(maxBlock_, numSamples - off);
            process(outL + off, outR + off, m);
            off += m;
        }
        return;
    }
    const int n = numSamples;
    bool anyActive = false;
    for (const auto& v : voices_) anyActive = anyActive || v.active;
    if (!anyActive && isSilent()) {
        tail_ += (float)n / fsf_;
        return;
    }

    // parameter smoothing (~25 ms)
    const float a = 1.f - std::exp(-(float)n / (0.025f * fsf_));
    sPress_ += a * (p_[kPressure] - sPress_);
    sSpeed_ += a * (p_[kSpeed] - sSpeed_);
    sPos_ += a * (p_[kPosition] - sPos_);
    sNoise_ += a * (p_[kNoise] - sNoise_);
    sBody_ += a * (p_[kBody] - sBody_);
    sMute_ += a * (p_[kMute] - sMute_);
    sProx_ += a * (p_[kProximity] - sProx_);
    sStiff_ += a * (p_[kStiffness] - sStiff_);
    sDamp_ += a * (p_[kDamping] - sDamp_);
    updateBodies(false);

    const ModelDef& md = modelDef(model_);
    const float prox = clampf(sProx_ + md.prox, 0.f, 1.f);
    if (std::fabs(prox - proxDesign_) > 0.003f) {
        const float hs = -8.f + 11.f * prox;
        const float ls = 2.f * (1.f - prox) - 1.f * prox;
        toneL_[0].set(Biquad::HighShelf, 4000.f, 0.6f, hs, fsf_);
        toneR_[0].set(Biquad::HighShelf, 4000.f, 0.6f, hs, fsf_);
        toneL_[1].set(Biquad::LowShelf, 250.f, 0.6f, ls, fsf_);
        toneR_[1].set(Biquad::LowShelf, 250.f, 0.6f, ls, fsf_);
        proxDesign_ = prox;
    }
    // section pans
    static const float pans[4][4] = {{0.f, 0.f, 0.f, 0.f}, {-0.35f, 0.35f, 0.f, 0.f}, {-0.5f, 0.5f, 0.f, 0.f}, {-0.6f, 0.6f, -0.2f, 0.2f}};
    for (int p = 0; p < kMaxPlayers; ++p) {
        float gl, gr;
        panGains(pans[players_ - 1][p], gl, gr);
        panL_[p] = gl * 1.41421356f;
        panR_[p] = gr * 1.41421356f;
    }

    for (int p = 0; p < kMaxPlayers; ++p) {
        std::fill(bodyIn_[p].begin(), bodyIn_[p].begin() + n, 0.f);
        std::fill(hairIn_[p].begin(), hairIn_[p].begin() + n, 0.f);
    }
    for (auto& v : voices_) if (v.active) renderVoice(v, n);

    std::fill(mixL_.begin(), mixL_.begin() + n, 0.f);
    std::fill(mixR_.begin(), mixR_.begin() + n, 0.f);
    for (int p = 0; p < kMaxPlayers; ++p) {
        bool used = false;
        for (const auto& v : voices_) if (v.active && p < v.players) used = true;
        if (!used && bodies_[p].lastLevel() < 1e-7f) continue;
        std::fill(tmpL_.begin(), tmpL_.begin() + n, 0.f);
        std::fill(tmpR_.begin(), tmpR_.begin() + n, 0.f);
        bodies_[p].process(bodyIn_[p].data(), tmpL_.data(), tmpR_.data(), n);
        const float gl = panL_[p], gr = panR_[p];
        const float* h = hairIn_[p].data();
        for (int j = 0; j < n; ++j) {
            mixL_[(size_t)j] += gl * (tmpL_[(size_t)j] + h[j]);
            mixR_[(size_t)j] += gr * (tmpR_[(size_t)j] + h[j]);
        }
    }

    // mic: tone, light diffusion, DC
    const float wet = 0.5f * std::pow(1.f - prox, 1.5f);
    const float dry = 1.f - 0.5f * wet;
    const float muteG = 1.f - 0.15f * clampf(sMute_ + md.mute, 0.f, 1.f);
    const float wetA = 1.f - std::exp(-kTwoPi * std::min(6500.f, 0.4f * fsf_) / fsf_);
    float peak = 0.f;
    for (int j = 0; j < n; ++j) {
        float l = toneL_[1].tick(toneL_[0].tick(mixL_[(size_t)j]));
        float r = toneR_[1].tick(toneR_[0].tick(mixR_[(size_t)j]));
        float dl, dr;
        diff_.tick(l, r, dl, dr);
        wetLpL_ += wetA * (dl - wetLpL_);  // air absorption on the diffuse part
        wetLpR_ += wetA * (dr - wetLpR_);
        dl = wetLpL_;
        dr = wetLpR_;
        l = dcL_.tick((dry * l + wet * dl) * muteG);
        r = dcR_.tick((dry * r + wet * dr) * muteG);
        outL[j] += l;
        outR[j] += r;
        peak = std::max(peak, std::max(std::fabs(l), std::fabs(r)));
    }
    outLevel_ = std::max(peak, outLevel_ * 0.95f);
    if (anyActive) tail_ = 0.f; else tail_ += (float)n / fsf_;
}

}  // namespace pnb
