// Penombre — "Voices" engine. See Voices.h, VoicesModel.h and docs/voices/README.md.
#include "Voices.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "../Macros.h"

namespace pnb {

using namespace voices;

namespace {

/// What a singing style does to the source and the tract (the parameters still move around these).
struct StyleSpec {
    float rdMul;    // glottal shape: < 1 pressed / efficient, > 1 breathy
    float ring;     // epilarynx narrowing (singer's formant)
    float breath;   // added aspiration
    float voicing;  // voiced part (the breath choir keeps a faint tone)
    float scoop;    // onset scoop
    float effort;   // added vocal effort
    float jitter;   // irregularity of the glottis
    float noise;    // turbulence gain (the breath choir is mostly air)
    float gain;     // loudness balance between styles (within ~2 dB at the same velocity)
};
const StyleSpec kStyles[kNumStyles] = {
    {1.00f, 0.05f, 0.00f, 1.00f, 0.7f, 0.00f, 1.0f, 1.0f, 1.0f},     // Choral: blended, light
    {0.80f, 0.85f, -0.08f, 1.00f, 1.0f, 0.08f, 0.85f, 1.0f, 0.75f},  // Classical: efficient source, singer's formant
    {1.30f, 0.00f, 0.16f, 1.00f, 1.2f, -0.10f, 1.2f, 1.15f, 1.35f},  // Intimate: soft, breathy, close
    {0.62f, 0.60f, -0.10f, 1.00f, 0.3f, 0.12f, 0.7f, 0.8f, 0.7f},    // Overtone: pressed, rich in harmonics
    {1.90f, 0.00f, 0.55f, 0.20f, 0.5f, -0.15f, 1.5f, 4.0f, 1.0f},    // Breath: mostly air
};

/// Voice types: fitted class and tract length relative to the class (Bass and Alto slightly longer).
struct TypeSpec { int cls; float len; };
const TypeSpec kTypes[kNumModels] = {
    {kMen, 1.f},          // Auto (resolved per note)
    {kWomen, 0.99f},      // Soprano
    {kWomen, 1.02f},      // Alto
    {kMen, 0.99f},        // Tenor
    {kMen, 1.03f},        // Bass
    {kChildren, 1.f},     // Child (boy treble)
};

constexpr float kOutCal = 0.17f;     // output calibration (velocity 0.8 solo ~ -15 dBFS peak, median over vowels)
constexpr float kNoiseCal = 0.6f;    // aspiration noise relative to the voiced excitation
constexpr float kLimit = 0.8f;       // safety limiter ceiling (-1.9 dBFS)
constexpr float kStealFade = 0.012f; // s

inline float smoothstep(float a, float b, float x) {
    const float t = clampf((x - a) / (b - a), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}
/// Shortest signed distance on the circular vowel line (period 6).
inline float vowelDelta(float from, float to) {
    float d = std::fmod(to - from, 6.f);
    if (d > 3.f) d -= 6.f;
    if (d < -3.f) d += 6.f;
    return d;
}
inline float wrapVowel(float v) {
    v = std::fmod(v, 6.f);
    return v < 0.f ? v + 6.f : v;
}
inline float onePole(float dt, float tau) { return tau <= 0.f ? 1.f : 1.f - std::exp(-dt / tau); }

}  // namespace

float Voices::measureTrim = 1.f;
bool Voices::measureWhisper = false;
bool Voices::bypassLimiter = false;

void Voices::addParams(ParamBuilder& b) {
    // Indices are checked against the Param enum (tests/engines/voices/test_voices.cpp).
    b.setSection("Model");
    b.choice("model", "Model", {"Auto", "Soprano", "Alto", "Tenor", "Bass", "Child"}, kAuto);
    b.choice("style", "Style", {"Choral", "Classical", "Intimate", "Overtone", "Breath"}, kChoral);
    b.setSection("Source");
    b.f("effort", "Effort", 0.f, 100.f, 45.f, 1.f, "%");
    b.f("breath", "Breath", 0.f, 100.f, 25.f, 1.f, "%");
    b.f("dynamics", "Velocity", 0.f, 100.f, 60.f, 1.f, "%");
    b.setSection("Tract");
    b.f("vowel", "Vowel", 0.f, 6.f, 0.f);  // A 0, O 1, Ou 2, U 3, I 4, E 5, A 6 (circular)
    b.f("vdrift", "Vowel drift", 0.f, 100.f, 0.f, 1.f, "%");
    b.f("hum", "Hum", 0.f, 100.f, 0.f, 1.f, "%");
    b.choice("humtype", "Hum type", {"Mm", "N", "Ng"}, 0);
    b.f("nasal", "Nasal", 0.f, 100.f, 0.f, 1.f, "%");
    b.f("size", "Size", 85.f, 115.f, 100.f, 1.f, "%");
    b.f("ring", "Ring", 0.f, 100.f, 0.f, 1.f, "%");
    b.setSection("Articulation");
    b.choice("onset", "Onset", {"Soft", "H", "M", "N", "L"}, kOnSoft);
    b.f("attack", "Attack", 0.02f, 4.f, 0.25f, 0.4f, "s");
    b.f("release", "Release", 0.05f, 6.f, 0.7f, 0.4f, "s");
    b.f("scoop", "Scoop", 0.f, 100.f, 40.f, 1.f, "%");
    b.f("glide", "Glide", 0.02f, 1.f, 0.15f, 0.5f, "s");
    b.choice("mode", "Mode", {"Poly", "Legato"}, 0);
    b.i("voices", "Voices", 1, kMaxNotes, 6);
    b.setSection("Vibrato");
    b.f("vibrato", "Vibrato", 0.f, 100.f, 25.f, 1.f, "ct");
    b.f("vibrate", "Vib rate", 4.f, 7.f, 5.4f, 1.f, "Hz");
    b.f("vibdelay", "Vib delay", 0.f, 2.f, 0.45f, 0.6f, "s");
    b.setSection("Choir");
    b.i("singers", "Singers", 1, kMaxSingers, 1);
    b.f("ensemble", "Ensemble", 0.f, 100.f, 40.f, 1.f, "%");
    b.f("width", "Width", 0.f, 100.f, 70.f, 1.f, "%");
    b.setSection("Overtone");
    b.f("overtone", "Overtone", 4.f, 16.f, 8.f);
    b.f("otmotion", "OT motion", 0.f, 100.f, 30.f, 1.f, "%");
    b.toggle("otfollow", "OT follow", false);
    b.f("otfocus", "OT focus", 0.f, 100.f, 70.f, 1.f, "%");
    b.setSection("Space");
    b.f("distance", "Distance", 0.f, 100.f, 20.f, 1.f, "%");
    b.f("level", "Level", -24.f, 6.f, 0.f, 1.f, "dB");
    Organic::addParams(b);
    static const LayerItem kLayer[8] = {
        {"model", nullptr, {}},
        {"vowel", nullptr, {}},
        {"m_breath", "Breathiness", {{"breath", 0.45f}, {"effort", -0.12f}}},
        {"m_effort", "Intensity", {{"effort", 0.4f}, {"ring", 0.2f}, {"dynamics", 0.1f}}},
        {"m_choir", "Choir", {{"singers", 0.5f}, {"ensemble", 0.35f}, {"width", 0.3f}}},
        {"m_vibrato", "Expression", {{"vibrato", 0.45f}, {"vibdelay", -0.3f}, {"scoop", 0.2f}}},
        {"m_length", "Length", {{"attack", 0.4f}, {"release", 0.45f}}},
        {"m_space", "Space", {{"distance", 0.5f}, {"width", 0.15f}}},
    };
    addLayer(b, kLayer);
}

Voices::Voices() {
    ParamLayout lay;
    ParamBuilder b(lay, "x.", "T", "S");
    addParams(b);
    for (int i = 0; i < kNumParams; ++i) p_[i] = lay.def(i).def;
    organic_.setInstrument(seed_);
    organic_.setParams(p_[kLife], p_[kWear]);
    computePersons();
}

void Voices::setInstanceSeed(uint32_t seed) {
    seed_ = seed;
    organic_.setInstrument(seed);
    computePersons();
}

void Voices::computePersons() {
    for (int s = 0; s < kMaxSingers; ++s)
        for (int k = 0; k < 12; ++k) personG_[s][k] = organic_.keyGauss((float)(20 + s), 100u + (uint32_t)k);
}

void Voices::prepare(double sampleRate, int maxBlock) {
    fs_ = (float)sampleRate;
    initTables();
    // tract rates: 88.2 / 96 kHz (solo, High) and 44.1 / 48 kHz (choirs, Eco), whatever the host rate
    auto divisor = [&](float target) {
        for (float base : {48000.f, 44100.f}) {
            const float r = fs_ / (base * target / 48000.f);
            if (r >= 0.99f && std::fabs(r - std::round(r)) < 0.01f) return std::max(1, (int)std::round(r));
        }
        return std::max(1, (int)std::ceil(fs_ / (1.15f * target)));
    };
    d1_ = divisor(96000.f);
    d2_ = divisor(48000.f);
    maxChunk_ = std::max(8, std::min(maxBlock, 1024));
    const size_t big = (size_t)maxChunk_ + 8;
    fineL_.assign(big, 0.f);
    fineR_.assign(big, 0.f);
    coarseL_.assign(big, 0.f);
    coarseR_.assign(big, 0.f);
    mixL_.assign(big, 0.f);
    mixR_.assign(big, 0.f);
    src_.assign(big, 0.f);
    rg_.assign(big, 0.f);
    nmod_.assign(big, 0.f);
    tout_.assign(big, 0.f);
    up1_.D = d1_;
    up2_.D = d2_;
    dcL_.prepare(fs_, 8.f);
    dcR_.prepare(fs_, 8.f);
    limRel_ = std::exp(-1.f / (0.15f * fs_));
    prepared_ = true;
    reset();
}

void Voices::reset() {
    for (auto& v : pool_) {
        v.active = false;
        v.held = false;
        v.owner = -1;
    }
    for (int i = 0; i < kMaxNotes; ++i) slot_[i].phys = i;
    alloc_ = VoiceAllocator<kMaxNotes>();
    numHeld_ = 0;
    up1_.reset();
    up2_.reset();
    dcL_.reset();
    dcR_.reset();
    limEnv_ = 0.f;
    lpL_ = lpR_ = 0.f;
    levelS_ = dbToGain(p_[kLevel]) * kOutCal * measureTrim;
    distS_ = p_[kDistance] * 0.01f;
}

void Voices::setParams(const float* p) {
    for (int i = 0; i < kNumParams; ++i) p_[i] = p[i];
    maxVoices_ = std::max(1, std::min((int)(p_[kVoices] + 0.5f), kMaxNotes));
    legato_ = p_[kMode] > 0.5f;
    organic_.setParams(p_[kLife], p_[kWear]);
}

bool Voices::isSilent() const {
    for (const auto& v : pool_)
        if (v.active) return false;
    return true;
}

int Voices::activeVoices() const {
    int n = 0;
    for (const auto& v : pool_) n += v.active ? 1 : 0;
    return n;
}

int Voices::poolIndexOf(float note) const {
    for (int i = 0; i < kPool; ++i)
        if (pool_[i].active && pool_[i].note == note) return i;
    return -1;
}

int Voices::freePhys() const {
    // a silent voice, else the quietest one that no slot plays any more (fading out)
    for (int i = 0; i < kPool; ++i)
        if (!pool_[i].active) return i;
    int best = 0;
    float lo = 1e9f;
    for (int i = 0; i < kPool; ++i) {
        const float l = pool_[i].owner >= 0 ? 1e6f + pool_[i].s[0].d2 : pool_[i].fade * pool_[i].s[0].d2;
        if (l < lo) { lo = l; best = i; }
    }
    return best;
}

int Voices::typeFor(float note) const {
    if (note < 50.f) return kBass;
    if (note < 59.f) return kTenor;
    if (note < 67.f) return kAlto;
    return kSoprano;
}

float Voices::effortBase() const { return p_[kEffort] * 0.01f; }

// ---------------------------------------------------------------------------------------------------------------
void Voices::noteOn(float note, float velocity) {
    if (!prepared_) return;
    velocity = clampf(velocity, 0.f, 1.f);
    if (legato_) {
        // monophonic: a new note while another is held glides the same singer(s) there
        if (numHeld_ < 16) held_[numHeld_++] = note;
        NoteVoice& cur = pool_[slot_[0].phys];
        if (cur.active && cur.held && alloc_.held[0]) {
            legatoTo(cur, note);
            alloc_.notes[0] = note;
            return;
        }
        if (cur.active && alloc_.notes[0] >= 0.f) {  // still ringing: re-attack on the same voice
            alloc_.notes[0] = note;
            alloc_.held[0] = true;
            startNote(slot_[0].phys, note, velocity, false);
            return;
        }
    }
    const int nv = legato_ ? 1 : maxVoices_;
    auto owned = [&](int i) { const NoteVoice& v = pool_[slot_[i].phys]; return v.active && v.owner == i; };
    const int sl = alloc_.allocate(
        note, nv, owned, [&](int i) { const NoteVoice& v = pool_[slot_[i].phys]; return v.fade * v.s[0].d2; });
    NoteVoice& old = pool_[slot_[sl].phys];
    if (owned(sl) && old.note == note && old.fadeStep <= 0.f) {
        startNote(slot_[sl].phys, note, velocity, false);  // the same note again: re-articulation, same singers
        return;
    }
    if (owned(sl)) {  // stolen: fades out while the new note starts elsewhere
        old.held = false;
        old.owner = -1;
        old.fadeStep = 1.f / (kStealFade * fs_);
    }
    const int ph = freePhys();
    slot_[sl].phys = ph;
    pool_[ph].active = false;  // no free voice at all: the quietest fading one is cut (rare: 12 voices for 8 notes)
    startNote(ph, note, velocity, true);
    pool_[ph].owner = sl;
}

void Voices::noteOff(float note) {
    if (legato_) {
        // notes still held from the polyphonic mode (mode switched while playing) are released normally
        for (int i = 1; i < kMaxNotes; ++i)
            if (alloc_.held[i] && alloc_.notes[i] == note) {
                alloc_.held[i] = false;
                NoteVoice& v = pool_[slot_[i].phys];
                if (v.owner == i && v.note == note) v.held = false;
            }
        int k = -1;
        for (int i = 0; i < numHeld_; ++i)
            if (held_[i] == note) k = i;
        if (k >= 0) {
            for (int i = k; i + 1 < numHeld_; ++i) held_[i] = held_[i + 1];
            --numHeld_;
        }
        NoteVoice& cur = pool_[slot_[0].phys];
        if (cur.active && cur.held && cur.note == note) {
            if (numHeld_ > 0) {  // back to the previous held note
                legatoTo(cur, held_[numHeld_ - 1]);
                alloc_.notes[0] = held_[numHeld_ - 1];
                return;
            }
            cur.held = false;
            alloc_.held[0] = false;
        }
        return;
    }
    const int sl = alloc_.release(note);
    if (sl >= 0) {
        NoteVoice& v = pool_[slot_[sl].phys];
        if (v.owner == sl && v.note == note) v.held = false;
    }
}

void Voices::allNotesOff(bool hard) {
    alloc_.releaseAll();
    numHeld_ = 0;
    for (auto& v : pool_) {
        v.held = false;
        if (hard && v.active) v.fadeStep = 1.f / (0.02f * fs_);
    }
}

void Voices::noteExpression(float note, float pressure, float timbre, float bend) {
    for (auto& v : pool_) {
        if (!v.active || !v.held || v.note != note) continue;
        v.expr = true;
        v.xP = clampf(pressure, 0.f, 1.f);
        v.xT = clampf(timbre, 0.f, 1.f);
        v.xB = clampf(bend, -48.f, 48.f);
    }
}

void Voices::setHarmonyPitches(const float* chord, int numChord, const float* scale, int numScale, float period) {
    (void)scale;
    (void)numScale;
    numChord_ = std::max(0, std::min(numChord, 12));
    for (int i = 0; i < numChord_; ++i) chord_[i] = chord[i];
    period_ = period > 0.5f ? period : 12.f;
}

// ---------------------------------------------------------------------------------------------------------------
void Voices::startNote(int ph, float note, float vel, bool fresh) {
    NoteVoice& v = pool_[ph];
    const StyleSpec& st = kStyles[std::max(0, std::min((int)(p_[kStyle] + 0.5f), kNumStyles - 1))];
    v.memory = organic_.memory(note);
    v.var = organic_.note(note, vel);
    ++noteCount_;
    const float lifeK = organic_.life() * 2.f;
    const float wear = organic_.wear();
    const float spreadK = 0.5f + wear;
    const float ens = p_[kEnsemble] * 0.01f;
    v.note = note;
    v.pitch = note;
    v.vel = clampf(vel * v.var.velocity, 0.02f, 1.f);
    v.held = true;
    v.time = 0.f;
    v.onsetT = 0.f;
    v.onset = (int)(p_[kOnset] + 0.5f);
    v.fade = v.fadePrev = 1.f;
    v.fadeStep = 0.f;
    if (fresh) {
        v.expr = false;
        v.xP = 0.f;
        v.xT = 0.5f;
        v.xB = v.xBs = 0.f;
        const int model = std::max(0, std::min((int)(p_[kModel] + 0.5f), kNumModels - 1));
        v.type = model == kAuto ? typeFor(note) : model;
        v.cls = kTypes[v.type].cls;
        const int S = std::max(1, std::min((int)(p_[kSingers] + 0.5f), kMaxSingers));
        v.nSingers = S;
        v.nGroups = std::min(S, fs_ >= 80000.f ? kMaxGroups : 3);
        v.fine = S <= 2;
        v.fsT = fs_ / (float)(v.fine ? d1_ : d2_);
        // the persons of the choir: traits fixed for this instrument, scaled by Wear (homogeneous .. amateur choir)
        float biasMean = 0.f, onsetMin = 1e9f;
        for (int k = 0; k < S; ++k) {
            Singer& s = v.s[k];
            const float* G = personG_[k];
            s.lenF = 1.f + 0.02f * spreadK * G[0];
            s.rdMul = std::exp(0.12f * spreadK * G[1]);
            s.breathAdd = 0.06f * spreadK * G[2];
            s.vibRateMul = 1.f + 0.06f * spreadK * G[3];
            s.vibDepthMul = std::exp(0.25f * spreadK * G[4]);
            s.pitchBias = S > 1 ? ens * 14.f * G[5] : 0.f;  // intonation scatter of choirs: 5-15 cents (Ternström 1991)
            s.onsetBias = S > 1 ? ens * 0.035f * G[6] : 0.f;
            s.vowelBias = 0.08f * spreadK * G[8];
            s.scoopMul = std::exp(0.3f * G[9]);
            biasMean += s.pitchBias;
            onsetMin = std::min(onsetMin, s.onsetBias);
        }
        biasMean /= (float)S;
        // places in the choir: the order of the persons' G[7] among the S singers, spread over -1..1
        for (int k = 0; k < S; ++k) {
            Singer& s = v.s[k];
            s.pitchBias -= biasMean;  // the choir as a whole is in tune (Ternström 1991)
            s.onsetBias -= onsetMin;
            int rank = 0;
            for (int j = 0; j < S; ++j) rank += personG_[j][7] < personG_[k][7] ? 1 : 0;
            // a small ensemble stands close together, a big choir spans the whole stage
            const float extent = std::min(1.f, 0.35f + 0.65f * (float)(S - 1) / 11.f);
            s.pos = S > 1 ? extent * (-1.f + 2.f * ((float)rank + 0.5f) / (float)S) : 0.f;
        }
        // groups: sections standing together (contiguous places), one tract each
        int order[kMaxSingers];
        for (int k = 0; k < S; ++k) order[k] = k;
        std::sort(order, order + S, [&](int a, int b) { return v.s[a].pos < v.s[b].pos; });
        const int G = v.nGroups;
        const float typeLen = kTypes[v.type].len * p_[kSize] * 0.01f;
        int start = 0;
        OrganicRng gr;
        gr.seed(v.var.seed ^ 0x6A09E667u);
        for (int gi = 0; gi < G; ++gi) {
            Group& g = v.g[gi];
            const int cnt = S / G + (gi < S % G ? 1 : 0);
            g.n = cnt;
            float pan = 0.f, vb = 0.f;
            for (int j = 0; j < cnt; ++j) {
                const int k = order[start + j];
                g.idx[j] = k;
                v.s[k].group = gi;
                pan += v.s[k].pos;
                vb += v.s[k].vowelBias;
            }
            g.lenF = v.s[order[start]].lenF;
            start += cnt;
            // a section sounds from its centre; widen the centres so that the outer sections reach the edges
            g.pan = clampf(pan / (float)cnt * (G > 1 && cnt > 1 ? (float)G / (float)(G - 1) * 0.85f : 1.f), -1.f, 1.f);
            g.vowelBias = vb / (float)cnt;
            const float len = classLength(v.cls) * typeLen * g.lenF;
            const int N = std::max(8, std::min(kMaxN, (int)std::lround(len * v.fsT / kSoundSpeed)));
            const int M = std::max(6, std::min(kMaxNasal, (int)std::lround(nasalLength(v.cls) * typeLen * g.lenF * v.fsT / kSoundSpeed)));
            g.tract.init(v.fsT, N, M, v.cls);
            for (float& m : g.micro) m = 0.026f * lifeK * gr.gauss();
            g.countdown = 0.f;
            for (float& x : g.sig) x = -1.f;
            // Life 0 = a machine: identical notes, the breath included
            const uint32_t nzSeed = organic_.life() > 0.f ? v.var.seed : (uint32_t)(note * 64.f) + 1u;
            g.noise.seed((nzSeed * 2654435761u) ^ (uint32_t)(gi * 0x9E3779B9u) ^ 0x1234567u);
            g.nzLp = g.nzHp = 0.f;
            g.nzA = 1.f - std::exp(-kTwoPi * 5500.f / v.fsT);
            g.nzB = 1.f - std::exp(-kTwoPi * 450.f / v.fsT);
            g.otM = 0.5f;
            g.otF = 0.f;
            g.otTarget = 0.f;
            const float pn = clampf(g.pan * p_[kWidth] * 0.01f + v.var.pan, -1.f, 1.f);
            g.gL = g.gLs = std::cos((pn + 1.f) * kPi * 0.25f);
            g.gR = g.gRs = std::sin((pn + 1.f) * kPi * 0.25f);
            const int itd = std::min(Group::kItd - 2, (int)std::lround(std::fabs(pn) * 0.0005f * v.fsT));
            g.dL = pn > 0.f ? itd : 0;
            g.dR = pn < 0.f ? itd : 0;
            g.itdW = 0;
            for (float& x : g.itd) x = 0.f;
        }
        // the vowel starts where it is asked (no glide from the previous note's)
        v.vowel = wrapVowel(p_[kVowel] + v.var.position * 5.f);
        v.jaw = 0.f;
        // the articulators start in place (no glide from the previous note's)
        const float hum0 = p_[kHum] * 0.01f;
        v.closure = smoothstep(0.3f, 0.95f, hum0);
        v.velum = clampf(std::min(1.f, hum0 * 2.2f) + p_[kNasal] * 0.01f, 0.f, 1.f);
        v.ring = clampf(st.ring + p_[kRing] * 0.01f, 0.f, 1.f);
        v.otAmt = (int)(p_[kStyle] + 0.5f) == kOvertoneStyle ? 1.f : 0.f;
        v.otTarget = v.otH = p_[kOvertone];
        v.otTimer = 0.f;
        v.vowelDrift.prepare(fs_, 0.07f, v.var.seed ^ 0xB5297A4Du);
        v.active = true;
    }
    // this note's performance by each singer
    // a note repeated soon after is attacked more directly (key memory); Life 0 = a machine: identical notes
    const float scoopBase =
        p_[kScoop] * 0.01f * 55.f * st.scoop * (1.f - 0.4f * std::min(v.memory, 1.f) * std::min(1.f, lifeK));
    for (int k = 0; k < v.nSingers; ++k) {
        Singer& s = v.s[k];
        s.rng.seed(((uint64_t)v.var.seed << 8) + (uint64_t)k * 0x9E3779B97F4A7C15ull);
        s.dev = lifeK * (0.9f + 2.f * ens * (v.nSingers > 1 ? 1.f : 0.f)) * s.rng.gauss();
        s.delay = s.onsetBias + v.var.delay + (v.nSingers > 1 ? lifeK * 0.006f * std::fabs(s.rng.gauss()) : 0.f);
        s.effortDev = lifeK * 0.012f * s.rng.gauss();
        s.attMul = std::exp(0.25f * spreadK * personG_[k][10] * (v.nSingers > 1 ? 1.f : 0.3f) + 0.15f * lifeK * s.rng.gauss());
        s.relMul = std::exp(0.2f * lifeK * s.rng.gauss());
        s.omega = kTwoPi * 4.6f * (1.f + 0.12f * lifeK * s.rng.gauss());
        s.zeta = clampf(0.6f + 0.06f * lifeK * s.rng.gauss(), 0.35f, 0.9f);
        s.vibDelay = p_[kVibDelay] * std::exp(0.2f * lifeK * s.rng.gauss() + 0.15f * spreadK * personG_[k][11]);
        s.vibRate = p_[kVibRate] * s.vibRateMul * (1.f + 0.02f * lifeK * s.rng.gauss());
        const float scoop = scoopBase * s.scoopMul * clampf(1.f + 0.25f * lifeK * s.rng.gauss(), 0.3f, 1.8f);
        s.time = 0.f;
        if (fresh || !s.active) {
            s.c = -scoop;
            s.cv = 0.f;
            s.d1 = s.d2 = 0.f;
            s.vibAmt = 0.f;
            s.vibPh = lifeK > 0.f ? kTwoPi * s.rng.uniform() : 2.4f * (float)k;  // Life 0: a machine
            s.flutter = 0.f;
            s.drift.prepare(fs_, 0.25f, (uint32_t)s.rng.next());
            s.f0 = midiToHz(note + (s.c + s.dev + s.pitchBias) * 0.01f);
            s.rd = 1.5f;
            s.ee = 0.f;
            s.glot = Glottis();
            s.glot.startPeriod(v.fsT / s.f0, 1.5f, 0.f, organic_.life() > 0.f || k > 0 ? s.rng.uniform() * 0.99f : 0.f);
            s.glot.voiced = false;
        } else {
            // re-articulation of a sounding voice: the pitch jumps to the new note (scooped), the vibrato restarts
            s.c = -scoop;
            s.cv = 0.f;
            s.vibAmt *= 0.3f;
        }
        s.active = true;
    }
    for (int k = v.nSingers; k < kMaxSingers; ++k) v.s[k].active = false;
}

void Voices::legatoTo(NoteVoice& v, float note) {
    const float d = note - v.pitch;
    v.memory = organic_.memory(note);
    const NoteVariation nv = organic_.note(note, v.vel);
    const float lifeK = organic_.life() * 2.f;
    v.var.pitchCents = nv.pitchCents;
    v.note = note;
    v.pitch = note;
    v.held = true;
    const float glide = std::max(0.02f, p_[kGlide]);
    for (int k = 0; k < v.nSingers; ++k) {
        Singer& s = v.s[k];
        s.c -= d * 100.f;  // the sung pitch is continuous; the dynamics carry it to the new note
        s.omega = 3.6f / glide * (1.f + 0.1f * lifeK * s.rng.gauss());
        s.zeta = clampf(0.66f + 0.05f * lifeK * s.rng.gauss(), 0.4f, 0.9f);
        s.dev = lifeK * 0.9f * s.rng.gauss() + (v.nSingers > 1 ? 2.f * lifeK * p_[kEnsemble] * 0.01f * s.rng.gauss() : 0.f);
    }
}

// ---------------------------------------------------------------------------------------------------------------
void Voices::control(NoteVoice& v, float dt, int n) {
    const int style = std::max(0, std::min((int)(p_[kStyle] + 0.5f), kNumStyles - 1));
    const StyleSpec& st = kStyles[style];
    const float lifeK = organic_.life() * 2.f;
    v.time += dt;
    v.onsetT += dt;
    v.fadePrev = v.fade;
    if (v.fadeStep > 0.f) {
        if (v.fade <= 0.f) {
            v.active = false;
            return;
        }
        v.fade = std::max(0.f, v.fade - v.fadeStep * (float)n);
    }
    const float dyn = p_[kDynamics] * 0.01f;
    float eff = effortBase() + st.effort + dyn * (v.vel - 0.7f) * 0.9f + v.var.hardness * 0.7f;
    if (v.expr) eff += (v.xP - 0.5f) * 0.7f;
    eff = clampf(eff, 0.f, 1.f);
    v.effort = eff;
    // velocity, and a partial compensation of the rise of loudness with pitch (+4.5 dB / octave at constant Ee)
    const float velGain = std::pow(std::max(v.vel, 0.02f) / 0.8f, dyn * 0.9f) *
                          std::pow(midiToHz(v.pitch) / 220.f, -0.42f);
    const float breath = clampf(p_[kBreath] * 0.01f + st.breath + v.var.noise * 0.4f, 0.f, 1.f);
    // a choir sums nearly independent voices: its crest factor is higher than a soloist's (Gaussian-like peaks),
    // so it is normalised a little more than 1/sqrt(S) (16 singers: RMS 2.2 dB below a soloist)
    const float choirNorm = std::pow((float)v.nSingers, -0.68f);
    v.sigJ = 0.0055f * lifeK * st.jitter * (1.f + 0.6f * breath);
    v.sigS = 0.035f * lifeK * st.jitter * (1.f + 0.6f * breath);
    // ---- articulation: vowel (articulators move with a ~65 ms time constant), jaw, hum, onsets
    float vt = p_[kVowel] + v.var.position * 5.f;
    const float vd = p_[kVowelDrift] * 0.01f;
    if (vd > 0.f) vt += 1.1f * vd * v.vowelDrift.tick(n);
    if (v.expr) vt += (v.xT - 0.5f) * 3.f;
    v.vowel = wrapVowel(v.vowel + vowelDelta(v.vowel, vt) * onePole(dt, 0.065f));
    // F1 tuning: above the vowel's first formant, singers open the jaw (Sundberg 1975; Joliveau et al. 2004)
    {
        int v0, v1;
        float t;
        vowelPair(v.vowel, v0, v1, t);
        const float lenK = kTypes[v.type].len * p_[kSize] * 0.01f;
        const float f1 = (nominalF1(v.cls, v0) + t * (nominalF1(v.cls, v1) - nominalF1(v.cls, v0))) / lenK;
        const float f1a = nominalF1(v.cls, kTA) / lenK;
        const float f0 = midiToHz(v.pitch);
        float jaw = 0.f;
        if (style != kOvertoneStyle && f1a > f1 + 20.f) jaw = clampf((1.25f * f0 - 0.92f * f1) / (f1a - 0.92f * f1), 0.f, 1.5f);
        v.jaw += (jaw - v.jaw) * onePole(dt, 0.08f);
    }
    // overtone target: a harmonic of the drone, wandering in a pentatonic set or following the chord
    if (style == kOvertoneStyle) {
        const float base = p_[kOvertone];
        const float motion = p_[kOtMotion] * 0.01f;
        v.otTimer -= dt;
        if (v.otTimer <= 0.f) {
            Singer& s0 = v.s[0];
            static const float kSet[7] = {6.f, 7.f, 8.f, 9.f, 10.f, 12.f, 13.f};
            float target = base;
            if (motion > 0.01f) {
                const int i = (int)(s0.rng.uniform() * 7.f) % 7;
                target = base + motion * (kSet[i] - 9.f) * 0.8f;
                target = std::round(target);
            }
            if (p_[kOtFollow] > 0.5f && numChord_ > 0) {
                float best = target, bestD = 1e9f;
                for (int h = 5; h <= 16; ++h) {
                    const float pitch = v.pitch + 12.f * std::log2((float)h);
                    float dmin = 1e9f;
                    for (int c = 0; c < numChord_; ++c) {
                        float dd = std::fmod(pitch - chord_[c], period_);
                        if (dd < 0.f) dd += period_;
                        dd = std::min(dd, period_ - dd);
                        dmin = std::min(dmin, dd);
                    }
                    const float cost = dmin + 0.04f * std::fabs((float)h - target);
                    if (dmin < 0.45f && cost < bestD) { bestD = cost; best = (float)h; }
                }
                target = best;
            }
            v.otTarget = target;
            v.otTimer = motion > 0.01f ? (1.6f - 1.1f * motion) * (0.6f + 0.8f * s0.rng.uniform()) : 0.25f;
        }
        v.otH += (v.otTarget - v.otH) * onePole(dt, 0.06f);
    }
    // hum, nasalisation and consonant onsets
    {
        const float hum = p_[kHum] * 0.01f;
        float closeHum = smoothstep(0.3f, 0.95f, hum);
        float vel = std::min(1.f, hum * 2.2f) + p_[kNasal] * 0.01f;
        float conVel = 0.f;  // "m", "n": the velum is open during the closure and closes just after
        if (v.onset == kOnM || v.onset == kOnN) conVel = 1.f - smoothstep(0.09f, 0.22f, v.onsetT);
        // the articulators move at their own speed (velum ~60 ms, lips / tongue ~40 ms, larynx ~80 ms)
        v.closure += (closeHum - v.closure) * onePole(dt, 0.04f);
        v.velum += (clampf(std::max(vel, conVel), 0.f, 1.f) - v.velum) * onePole(dt, conVel > 0.f ? 0.015f : 0.06f);
        v.ring += (clampf(st.ring + p_[kRing] * 0.01f, 0.f, 1.f) - v.ring) * onePole(dt, 0.08f);
        v.otAmt += ((style == kOvertoneStyle ? 1.f : 0.f) - v.otAmt) * onePole(dt, 0.06f);
    }
    // ---- singers
    const float hOnset = v.onset == kOnH ? smoothstep(0.07f, 0.14f, v.onsetT) : 1.f;
    const float hBoost = v.onset == kOnH ? 1.f + 3.f * (1.f - smoothstep(0.05f, 0.16f, v.onsetT)) : 1.f;
    const float attack = std::max(0.01f, p_[kAttack]);
    const float release = std::max(0.03f, p_[kRelease]) * v.var.decay;
    const float vib = p_[kVibrato];
    const float wearK = 1.f + organic_.wear();
    bool sounding = v.held;
    for (int k = 0; k < v.nSingers; ++k) {
        Singer& s = v.s[k];
        if (!s.active) continue;
        s.time += dt;
        const float local = s.time - s.delay;
        const bool gate = v.held && local >= 0.f;
        // attack: 80 % of the drive after Attack; release: -20 dB after Release, silent (-54 dB) after 2.3 x Release
        const float tau = gate ? attack * s.attMul / 3.f : release * s.relMul / 4.f;
        const float a = onePole(dt, tau);
        s.d1 += a * ((gate ? 1.f : 0.f) - s.d1);
        s.d2 += a * (s.d1 - s.d2);
        const float d = s.d2;
        if (d > 2e-3f || gate) sounding = true;
        // source: vocal effort -> Rd (spectral tilt) and Ee (strength); breathier when the drive is low
        // The phonation pressure (drive d) sets the flow amplitude; the glottal shape Rd then sets how sharp the
        // closure is: Ee = Up / (T0 up(Rd)) (Fant 1995: Rd ~ Up / (Ee T0)). A breathier glottis (onset, release,
        // Breath) thus has a weaker excitation for the same flow, as in a real voice.
        const float e = clampf(eff + s.effortDev, 0.f, 1.f);
        const float rdRef = clampf(2.1f * std::pow(0.62f / 2.1f, e) * st.rdMul * s.rdMul, 0.3f, 2.7f);
        s.rd = clampf(rdRef * (1.f + 0.45f * (1.f - d)) + 0.7f * breath, 0.3f, 2.7f);
        const float drv = s.drift.tick(n);
        const float eeNote = dbToGain((e - 0.55f) * 20.f + 0.5f * lifeK * drv) * velGain;
        const float voicing = smoothstep(0.03f, 0.22f, d) * st.voicing * hOnset;
        const float shape = lfShape(rdRef).up / lfShape(s.rd).up;
        s.ee = eeNote * voicing * choirNorm * std::pow(d, 1.3f) * shape * st.gain;
        const float br = clampf(breath + s.breathAdd, 0.f, 1.f);
        s.noise = kNoiseCal * st.noise * st.gain * br * dbToGain((e - 0.55f) * 14.f) * velGain * d * choirNorm * hBoost;
        s.leak = v.onset == kOnH && hOnset < 1.f ? 1.f : 0.12f + 0.7f * br;
        if (measureWhisper) {  // test: white noise at a closed glottis (the tract's transfer function in the output)
            s.ee = 0.f;
            s.noise = 4.f * kNoiseCal * d * choirNorm;
            s.leak = 1.f;
            s.rgOpen = 0.97f;
        }
        s.rgOpen = 0.45f + 0.4f * clampf((2.7f - s.rd) / 2.4f, 0.f, 1.f);
        // pitch: second-order dynamics towards the note (scoop, overshoot, legato), vibrato, drift, flutter
        const float acc = -s.omega * s.omega * s.c - 2.f * s.zeta * s.omega * s.cv;
        s.cv += acc * dt;
        s.c += s.cv * dt;
        if (local > s.vibDelay) s.vibAmt = std::min(1.f, s.vibAmt + dt / 0.5f);
        s.vibPh += kTwoPi * s.vibRate * (1.f + 0.035f * lifeK * drv) * dt;
        if (s.vibPh > kTwoPi) s.vibPh -= kTwoPi;
        const float vibC = vib * s.vibDepthMul * s.vibAmt * (1.f + 0.12f * lifeK * drv) * std::sin(s.vibPh);
        s.eeAm = 1.f + 0.0015f * vibC;  // the vibrato also breathes in loudness
        s.flutter += onePole(dt, 0.02f) * (s.rng.gauss() * 4.f - s.flutter);
        const float cents = s.c + vibC + lifeK * wearK * (1.6f * drv + 0.35f * s.flutter) + s.dev + s.pitchBias +
                            v.var.pitchCents + 1.7f * organic_.wear() * organic_.keyGauss(v.note, 1u) + v.xBs * 100.f;
        s.f0 = midiToHz(v.pitch + cents * 0.01f);
    }
    v.xBs += (v.xB - v.xBs) * onePole(dt, 0.01f);
    if (!sounding) {
        float e = 0.f;
        for (int gi = 0; gi < v.nGroups; ++gi) e += v.g[gi].tract.energy();
        if (e < 1e-10f) {
            v.active = false;
            return;
        }
    }
    // ---- tracts
    const float width = p_[kWidth] * 0.01f;
    const bool fast = v.onsetT < 0.3f;
    for (int gi = 0; gi < v.nGroups; ++gi) {
        Group& g = v.g[gi];
        const float pn = clampf(g.pan * width + v.var.pan, -1.f, 1.f);
        g.gL = std::cos((pn + 1.f) * kPi * 0.25f);
        g.gR = std::sin((pn + 1.f) * kPi * 0.25f);
        g.countdown -= dt;
        if (g.countdown <= 0.f) {
            const float interval = fast ? 0.0008f : (v.fine ? 0.0015f : 0.002f);
            g.countdown += interval;
            if (g.countdown < 0.f) g.countdown = 0.f;
            // nothing moved (a held vowel): the tract keeps its shape
            const float sig[6] = {v.vowel, v.jaw, v.closure, v.velum, v.ring, v.otAmt};
            bool moved = v.otAmt > 1e-3f || fast;
            for (int k = 0; k < 6; ++k) moved = moved || std::fabs(sig[k] - g.sig[k]) > 2e-4f;
            if (moved) {
                const int ramp = std::max(1, (int)(interval * v.fsT + 0.5f));
                updateAreas(v, g, ramp);
                for (int k = 0; k < 6; ++k) g.sig[k] = sig[k];
            }
        }
    }
}

void Voices::updateAreas(NoteVoice& v, Group& g, int ramp) {
    Articulation a;
    a.micro[0] = g.micro[0];
    a.micro[1] = g.micro[1];
    a.micro[2] = g.micro[2];
    a.vowel = wrapVowel(v.vowel + g.vowelBias);
    a.jaw = v.jaw;
    a.ring = v.ring;
    const int place = (int)(p_[kHumType] + 0.5f);
    float lips = 0.f, tip = 0.f, dor = 0.f;
    if (place == 0) lips = v.closure;
    else if (place == 1) tip = v.closure;
    else dor = v.closure;
    if (v.onset == kOnM || v.onset == kOnN || v.onset == kOnL) {
        const float con = 1.f - smoothstep(0.075f, 0.15f, v.onsetT);
        if (v.onset == kOnM) lips = std::max(lips, con);
        else if (v.onset == kOnN) tip = std::max(tip, con);
        else tip = std::max(tip, 0.78f * con);
    }
    a.lips = lips;
    a.tip = tip;
    a.dorsum = dor;
    a.velum = v.velum;
    float lossScale = 1.f;
    float areas[kMaxN];
    if (v.otAmt > 1e-3f) {
        // the overtone singer tunes the sharp front-cavity resonance onto a harmonic of the drone by ear: first a
        // guess from the nominal tube (scaled by this tract's length), then a feedback loop on the resonance actually
        // heard (exact gain of this tube around the last estimate)
        const float focus = p_[kOtFocus] * 0.01f;
        lossScale = 1.f - 0.82f * focus * v.otAmt;
        const int N = g.tract.sections();
        const float nNom = std::round(classLength(v.cls) * 96000.f / kSoundSpeed);
        const float toNominal = ((float)N / v.fsT) * (96000.f / nNom);
        const float fT = v.otH * midiToHz(v.pitch + v.xBs);
        // the shape is fully formed while singing overtones (OT focus sets how sharp, lossless, the front cavity is);
        // entering / leaving the style, the tract moves between the vowel and this shape
        a.vowel = wrapVowel(a.vowel + vowelDelta(a.vowel, kOvertoneVowel) * v.otAmt);
        a.overtone = v.otAmt;
        if (g.otF <= 0.f || std::fabs(fT / std::max(g.otTarget, 1.f) - 1.f) > 0.08f) {
            // a new target far away: the first guess from the nominal tube (a jump only at the very start)
            const float guess = overtonePosition(v.cls, fT * toNominal);
            g.otM = g.otF <= 0.f && g.otTarget <= 0.f ? guess : g.otM + clampf(guess - g.otM, -0.03f, 0.03f);
            g.otF = 0.f;
        }
        g.otTarget = fT;
        a.otPos = g.otM;
        buildAreas(v.cls, a, N, areas);
        const float heard = resonanceNear(areas, N, v.fsT, g.otF > 0.f ? g.otF : fT, 0.08f, lossScale);
        g.otF = heard;
        const float slope = overtoneSlope(v.cls, g.otM) / toNominal;
        // the tongue has a finite speed: at most 0.03 of its range per update (a full sweep in ~60 ms)
        g.otM = clampf(g.otM + clampf(0.7f * (fT - heard) / slope, -0.03f, 0.03f), 0.f, 1.f);
        a.otPos = g.otM;
    }
    const float port = buildAreas(v.cls, a, g.tract.sections(), areas);
    g.tract.setAreas(areas, port, lossScale, ramp);
}

void Voices::newPeriod(NoteVoice& v, Singer& s) {
    const float jit = v.sigJ * s.rng.gauss();
    const float shim = v.sigS * s.rng.gauss();
    const float T = v.fsT / std::max(s.f0, 20.f) * (1.f + jit);
    const float ee = s.ee * s.eeAm * std::max(0.f, 1.f + shim);
    Glottis& gl = s.glot;
    const float t0 = gl.t - gl.T;
    gl.startPeriod(T, s.rd, ee, t0);
    gl.voiced = ee > 1e-7f;
    if (periodLog && &s == &v.s[0] && periodLog->size() < periodLog->capacity()) periodLog->push_back({T, ee});
}

void Voices::renderVoice(NoteVoice& v, int fineN, int coarseN) {
    const int m = v.fine ? fineN : coarseN;
    if (m <= 0) return;
    float* busL = v.fine ? fineL_.data() : coarseL_.data();
    float* busR = v.fine ? fineR_.data() : coarseR_.data();
    float* src = src_.data();
    float* rg = rg_.data();
    float* nmod = nmod_.data();
    float* out = tout_.data();
    for (int gi = 0; gi < v.nGroups; ++gi) {
        Group& g = v.g[gi];
        std::fill(src, src + m, 0.f);
        std::fill(nmod, nmod + m, 0.f);
        const bool single = g.n == 1;
        float rgConst = 0.9f;
        for (int j = 0; j < g.n; ++j) {
            Singer& s = v.s[g.idx[j]];
            if (!s.active) continue;
            Glottis& gl = s.glot;
            const float nz = s.noise, leak = s.leak;
            const float rgC = measureWhisper ? 0.97f : 0.97f - 0.2f * leak, rgO = s.rgOpen;
            rgConst = 0.5f * (rgC + rgO);
            for (int i = 0; i < m; ++i) {
                const float e = gl.tick();
                const float fl = gl.voiced ? clampf(gl.flow * gl.upInv, 0.f, 1.f) : 0.f;
                src[i] += e;
                const float nm = nz * (leak + (1.f - leak) * fl);
                nmod[i] += single ? nm : nm * nm;  // one singer: the amplitude itself (no square root needed)
                if (single) rg[i] = rgC - (rgC - rgO) * fl;
                if (gl.t >= gl.T) newPeriod(v, s);
            }
        }
        // aspiration: turbulence noise at the glottis, band-limited, modulated by the flow of each singer
        for (int i = 0; i < m; ++i) {
            const float w = g.noise.bi();
            g.nzLp += g.nzA * (w - g.nzLp);
            g.nzHp += g.nzB * (g.nzLp - g.nzHp);
            src[i] += (measureWhisper ? w : g.nzLp - g.nzHp) * (single ? nmod[i] : std::sqrt(nmod[i]));
        }
        std::fill(out, out + m, 0.f);
        g.tract.render(src, single ? rg : nullptr, rgConst, out, m);
        if (!g.tract.finite()) {  // never expected; a safety net for extreme parameter jumps
            g.tract.clear();
            std::fill(out, out + m, 0.f);
        }
        float f = v.fadePrev;
        const float df = (v.fade - v.fadePrev) / (float)m;
        const float sm = 0.002f;
        for (int i = 0; i < m; ++i) {
            g.gLs += sm * (g.gL - g.gLs);
            g.gRs += sm * (g.gR - g.gRs);
            f += df;
            const float y = out[i] * f;
            g.itd[g.itdW] = y;
            busL[i] += g.itd[(g.itdW - g.dL) & (Group::kItd - 1)] * g.gLs;
            busR[i] += g.itd[(g.itdW - g.dR) & (Group::kItd - 1)] * g.gRs;
            g.itdW = (g.itdW + 1) & (Group::kItd - 1);
        }
    }
}

void Voices::Upsampler::run(const float* inL, const float* inR, int m, float* outL, float* outR, int n) {
    if (D == 1) {
        for (int i = 0; i < n; ++i) {
            outL[i] += inL[i];
            outR[i] += inR[i];
        }
        return;
    }
    const float invD = 1.f / (float)D;
    for (int c = 0; c < 2; ++c) {
        const float* in = c == 0 ? inL : inR;
        float* out = c == 0 ? outL : outR;
        float* hh = h[c];
        auto at = [&](int j) { return j < 4 ? hh[j] : in[j - 4]; };
        // output t (phase-relative) uses x[K-3..K], K = floor(t / D): indices r .. r + 3 of [h0 h1 h2 h3 in...]
        int t = phase;
        int r = phase == 0 ? 1 : 0;
        for (int j = 0; j < n; ++j) {
            const int q = t % D;
            if (j > 0 && q == 0) ++r;
            const float fr = (float)q * invD;
            const float x0 = at(r), x1 = at(r + 1), x2 = at(r + 2), x3 = at(r + 3);
            const float c1 = 0.5f * (x2 - x0), c2 = x0 - 2.5f * x1 + 2.f * x2 - 0.5f * x3;
            const float c3 = 0.5f * (x3 - x0) + 1.5f * (x1 - x2);
            out[j] += ((c3 * fr + c2) * fr + c1) * fr + x1;
            ++t;
        }
        // keep the last four low-rate samples
        float nh[4];
        for (int j = 0; j < 4; ++j) nh[j] = at(m + j);
        for (int j = 0; j < 4; ++j) hh[j] = nh[j];
    }
    phase = (phase + n) % D;
}

void Voices::processChunk(float* outL, float* outR, int n) {
    const float dt = (float)n / fs_;
    const int m1 = up1_.need(n), m2 = up2_.need(n);
    std::fill(fineL_.begin(), fineL_.begin() + m1, 0.f);
    std::fill(fineR_.begin(), fineR_.begin() + m1, 0.f);
    std::fill(coarseL_.begin(), coarseL_.begin() + m2, 0.f);
    std::fill(coarseR_.begin(), coarseR_.begin() + m2, 0.f);
    for (auto& v : pool_) {
        if (!v.active) continue;
        control(v, dt, n);
        if (v.active) renderVoice(v, m1, m2);
    }
    std::fill(mixL_.begin(), mixL_.begin() + n, 0.f);
    std::fill(mixR_.begin(), mixR_.begin() + n, 0.f);
    up1_.run(fineL_.data(), fineR_.data(), m1, mixL_.data(), mixR_.data(), n);
    up2_.run(coarseL_.data(), coarseR_.data(), m2, mixL_.data(), mixR_.data(), n);
    // output: distance (air absorption, softer), level, DC, safety limiter
    const float lvT = dbToGain(p_[kLevel]) * kOutCal * measureTrim;
    const float dsT = p_[kDistance] * 0.01f;
    const float sm = onePole(dt, 0.03f);
    const float lv0 = levelS_, ds0 = distS_;
    levelS_ += (lvT - levelS_) * sm;
    distS_ += (dsT - distS_) * sm;
    const float fc = 19000.f * std::pow(0.22f, distS_);
    const float a = 1.f - std::exp(-kTwoPi * std::min(fc, 0.45f * fs_) / fs_);
    const float g0 = lv0 * (1.f - 0.3f * ds0), g1 = levelS_ * (1.f - 0.3f * distS_);
    const float dg = (g1 - g0) / (float)n;
    float g = g0;
    for (int i = 0; i < n; ++i) {
        g += dg;
        lpL_ += a * (mixL_[i] - lpL_);
        lpR_ += a * (mixR_[i] - lpR_);
        float l = dcL_.tick(lpL_) * g, r = dcR_.tick(lpR_) * g;
        const float pk = std::max(std::fabs(l), std::fabs(r));
        limEnv_ = pk > limEnv_ ? pk : pk + (limEnv_ - pk) * limRel_;
        if (limEnv_ > kLimit && !bypassLimiter) {
            const float k = kLimit / limEnv_;
            l *= k;
            r *= k;
        }
        outL[i] += l;
        outR[i] += r;
    }
    lpL_ = flushDenorm(lpL_);
    lpR_ = flushDenorm(lpR_);
}

void Voices::process(float* outL, float* outR, int numSamples) {
    if (!prepared_) return;
    ScopedNoDenormals nd;
    organic_.advance(numSamples, fs_);
    int done = 0;
    while (done < numSamples) {
        const int n = std::min(maxChunk_, numSamples - done);
        processChunk(outL + done, outR + done, n);
        done += n;
    }
}

}  // namespace pnb
