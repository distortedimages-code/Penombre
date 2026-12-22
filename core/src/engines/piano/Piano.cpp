// Penombre — "Piano" engine (Instrument wrapper): parameters, voices, organic layer, pedals. See Piano.h.
#include "Piano.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "../Macros.h"

namespace pnb {

using namespace piano;

namespace {
constexpr float kOutCal = 0.0072f;   // bridge force (N) -> output, before the per-model calibration (+4 dB over the
                                     // common -15 dBFS reference: the piano's wide velocity range left it ~6 dB
                                     // under the other engines on the same phrase, tools/audition.cpp)
constexpr float kMechCal = 0.045f;   // action noises
constexpr float kThockCal = 0.05f;   // hammer impact radiation
constexpr float kLimit = 0.89f;      // safety limiter ceiling (-1 dBFS)
constexpr float kFade = 0.012f;      // fade of a stolen voice (s)

inline uint32_t hashKey(float note, uint32_t salt) {
    uint32_t h = (uint32_t)(std::lround(note * 64.f) + 65536) * 0x9E3779B1u ^ (salt * 0x85EBCA6Bu);
    h ^= h >> 16; h *= 0x7feb352du; h ^= h >> 15; h *= 0x846ca68bu; h ^= h >> 16;
    return h;
}
inline float uni(uint32_t h) { return (float)(h >> 8) * (1.f / 16777216.f); }
inline float keyPan(float note) { return clampf((note - 64.5f) / 43.5f, -1.f, 1.f); }
}  // namespace

float Piano::measureTrim = 1.f;
float Piano::glideScale = 1.f;

void Piano::addParams(ParamBuilder& b) {
    // Indices are checked against the Param enum (tests/engines/piano/test_piano.cpp).
    std::vector<std::string> models;
    for (int m = 0; m < kNumModels; ++m) models.push_back(modelSpec(m).name);
    std::vector<std::string> preps;
    for (int p = 0; p < kNumPreps; ++p) preps.push_back(prepName(p));
    b.setSection("Model");
    b.choice("model", "Model", models, kConcertGrand);
    b.setSection("Hammer");
    b.f("hardness", "Hardness", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("dynamics", "Dynamics", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("strike", "Strike point", -100.f, 100.f, 0.f, 1.f, "%");
    b.f("moderator", "Felt", 0.f, 100.f, 0.f, 1.f, "%");
    b.f("unacorda", "Una corda", 0.f, 100.f, 0.f, 1.f, "%");
    b.setSection("Strings");
    b.f("unison", "Unison", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("stiffness", "Stiffness", 0.f, 200.f, 100.f, 1.f, "%");
    b.f("sustain", "Sustain", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("brightness", "Brightness", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("stretch", "Stretch", 0.f, 200.f, 100.f, 1.f, "%");
    b.f("phantom", "Phantom", 0.f, 100.f, 50.f, 1.f, "%");
    b.setSection("Body");
    b.f("soundboard", "Soundboard", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("lid", "Lid", 0.f, 100.f, 70.f, 1.f, "%");
    b.f("distance", "Distance", 0.f, 100.f, 35.f, 1.f, "%");
    b.f("width", "Width", 0.f, 100.f, 70.f, 1.f, "%");
    b.setSection("Pedal & dampers");
    b.f("pedal", "Pedal", 0.f, 100.f, 0.f, 1.f, "%");
    b.toggle("autopedal", "Auto pedal", false);
    b.f("sympathy", "Sympathy", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("damper", "Dampers", 0.f, 100.f, 50.f, 1.f, "%");
    b.setSection("Mechanics");
    b.f("mechanics", "Mechanics", 0.f, 100.f, 40.f, 1.f, "%");
    b.f("pedalnoise", "Pedal noise", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("relnoise", "Release", 0.f, 100.f, 50.f, 1.f, "%");
    b.setSection("Prepared");
    b.choice("prep", "Preparation", preps, kPrepMixed);
    b.f("prepamount", "Prep amount", 0.f, 100.f, 60.f, 1.f, "%");
    b.f("preppos", "Prep place", 0.f, 100.f, 40.f, 1.f, "%");
    Organic::addParams(b, 50.f, 20.f);
    b.setSection("Play");
    b.i("voices", "Voices", 1, kMaxVoices, kMaxVoices);
    static const LayerItem kLayer[8] = {
        {"model", nullptr, {}},
        {"m_touch", "Touch", {{"hardness", 0.30f}, {"dynamics", 0.25f}, {"mechanics", 0.10f}}},
        {"m_colour", "Colour", {{"brightness", 0.40f}, {"hardness", 0.15f}, {"lid", 0.25f}, {"distance", -0.20f}}},
        {"moderator", nullptr, {}},
        {"pedal", nullptr, {}},
        {"m_resonance", "Resonance", {{"sustain", 0.30f}, {"sympathy", 0.40f}, {"soundboard", 0.30f}, {"damper", -0.25f}}},
        {"m_distance", "Distance", {{"distance", 0.45f}, {"width", -0.20f}, {"mechanics", -0.25f}, {"soundboard", 0.15f}}},
        {"m_age", "Age", {{"wear", 0.50f}, {"unison", 0.30f}, {"mechanics", 0.20f}, {"hardness", 0.10f}}},
    };
    addLayer(b, kLayer);
}

Piano::Piano() {
    ParamLayout lay;
    ParamBuilder b(lay, "x.", "T", "S");
    addParams(b);
    for (int i = 0; i < kNumParams; ++i) p_[i] = lay.def(i).def;
    organic_.setInstrument(seed_);
    organic_.setParams(p_[kLife], p_[kWear]);
}

void Piano::setInstanceSeed(uint32_t seed) {
    seed_ = seed;
    organic_.setInstrument(seed);
    tuningDirty_ = true;
    if (prepared_) body_.setModel(model_, seed_, quality_);
}

void Piano::prepare(double sampleRate, int maxBlock) {
    fs_ = (float)sampleRate;
    maxBlock_ = std::max(1, maxBlock);
    for (auto& v : pool_) v.allocate(fs_, 13.f);
    body_.prepare(fs_);
    body_.setModel(model_, seed_, quality_);
    mech_.prepare(fs_);
    mech_.setModel(model_);
    symp_.prepare(fs_);
    symp_.setQuality(quality_);
    const size_t mb = (size_t)maxBlock_;
    for (auto& z : zone_) z.assign(mb, 0.f);
    thock_.assign(mb, 0.f);
    mechL_.assign(mb, 0.f);
    mechR_.assign(mb, 0.f);
    drive_.assign(mb, 0.f);
    outL_.assign(mb, 0.f);
    outR_.assign(mb, 0.f);
    dcL_.prepare(fs_, 5.f);
    dcR_.prepare(fs_, 5.f);
    limRel_ = std::exp(-1.f / (0.15f * fs_));
    preparedQuality_ = quality_;
    prepared_ = true;
    tuningDirty_ = true;
    reset();
}

void Piano::reset() {
    for (auto& v : pool_) v.reset();
    for (int i = 0; i < kMaxVoices; ++i) slot_[i] = Slot{i, 60.f, 0.8f, false};
    alloc_ = VoiceAllocator<kMaxVoices>();
    body_.reset();
    mech_.reset();
    symp_.reset();
    dcL_.reset();
    dcR_.reset();
    limEnv_ = 0.f;
    pedal_ = p_[kAutoPedal] > 0.5f ? 1.f : p_[kPedal] * 0.01f;
    pedalDown_ = pedal_ > 0.35f;
    autoDip_ = 0.f;
    tuningDirty_ = true;
}

void Piano::setParams(const float* p) {
    const int oldModel = model_;
    const float oldStretch = p_[kStretch], oldWear = p_[kWear], oldSustain = p_[kSustain], oldBright = p_[kBrightness];
    for (int i = 0; i < kNumParams; ++i) p_[i] = p[i];
    model_ = std::max(0, std::min((int)(p_[kModel] + 0.5f), kNumModels - 1));
    maxVoices_ = std::max(1, std::min((int)(p_[kVoices] + 0.5f), kMaxVoices));
    organic_.setParams(p_[kLife], std::min(100.f, p_[kWear] + 100.f * modelSpec(model_).wear));
    if (model_ != oldModel || oldStretch != p_[kStretch] || oldWear != p_[kWear] || oldSustain != p_[kSustain] ||
        oldBright != p_[kBrightness])
        tuningDirty_ = true;
    if (prepared_ && model_ != oldModel) {
        body_.setModel(model_, seed_, quality_);
        mech_.setModel(model_);
    }
}

float Piano::effWear() const { return clampf(p_[kWear] * 0.01f + modelSpec(model_).wear, 0.f, 1.f); }
float Piano::effModerator() const {
    const float m0 = modelSpec(model_).moderator;
    return clampf(m0 + (1.f - m0) * p_[kModerator] * 0.01f, 0.f, 1.f);
}

float Piano::tunedPitch(float note) const {
    return note + 0.01f * (stretchCents(model_, note) * p_[kStretch] * 0.01f + organic_.keyCents(note));
}

// ---------------------------------------------------------------------------------------------------------------
NoteSetup Piano::makeSetup(float note, float vel, const NoteVariation& nv, float memory, bool draw) const {
    (void)draw;
    NoteSetup s;
    const ModelSpec& S = modelSpec(model_);
    const KeyPhysics kp = keyPhysics(model_, note);
    const float wear = effWear(), mod = effModerator();
    const float life = organic_.life();
    const float lifeMem = std::min(1.f, 2.f * life);
    const float uc = clampf(p_[kUnaCorda] * 0.01f, 0.f, 1.f);
    const float n = clampf(note, 21.f, 108.f);

    // ---- tuning: stretch, the key's own error, the strings of the unison, the second polarisation
    const float base = stretchCents(model_, note) * p_[kStretch] * 0.01f + organic_.keyCents(note) + 0.25f * nv.pitchCents;
    const int N = kp.strings;
    s.strings = N;
    const float spread = S.unisonCents * (p_[kUnison] / 50.f) * nv.spread * organic_.keySpread(note) * (1.f + 1.2f * wear);
    float off[4] = {0.f, 0.f, 0.f, 0.f};
    if (N == 3) { off[0] = -0.5f * spread; off[1] = 0.06f * spread; off[2] = 0.44f * spread; }
    else if (N == 2) { off[0] = -0.5f * spread; off[1] = 0.5f * spread; }
    for (int k = 0; k < N && N > 1; ++k) off[k] += 0.2f * spread * organic_.keyGauss(note, 11u + (uint32_t)k);
    float mean = 0.f;
    for (int k = 0; k < N; ++k) mean += off[k];
    mean /= (float)N;
    for (int k = 0; k < N; ++k) off[k] -= mean;
    off[3] = off[0] + S.polCents * (1.f + 2.f * wear) * (0.6f + 0.4f * organic_.keyGauss(note, 20u));
    for (int k = 0; k < 4; ++k) {
        const float c = (k < N || k == 3) ? off[k] : off[0];
        s.f1[k] = midiToHz(note + 0.01f * (base + c));
    }
    // ---- strings
    s.B = std::max(0.f, kp.B * p_[kStiffness] * 0.01f * (1.f + 0.15f * wear * organic_.keyGauss(note, 21u)));
    s.Z = kp.Z;
    s.length = kp.length;
    const float kd = nv.decay * organic_.keyDecay(note);
    s.t60After = kp.t60After * kd * (1.f - 0.3f * wear);
    s.t60Prompt = kp.t60Prompt * kd * (1.f - 0.2f * wear);
    s.hfCorner = kp.hfCorner * (1.f - 0.45f * mod) * (1.f - 0.25f * wear);
    s.strike = clampf(kp.strike * std::exp2(0.5f * p_[kStrike] * 0.01f) * (1.f + 0.7f * nv.position), 0.03f, 0.3f);
    s.maxStages = quality_ <= 0 ? 10 : kMaxStages;
    s.t60Mul = std::pow(3.f, (p_[kSustain] - 50.f) / 50.f);
    s.hfMul = std::pow(2.5f, (p_[kBrightness] - 50.f) / 50.f);
    s.polCouple = 0.5f + 0.4f * wear;
    s.polRadiation = 0.5f;

    // ---- hammer: velocity -> speed, felt (voicing, wear, una corda, moderator, key memory)
    const float h = (p_[kHardness] - 50.f) / 50.f;
    float dec = 0.9f * h + 0.7f * nv.hardness + 2.5f * organic_.keyBrightness(note) + 0.45f * wear + 0.08f * memory * lifeMem;
    if (S.grand) dec -= 0.3f * uc;  // the shifted hammer strikes the softer, unworn felt
    const float P = kp.hamP + 0.2f * h + 0.15f * wear;
    float F1 = kp.hamK / std::pow(1000.f, kp.hamP) * std::pow(10.f, dec);  // force at 1 mm
    F1 *= std::pow(1.f + 2.5f * mod, -P);                                  // the felt strip in series
    s.hamP = P;
    s.hamK = F1 * std::pow(1000.f, P);
    s.hamMass = kp.hamMass + 0.0006f * mod;
    s.hamLambda = S.hamLambda * (1.f + 3.f * mod) * (1.f + 0.5f * wear);
    const float v = clampf(vel * nv.velocity, 0.005f, 1.f);
    const float curve = 1.0f + 1.2f * p_[kDynamics] * 0.01f;
    float speed = 0.15f + 5.85f * std::pow(v, curve);
    if (!S.grand) speed *= 1.f - 0.4f * uc;  // upright soft pedal: hammers closer to the strings (half blow)
    s.hamSpeed = speed;
    for (int k = 0; k < 3; ++k) s.laneFelt[k] = 1.f;
    if (S.grand && N >= 2) s.laneFelt[0] = 1.f - uc;  // una corda: the shifted hammer misses one string
    // string levelling: the strings of a unison are never at exactly the same height under the hammer (+-20 um on a
    // regulated piano, more when worn); the hammer meets them a few tens of microseconds apart, which smears the
    // nulls of the force spectrum; each string's felt groove is also a little different
    for (int k = 0; k < 3; ++k) {
        s.laneLevel[k] = 2e-5f * (1.f + 2.f * wear) * organic_.keyGauss(note, 30u + (uint32_t)k);
        s.laneFelt[k] *= std::max(0.3f, 1.f + (0.08f + 0.15f * wear) * organic_.keyGauss(note, 40u + (uint32_t)k));
    }
    // the horizontal polarisation: excited by the hammer's obliquity / felt grooves (5..20 % of the vertical
    // amplitude in measurements), more on worn hammers; single-string bass notes rely on it for their aftersound
    s.hKappa = (N == 1 ? 0.14f : 0.08f) + 0.04f * std::fabs(organic_.keyGauss(note, 22u)) + 0.08f * wear + 1.5f * std::fabs(nv.position);
    s.moderator = mod;
    // the strip resting on the strings: an extra decay of (4 .. 14 dB/s) x thickness (dB per period = 17.4 kd)
    s.modRest = mod * (4.f + 10.f * (n - 21.f) / 87.f) / (17.4f * s.f1[0]);
    s.delay = (int)(nv.delay * fs_);
    // ---- nonlinear string
    s.glide = glideScale;
    s.longRatio = kp.longRatio;
    // phantom partials matter in the bass and low middle (Bank & Sujbert 2005); fade them out above C4
    s.longLevel = p_[kPhantom] * 0.02f * (S.grand ? 1.f : 0.7f) * (n < 52.f ? 1.f : std::max(0.f, (64.f - n) / 12.f));
    // ---- dampers
    s.hasDamper = note <= (float)S.damperTop + 0.5f;
    s.damperT60 = 0.25f * std::exp2((60.f - n) / 24.f) * std::pow(3.f, (50.f - p_[kDamper]) / 50.f) * (1.f + 1.5f * wear);
    s.damperTime = (0.012f + 0.03f * (108.f - n) / 87.f) * (1.f + wear);
    // ---- preparation
    s.prep = -1;
    if (model_ == kPrepared) {
        int type = (int)(p_[kPrep] + 0.5f);
        float amt = p_[kPrepAmount] * 0.01f, pos = p_[kPrepPos] * 0.01f;
        if (type == kPrepMixed) {
            // a Cage table: every key its own object, mass and place (fixed for this instrument)
            const uint32_t hh = hashKey(std::round(note), seed_ ^ 0xCA6Eu);
            const float u = uni(hh), u2 = uni(hh * 0x2C1B3C6Du + 7u), u3 = uni(hh * 0x297A2D39u + 3u);
            type = u < 0.3f ? kPrepBolts : (u < 0.55f ? kPrepScrews : (u < 0.8f ? kPrepRubber : (u < 0.92f ? kPrepPaper : -1)));
            amt = clampf(amt * (0.6f + 0.8f * u2), 0.f, 1.f);
            pos = clampf(pos * (0.6f + 0.8f * u3), 0.f, 1.f);
        }
        s.prep = type;
        s.prepAmount = amt;
        s.prepPos = s.strike + 0.04f + (0.42f - s.strike) * pos;
    }
    // ---- output
    s.seed = life > 1e-4f ? nv.seed : hashKey(note, 0x5EEDu);
    s.gain = S.gain * kp.trim * kOutCal * (1.f + 1.3f * mod) * measureTrim;
    zoneWeights(note, s.zone);
    s.thock = kThockCal * (1.f + 3.f * mod) * (S.grand ? 1.f : 1.3f);
    return s;
}

NoteSetup Piano::previewSetup(float note, float velocity) const {
    NoteVariation nv;
    return makeSetup(note, velocity, nv, 0.f, false);
}

// ---------------------------------------------------------------------------------------------------------------
int Piano::freePhys() const {
    bool used[kPool] = {};
    for (int i = 0; i < kMaxVoices; ++i)
        if (pool_[slot_[i].phys].active() && !pool_[slot_[i].phys].fading()) used[slot_[i].phys] = true;
    for (int k = 0; k < kPool; ++k)
        if (!pool_[k].active() && !used[k]) return k;
    int best = -1;
    float lv = 1e9f;
    for (int k = 0; k < kPool; ++k)
        if (!used[k] && pool_[k].level() < lv) { lv = pool_[k].level(); best = k; }
    return best;
}

void Piano::noteOn(float note, float velocity) {
    if (!prepared_ || !std::isfinite(note)) return;
    note = clampf(note, 9.f, 127.f);
    velocity = clampf(velocity, 0.f, 1.f);
    auto isActive = [this](int i) { return pool_[slot_[i].phys].active() && !pool_[slot_[i].phys].fading(); };
    auto level = [this](int i) { return pool_[slot_[i].phys].level(); };
    const int si = alloc_.allocate(note, maxVoices_, isActive, level);
    if (si < 0) return;
    Slot& sl = slot_[si];
    Voice* v = &pool_[sl.phys];
    bool keep = false;
    if (v->active() && !v->fading() && std::fabs(v->note() - note) < 1e-4f) {
        keep = true;  // the same strings struck again
    } else if (v->active()) {
        if (!v->fading()) v->startFade(kFade);
        const int k = freePhys();
        if (k < 0) return;
        if (pool_[k].active()) pool_[k].reset();
        sl.phys = k;
        v = &pool_[k];
    }
    const float mem = organic_.memory(note);
    const NoteVariation nv = organic_.note(note, velocity);
    const NoteSetup s = makeSetup(note, velocity, nv, mem, true);
    v->start(s, keep);
    v->setNote(note);
    sl.note = note;
    sl.vel = velocity;
    sl.held = true;
    // the action: key bed, back check
    const ModelSpec& S = modelSpec(model_);
    const float mech = p_[kMechanics] * 0.01f * S.mech * (1.f + 0.8f * effWear()) * kMechCal * (1.f + 2.f * nv.noise);
    const float pan = keyPan(note) * 0.6f * p_[kWidth] * 0.01f;
    const float vv = clampf(velocity * nv.velocity, 0.f, 1.f);
    mech_.trigger(Mechanics::kKeyBottom, mech * std::pow(vv, 1.5f), pan, s.delay + (int)(0.002f * fs_), s.seed);
    mech_.trigger(Mechanics::kHammerCheck, 0.3f * mech * vv, pan, s.delay + (int)((0.022f + 0.01f * uni(s.seed)) * fs_),
                  s.seed * 3u + 1u);
}

void Piano::noteOff(float note) {
    if (!prepared_) return;
    const int si = alloc_.release(note);
    if (si < 0) return;
    Slot& sl = slot_[si];
    sl.held = false;
    const ModelSpec& S = modelSpec(model_);
    const float rel = p_[kReleaseNoise] * 0.01f * p_[kMechanics] * 0.01f * S.mech * (1.f + effWear()) * kMechCal;
    const float pan = keyPan(note) * 0.6f * p_[kWidth] * 0.01f;
    const uint32_t sd = organic_.life() > 1e-4f ? organic_.rng().next() : hashKey(note, (uint32_t)(sl.vel * 1000.f));
    mech_.trigger(Mechanics::kKeyRelease, 0.35f * rel * (0.5f + 0.5f * sl.vel), pan, 0, sd);
    if (note <= (float)S.damperTop + 0.5f && pedal_ < 0.35f)
        mech_.trigger(Mechanics::kDamperFall, 0.3f * rel, pan, (int)(0.008f * fs_), sd * 5u + 2u);
}

void Piano::allNotesOff(bool hard) {
    alloc_.releaseAll();
    for (auto& s : slot_) s.held = false;
    if (hard) {
        for (auto& v : pool_) v.reset();
        symp_.reset();
        mech_.reset();
        body_.reset();
        limEnv_ = 0.f;
    }
}

// ---------------------------------------------------------------------------------------------------------------
float Piano::pedalLift(float pedal, float keyPos) const {
    // dampers start leaving the strings around 15 % of the travel, all off by 85 %; in half pedal the heavier bass
    // dampers rest more lightly (keyPos 0 = bass)
    const float l = clampf((pedal - 0.15f) / 0.7f, 0.f, 1.f);
    return std::pow(l, 0.75f + 0.5f * keyPos);
}

void Piano::setHarmony(const int* chordPcs, int numChordPcs, const int* scalePcs, int numScalePcs) {
    float c[12], s[16];
    const int nc = std::min(numChordPcs, 12), ns = std::min(numScalePcs, 16);
    for (int i = 0; i < nc; ++i) c[i] = 60.f + (float)chordPcs[i];
    for (int i = 0; i < ns; ++i) s[i] = 60.f + (float)scalePcs[i];
    setHarmonyPitches(c, nc, s, ns, 12.f);
}

void Piano::setHarmonyPitches(const float* chord, int numChord, const float* scale, int numScale, float period) {
    // automatic pedalling: the pedal is changed when the chord changes
    int pcs[12];
    const int nc = std::min(numChord, 12);
    bool changed = nc != lastChordN_;
    for (int i = 0; i < nc; ++i) {
        pcs[i] = (int)std::lround(chord[i] * 16.f);
        if (!changed && pcs[i] != lastChord_[i]) changed = true;
    }
    if (changed && lastChordN_ >= 0 && p_[kAutoPedal] > 0.5f) autoDip_ = 0.16f;
    for (int i = 0; i < nc; ++i) lastChord_[i] = pcs[i];
    lastChordN_ = nc;
    // the strings follow the tuning system: each string near a scale degree is tuned to it
    period = (period > 1.f && period < 48.f) ? period : 12.f;
    const int ns = std::min(numScale, 16);
    bool sc = ns != numScale_ || period != period_;
    for (int i = 0; i < ns; ++i)
        if (std::fabs(scale[i] - scalePitch_[i]) > 1e-4f) sc = true;
    if (sc) {
        for (int i = 0; i < ns; ++i) scalePitch_[i] = scale[i];
        numScale_ = ns;
        period_ = period;
        tuningDirty_ = true;
    }
}

void Piano::updateSympathetic(bool force) {
    const ModelSpec& S = modelSpec(model_);
    if (force || tuningDirty_ || sympModel_ != model_) {
        const float sus = std::pow(3.f, (p_[kSustain] - 50.f) / 50.f);
        const float br = std::pow(2.5f, (p_[kBrightness] - 50.f) / 50.f);
        const float wear = effWear();
        for (int i = 0; i < Sympathetic::kKeys; ++i) {
            const float key = (float)(21 + i);
            float pitch = key;
            // nearest degree of the current scale, if the tuning is not 12-TET
            if (numScale_ > 0) {
                float best = 1e9f, cand = key;
                for (int k = 0; k < numScale_; ++k) {
                    const float c = scalePitch_[k] + period_ * std::round((key - scalePitch_[k]) / period_);
                    if (std::fabs(c - key) < best) { best = std::fabs(c - key); cand = c; }
                }
                if (best <= 0.5f) pitch = cand;
            }
            pitch += 0.01f * (stretchCents(model_, key) * p_[kStretch] * 0.01f + organic_.keyCents(key));
            const KeyPhysics kp = keyPhysics(model_, key);
            symp_.setString(i, pitch, kp.t60After * sus * (1.f - 0.3f * wear), 0.12f, kp.hfCorner * br, kp.Z,
                            sympModel_ == model_ ? 0.05f : 0.f);
        }
        // duplex segments (grands): an octave and a fifth above their key, tuned by the bridge geometry (+-15 cents),
        // short and lightly damped by nothing: a faint shimmer under the treble
        for (int i = Sympathetic::kKeys; i < Sympathetic::kStrings; ++i) {
            const float key = Sympathetic::baseKey(i);
            const float pitch = Sympathetic::nominalKey(i) + 0.01f * (stretchCents(model_, key) * p_[kStretch] * 0.01f +
                                                                      15.f * organic_.keyGauss(key, 50u));
            const KeyPhysics kp = keyPhysics(model_, Sympathetic::nominalKey(i));
            symp_.setString(i, pitch, 0.5f * kp.t60After * sus, 0.05f, kp.hfCorner * br, 0.5f * kp.Z,
                            sympModel_ == model_ ? 0.05f : 0.f);
        }
        tuningDirty_ = false;
        sympModel_ = model_;
    }
    // dampers of the free strings, keys sounding in a voice muted
    bool busy[Sympathetic::kStrings] = {};
    for (const auto& v : pool_)
        if (v.active() && !v.fading()) {
            const int k = (int)std::lround(v.note()) - 21;
            if (k >= 0 && k < Sympathetic::kKeys) busy[k] = true;
        }
    for (int i = 0; i < Sympathetic::kKeys; ++i) {
        const float key = (float)(21 + i);
        const float pos = (float)i / 87.f;
        const float e = key > (float)S.damperTop + 0.5f ? 0.f : 1.f - pedalLift(pedal_, pos);
        symp_.setDamper(i, e);
        symp_.setBusy(i, busy[i]);
    }
    for (int i = Sympathetic::kKeys; i < Sympathetic::kStrings; ++i) symp_.setDamper(i, S.grand ? 0.f : 1.f);
}

// ---------------------------------------------------------------------------------------------------------------
int Piano::activeVoices() const {
    int n = 0;
    for (const auto& v : pool_) n += v.active() ? 1 : 0;
    return n;
}

int Piano::voiceOf(float note) const {
    for (int i = 0; i < kMaxVoices; ++i)
        if (std::fabs(slot_[i].note - note) < 1e-4f && pool_[slot_[i].phys].active() && !pool_[slot_[i].phys].fading())
            return slot_[i].phys;
    return -1;
}

bool Piano::isSilent() const {
    for (const auto& v : pool_)
        if (v.active()) return false;
    return symp_.silent() && mech_.silent() && body_.silent();
}

void Piano::process(float* outL, float* outR, int numSamples) {
    if (!prepared_ || numSamples <= 0) return;
    if (quality_ != preparedQuality_) {  // quality changed without prepare(): keep running, adapt what is cheap
        preparedQuality_ = quality_;
        symp_.setQuality(quality_);
        body_.setModel(model_, seed_, quality_);
    }
    ScopedNoDenormals noDenormals;
    const ModelSpec& S = modelSpec(model_);
    int pos = 0;
    while (pos < numSamples) {
        const int n = std::min(maxBlock_, numSamples - pos);
        const float dt = (float)n / fs_;
        organic_.advance(n, fs_);
        // ---- pedal (foot speed ~40 ms; automatic re-pedalling at chord changes)
        float target = p_[kPedal] * 0.01f;
        if (p_[kAutoPedal] > 0.5f) {
            if (target < 0.01f) target = 1.f;
            if (autoDip_ > 0.f) { target = 0.f; autoDip_ -= dt; }
        }
        pedal_ += (1.f - std::exp(-dt / 0.04f)) * (target - pedal_);
        const float pnoise = p_[kPedalNoise] * 0.01f * S.mech * kMechCal * 0.9f;
        if (!pedalDown_ && pedal_ > 0.4f) {
            pedalDown_ = true;
            mech_.trigger(Mechanics::kPedalDown, pnoise, 0.1f, 0, 0x9EDA1u + (uint32_t)(pedal_ * 1000.f));
        } else if (pedalDown_ && pedal_ < 0.25f) {
            pedalDown_ = false;
            mech_.trigger(Mechanics::kPedalUp, pnoise, 0.1f, 0, 0x9EDA2u + (uint32_t)(pedal_ * 1000.f));
        }
        // ---- voices: dampers, live losses, gain
        const float sus = std::pow(3.f, (p_[kSustain] - 50.f) / 50.f);
        const float br = std::pow(2.5f, (p_[kBrightness] - 50.f) / 50.f);
        for (int i = 0; i < kMaxVoices; ++i) {
            Voice& v = pool_[slot_[i].phys];
            if (!v.active() || v.fading()) continue;
            const float key = v.note();
            const bool hasDamper = key <= (float)S.damperTop + 0.5f;
            const float lift = slot_[i].held || !hasDamper ? 1.f : pedalLift(pedal_, clampf((key - 21.f) / 87.f, 0.f, 1.f));
            v.setDamper(1.f - lift);
            v.setLive(sus, br);
        }
        updateSympathetic(false);
        // ---- render
        for (auto& z : zone_) std::memset(z.data(), 0, sizeof(float) * (size_t)n);
        std::memset(thock_.data(), 0, sizeof(float) * (size_t)n);
        std::memset(mechL_.data(), 0, sizeof(float) * (size_t)n);
        std::memset(mechR_.data(), 0, sizeof(float) * (size_t)n);
        std::memset(outL_.data(), 0, sizeof(float) * (size_t)n);
        std::memset(outR_.data(), 0, sizeof(float) * (size_t)n);
        VoiceBus bus;
        for (int z = 0; z < kZones; ++z) bus.zone[z] = zone_[z].data();
        bus.thock = thock_.data();
        for (auto& v : pool_)
            if (v.active()) v.render(n, bus);
        for (int t = 0; t < n; ++t) drive_[(size_t)t] = zone_[0][(size_t)t] + zone_[1][(size_t)t] + zone_[2][(size_t)t] + zone_[3][(size_t)t];
        float* zones[kZones] = {zone_[0].data(), zone_[1].data(), zone_[2].data(), zone_[3].data()};
        symp_.process(drive_.data(), p_[kSympathy] / 50.f, n, zones);
        mech_.process(n, mechL_.data(), mechR_.data());
        BodySettings bs;
        bs.soundboard = p_[kSoundboard] * 0.01f;
        bs.lid = p_[kLid] * 0.01f;
        bs.distance = p_[kDistance] * 0.01f;
        bs.width = p_[kWidth] * 0.01f;
        bs.mech = p_[kMechanics] / 40.f;  // the hammer impact radiation follows the Mechanics control (40 % = nominal)
        bs.moderator = effModerator();
        body_.setSettings(bs);
        body_.process(zones, thock_.data(), mechL_.data(), mechR_.data(), n, outL_.data(), outR_.data());
        // ---- DC blocker and a safety limiter (inactive at normal levels)
        for (int t = 0; t < n; ++t) {
            float l = dcL_.tick(outL_[(size_t)t]), r = dcR_.tick(outR_[(size_t)t]);
            const float pk = std::max(std::fabs(l), std::fabs(r));
            limEnv_ = pk > limEnv_ ? pk : limEnv_ * limRel_ + (1.f - limRel_) * pk;
            if (limEnv_ > kLimit) {
                const float g = kLimit / limEnv_;
                l *= g;
                r *= g;
            }
            if (!std::isfinite(l) || !std::isfinite(r)) { l = r = 0.f; }
            outL[pos + t] += l;
            outR[pos + t] += r;
        }
        pos += n;
    }
}

}  // namespace pnb
