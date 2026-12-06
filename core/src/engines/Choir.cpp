// Penombre — "Chœur" engine implementation. See Choir.h for the overview.
#include "Choir.h"

#include <cassert>

namespace pnb {
namespace choeur {

void SlowNoise::setup(float hz, float rate, uint32_t seed) {
    rng.seed(seed);
    a = clampf(1.f - std::exp(-kTwoPi * hz / rate), 1e-7f, 0.9f);
    const double p = 1.0 - (double)a, q = p * p;
    const double aa = (double)a * (double)a;
    const double var = aa * aa * (1.0 + q) / ((1.0 - q) * (1.0 - q) * (1.0 - q));
    norm = (float)(1.0 / std::sqrt(std::max(var, 1e-30)));
}

namespace {

// Classic published formant tables (as used for FOF / CHANT singing synthesis):
// [type: basse, ténor, alto, soprano][vowel: a, é, i, o, ou, mm] -> F (Hz), level (dB re F1), bandwidth (Hz).
// The nasal murmur "mm" (closed lips, nasal tract open) is a strong low nasal formant with weak, broad
// upper resonances.
const FormantSet kTable[kTypes][kVowels] = {
    {   // basse
        {{600, 1040, 2250, 2450, 2750}, {0, -7, -9, -9, -20}, {60, 70, 110, 120, 130}},
        {{400, 1620, 2400, 2800, 3100}, {0, -12, -9, -12, -18}, {40, 80, 100, 120, 120}},
        {{250, 1750, 2600, 3050, 3340}, {0, -30, -16, -22, -28}, {60, 90, 100, 120, 120}},
        {{400, 750, 2400, 2600, 2900}, {0, -11, -21, -20, -40}, {40, 80, 100, 120, 120}},
        {{350, 600, 2400, 2675, 2950}, {0, -20, -32, -28, -36}, {40, 80, 100, 120, 120}},
        {{260, 1000, 2200, 2650, 3200}, {0, -28, -30, -34, -44}, {50, 160, 200, 220, 250}},
    },
    {   // ténor
        {{650, 1080, 2650, 2900, 3250}, {0, -6, -7, -8, -22}, {80, 90, 120, 130, 140}},
        {{400, 1700, 2600, 3200, 3580}, {0, -14, -12, -14, -20}, {70, 80, 100, 120, 120}},
        {{290, 1870, 2800, 3250, 3540}, {0, -15, -18, -20, -30}, {40, 90, 100, 120, 120}},
        {{400, 800, 2600, 2800, 3000}, {0, -10, -12, -12, -26}, {40, 80, 100, 120, 120}},
        {{350, 600, 2700, 2900, 3300}, {0, -20, -17, -14, -26}, {40, 60, 100, 120, 120}},
        {{280, 1050, 2300, 2800, 3300}, {0, -28, -30, -34, -44}, {50, 160, 200, 220, 250}},
    },
    {   // alto
        {{800, 1150, 2800, 3500, 4950}, {0, -4, -20, -36, -60}, {80, 90, 120, 130, 140}},
        {{400, 1600, 2700, 3300, 4950}, {0, -24, -30, -35, -60}, {60, 80, 120, 150, 200}},
        {{350, 1700, 2700, 3700, 4950}, {0, -20, -30, -36, -60}, {50, 100, 120, 150, 200}},
        {{450, 800, 2830, 3500, 4950}, {0, -9, -16, -28, -55}, {70, 80, 100, 130, 135}},
        {{325, 700, 2530, 3500, 4950}, {0, -12, -30, -40, -64}, {50, 60, 170, 180, 200}},
        {{300, 1150, 2600, 3300, 4200}, {0, -30, -34, -40, -52}, {55, 180, 220, 250, 280}},
    },
    {   // soprano
        {{800, 1150, 2900, 3900, 4950}, {0, -6, -32, -20, -50}, {80, 90, 120, 130, 140}},
        {{350, 2000, 2800, 3600, 4950}, {0, -20, -15, -40, -56}, {60, 100, 120, 150, 200}},
        {{270, 2140, 2950, 3900, 4950}, {0, -12, -26, -26, -44}, {60, 90, 100, 120, 120}},
        {{450, 800, 2830, 3800, 4950}, {0, -11, -22, -22, -50}, {70, 80, 100, 130, 135}},
        {{325, 700, 2700, 3800, 4950}, {0, -16, -35, -40, -60}, {50, 60, 170, 180, 200}},
        {{320, 1250, 2700, 3500, 4600}, {0, -30, -34, -40, -52}, {60, 180, 220, 250, 280}},
    },
};

/// log-domain copy of the table (frequencies and bandwidths), built once at static-init time.
struct LogTable {
    float lf[kTypes][kVowels][kFormants], lb[kTypes][kVowels][kFormants];
    LogTable() {
        for (int t = 0; t < kTypes; ++t)
            for (int v = 0; v < kVowels; ++v)
                for (int k = 0; k < kFormants; ++k) {
                    lf[t][v][k] = std::log(kTable[t][v].f[k]);
                    lb[t][v][k] = std::log(kTable[t][v].bw[k]);
                }
    }
};
const LogTable kLog;

/// per-vowel loudness trim (dB) so that every vowel sits at a similar level (mm a little softer)
const float kVowelTrimDb[kVowels] = {4.1f, -0.4f, -2.5f, 1.3f, 0.1f, -2.9f};

constexpr float kLevel = 1.0f;          // calibration
constexpr float kJitter = 0.003f;       // per-cycle period jitter (relative std)
constexpr float kShimmer = 0.03f;       // per-cycle amplitude shimmer (relative std)

void chk(int got, int want) {
    assert(got == want);
    (void)got;
    (void)want;
}
inline float smoothstep01(float x) {
    x = clampf(x, 0.f, 1.f);
    return x * x * (3.f - 2.f * x);
}
}  // namespace
}  // namespace choeur

using namespace choeur;

// ===========================================================================
void Choir::addParams(ParamBuilder& b) {
    b.setSection("Voix");
    chk(b.f("vowel", "Voyelle", 0.f, 5.f, 0.f), pVoyelle);
    chk(b.choice("register", "Registre", {"Auto", "Soprano", "Alto", "Ténor", "Basse", "Mixte"}, 0), pRegistre);
    chk(b.f("formant", "Formant", -12.f, 12.f, 0.f, 1.f, "st"), pFormant);
    chk(b.f("movement", "Mouvement", 0.f, 1.f, 0.25f), pMouvement);
    b.setSection("Chœur");
    chk(b.i("singers", "Chanteurs", 1, kMaxSingers, 4), pChanteurs);
    chk(b.f("ensemble", "Ensemble", 0.f, 40.f, 10.f, 1.f, "ct"), pEnsemble);
    chk(b.f("spread", "Décalage", 0.f, 0.4f, 0.05f, 0.6f, "s"), pDecalage);
    chk(b.f("width", "Largeur", 0.f, 1.f, 0.7f), pLargeur);
    chk(b.i("voices", "Voix", 1, kMaxNotes, 6), pPolyphonie);
    b.setSection("Source");
    chk(b.f("breath", "Souffle", 0.f, 1.f, 0.25f), pSouffle);
    chk(b.f("whisper", "Chuchoté", 0.f, 1.f, 0.f), pChuchote);
    chk(b.f("brightness", "Brillance", 0.f, 1.f, 0.5f), pBrillance);
    chk(b.f("drift", "Dérive", 0.f, 1.f, 0.3f), pDerive);
    b.setSection("Vibrato");
    chk(b.f("vibrato", "Vibrato", 0.f, 1.f, 0.25f), pVibrato);
    chk(b.f("vibrate", "Vib. vitesse", 3.5f, 8.f, 5.2f, 1.f, "Hz"), pVibVitesse);
    chk(b.f("vibdelay", "Vib. délai", 0.f, 2.f, 0.5f, 0.6f, "s"), pVibDelai);
    b.setSection("Enveloppe");
    chk(b.f("attack", "Attaque", 0.01f, 4.f, 0.35f, 0.4f, "s"), pAttaque);
    chk(b.f("release", "Relâche", 0.03f, 6.f, 0.8f, 0.4f, "s"), pRelache);
}

FormantSet Choir::formantsFor(float typeCoord, float vowelPos) {
    const float c = clampf(typeCoord, 0.f, (float)(kTypes - 1));
    const float v = clampf(vowelPos, 0.f, (float)(kVowels - 1));
    const int j0 = std::min((int)c, kTypes - 2), i0 = std::min((int)v, kVowels - 2);
    const float u = c - (float)j0, t = v - (float)i0;
    const float w00 = (1.f - u) * (1.f - t), w01 = (1.f - u) * t, w10 = u * (1.f - t), w11 = u * t;
    FormantSet o;
    for (int k = 0; k < kFormants; ++k) {
        o.f[k] = std::exp(w00 * kLog.lf[j0][i0][k] + w01 * kLog.lf[j0][i0 + 1][k] + w10 * kLog.lf[j0 + 1][i0][k] +
                          w11 * kLog.lf[j0 + 1][i0 + 1][k]);
        o.bw[k] = std::exp(w00 * kLog.lb[j0][i0][k] + w01 * kLog.lb[j0][i0 + 1][k] + w10 * kLog.lb[j0 + 1][i0][k] +
                           w11 * kLog.lb[j0 + 1][i0 + 1][k]);
        o.a[k] = w00 * kTable[j0][i0].a[k] + w01 * kTable[j0][i0 + 1].a[k] + w10 * kTable[j0 + 1][i0].a[k] +
                 w11 * kTable[j0 + 1][i0 + 1].a[k];
    }
    return o;
}

Choir::Choir() {
    ParamLayout layout;
    ParamBuilder b(layout, "x.", "T", "S");
    addParams(b);
    for (int i = 0; i < kNumParams && i < layout.size(); ++i) p_[i] = layout.def(i).def;
    prepare(48000.0, 512);
}

void Choir::prepare(double sampleRate, int maxBlock) {
    (void)maxBlock;
    sr_ = (float)sampleRate;
    invSr_ = 1.f / sr_;
    aspLpC_ = std::exp(-kTwoPi * 700.f / sr_);
    aspHpC_ = 1.f - std::exp(-kTwoPi * 220.f / sr_);
    dcL_.prepare(sr_, 12.f);
    dcR_.prepare(sr_, 12.f);
    const float ctl = sr_ / (float)kSub;
    for (int v = 0; v < kMaxNotes; ++v) {
        Voice& V = voices_[v];
        V.vowelDrift.setup(0.09f, ctl, 0x7000u + (uint32_t)v * 17u);
        for (int s = 0; s < kMaxSingers; ++s) {
            Singer& g = V.s[s];
            const uint32_t seed = 0x1000u + (uint32_t)(v * kMaxSingers + s) * 7919u;
            g.rng.seed(seed * 2654435761u + 1u);
            g.drift.setup(0.22f, ctl, seed + 1u);
            g.wander.setup(0.12f, ctl, seed + 2u);
            g.rateWander.setup(0.35f, ctl, seed + 3u);
        }
    }
    reset();
}

void Choir::reset() {
    for (int v = 0; v < kMaxNotes; ++v) {
        Voice& V = voices_[v];
        V.active = V.held = false;
        V.time = 0.f;
        V.vowelDrift.reset();
        std::memset(V.ic1, 0, sizeof(V.ic1));
        std::memset(V.ic2, 0, sizeof(V.ic2));
        std::memset(V.gain, 0, sizeof(V.gain));
        for (int s = 0; s < kMaxSingers; ++s) {
            Singer& g = V.s[s];
            g.gate = false;
            g.env1 = g.env2 = 0.f;
            g.tilt = g.nLp = g.nHp = 0.f;
            g.entry = 0.f;
            g.drift.reset(); g.wander.reset(); g.rateWander.reset();
        }
    }
    alloc_ = VoiceAllocator<kMaxNotes>();
    dcL_.reset();
    dcR_.reset();
}

void Choir::setParams(const float* p) {
    for (int i = 0; i < kNumParams; ++i) p_[i] = p[i];
}

float Choir::typeCoordFor(float note, bool male) const {
    const int reg = (int)p_[pRegistre];
    switch (reg) {
        case kSoprano: return 3.f;
        case kAlto: return 2.f;
        case kTenor: return 1.f;
        case kBasse: return 0.f;
        case kMixte: return male ? clampf((note - 45.f) / 8.f, 0.f, 1.f) : clampf(2.f + (note - 62.f) / 8.f, 2.f, 3.f);
        case kAuto:
        default: return clampf((note - 43.f) / 8.f, 0.f, 3.f);
    }
}

// ---------------------------------------------------------------------------
void Choir::startVoice(int vi, float note, float vel) {
    Voice& V = voices_[vi];
    const bool continuing = V.active;
    V.note = note;
    V.vel = clampf(vel, 0.f, 1.f);
    V.held = true;
    V.time = 0.f;
    if (!continuing) V.pitch = note;   // a stolen / retriggered voice glides (35 ms) to the new pitch
    V.active = true;
    const int N = std::max(1, std::min(kMaxSingers, (int)p_[pChanteurs]));
    V.nSingers = N;
    V.panOffset = 0.35f * std::sin(2.39996f * (float)(++noteCounter_));
    // ensemble detune: evenly spread, jittered, centred on the note
    const float E = clampf(p_[pEnsemble], 0.f, 100.f);
    float det[kMaxSingers];
    float mean = 0.f;
    for (int s = 0; s < kMaxSingers; ++s) {
        const float spread = (s < N && N > 1) ? (2.f * ((float)s + 0.5f) / (float)N - 1.f) : rng_.bi();
        det[s] = E * (0.9f * spread + 0.25f * rng_.bi());
        if (s < N) mean += det[s];
    }
    mean /= (float)N;
    for (int s = 0; s < kMaxSingers; ++s) det[s] -= mean;
    // stereo: evenly spaced positions, shuffled among the singers (detune and position uncorrelated)
    int perm[kMaxSingers];
    for (int s = 0; s < kMaxSingers; ++s) perm[s] = s;
    for (int s = N - 1; s > 0; --s) { const int j = rng_.range(s + 1); std::swap(perm[s], perm[j]); }
    const float drift = clampf(p_[pDerive], 0.f, 1.f);
    for (int s = 0; s < kMaxSingers; ++s) {
        Singer& g = V.s[s];
        const bool sounding = g.env2 > 1e-3f;
        g.detune = det[s];
        g.vibRate = clampf(1.f + 0.07f * rng_.gauss(), 0.8f, 1.2f);
        g.vibDepth = 0.65f + 0.7f * rng_.uni();
        g.vibDelay = 0.7f + 0.6f * rng_.uni();
        g.tract = clampf(1.f + 0.035f * rng_.gauss(), 0.92f, 1.08f);
        for (int k = 0; k < kFormants; ++k) {
            g.fJit[k] = clampf(1.f + 0.02f * rng_.gauss(), 0.95f, 1.05f);
            g.bwJit[k] = 1.f + 0.12f * rng_.bi();
        }
        g.attMul = 0.8f + 0.4f * rng_.uni();
        g.relMul = 0.85f + 0.3f * rng_.uni();
        if (s < N) {
            g.pan = (N > 1 ? (2.f * ((float)perm[s] + 0.5f) / (float)N - 1.f) : 0.f) + 0.12f * rng_.bi();
        } else {
            g.pan = rng_.bi();
        }
        g.gate = s < N;
        if (!sounding) {
            g.entry = (s == 0) ? 0.f : clampf(p_[pDecalage], 0.f, 2.f) * rng_.uni();
            g.scoop = -drift * (8.f + 22.f * rng_.uni());
            g.phase = (double)rng_.uni();
            g.vibPh = rng_.uni();
            g.env1 = g.env2 = 0.f;
            g.cycJit = g.cycAmp = 1.f;
        } else {
            g.entry = 0.f;
            g.scoop = continuing ? -drift * 6.f * rng_.uni() : g.scoop;
        }
    }
    // the ensemble average of the individual vocal tracts is the nominal voice type
    float mt = 0.f, mf[kFormants] = {};
    for (int s = 0; s < N; ++s) {
        mt += std::log(V.s[s].tract);
        for (int k = 0; k < kFormants; ++k) mf[k] += std::log(V.s[s].fJit[k]);
    }
    for (int s = 0; s < N; ++s) {
        V.s[s].tract *= std::exp(-mt / (float)N);
        for (int k = 0; k < kFormants; ++k) V.s[s].fJit[k] *= std::exp(-mf[k] / (float)N);
    }
}

void Choir::noteOn(float note, float velocity) {
    const int nv = std::max(1, std::min(kMaxNotes, (int)p_[pPolyphonie]));
    const int v = alloc_.allocate(
        note, nv, [this](int i) { return voices_[i].active; },
        [this](int i) {
            float m = 0.f;
            for (int s = 0; s < kMaxSingers; ++s) m = std::max(m, voices_[i].s[s].env2);
            return m * voices_[i].amp;
        });
    if (v < 0) return;
    startVoice(v, note, velocity);
}

void Choir::noteOff(float note) {
    const int v = alloc_.release(note);
    if (v < 0) return;
    voices_[v].held = false;
    for (int s = 0; s < kMaxSingers; ++s) voices_[v].s[s].gate = false;
}

void Choir::allNotesOff(bool hard) {
    alloc_.releaseAll();
    for (int v = 0; v < kMaxNotes; ++v) {
        Voice& V = voices_[v];
        V.held = false;
        for (int s = 0; s < kMaxSingers; ++s) V.s[s].gate = false;
    }
    if (hard) reset();
}

bool Choir::isSilent() const {
    for (int v = 0; v < kMaxNotes; ++v)
        if (voices_[v].active) return false;
    return true;
}

// ---------------------------------------------------------------------------
void Choir::controlUpdate(Voice& V, int n) {
    const float dt = (float)n * invSr_;
    V.time += dt;
    V.pitch += (V.note - V.pitch) * (1.f - std::exp(-dt / 0.035f));

    // singers (count may change while the note is held)
    const int N = std::max(1, std::min(kMaxSingers, (int)p_[pChanteurs]));
    if (V.held) {
        for (int s = 0; s < kMaxSingers; ++s) V.s[s].gate = s < N;
        V.nSingers = N;
    }
    int nOn = 0;
    for (int s = 0; s < kMaxSingers; ++s) nOn += V.s[s].gate ? 1 : 0;
    const float gTarget = 1.f / std::sqrt((float)std::max(1, V.held ? nOn : V.nSingers));
    V.gNorm += (gTarget - V.gNorm) * (1.f - std::exp(-dt / 0.15f));

    // source: velocity -> open quotient, spectral tilt, loudness
    const float vel = V.vel;
    const float br = clampf(p_[pBrillance], 0.f, 1.f);
    V.oq = 0.72f - 0.22f * vel;
    const float bi = clampf(0.35f + 0.55f * vel + 0.8f * (br - 0.5f), 0.05f, 1.2f);
    const float fcT = std::min(400.f * std::exp2(5.f * bi), 0.45f * sr_);
    V.tiltA = 1.f - std::exp(-kTwoPi * fcT * invSr_);

    // vowel position (+ slow drift)
    const float mouv = clampf(p_[pMouvement], 0.f, 1.f);
    V.vowelPos = clampf(p_[pVoyelle] + mouv * 0.45f * V.vowelDrift.tick(), 0.f, (float)(kVowels - 1));
    float trimDb;
    {
        const int i0 = std::min((int)V.vowelPos, kVowels - 2);
        const float t = V.vowelPos - (float)i0;
        trimDb = kVowelTrimDb[i0] + t * (kVowelTrimDb[i0 + 1] - kVowelTrimDb[i0]);
    }
    V.amp = (0.2f + 0.8f * std::pow(vel, 1.3f)) * kLevel * dbToGain(trimDb);

    const bool mixte = (int)p_[pRegistre] == kMixte;
    const FormantSet fsA = formantsFor(typeCoordFor(V.note, false), V.vowelPos);
    const FormantSet fsB = mixte ? formantsFor(typeCoordFor(V.note, true), V.vowelPos) : fsA;
    // shared per-set gains: table level x source-slope compensation (F/F1)^(1+tilt)
    const float shift = std::exp2(clampf(p_[pFormant], -24.f, 24.f) / 12.f);
    const float brT = (br - 0.5f) * 0.8f;
    float linA[kFormants], linB[kFormants];
    for (int k = 0; k < kFormants; ++k) {
        linA[k] = dbToGain(fsA.a[k]) * std::pow(fsA.f[k] / fsA.f[0], 1.f + brT);
        linB[k] = dbToGain(fsB.a[k]) * std::pow(fsB.f[k] / fsB.f[0], 1.f + brT);
    }

    // vibrato / pitch parameters
    const float vibCents = 80.f * clampf(p_[pVibrato], 0.f, 1.f);
    const float vibRate = clampf(p_[pVibVitesse], 1.f, 12.f);
    const float vibDelay = clampf(p_[pVibDelai], 0.f, 4.f);
    const float driftAmt = 6.f * clampf(p_[pDerive], 0.f, 1.f);
    const float width = clampf(p_[pLargeur], 0.f, 1.f);
    const float att = clampf(p_[pAttaque], 0.005f, 10.f), rel = clampf(p_[pRelache], 0.01f, 20.f);
    const float scoopDecay = std::exp(-dt / 0.1f);
    const float fMax = 0.45f * sr_;

    for (int s = 0; s < kMaxSingers; ++s) {
        Singer& g = V.s[s];
        if (!g.gate && g.env2 < 1e-6f) continue;
        // --- pitch
        const float on = smoothstep01((V.time - vibDelay * g.vibDelay) / 0.6f);
        g.vibPh += vibRate * g.vibRate * (1.f + 0.04f * g.rateWander.tick()) * dt;
        g.vibPh -= std::floor(g.vibPh);
        const float ph = kTwoPi * g.vibPh;
        const float vib = vibCents * g.vibDepth * on * (std::sin(ph) + 0.08f * std::sin(2.f * ph + 1.f));
        g.scoop *= scoopDecay;
        const float cents = g.detune + vib + driftAmt * g.drift.tick() + g.scoop;
        const float f0 = midiToHz(V.pitch + 0.01f * cents);
        g.inc = clampf(f0 * invSr_, 0.f, 0.2f);
        // the source is normalised per glottal cycle (output power ~ f0): even out the range
        g.lvl = clampf(std::pow(220.f / f0, 0.3f), 0.4f, 2.5f);
        // --- envelope coefficient
        const float T = g.gate ? att * g.attMul : rel * g.relMul;
        g.aEnv = 1.f - std::exp(-3.9f / (T * sr_));
        // --- formants
        const bool useB = mixte && (s & 1);
        const FormantSet& fs = useB ? fsB : fsA;
        const float* lin = useB ? linB : linA;
        const float wander = 1.f + mouv * 0.025f * g.wander.tick();
        const float scale = shift * g.tract * wander;
        float Fk[kFormants];
        for (int k = 0; k < kFormants; ++k) Fk[k] = fs.f[k] * scale * g.fJit[k];
        {   // F1 tuning: never below ~1.1 f0 (soft maximum, sharp knee)
            const float r = 1.1f * f0 / Fk[0], r2 = r * r, r4 = r2 * r2;
            Fk[0] *= std::sqrt(std::sqrt(std::sqrt(1.f + r4 * r4)));
        }
        // formants never cross (they would cancel: alternating polarity)
        Fk[1] = std::max(Fk[1], 1.25f * Fk[0]);
        for (int k = 2; k < kFormants; ++k) Fk[k] = std::max(Fk[k], 1.06f * Fk[k - 1]);
        for (int k = 0; k < kFormants; ++k) {
            const float F = clampf(Fk[k], 50.f, fMax);
            // bandwidths widen with f0 (glottal damping; keeps sparse harmonics of high notes audible)
            const float B0 = fs.bw[k] * g.bwJit[k] * std::sqrt(shift), Bf = 0.4f * f0;
            const float B = std::max(std::sqrt(B0 * B0 + Bf * Bf), 20.f);
            const float kq = clampf(B / F, 0.005f, 2.f);
            const float gg = std::tan(kPi * F * invSr_);
            const float a1 = 1.f / (1.f + gg * (gg + kq));
            V.c1[k][s] = a1;
            V.c2[k][s] = gg * a1;
            V.c3[k][s] = gg * gg * a1;
            V.gain[k][s] = ((k & 1) ? -1.f : 1.f) * lin[k] * kq;
        }
        // --- stereo
        panGains(width * clampf(0.85f * g.pan + 0.3f * V.panOffset, -1.f, 1.f), g.gl, g.gr);
    }
}

void Choir::renderVoice(Voice& V, float* outL, float* outR, int n) {
    const float oq = V.oq, invOq = 1.f / oq;
    const float norm = oq / 6.75f;
    const float blepH = 3.375f * invOq;            // (closure step 6.75/oq) / 2
    const float blampO = 6.75f * invOq * invOq;    // 0.5 * slope jump 13.5/oq^2 at opening
    const float blampC = 13.5f * invOq * invOq;    // 0.5 * slope jump 27/oq^2 at closure
    const float tiltA = V.tiltA;
    const float level = V.amp * V.gNorm;
    const float wh = clampf(p_[pChuchote], 0.f, 1.f);
    const float voiced = 1.f - wh;
    const float aspG = 1.6f * clampf(p_[pSouffle], 0.f, 1.f);
    const float whG = 2.2f * wh;
    const float lpC = aspLpC_, hpC = aspHpC_;
    bool live[kMaxSingers];
    for (int s = 0; s < kMaxSingers; ++s) live[s] = V.s[s].gate || V.s[s].env2 >= 1e-6f;

    for (int i = 0; i < n; ++i) {
        alignas(16) float src[kMaxSingers];
        for (int s = 0; s < kMaxSingers; ++s) {
            Singer& g = V.s[s];
            src[s] = 0.f;
            if (!live[s]) continue;
            if (g.entry > 0.f) {
                if (!g.gate) { g.entry = 0.f; continue; }   // released before entering: never sings
                g.entry -= invSr_;
                continue;
            }
            // swell envelope
            const float target = g.gate ? 1.f : 0.f;
            g.env1 += g.aEnv * (target - g.env1);
            g.env2 += g.aEnv * (g.env1 - g.env2);
            // glottal flow derivative (KLGLOTT88), bandlimited
            const float dt = g.inc * g.cycJit;
            g.phase += (double)dt;
            if (g.phase >= 1.0) {
                g.phase -= 1.0;
                g.cycJit = 1.f + kJitter * g.rng.gauss();
                g.cycAmp = 1.f + kShimmer * g.rng.gauss();
            }
            const float p = (float)g.phase;
            float u = 0.f, du = 0.f;
            if (p < oq) {
                const float tau = p * invOq;
                u = 6.75f * tau * tau * (1.f - tau);
                du = 6.75f * tau * (2.f - 3.f * tau) * invOq;
            }
            float tc = p - oq;
            if (tc < 0.f) tc += 1.f;
            du += blepH * polyBlep(tc, dt) + dt * (blampO * polyBlamp(p, dt) + blampC * polyBlamp(tc, dt));
            const float v = du * norm * g.cycAmp;
            g.tilt += tiltA * (v - g.tilt);
            // turbulence noise, shaped like the voiced source (-6 dB/oct above ~700 Hz), high-passed
            const float nz = g.rng.bi();
            g.nLp = nz + lpC * (g.nLp - nz);
            g.nHp += hpC * (g.nLp - g.nHp);
            const float ns = g.nLp - g.nHp;
            const float asp = ns * (0.12f + 0.88f * u) * aspG;
            src[s] = (voiced * (g.tilt + asp) + whG * ns) * g.env2 * level * g.lvl;
        }
        // formant bank (parallel all-pole resonators, unity peak gain, alternating polarity)
        alignas(16) float y[kMaxSingers] = {};
        for (int k = 0; k < kFormants; ++k) {
            for (int s = 0; s < kMaxSingers; ++s) {
                const float v3 = src[s] - V.ic2[k][s];
                const float v1 = V.c1[k][s] * V.ic1[k][s] + V.c2[k][s] * v3;
                const float v2 = V.ic2[k][s] + V.c2[k][s] * V.ic1[k][s] + V.c3[k][s] * v3;
                V.ic1[k][s] = 2.f * v1 - V.ic1[k][s];
                V.ic2[k][s] = 2.f * v2 - V.ic2[k][s];
                y[s] += V.gain[k][s] * v2;
            }
        }
        float l = 0.f, r = 0.f;
        for (int s = 0; s < kMaxSingers; ++s) {
            l += y[s] * V.s[s].gl;
            r += y[s] * V.s[s].gr;
        }
        outL[i] += l;
        outR[i] += r;
    }
    // housekeeping: denormals, end of note
    float m = 0.f;
    for (int s = 0; s < kMaxSingers; ++s) {
        Singer& g = V.s[s];
        g.env1 = flushDenorm(g.env1);
        g.env2 = flushDenorm(g.env2);
        g.tilt = flushDenorm(g.tilt);
        if (g.gate) m = 1.f;
        m = std::max(m, g.env2);
    }
    for (int k = 0; k < kFormants; ++k)
        for (int s = 0; s < kMaxSingers; ++s) {
            V.ic1[k][s] = flushDenorm(V.ic1[k][s]);
            V.ic2[k][s] = flushDenorm(V.ic2[k][s]);
        }
    if (!V.held && m < 2e-5f) {
        V.active = false;
        for (int s = 0; s < kMaxSingers; ++s) V.s[s].env1 = V.s[s].env2 = 0.f;
        std::memset(V.ic1, 0, sizeof(V.ic1));
        std::memset(V.ic2, 0, sizeof(V.ic2));
    }
}

void Choir::process(float* outL, float* outR, int numSamples) {
    if (isSilent()) return;
    int pos = 0;
    while (pos < numSamples) {
        const int n = std::min(kSub, numSamples - pos);
        alignas(16) float bl[kSub] = {}, br[kSub] = {};
        for (int v = 0; v < kMaxNotes; ++v) {
            Voice& V = voices_[v];
            if (!V.active) continue;
            controlUpdate(V, n);
            renderVoice(V, bl, br, n);
        }
        for (int i = 0; i < n; ++i) {
            outL[pos + i] += dcL_.tick(bl[i]);
            outR[pos + i] += dcR_.tick(br[i]);
        }
        pos += n;
    }
}

}  // namespace pnb
