// Penombre — "Strings" engine (see Strings.h and docs/strings/README.md).
#include "Strings.h"

#include <algorithm>
#include <cstring>

#include "../Macros.h"

namespace pnb {
using namespace strings;

namespace {
constexpr float kMuS = 0.8f, kMuD = 0.35f, kDmu = kMuS - kMuD;
constexpr float kLimit = 0.89f;       // safety limiter ceiling (-1 dBFS)
// Bow-force number phi = F (mu_s - mu_d) beta / (2 Z v)  (Schelleng's maximum: phi ~ 1). Measured on the waveguide
// (tests/engines/strings): once Helmholtz motion runs it survives from phi_min ~ 0.0072 / beta (F_min ~ 1 / beta^2) to
// phi_max ~ 0.6 (torsion lowers it); from rest it is reached only inside a narrower "cold-start" band around phi ~ 0.4
// (Guettler's attack problem), so the player attacks there and then settles on the sustain force chosen by Pressure.
constexpr float kPhiMax = 0.6f;
constexpr float kPhiMinBeta = 0.0072f;
constexpr float kBetaRef = 0.075f;    // reference bow position for the loudness compensation
constexpr float kTorsQ = 10.f;        // quality factor of the torsional waves (strongly damped)
// bow hair (Pitteroff & Woodhouse 1998): tangential stiffness and damping in series with the contact. Measured on the
// engine: bow changes recover their Helmholtz motion in 50-130 ms with it, 70-500 ms without.
constexpr float kHairK = 2.0e4f;      // N/m
constexpr float kHairR = 3.0f;        // N s/m
constexpr float kBowNorm = 0.33f;    // bridge force -> output (bowed)
constexpr float kPluckNorm = 1.4f;    // bridge force -> output (plucked)
constexpr float kSymIn = 0.012f;      // bridge -> sympathetic strings
constexpr float kSymOut = 0.9f;       // sympathetic strings -> bridge (at Sympathy 100 %)
constexpr float kStealTime = 0.004f;  // fade of a stolen voice (s)

inline float smooth01(float x) {
    x = clampf(x, 0.f, 1.f);
    return x * x * (3.f - 2.f * x);
}
inline uint32_t hmix(uint32_t h, uint32_t v) {
    h ^= v + 0x9E3779B9u + (h << 6) + (h >> 2);
    h ^= h >> 16; h *= 0x7feb352du; h ^= h >> 15;
    return h;
}
/// Independent per-player deviations for a note (same structure and scale as Organic::note, without the key memory).
NoteVariation drawVariation(OrganicRng& r, float a) {
    NoteVariation v;
    v.seed = r.next() | 1u;
    const float gv = r.gauss();
    v.velocity = 1.f + a * 0.06f * gv;
    v.hardness = a * (0.04f * r.gauss() + 0.02f * gv);
    v.brightness = a * (0.035f * r.gauss() + 0.015f * gv);
    v.position = a * 0.015f * r.gauss();
    v.pitchCents = a * 1.0f * r.gauss();
    v.decay = 1.f + a * 0.045f * r.gauss();
    v.delay = a * 0.0025f * std::fabs(r.gauss());
    v.pan = a * 0.03f * r.gauss();
    v.spread = 1.f + a * 0.12f * r.gauss();
    v.noise = a * 0.08f * r.gauss();
    return v;
}
}  // namespace

// ===========================================================================
void Strings::addParams(ParamBuilder& b) {
    b.setSection("Instrument");
    b.choice("model", "Model", {"Violin", "Viola", "Cello", "Double Bass", "Viol", "Harp", "Nylon Guitar", "Steel Guitar"}, 2);
    b.i("players", "Players", 1, kMaxPlayers, 1);
    b.choice("articulation", "Articulation", {"Arco", "Spiccato", "Pizzicato", "Col legno", "Harmonics", "Tremolo"}, 0);
    b.setSection("Bow");
    b.f("pressure", "Pressure", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("bowspeed", "Bow speed", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("position", "Bow position", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("rosin", "Rosin", 0.f, 100.f, 40.f, 1.f, "%");
    b.f("attack", "Attack", 5.f, 2000.f, 120.f, 0.35f, "ms");
    b.f("release", "Release", 20.f, 4000.f, 350.f, 0.35f, "ms");
    b.f("stroke", "Stroke", 40.f, 800.f, 140.f, 0.4f, "ms");
    b.f("tremrate", "Tremolo rate", 4.f, 20.f, 12.f, 1.f, "Hz");
    b.toggle("legato", "Legato", true);
    b.f("portamento", "Portamento", 0.f, 100.f, 20.f, 1.f, "%");
    b.setSection("String");
    b.f("bright", "Brightness", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("pluck", "Pluck position", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("hardness", "Hardness", 0.f, 100.f, 40.f, 1.f, "%");
    b.f("sympathy", "Sympathy", 0.f, 100.f, 35.f, 1.f, "%");
    b.f("halo", "Harmony strings", 0.f, 100.f, 0.f, 1.f, "%");
    b.f("ring", "Let ring", 0.f, 100.f, 60.f, 1.f, "%");
    b.setSection("Body");
    b.f("body", "Body", 0.f, 100.f, 80.f, 1.f, "%");
    b.f("bodysize", "Body size", 85.f, 115.f, 100.f, 1.f, "%");
    b.f("distance", "Distance", 0.f, 100.f, 30.f, 1.f, "%");
    b.f("width", "Width", 0.f, 100.f, 70.f, 1.f, "%");
    b.setSection("Vibrato");
    b.f("vibdepth", "Vibrato depth", 0.f, 200.f, 100.f, 1.f, "%");
    b.f("vibrate", "Vibrato rate", 3.5f, 8.f, 5.5f, 1.f, "Hz");
    b.f("vibonset", "Vibrato onset", 0.f, 1500.f, 280.f, 1.f, "ms");
    b.f("vibirreg", "Irregularity", 0.f, 100.f, 40.f, 1.f, "%");
    b.setSection("Section");
    b.f("spread", "Intonation spread", 0.f, 100.f, 40.f, 1.f, "%");
    b.f("loose", "Timing", 0.f, 100.f, 40.f, 1.f, "%");
    b.f("seating", "Section width", 0.f, 100.f, 70.f, 1.f, "%");
    Organic::addParams(b, 50.f, 30.f);
    b.setSection("Output");
    b.f("level", "Level", -24.f, 12.f, 0.f, 1.f, "dB");
    const LayerItem layer[8] = {
        {"model", nullptr, {}},
        {"articulation", nullptr, {}},
        {"m_pressure", "Pressure", {{"pressure", 0.35f}, {"bowspeed", 0.2f}, {"rosin", 0.08f}}},
        {"position", nullptr, {}},
        {"m_expr", "Expression", {{"vibdepth", 0.3f}, {"vibonset", -0.25f}, {"vibirreg", 0.15f}, {"portamento", 0.25f}}},
        {"m_space", "Distance", {{"distance", 0.45f}, {"width", 0.15f}, {"body", -0.1f}}},
        {"players", nullptr, {}},
        {"m_length", "Length", {{"attack", 0.35f}, {"release", 0.35f}, {"stroke", 0.3f}, {"ring", 0.3f}}},
    };
    addLayer(b, layer);
}

Strings::Strings() {
    ParamLayout l;
    ParamBuilder b(l, "", "", "");
    addParams(b);
    for (int i = 0; i < kNumParams && i < l.size(); ++i) p_[i] = l.def(i).def;
    model_ = (int)p_[kModel];
    organic_.setInstrument(seed_);
}

void Strings::setInstanceSeed(uint32_t seed) {
    seed_ = seed;
    organic_.setInstrument(seed);
    for (auto& pl : players_) pl.designKey = 0;
    symDirty_ = true;
}

// ---------------------------------------------------------------------------
void Strings::prepare(double sampleRate, int maxBlock) {
    fs_ = sampleRate;
    fsf_ = (float)sampleRate;
    maxBlock_ = std::max(1, maxBlock);
    lineSize_ = nextPow2((int)(fsf_ / 22.f) + 16);
    mem_.assign((size_t)kMaxSlots * 4 * (size_t)lineSize_, 0.f);
    symMem_.assign((size_t)kMaxSym * (size_t)lineSize_, 0.f);
    for (int i = 0; i < kMaxSlots; ++i) {
        Slot& s = slots_[i];
        float* m = mem_.data() + (size_t)i * 4 * (size_t)lineSize_;
        s.bw.attach(m, lineSize_);
        s.pl.attach(m, lineSize_);
        s.bw.prepare(fsf_);
        s.pl.prepare(fsf_);
        s.on = false;
    }
    for (int k = 0; k < kMaxSym; ++k) {
        sym_[k].line.attach(symMem_.data() + (size_t)k * (size_t)lineSize_, lineSize_);
        sym_[k].on = false;
    }
    for (auto& pl : players_) {
        pl.dmask = nextPow2((int)(0.02f * fsf_) + 4) - 1;
        pl.del.assign((size_t)(pl.dmask + 1) * 2, 0.f);
        pl.dw = 0;
        pl.body.prepare(fsf_, kSub);
        pl.in.assign(kSub, 0.f);
        pl.bl.assign(kSub, 0.f);
        pl.br.assign(kSub, 0.f);
        pl.designKey = 0;
    }
    symIn_.assign(kSub, 0.f);
    symOut_.assign(kSub, 0.f);
    mixL_.assign(kSub, 0.f);
    mixR_.assign(kSub, 0.f);
    ext_.assign(kSub, 0.f);
    dcL_.prepare(fsf_, 12.f);
    dcR_.prepare(fsf_, 12.f);
    limRel_ = std::exp(-1.f / (0.3f * fsf_));
    levelA_ = 1.f - std::exp(-1.f / (0.02f * fsf_));
    levelS_ = levelGain_;
    prepared_ = true;
    reset();
    updatePlayers();
    symDirty_ = true;
}

void Strings::reset() {
    for (auto& s : slots_) {
        s.on = false;
        s.bw.clear();
        s.pl.clear();
    }
    for (auto& v : voices_) v = Voice{};
    for (auto& pl : players_) {
        std::fill(pl.del.begin(), pl.del.end(), 0.f);
        pl.body.reset();
        pl.active = false;
        pl.lpL = pl.lpR = 0.f;
        pl.dir = -1;
        pl.bowX = 0.1f;
    }
    for (auto& s : sym_) { s.line.clear(); s.y = 0.f; s.level = 0.f; }
    symActive_ = false;
    dcL_.reset();
    dcR_.reset();
    limG_ = 1.f;
}

// ---------------------------------------------------------------------------
void Strings::setParams(const float* p) {
    std::memcpy(p_, p, sizeof(float) * kNumParams);
    const int m = std::max(0, std::min((int)p_[kModel], kNumModels - 1));
    if (m != model_) { model_ = m; symDirty_ = true; }
    players_n_ = std::max(1, std::min((int)p_[kPlayers], kMaxPlayers));
    art_ = std::max(0, std::min((int)p_[kArticulation], kNumArticulations - 1));
    organic_.setParams(p_[kLife], p_[kWear]);
    levelGain_ = dbToGain(p_[kLevel]);
    if (prepared_) updatePlayers();
}

void Strings::updatePlayers() {
    const int P = players_n_;
    const float life = organic_.life();
    const float ts = 0.4f + 1.2f * life;  // the ensemble's looseness scales the players' differences
    const float size = p_[kBodySize] * 0.01f, amount = p_[kBody] * 0.01f, dist = p_[kDistance] * 0.01f;
    const bool light = P > 2 || quality_ <= 0;
    uint32_t key = 0x811C9DC5u;
    key = hmix(key, (uint32_t)model_);
    key = hmix(key, (uint32_t)P);
    key = hmix(key, light ? 1u : 0u);
    key = hmix(key, (uint32_t)std::lround(size * 400.f));
    key = hmix(key, (uint32_t)std::lround(amount * 200.f));
    key = hmix(key, (uint32_t)std::lround(dist * 200.f));
    key = hmix(key, seed_);
    key = hmix(key, (uint32_t)std::lround(p_[kSeating] * 4.f));
    key = hmix(key, (uint32_t)std::lround(p_[kWidth] * 4.f));
    key = hmix(key, (uint32_t)std::lround(life * 100.f));
    key |= 1u;
    // seating: P positions across the section, given to the players in a shuffled order (instrument seed)
    int order[kMaxPlayers];
    for (int i = 0; i < kMaxPlayers; ++i) order[i] = i;
    for (int i = P - 1; i > 0; --i) {
        const int j = (int)(hmix(seed_ ^ 0x51A7u, (uint32_t)i) % (uint32_t)(i + 1));
        std::swap(order[i], order[j]);
    }
    const float seat = p_[kSeating] * 0.01f, width = p_[kWidth] * 0.01f;
    for (int p = 0; p < kMaxPlayers; ++p) {
        Player& pl = players_[p];
        if (pl.designKey == key) continue;
        auto g = [&](uint32_t k) { return organic_.keyGauss((float)p, 50u + k); };
        pl.vibRate = std::exp(0.055f * ts * g(1));
        pl.vibDepth = std::exp(0.22f * ts * g(2));
        pl.vibOnset = std::exp(0.3f * ts * g(3));
        pl.speed = std::exp(0.09f * ts * g(4));
        pl.press = std::exp(0.12f * ts * g(5));
        pl.pos = std::exp(0.1f * ts * g(6));
        pl.attack = std::exp(0.2f * ts * g(7));
        pl.timing = g(8);
        pl.changeAt = clampf(0.9f + 0.035f * g(9), 0.8f, 0.97f);
        pl.tune = g(10);
        if (P == 1) {
            pl.pan = 0.f;
            pl.row = 0.f;
            pl.gain = 1.f;
        } else {
            const int slot = order[p % P];
            pl.pan = seat * (((float)slot + 0.5f) / (float)P * 2.f - 1.f) + 0.04f * g(11);
            pl.row = (P > 2) ? (float)(slot / 2) / (float)std::max(1, (P - 1) / 2) : 0.f;
            // a section is louder than one player, but much less than the sum: normalise, +4 dB at 16 players
            pl.gain = std::pow((float)P, -0.5f) * std::pow((float)P, 0.11f) * (1.f - 0.22f * pl.row);
        }
        float gl, gr;
        panGains(clampf(pl.pan, -1.f, 1.f), gl, gr);
        pl.gl = gl * 1.41421356f;
        pl.gr = gr * 1.41421356f;
        pl.side = width * (P == 1 ? 1.f : 0.6f);
        // a section recorded by a spaced pair: the back desks arrive later, a player on the right reaches the left
        // microphone later (time differences decorrelate the two sides much more than level differences)
        if (P == 1) { pl.dL = pl.dR = 0; }
        else {
            const float rowMs = 5.5f * pl.row, x = clampf(pl.pan, -1.f, 1.f);
            pl.dL = (int)std::lround((rowMs + 0.35f * std::max(0.f, x)) * 0.001f * fsf_);
            pl.dR = (int)std::lround((rowMs + 0.35f * std::max(0.f, -x)) * 0.001f * fsf_);
        }
        pl.lpA = 1.f - std::exp(-kTwoPi * (16000.f - 9000.f * pl.row) / fsf_);
        if (p < P) {
            const uint32_t bseed = hmix(seed_ * 0x9E3779B1u + 0x7F4A7C15u, (uint32_t)p * 7919u + (uint32_t)model_);
            pl.body.design(bodySpec(model_), bseed, size, amount, dist, light);
        }
        pl.designKey = key;
    }
}

// ---------------------------------------------------------------------------
int Strings::maxVoices() const {
    const ModelData& md = modelData(model_);
    const int cap = md.plucked || art_ == kPizzicato ? kMaxVoices : 12;
    return std::max(1, std::min(cap, kMaxSlots / std::max(1, players_n_)));
}

int Strings::freeSlots() const {
    int n = 0;
    for (const auto& s : slots_) n += s.on ? 0 : 1;
    return n;
}

int Strings::freeVoice() const {
    for (int i = 0; i < kMaxVoices; ++i)
        if (!voices_[i].active) return i;
    return -1;
}

int Strings::findVoice(float note) const {
    for (int i = 0; i < kMaxVoices; ++i) {
        const Voice& v = voices_[i];
        if (v.active && !v.stealing && v.note == note && v.model == model_ && v.art == art_) return i;
    }
    return -1;
}

int Strings::activeVoices() const {
    int n = 0;
    for (const auto& v : voices_) n += v.active ? 1 : 0;
    return n;
}

int Strings::activeSlots() const {
    int n = 0;
    for (const auto& s : slots_) n += s.on ? 1 : 0;
    return n;
}

float Strings::slotPhi(int slot) const { return slots_[slot].lastPhi; }

float Strings::bowDistance(const ModelData& md, float pos) const {
    return md.bowDist * 0.25f * std::pow(14.f, clampf(pos, 0.f, 1.f));
}

float Strings::dynamics(const Voice& v, const Slot& s) const {
    float d = v.vel * s.velMul;
    if (v.expr) d *= 0.25f + 1.5f * v.sP;
    return clampf(d, 0.02f, 1.25f);
}

// ---------------------------------------------------------------------------
void Strings::noteOn(float note, float velocity) {
    if (!prepared_) return;
    if (velocity <= 0.f) { noteOff(note); return; }
    velocity = clampf(velocity, 0.f, 1.f);
    const ModelData& md = modelData(model_);
    // legato: a monophonic line (one note held, or the previous one released just now)
    const bool legatoArt = md.plucked ? art_ == kArco : (art_ == kArco || art_ == kTremolo || art_ == kHarmonics);
    if (p_[kLegato] > 0.5f && legatoArt) {
        int held = -1, nHeld = 0, recent = -1;
        for (int i = 0; i < kMaxVoices; ++i) {
            const Voice& v = voices_[i];
            if (!v.active || v.stealing || v.model != model_ || v.art != art_) continue;
            if (v.gate) { ++nHeld; held = i; }
            else if (v.tOff < 0.025f && (recent < 0 || voices_[recent].tOff > v.tOff)) recent = i;
        }
        const int lv = nHeld == 1 ? held : (nHeld == 0 ? recent : -1);
        if (lv >= 0 && voices_[lv].t > 0.04f && std::fabs(note - voices_[lv].note) <= 12.f &&
            std::fabs(note - voices_[lv].note) > 0.01f) {
            legatoTo(voices_[lv], note, velocity);
            return;
        }
    }
    const int same = findVoice(note);
    if (same >= 0) { retrigger(voices_[same], velocity); return; }
    int nActive = 0;
    for (const auto& v : voices_) nActive += v.active ? 1 : 0;
    const int vi = freeVoice();
    if (vi >= 0 && nActive < maxVoices() && freeSlots() >= players_n_) {
        startVoice(vi, note, velocity);
        return;
    }
    // steal: a released voice (the quietest), else the oldest
    int victim = -1;
    float best = 1e30f;
    for (int i = 0; i < kMaxVoices; ++i) {
        const Voice& v = voices_[i];
        if (!v.active || v.gate || v.stealing) continue;
        float lv = 0.f;
        for (int k = 0; k < v.nP; ++k) lv = std::max(lv, slots_[v.slot[k]].level);
        if (lv < best) { best = lv; victim = i; }
    }
    if (victim < 0) {
        uint32_t oldest = 0xFFFFFFFFu;
        for (int i = 0; i < kMaxVoices; ++i) {
            const Voice& v = voices_[i];
            if (v.active && !v.stealing && v.order < oldest) { oldest = v.order; victim = i; }
        }
    }
    if (victim < 0) {  // every voice is already being stolen: queue on the first
        for (int i = 0; i < kMaxVoices; ++i)
            if (voices_[i].stealing) { voices_[i].pendNote = note; voices_[i].pendVel = velocity; voices_[i].pending = true; return; }
        return;
    }
    Voice& w = voices_[victim];
    w.stealing = true;
    w.pending = true;
    w.pendNote = note;
    w.pendVel = velocity;
    const float step = 1.f / (kStealTime * fsf_);
    for (int k = 0; k < w.nP; ++k) slots_[w.slot[k]].fadeStep = step;
}

void Strings::startVoice(int vi, float note, float vel) {
    Voice& v = voices_[vi];
    v = Voice{};
    v.active = true;
    v.gate = true;
    v.note = v.onNote = note;
    v.vel = vel;
    v.model = model_;
    v.art = art_;
    v.order = ++order_;
    v.nv = organic_.note(note, vel);
    int k = 0;
    for (int si = 0; si < kMaxSlots && k < players_n_; ++si)
        if (!slots_[si].on) v.slot[k++] = si;
    v.nP = k;
    for (int p = 0; p < k; ++p) {
        slots_[v.slot[p]].voice = vi;
        startSlot(v, v.slot[p], p, false);
    }
    if (k == 0) v.active = false;
}

void Strings::startSlot(Voice& v, int si, int p, bool legato) {
    (void)legato;
    Slot& s = slots_[si];
    Player& pl = players_[p];
    const ModelData& md = modelData(v.model);
    const float life = organic_.life(), wear = organic_.wear();
    const bool section = v.nP > 1;
    const float spread = p_[kSpread] * 0.01f, loose = p_[kLoose] * 0.01f;
    OrganicRng r;
    r.seed((uint64_t)v.nv.seed * 0x9E3779B97F4A7C15ull + (uint64_t)(p + 1) * 0xBF58476D1CE4E5B9ull);
    const NoteVariation nv = p == 0 ? v.nv : drawVariation(r, life);
    s.on = true;
    s.player = p;
    s.model = v.model;
    s.plucked = md.plucked || v.art == kPizzicato;
    // intonation: the key's error on this instrument (fixed), the player's tendency in a section, this note's error
    const float sigmaSec = spread * 10.f;
    float habit = p == 0 ? organic_.keyCents(v.note) : (0.6f + 3.4f * wear) * organic_.keyGauss(v.note, 300u + (uint32_t)p);
    if (section) habit += sigmaSec * (0.55f * pl.tune + 0.7f * organic_.keyGauss(v.note, 400u + (uint32_t)p));
    s.tune = habit + nv.pitchCents;
    // the finger lands a little off and the ear brings it back (cents, seconds)
    s.e0 = life * (section ? 3.f + 4.f * spread : 3.f) * r.gauss();
    s.eTau = 0.1f + 0.12f * r.uniform();
    // micro-timing: the player's own delay, plus a section's spread of entries
    s.wait = nv.delay;
    if (section) s.wait += loose * (0.010f * std::fabs(pl.timing) + 0.020f * life * std::fabs(r.gauss()));
    s.speedMul = pl.speed * (1.f + 0.03f * life * r.gauss());
    s.pressMul = pl.press * std::exp(1.6f * nv.hardness);
    s.posMul = pl.pos * (1.f + 5.f * nv.position);
    s.attackMul = pl.attack * (1.f + 0.15f * life * r.gauss());
    s.relMul = std::exp(0.15f * life * r.gauss());
    s.velMul = 1.f + 0.6f * (nv.velocity - 1.f);
    s.noiseMul = std::exp(3.f * nv.noise);
    const float rateParam = p_[kVibRate] * md.vibRate / 5.5f;
    s.vibDepth = md.vibDepth * p_[kVibDepth] * 0.01f * pl.vibDepth * (1.f + 0.08f * life * r.gauss());
    s.vibRate = rateParam * pl.vibRate * (1.f + 0.03f * life * r.gauss());
    s.vibOnset = p_[kVibOnset] * 0.001f * pl.vibOnset * std::max(0.3f, 1.f + 0.25f * life * r.gauss());
    s.vibFade = 0.35f + 0.2f * life * (2.f * r.uniform() - 1.f);
    s.vibPh = life > 0.f ? kTwoPi * r.uniform() : 0.f;
    const uint32_t ds = life > 0.f ? nv.seed : 0xC0FFEEu + (uint32_t)p * 77u;
    s.dPitch.prepare(fsf_, 0.3f, ds ^ 0x1111u);
    s.dPress.prepare(fsf_, 0.45f, ds ^ 0x2222u);
    s.dVib.prepare(fsf_, 0.7f, ds ^ 0x3333u);
    s.dTrem.prepare(fsf_, 1.3f, ds ^ 0x4444u);
    s.driftK = s.driftN = 0;
    // bow arm: alternate down-bow / up-bow, continue from where the bow is
    s.dir = -pl.dir;
    pl.dir = s.dir;
    s.bowX = clampf(pl.bowX, 0.04f, 0.96f);
    if (s.dir > 0 && s.bowX > 0.7f) s.bowX = 0.15f;  // retake: a down-bow after a long note starts near the frog
    if (s.dir < 0 && s.bowX < 0.3f) s.bowX = 0.85f;
    if (life <= 0.f) s.bowX = s.dir > 0 ? 0.1f : 0.9f;  // Life 0: every stroke from the same place
    s.changeAt = pl.changeAt;
    s.changeT = -1.f;
    s.changeDur = 0.075f * (1.f + 0.2f * life * r.gauss());
    s.strokeT = p_[kStroke] * 0.001f * (1.f + 0.1f * life * r.gauss());
    s.tremPh = 0.f;
    s.ear = learned_[v.model][std::max(0, std::min(127, (int)std::lround(v.note)))];
    s.stage = 0;
    s.t = s.tStage = s.tHand = s.tAtt = 0.f;
    s.spoke = false;
    s.tSpoke = 0.f;
    s.lostT = 0.f;
    s.relSv = 1.f;
    s.fade = 1.f;
    s.fadeStep = 0.f;
    s.level = 0.f;
    s.quiet = 0.f;
    s.damped = false;
    s.pitch = v.note;
    s.glideFrom = v.note;
    s.glideT = 1.f;
    s.glideDur = 0.f;
    s.fingerNoise = 0.f;
    s.clkN = 0;
    s.extAmp = 0.f;
    s.lastPhi = 0.f;
    // Life 0: the same note is the same sound (the rosin noise too)
    s.bw.seed(life > 0.f ? nv.seed : 0xABCDu + 7919u * (uint32_t)p + 131u * (uint32_t)std::lround(v.note));
    designString(s, v, true);
}

void Strings::designString(Slot& s, const Voice& v, bool initial) {
    const ModelData& md = modelData(s.model);
    const float note = s.pitch;
    const bool harmonics = v.art == kHarmonics;
    s.harm = 1;
    float fund = note;
    int natural = -1;
    if (harmonics) {
        static const int kH[4] = {2, 3, 4, 5};
        if (!(s.model == kHarp)) {
            for (int hi = 0; hi < 4 && natural < 0; ++hi) {
                const float fN = note - 12.f * std::log2((float)kH[hi]);
                for (int k = 0; k < md.nStr; ++k)
                    if (std::fabs(fN - md.str[k].midi) < 0.35f) { natural = k; s.harm = kH[hi]; break; }
            }
        }
        if (natural < 0) {
            if (note - 24.f >= md.lo) s.harm = 4;
            else if (note - 12.f >= md.lo) s.harm = 2;
        }
        fund = note - 12.f * std::log2((float)s.harm);
    }
    float Z, t60, t60Hi;
    if (s.model == kHarp) {
        s.str = 0;
        s.openMidi = fund;
        s.open = true;
        s.lenRel = 1.f;
        harpString(fund, Z, t60, t60Hi);
    } else {
        const bool preferStopped = !md.plucked && !harmonics && p_[kVibDepth] > 20.f;
        s.str = natural >= 0 ? natural : chooseString(md, fund, preferStopped);
        s.openMidi = md.str[s.str].midi;
        s.open = std::fabs(fund - s.openMidi) < 0.3f;
        s.lenRel = clampf(std::exp2((s.openMidi - fund) / 12.f), 0.08f, 1.f);
        Z = md.str[s.str].Z;
        t60 = md.str[s.str].t60 * (s.open ? 1.f : md.stopT60) * std::sqrt(s.lenRel);
        t60Hi = md.t60Hi;
    }
    const float bright = p_[kBright] * 0.01f;
    t60Hi *= std::exp2(2.f * (bright - 0.5f));
    t60 *= std::exp2(0.6f * (bright - 0.5f));
    // a light finger touching the node: the pad absorbs the high partials (a pure, flute-like tone)
    if (harmonics && !s.plucked) { t60 *= 0.75f; t60Hi *= 0.18f; }
    t60Hi = std::min(t60Hi, t60);
    s.Z = Z;
    s.t60 = t60;
    s.t60Hi = t60Hi;
    const float f = midiToHz(note);
    const float fHi = clampf(std::max(md.fHi, 1.6f * f), 100.f, 0.42f * fsf_);
    const float w0 = kTwoPi * f / fsf_, w1 = kTwoPi * fHi / fsf_;
    const float P = fsf_ / f;
    s.period = P;
    if (s.plucked) {
        PluckSetup ps;
        const float tv = t60 * 0.75f, th = t60 * 1.6f;
        ps.lossV = designLoss(loopGain(tv, f), w0, loopGain(t60Hi * 0.8f, f), w1);
        ps.lossH = designLoss(loopGain(th, f), w0, loopGain(t60Hi * 1.4f, f), w1);
        ps.detune = 1.f + 0.0009f * (1.f + 0.8f * organic_.keyGauss(note, 9u)) * (0.6f + 0.8f * organic_.wear());
        ps.outH = 0.35f;
        const float dyn = clampf(v.vel, 0.f, 1.f);
        ps.glide = md.maxGlide * dyn * dyn;
        s.pl.setup(ps);
        if (initial) {
            s.pl.clear();
            s.pl.setPeriod(P, true);
        }
    } else {
        BowedSetup bs;
        bs.Z = Z;
        const float G0 = std::sqrt(loopGain(t60, f)), G1 = std::sqrt(loopGain(t60Hi, f));
        bs.loss = designLoss(G0, w0, G1, w1);
        // torsional waves: implemented (Waveguide.h) but off: with a single contact point they were driven into
        // squeal at slow bow speeds (tests/engines/strings, docs/strings/README.md)
        bs.torsion = false;
        bs.cubic = quality_ >= 2 || (quality_ == 1 && v.nP <= 2);  // section players: linear (cheaper)
        bs.torsRatio = md.torsRatio;
        bs.torsRho = 0.35f;
        bs.torsG = std::exp(-kPi / (2.f * kTorsQ));
        const float rosin = p_[kRosin] * 0.01f;
        bs.muS = kMuS + 0.06f * (rosin - 0.4f);
        bs.muD = kMuD;
        bs.v0 = 0.15f * (1.2f - 0.5f * rosin);
        bs.thermal = 0.1f + 0.25f * rosin;
        bs.noiseHz = 2500.f + 2500.f * rosin;
        bs.hairK = kHairK;
        bs.hairR = kHairR;
        if (initial) {
            s.bw.setup(bs);
            s.bw.clear();
            s.bw.setGeometry(P, 0.1f, true);
        } else {
            s.bw.setup(bs);
        }
    }
    // output gain: calibration of the model and register, the player's place in the section
    const float reg = dbToGain(registerGainDb(s.model, note, s.plucked));
    if (s.plucked) s.gain = kPluckNorm * md.gain * reg / std::pow(Z, 0.3f) * (md.plucked ? 1.f : 10.f);
    else s.gain = kBowNorm * md.gain * reg / (std::pow(Z, 0.6f) * md.vRef / 0.08f);
    s.gain *= players_[s.player].gain;
}

void Strings::retrigger(Voice& v, float vel) {
    v.gate = true;
    v.vel = vel;
    v.tOff = 0.f;
    v.nv = organic_.note(v.note, vel);
    const ModelData& md = modelData(v.model);
    for (int k = 0; k < v.nP; ++k) {
        Slot& s = slots_[v.slot[k]];
        if (!s.on) continue;
        if (s.plucked) {
            s.stage = 0;
            s.wait = (k == 0 ? v.nv.delay : 0.002f * organic_.life() * (float)k);
            s.damped = false;
            s.pl.setDamping(1.f);
        } else {
            // a new bow stroke on the vibrating string: bow change, new attack
            s.dir = -s.dir;
            players_[s.player].dir = s.dir;
            s.stage = 1;
            s.tStage = 0.f;
            s.tAtt = 0.f;
            s.spoke = false;
            s.relSv = 1.f;
            s.changeT = -1.f;
            if (s.damped) { s.damped = false; designString(s, v, false); }
            if (v.art == kColLegno) { s.extAmp = 0.f; s.stage = 0; s.wait = 0.f; }
        }
        (void)md;
    }
}

void Strings::legatoTo(Voice& v, float note, float vel) {
    const float from = v.note;
    v.note = note;
    v.gate = true;
    v.tOff = 0.f;
    v.vel = 0.65f * v.vel + 0.35f * vel;
    v.nv = organic_.note(note, vel);
    const float port = p_[kPortamento] * 0.01f;
    const float life = organic_.life(), wear = organic_.wear();
    const float interval = std::fabs(note - from);
    for (int k = 0; k < v.nP; ++k) {
        Slot& s = slots_[v.slot[k]];
        if (!s.on) continue;
        OrganicRng r;
        r.seed((uint64_t)v.nv.seed * 0x9E3779B97F4A7C15ull + (uint64_t)(k + 3) * 0xBF58476D1CE4E5B9ull);
        float aim = s.pitch;
        if (s.glideT < 1.f) aim = s.glideFrom + (s.pitch - s.glideFrom) * smooth01(s.glideT);
        s.glideFrom = aim;
        s.pitch = note;
        // a slide (portamento) for some notes, else the finger simply changes (a few ms)
        const bool slide = port > 0.f && interval > 0.5f && r.uniform() < 0.25f + 0.75f * port;
        float dur = slide ? (0.035f + 0.014f * interval) * (0.5f + port) * std::exp(0.2f * life * r.gauss()) : 0.012f;
        s.glideDur = std::min(dur, 0.25f);
        s.glideT = 0.f;
        s.fingerNoise = slide ? 0.6f * std::min(1.f, interval / 4.f) : 0.f;
        const float habit = k == 0 ? organic_.keyCents(note) : (0.6f + 3.4f * wear) * organic_.keyGauss(note, 300u + (uint32_t)k);
        float sec = 0.f;
        if (v.nP > 1) sec = p_[kSpread] * 0.1f * (0.55f * players_[s.player].tune + 0.7f * organic_.keyGauss(note, 400u + (uint32_t)k));
        s.tune = habit + sec + life * r.gauss();
        s.e0 = 0.6f * life * 3.f * r.gauss();
        s.tHand = 0.f;
        s.tStage = std::max(s.tStage, 1.f);  // no new attack
        if (s.stage >= 2 && !s.plucked) { s.stage = 1; s.relSv = 1.f; }
        designString(s, v, false);
        s.t = std::max(s.t, 0.f);
        if (s.plucked) {
            // left-hand slur on a plucked string: the string keeps ringing, a small re-excitation (hammer-on)
            s.stage = 1;
            s.damped = false;
            s.pl.setDamping(1.f);
            const float amp = 0.25f * s.period * 0.01f * clampf(vel, 0.1f, 1.f);
            s.pl.pluck(amp, 0.3f, 0.002f, 1.f, 0.f, v.nv.seed, 1.f);
        }
    }
}

void Strings::noteOff(float note) {
    for (auto& v : voices_)
        if (v.active && v.gate && v.note == note) releaseVoice(v);
}

void Strings::releaseVoice(Voice& v) {
    v.gate = false;
    v.tOff = 0.f;
    float earSum = 0.f;
    int earN = 0;
    for (int k = 0; k < v.nP; ++k) {
        Slot& s = slots_[v.slot[k]];
        if (!s.on) continue;
        if (!s.plucked) {
            if (s.stage == 0) { s.stage = 3; s.tStage = 0.f; continue; }  // never started
            if (v.art == kSpiccato) {
                const float rampOut = clampf(0.35f * s.strokeT, 0.012f, 0.06f);
                s.strokeT = std::min(s.strokeT, s.tStage + rampOut);
            } else if (s.stage == 1 && v.art != kColLegno) {
                s.stage = 2;
                s.tStage = 0.f;
                s.relSv = 1.f;
            }
            if (s.t > 0.2f) { earSum += s.ear; ++earN; }
        }
    }
    if (earN > 0 && organic_.life() > 0.f) {
        float& l = learned_[v.model][std::max(0, std::min(127, (int)std::lround(v.note)))];
        l = 0.6f * l + 0.4f * (earSum / (float)earN);
    }
}

void Strings::allNotesOff(bool hard) {
    for (auto& v : voices_) {
        if (!v.active) continue;
        if (hard) {
            v.pending = false;
            v.stealing = true;
            for (int k = 0; k < v.nP; ++k) slots_[v.slot[k]].fadeStep = 1.f / (kStealTime * fsf_);
        } else if (v.gate) {
            releaseVoice(v);
        }
    }
}

// ---------------------------------------------------------------------------
void Strings::noteExpression(float note, float pressure, float timbre, float bend) {
    for (auto& v : voices_) {
        if (!v.active || v.onNote != note) continue;
        if (!v.expr) { v.sP = clampf(pressure, 0.f, 1.f); v.sT = clampf(timbre, 0.f, 1.f); v.sB = bend; }
        v.expr = true;
        v.xP = clampf(pressure, 0.f, 1.f);
        v.xT = clampf(timbre, 0.f, 1.f);
        v.xB = clampf(bend, -48.f, 48.f);
    }
}

void Strings::setLiveGesture(const LiveGesture& g) { gest_ = g; }

void Strings::setHarmonyPitches(const float* chord, int numChord, const float* scale, int numScale, float period) {
    nChord_ = std::max(0, std::min(numChord, 12));
    nScale_ = std::max(0, std::min(numScale, 16));
    for (int i = 0; i < nChord_; ++i) harmChord_[i] = chord[i];
    for (int i = 0; i < nScale_; ++i) harmScale_[i] = scale[i];
    harmPeriod_ = period > 0.5f ? period : 12.f;
    symDirty_ = true;
}

// ---------------------------------------------------------------------------
void Strings::leftHand(Slot& s, Voice& v, float dt) {
    const ModelData& md = modelData(s.model);
    const float life = organic_.life(), wear = organic_.wear();
    float aim = s.pitch;
    if (s.glideT < 1.f) {
        s.glideT = std::min(1.f, s.glideT + dt / std::max(s.glideDur, 1e-3f));
        aim = s.glideFrom + (s.pitch - s.glideFrom) * smooth01(s.glideT);
    }
    // slow wander of the hand (cents), the correction of the landing error, the ear
    const float drift = life * (1.2f + 2.5f * wear) * s.dPitch.value();
    s.tHand += dt;
    float cents = s.tune + s.e0 * std::exp(-s.tHand / s.eTau) + drift;
    // vibrato: after the attack, fading in, with its own irregular rate and depth
    float vib = 0.f;
    const bool openNat = s.open || (v.art == kHarmonics && s.harm > 1 && s.open);
    if (!openNat && s.vibDepth > 0.01f && s.t > s.vibOnset && s.model != kHarp) {
        const float irr = p_[kVibIrreg] * 0.01f;
        const float amp = s.vibDepth * smooth01((s.t - s.vibOnset) / s.vibFade) * (1.f + 0.35f * irr * s.dVib.value()) *
                          (v.art == kHarmonics ? 0.5f : 1.f);
        const float rate = s.vibRate * (1.f + 0.09f * irr * s.dTrem.value());
        s.vibPh += kTwoPi * rate * dt;
        if (s.vibPh > kTwoPi) s.vibPh -= kTwoPi;
        vib = amp * (std::sin(s.vibPh) + 0.08f * std::sin(2.f * s.vibPh));
    }
    // a natural harmonic sounds exactly where the open string is tuned (no finger error)
    if (v.art == kHarmonics && s.open) cents = 0.3f * cents;
    const float midi = aim + (cents + vib) * 0.01f + v.sB;
    const float f = clampf(midiToHz(midi), 20.f, 0.4f * fsf_);
    s.targetHz = f;
    s.period = fsf_ / f * std::exp2(-s.ear / 1200.f);
    (void)md;
}

void Strings::controlBowed(Slot& s, Voice& v, float dt, float& vbOut, float& FOut, float& nzOut) {
    const ModelData& md = modelData(s.model);
    const float life = organic_.life();
    const float dyn = dynamics(v, s);
    const bool harm = v.art == kHarmonics;
    const bool hand = gw_ > 0.5f && v.gate;
    // ---- contact point: the player's choice, the per-note deviation, louder = nearer the bridge, MPE timbre
    float pos = p_[kPosition] * 0.01f;
    if (v.expr) pos = clampf(pos + 0.8f * (0.5f - v.sT), 0.f, 1.f);
    // in high positions the player bows nearer the bridge (the vibrating length shrinks)
    float d = bowDistance(md, pos) * s.posMul * (1.1f - 0.2f * std::min(dyn, 1.f)) * std::sqrt(s.lenRel);
    if (harm) d *= 0.8f;
    // ---- bow speed (dynamics) and the place of the sustain force inside the Schelleng band (Pressure)
    float spd = md.vRef * std::exp2(2.2f * (p_[kBowSpeed] * 0.01f - 0.5f)) * (0.45f + 0.7f * dyn) * s.speedMul;
    float press = p_[kPressure] * 0.01f + 0.15f * (std::min(dyn, 1.f) - 0.6f) + 0.08f * life * s.dPress.value();
    if (v.expr) press += 0.3f * (v.sP - 0.5f);
    if (harm) { spd *= 1.3f; press -= 0.18f; }
    // ---- live gesture (touch surface): speed, contact point, force
    if (gw_ > 1e-3f && v.gate) {
        d = d + gw_ * (bowDistance(md, gPos_) - d);
        spd = spd + gw_ * (md.vRef * 2.0f * gSpeed_ - spd);
        press = press + gw_ * (gPress_ - press);
    }
    const float Lv = md.scale * s.lenRel / (float)s.harm;
    const float beta = clampf(d / std::max(Lv, 1e-3f), 0.012f, 0.42f);
    spd *= std::sqrt(beta / kBetaRef);  // the player keeps the loudness when moving the contact point
    // sustain: log position between phi_min(beta) and phi_max (Pressure 0 = below F_min: surface sound / multiple
    // slips; 100 % = above F_max: raucous crunch); attack: inside the cold-start band
    const float phiMin = std::min(kPhiMinBeta / beta, 0.3f);
    const float x = -0.25f + 1.55f * press;
    const float phiS = phiMin * std::pow(kPhiMax / phiMin, x) * s.pressMul * testPhi_;
    const float bite = clampf(1.3f * dyn - 0.55f, 0.f, 0.6f);
    // cold-start band (measured): phi ~ 0.5 up to beta ~ 0.15, lower further from the bridge
    const float phiA = 0.5f * std::pow(std::min(1.f, 0.15f / beta), 0.9f) * (1.f + 0.15f * bite) * std::sqrt(s.pressMul) *
                       (testPhi_ == 1.f ? 1.f : testPhi_);
    const float Ta = std::max(0.005f, p_[kAttack] * 0.001f * s.attackMul * (1.25f - 0.5f * std::min(dyn, 1.f)));
    // force number now: attack band, then a glide to the sustain force (after the note's attack and each bow change)
    // (the player keeps the attack force until the string speaks: regular slips, or 0.8 s)
    s.tAtt += dt;
    const float from = std::max(std::min(Ta, 0.5f) + 0.04f, s.spoke ? s.tSpoke : 1e9f);
    const float settle = clampf((s.tAtt - from) / 0.22f, 0.f, 1.f);
    // not speaking yet: the player searches the weight that makes it speak (slowly, around the attack force)
    float search = 1.f;
    const float tSearch = std::max(std::min(Ta, 0.5f), 0.12f) + 10.f / std::max(s.targetHz, 20.f);
    if (!s.spoke && s.tAtt > tSearch) search = std::exp(0.45f * std::sin(kTwoPi * 1.6f * (s.tAtt - tSearch)));
    float phi = phiA * search * std::pow(phiS / (phiA * search), smooth01(settle));
    const float Fof = 2.f * s.Z * std::max(spd, 0.02f * md.vRef) / (kDmu * beta);  // force per unit phi
    // still no clean tone: a new bow stroke (the bow change damps the string and attacks afresh)
    if (!s.spoke && s.tAtt > tSearch + 0.6f && s.changeT < 0.f && s.stage == 1 && !hand) {
        s.changeT = s.t;
        s.Fhold = phiA * Fof;
    }
    float vb = 0.f, F = 0.f, nz = 0.3f + 0.7f * p_[kRosin] * 0.01f;
    nz *= 0.012f * s.noiseMul;
    const float bowLen = md.bowLen;
    float Fm = 1.f, nzm = 1.f;
    if (hand && s.dir != gDir_ && s.changeT < 0.f) { s.changeT = s.t; s.Fhold = phi * Fof; }  // the hand reverses
    auto bowChanges = [&](float sv) {
        // the bow runs out: a quick deceleration through zero, lighter on the string, the hair re-gripping (noise),
        // then a new attack in the other direction
        if (s.changeT >= 0.f) {
            const float u = (s.t - s.changeT) / s.changeDur;
            if (u >= 1.f) {
                s.dir = -s.dir;
                players_[s.player].dir = s.dir;
                s.changeT = -1.f;
                s.tAtt = std::min(s.tAtt, 0.03f);
                s.spoke = false;
                vb = (float)s.dir * spd * sv;
            } else {
                const float c = std::cos(kPi * u);
                vb = (float)s.dir * spd * sv * c;
                // slowing down, the bow keeps its weight (the hair holds the string: the old motion dies);
                // reversing, the force follows the new speed (a fresh attack in the other direction)
                // slowing down, the bow keeps most of its weight (the hair holds the string: the old motion dies);
                // reversing, the force passes continuously to a fresh attack law (force following the new speed)
                const float hold = s.Fhold * (1.f - 0.35f * std::sin(kPi * std::min(u, 0.5f)));
                const float att = (u > 0.5f ? std::fabs(c) : 0.f) * phiA * Fof;
                const float w = smooth01((u - 0.5f) / 0.3f);
                Fm = (hold + (att - hold) * w) / std::max(phi * Fof, 1e-6f);
                nzm = 1.f + 2.5f * std::sin(kPi * u);
            }
        } else {
            vb = (float)s.dir * spd * sv;
            if (!hand && ((s.dir > 0 && s.bowX > s.changeAt) || (s.dir < 0 && s.bowX < 1.f - s.changeAt))) s.changeT = s.t;
            s.Fhold = phi * Fof;
        }
    };
    switch (v.art) {
        default:
        case kArco:
        case kHarmonics: {
            float sv = 1.f, fs = 1.f;
            if (s.stage == 1) {
                const float u = s.tStage / Ta;
                sv = u < 1.f ? 0.5f - 0.5f * std::cos(kPi * u) : 1.f;
                // the force follows the bow speed (the string speaks from the first periods, Guettler); a quick
                // forte attack leads with a little extra weight (bite)
                fs = std::max(sv, 0.03f) * (1.f + 0.5f * bite * clampf(0.15f / Ta, 0.f, 1.f) * std::exp(-s.tStage / 0.03f));
            } else if (s.stage == 2) {
                const float tau = std::max(0.01f, p_[kRelease] * 0.001f * s.relMul * 0.3f);
                s.relSv *= std::exp(-dt / tau);
                sv = fs = s.relSv;
                if (s.relSv < 0.03f) { s.stage = 3; s.tStage = 0.f; }
            } else {
                sv = fs = 0.f;
            }
            if (s.stage <= 2) {
                bowChanges(sv);
                F = phi * Fof * fs * Fm * (1.f + 0.12f * life * (0.5f - s.bowX));
            }
        } break;
        case kSpiccato: {
            if (s.stage == 1 || s.stage == 2) {
                const float Ts = s.strokeT * (1.15f - 0.3f * std::min(dyn, 1.f));
                const float rin = clampf(0.3f * Ts, 0.008f, 0.04f), rout = clampf(0.35f * Ts, 0.012f, 0.06f);
                const float t = s.tStage;
                if (t >= Ts) {
                    s.stage = 3;
                    s.tStage = 0.f;
                } else {
                    const float env = smooth01(t / rin) * smooth01((Ts - t) / rout);
                    const float bounce = clampf(1.f - (Ts - 0.12f) / 0.3f, 0.f, 1.f);  // short strokes leave the string
                    vb = (float)s.dir * spd * 1.35f * env;
                    F = phiA * Fof * (1.05f + 0.2f * bounce) * std::pow(env, 1.f - 0.5f * bounce);
                }
            }
        } break;
        case kTremolo: {
            if (s.stage <= 2) {
                float amp = 1.f;
                if (s.stage == 1) amp = smooth01(s.tStage / std::min(Ta, 0.15f));
                else if (s.stage == 2) {
                    const float tau = std::max(0.01f, p_[kRelease] * 0.001f * s.relMul * 0.3f);
                    s.relSv *= std::exp(-dt / tau);
                    amp = s.relSv;
                    if (s.relSv < 0.03f) { s.stage = 3; s.tStage = 0.f; }
                }
                const float rate = p_[kTremRate] * players_[s.player].vibRate * (1.f + 0.07f * life * s.dTrem.value());
                s.tremPh += rate * dt;
                if (s.tremPh > 2.f) s.tremPh -= 2.f;
                const float sn = std::sin(kPi * s.tremPh);
                vb = spd * 1.3f * amp * sn;
                F = 0.9f * phiA * Fof * amp * (0.75f + 0.25f * std::fabs(sn));
            }
        } break;
        case kColLegno: {
            // the wood strikes the string once (stage 1 starts with the impact), then the string rings
            if (s.stage == 1) { s.stage = 3; s.tStage = 0.f; }
        } break;
    }
    s.bowX = clampf(s.bowX + vb * dt / bowLen, 0.f, 1.f);
    players_[s.player].bowX = s.bowX;
    // free string: the finger relaxes a little after the bow has left (stopped strings)
    if (s.stage == 3 && !s.damped && s.tStage > 0.12f && v.art != kHarmonics) {
        const float ring = p_[kRing] * 0.01f;
        const float k = s.open ? 1.f : 0.15f + 0.85f * ring * ring;
        if (k < 0.999f) {
            const float f = s.targetHz;
            const float fHi = clampf(std::max(md.fHi, 1.6f * f), 100.f, 0.42f * fsf_);
            const float G0 = std::sqrt(loopGain(s.t60 * k, f)), G1 = std::sqrt(loopGain(s.t60Hi * std::max(k, 0.4f), f));
            s.bw.setLoss(designLoss(G0, kTwoPi * f / fsf_, G1, kTwoPi * fHi / fsf_));
        }
        s.damped = true;
    }
    s.lastPhi = (vb != 0.f) ? F * kDmu * beta / (2.f * s.Z * std::fabs(vb)) : 0.f;
    vbOut = vb;
    FOut = F;
    nzOut = nz * nzm * (1.f + 3.f * s.fingerNoise * (s.glideT < 1.f ? 1.f : 0.f));
    s.bw.setGeometry(s.period, beta, false);
}

void Strings::controlPlucked(Slot& s, Voice& v, float dt) {
    (void)dt;
    const ModelData& md = modelData(s.model);
    const float ring = p_[kRing] * 0.01f;
    // release of the note: the finger / palm damps the string, more or less (Let ring)
    float damp = 1.f;
    auto dampFor = [&](float t60d) { return loopGain(std::max(t60d, 0.02f), s.targetHz); };
    if (v.art == kSpiccato && s.tStage > s.strokeT * 0.6f) damp = dampFor(0.05f);   // etouffe / palm mute
    else if (!v.gate && ring < 0.98f) damp = dampFor((md.plucked ? 0.08f : 0.05f) * std::exp(5.f * ring));
    if (v.art == kPizzicato && !md.plucked && !s.open && s.tStage > 0.25f && ring < 0.98f)
        damp = std::min(damp, dampFor(0.5f + 3.f * ring));  // pizzicato on a stopped string: the finger is soft
    s.pl.setDamping(damp);
    // tremolo: repeated plucks (alternating fingers) while the note is held
    if (v.art == kTremolo && v.gate && s.stage == 1) {
        const float rate = p_[kTremRate] * players_[s.player].vibRate;
        s.tremPh += rate * dt;
        if (s.tremPh >= 1.f) {
            s.tremPh -= 1.f;
            const float dyn = dynamics(v, s) * (0.85f + 0.15f * (float)((s.dir = -s.dir) > 0));
            const float amp = s.period * 0.01f * (0.15f + 0.85f * std::pow(dyn, 1.1f)) * 0.8f;
            const float Lv = md.scale * s.lenRel;
            const float beta = clampf(md.pluckDist * (0.9f + 0.2f * (float)(s.dir > 0)) / std::max(Lv, 1e-3f), 0.04f, 0.5f);
            s.pl.pluck(amp, beta, md.release * 1.2f, 0.7f, 0.2f, (uint32_t)(s.t * 1000.f) + 17u, 0.55f);
        }
    }
}

// ---------------------------------------------------------------------------
void Strings::renderSlot(int si, int n) {
    Slot& s = slots_[si];
    Voice& v = voices_[s.voice];
    Player& pl = players_[s.player];
    const ModelData& md = modelData(s.model);
    const float dt = (float)n / fsf_;
    pl.active = true;
    if (s.stage == 0) {
        s.wait -= dt;
        if (s.wait > 0.f) return;
        s.stage = 1;
        s.tStage = 0.f;
        const float dyn = dynamics(v, s);
        if (s.plucked) {
            // the pluck: position, finger / nail / plectrum release, polarisation, a little nail noise
            const float Lv = md.scale * s.lenRel;
            float beta;
            if (s.model == kHarp) beta = 0.5f * (0.35f + 0.65f * p_[kPluck] * 0.01f);
            else beta = md.pluckDist * std::pow(2.5f, 2.f * (p_[kPluck] * 0.01f - 0.5f)) / std::max(Lv, 1e-3f);
            if (v.art == kPizzicato && md.plucked) beta *= 0.4f;  // near the bridge / soundboard
            if (v.art == kColLegno) beta = 0.06f;               // tambora: struck near the bridge
            beta *= 1.f + 4.f * v.nv.position;
            beta = clampf(beta, 0.03f, 0.5f);
            if (v.art == kHarmonics && s.harm > 1) {
                float x = std::fmod(beta * (float)s.harm, 1.f);
                if (x > 0.5f) x = 1.f - x;
                beta = std::max(0.04f, x);
            }
            const float hard = clampf(p_[kHardness] * 0.01f + 2.f * v.nv.hardness, 0.f, 1.f);
            float rel = md.release * std::exp2(-2.5f * (hard - 0.4f)) * (1.15f - 0.3f * std::min(dyn, 1.f));
            if (!md.plucked) rel = 0.0028f * std::exp2(-1.5f * (hard - 0.4f));  // pizzicato: the flesh of the finger
            if (v.art == kHarmonics) rel *= 1.8f;
            if (v.art == kColLegno) rel = 0.00025f;
            // the finger leaves a short, stiff (high) string faster: at most a third of a period
            rel = std::min(rel, 0.33f * s.period / fsf_);
            OrganicRng r;
            r.seed(v.nv.seed + 31u * (uint32_t)s.player);
            const float angle = 0.75f + 0.25f * organic_.life() * r.gauss();
            const float amp = s.period * 0.01f * (0.12f + 0.88f * std::pow(dyn, 1.1f)) * (v.art == kColLegno ? 0.7f : 1.f);
            const float keep = s.pl.energy() > 1e-12f ? 0.35f : 1.f;
            const uint32_t nseed = organic_.life() > 0.f ? v.nv.seed ^ (uint32_t)s.player : 0x5EEDu + 977u * (uint32_t)s.player;
            s.pl.pluck(amp, beta, rel, angle, hard * hard * 0.8f, nseed, keep);
            s.tremPh = 0.f;
        }
        if (v.art == kColLegno) {
            // the bow stick hits the string: a short force pulse at the bow, and the wood's own click
            const float A = (0.15f + 0.85f * dyn) * s.Z * md.vRef * 6.f;
            if (!s.plucked) { s.extAmp = A; s.extT = 0.f; s.extW = std::max(2.f, 0.0009f * fsf_); }
            const float base = s.plucked ? 700.f : 2100.f;
            const float fr[3] = {base, base * 1.93f, base * 3.4f};
            const float dec[3] = {0.012f, 0.008f, 0.005f};
            s.clkN = 3;
            OrganicRng r;
            r.seed(v.nv.seed ^ 0xC011u);
            for (int k = 0; k < 3; ++k) {
                const float f = std::min(fr[k] * (1.f + 0.05f * r.gauss()), 0.4f * fsf_);
                const float rho = std::exp(-1.f / (dec[k] * fsf_));
                s.clkC[k][0] = rho * std::cos(kTwoPi * f / fsf_);
                s.clkC[k][1] = rho * std::sin(kTwoPi * f / fsf_);
                s.clk[k][0] = 0.f;
                s.clk[k][1] = (0.5f + 0.5f * dyn) * (k == 0 ? 1.f : 0.6f / (float)k) * (s.plucked ? 0.8f : 0.5f);
                s.clkG[k] = 1.f;
            }
        }
    }
    s.t += dt;
    s.tStage += dt;
    // slow drifts (0.3 .. 1.3 Hz): advanced every fourth block
    s.driftN += n;
    if (++s.driftK >= 4) {
        s.dPitch.tick(s.driftN);
        s.dPress.tick(s.driftN);
        s.dVib.tick(s.driftN);
        s.dTrem.tick(s.driftN);
        s.driftK = 0;
        s.driftN = 0;
    }
    leftHand(s, v, dt);
    float* tmp = symOut_.data();  // scratch (symOut_ is filled later in the block)
    std::fill(tmp, tmp + n, 0.f);
    if (s.plucked) {
        controlPlucked(s, v, dt);
        s.pl.setPeriod(s.period, false);
        s.pl.process(n, tmp);
    } else {
        float vb, F, nz;
        controlBowed(s, v, dt, vb, F, nz);
        const float* ext = nullptr;
        if (s.extAmp > 0.f) {
            for (int i = 0; i < n; ++i) {
                const float t = s.extT + (float)i;
                ext_[(size_t)i] = t < s.extW ? s.extAmp * (1.f - std::cos(kTwoPi * t / s.extW)) * 0.5f : 0.f;
            }
            s.extT += (float)n;
            if (s.extT > s.extW) s.extAmp = 0.f;
            ext = ext_.data();
        }
        s.bw.process(n, vb, F, nz, ext, tmp);
        const bool regular = s.bw.slipPeriod(4, s.period) > 0.f;
        if (!s.spoke && s.stage == 1 && regular) {
            s.spoke = true;
            s.tSpoke = s.tAtt;
            s.lostT = 0.f;
        } else if (s.spoke && s.stage == 1 && s.changeT < 0.f && (v.art == kArco || v.art == kHarmonics) && testPhi_ == 1.f) {
            // Helmholtz motion lost (a hollow or creaky tone for a while): the player re-attacks
            s.lostT = regular ? 0.f : s.lostT + dt;
            if (s.lostT > 0.25f) { s.spoke = false; s.tAtt = 0.f; s.lostT = 0.f; }
        }
    }
    if (s.clkN > 0) {
        float e = 0.f;
        for (int k = 0; k < 3; ++k) {
            float zr = s.clk[k][0], zi = s.clk[k][1];
            const float cr = s.clkC[k][0], ci = s.clkC[k][1];
            const float g = 0.6f * s.Z * md.vRef * 20.f;
            for (int i = 0; i < n; ++i) {
                const float nr = cr * zr - ci * zi, ni = cr * zi + ci * zr;
                zr = nr; zi = ni;
                tmp[i] += g * zi;
            }
            s.clk[k][0] = zr; s.clk[k][1] = zi;
            e += std::fabs(zr) + std::fabs(zi);
        }
        if (e < 1e-6f) s.clkN = 0;
    }
    // output: calibrated gain, fade when stolen
    float* dst = pl.in.data();
    float* sin = symIn_.data();
    float peak = 0.f;
    float fade = s.fade;
    const float g = s.gain;
    for (int i = 0; i < n; ++i) {
        if (s.fadeStep > 0.f) fade = std::max(0.f, fade - s.fadeStep);
        const float y = tmp[i] * g * fade;
        dst[i] += y;
        sin[i] += y;
        peak = std::max(peak, std::fabs(y));
    }
    s.fade = fade;
    if (!std::isfinite(peak)) {  // never let a fault reach the output
        s.on = false;
        s.bw.clear();
        s.pl.clear();
        return;
    }
    s.level = peak;
    // the player's ear: the measured slip period corrects the intonation slowly
    if (!s.plucked && s.stage == 1 && s.t > 0.1f && (v.art == kArco || v.art == kHarmonics) && s.changeT < 0.f) {
        const float expect = fsf_ / s.targetHz;
        const float pm = s.bw.slipPeriod(4, s.period);
        if (pm > 0.f) {
            const float err = 1200.f * std::log2(pm / expect);
            s.ear = clampf(s.ear + clampf(err, -40.f, 40.f) * std::min(1.f, dt / 0.25f), -80.f, 80.f);
        }
    }
    const bool free = s.plucked ? (!v.gate || s.stage >= 3 || v.art == kSpiccato || true) : s.stage == 3;
    if (free && s.stage >= 1) {
        s.quiet = peak < 1.5e-5f ? s.quiet + dt : 0.f;
        if (s.quiet > 0.06f && (s.plucked ? (!v.gate || s.t > 0.5f) : true)) s.on = false;
    }
    if (s.fade <= 0.f) s.on = false;
}

// ---------------------------------------------------------------------------
void Strings::retuneSym() {
    symDirty_ = false;
    const ModelData& md = modelData(model_);
    const float wear = organic_.wear();
    float hz[kMaxSym];
    float t60[kMaxSym];
    int n = 0;
    nSymOpen_ = 0;
    if (model_ == kHarp) {
        // the harp's other strings: the scale, two octaves around the middle (undamped, they ring with the music)
        if (nScale_ > 0) {
            for (int oct = 0; oct < 2 && n < kMaxSym; ++oct)
                for (int i = 0; i < nScale_ && n < kMaxSym; ++i) {
                    float m = harmScale_[i];
                    while (m < 55.f) m += harmPeriod_;
                    while (m >= 55.f + harmPeriod_) m -= harmPeriod_;
                    m += harmPeriod_ * (float)oct;
                    float Z, t, th;
                    harpString(m, Z, t, th);
                    hz[n] = midiToHz(m);
                    t60[n] = t;
                    ++n;
                }
        } else {
            static const float kC[7] = {0.f, 2.f, 4.f, 5.f, 7.f, 9.f, 11.f};
            for (int i = 0; i < 12 && n < kMaxSym; ++i) {
                const float m = 55.f + kC[i % 7] + 12.f * (float)(i / 7);
                float Z, t, th;
                harpString(m, Z, t, th);
                hz[n] = midiToHz(m);
                t60[n] = t;
                ++n;
            }
        }
        nSymOpen_ = n;
    } else {
        for (int k = 0; k < md.nStr && n < kMaxSym; ++k) {
            hz[n] = midiToHz(md.str[k].midi + 0.01f * (0.5f + 2.f * wear) * organic_.keyGauss((float)k, 77u));
            t60[n] = md.str[k].t60 * 1.2f;
            ++n;
        }
        nSymOpen_ = n;
    }
    // harmony strings: chord tones (a viola d'amore's sympathetic set, retuned with the music)
    for (int i = 0; i < nChord_ && n < kMaxSym; ++i) {
        float m = harmChord_[i];
        while (m < 50.f) m += harmPeriod_;
        while (m >= 50.f + harmPeriod_) m -= harmPeriod_;
        hz[n] = midiToHz(m);
        t60[n] = 5.f;
        ++n;
    }
    for (int k = 0; k < kMaxSym; ++k) {
        Sym& s = sym_[k];
        if (k >= n) { if (s.on) { s.line.clear(); s.y = 0.f; } s.on = false; continue; }
        const float f = clampf(hz[k], 25.f, 0.4f * fsf_);
        const float P = std::min(fsf_ / f, (float)lineSize_ - 8.f);
        const float w0 = kTwoPi * f / fsf_;
        const float fHi = clampf(std::max(3000.f, 1.6f * f), 100.f, 0.42f * fsf_);
        s.loss = designLoss(loopGain(t60[k], f), w0, loopGain(0.25f * t60[k], f), kTwoPi * fHi / fsf_);
        s.d = std::max(2.05f, P - onePoleDelay(s.loss.p, w0));
        if (!s.on || std::fabs(s.hz - f) > 0.01f * f) { s.line.clear(); s.y = 0.f; }
        s.hz = f;
        s.on = true;
    }
    nSym_ = n;
}

void Strings::processSym(const float* in, float* out, int n) {
    std::fill(out, out + n, 0.f);
    const float wOpen = p_[kSympathy] * 0.01f * kSymOut, wHalo = p_[kHalo] * 0.01f * kSymOut;
    bool any = false;
    constexpr float kSymSleep = 1e-11f;  // far below hearing, far above the denormals (slow in WebAssembly)
    float inPk = 0.f;
    for (int i = 0; i < n; ++i) inPk = std::max(inPk, std::fabs(in[i]));
    for (int k = 0; k < nSym_; ++k) {
        Sym& s = sym_[k];
        if (!s.on) continue;
        if (s.asleep) {
            if (inPk * kSymIn < kSymSleep) continue;
            s.asleep = false;
            s.quiet = 0;
        }
        const float w = k < nSymOpen_ ? wOpen : wHalo;
        if (w <= 0.f && s.level < 1e-7f) continue;
        const float g = s.loss.g, p = s.loss.p;
        float y = s.y, pk = 0.f;
        const float kin = w > 0.f ? kSymIn : 0.f;
        for (int i = 0; i < n; ++i) {
            const float x = s.line.readCubic(s.d);
            y = p * y + (1.f - p) * x;
            const float v = g * y + kin * in[i];
            s.line.write(v);
            out[i] += w * v;
            pk = std::max(pk, std::fabs(v));
        }
        s.y = flushDenorm(y);
        s.level = pk;
        s.quiet = pk < kSymSleep ? s.quiet + n : 0;
        if (s.quiet > (int)s.d + 4) {  // a whole period without motion
            std::fill(s.line.buf, s.line.buf + s.line.mask + 1, 0.f);
            s.y = s.level = 0.f;
            s.asleep = true;
        }
        if (pk > 1e-7f) any = true;
    }
    symActive_ = any;
}

// ---------------------------------------------------------------------------
bool Strings::isSilent() const {
    if (symActive_) return false;
    for (const auto& s : slots_)
        if (s.on) return false;
    for (const auto& pl : players_)
        if (pl.active) return false;
    return true;
}

void Strings::process(float* outL, float* outR, int numSamples) {
    if (!prepared_ || numSamples <= 0) return;
    ScopedNoDenormals noDenormals;
    organic_.advance(numSamples, fs_);
    int off = 0;
    while (off < numSamples) {
        const int n = std::min(kSub, numSamples - off);
        const float dt = (float)n / fsf_;
        if (symDirty_) retuneSym();
        // live gesture smoothing
        {
            const float a = 1.f - std::exp(-dt / 0.03f), aw = 1.f - std::exp(-dt / 0.05f);
            gw_ += aw * ((gest_.active ? 1.f : 0.f) - gw_);
            if (gest_.active) {
                gSpeed_ += a * (clampf(gest_.speed, 0.f, 1.f) - gSpeed_);
                gPos_ += a * (clampf(gest_.position, 0.f, 1.f) - gPos_);
                gPress_ += a * (clampf(gest_.pressure, 0.f, 1.f) - gPress_);
                if (gSpeed_ < 0.02f) gArmed_ = true;
                else if (gArmed_) { gArmed_ = false; gDir_ = -gDir_; }
            }
        }
        // voices: time, expression smoothing
        const float ax = 1.f - std::exp(-dt / 0.02f);
        for (auto& v : voices_) {
            if (!v.active) continue;
            v.t += dt;
            if (!v.gate) v.tOff += dt;
            if (v.expr) {
                v.sP += ax * (v.xP - v.sP);
                v.sT += ax * (v.xT - v.sT);
                v.sB += ax * (v.xB - v.sB);
            }
        }
        for (auto& pl : players_) std::fill(pl.in.begin(), pl.in.begin() + n, 0.f);
        std::fill(symIn_.begin(), symIn_.begin() + n, 0.f);
        for (int si = 0; si < kMaxSlots; ++si)
            if (slots_[si].on) renderSlot(si, n);
        // voices that ended, stolen voices that can start their new note
        for (int vi = 0; vi < kMaxVoices; ++vi) {
            Voice& v = voices_[vi];
            if (!v.active) continue;
            bool any = false;
            for (int k = 0; k < v.nP; ++k) any = any || slots_[v.slot[k]].on;
            if (any) continue;
            v.active = false;
            if (v.pending) {
                const float note = v.pendNote, vel = v.pendVel;
                v.pending = false;
                startVoice(vi, note, vel);
            }
        }
        // sympathetic strings, fed by every bridge, radiating through the bodies
        bool symOn = symActive_;
        if (!symOn)
            for (int i = 0; i < n && !symOn; ++i) symOn = symIn_[(size_t)i] != 0.f;
        float symToBody = 0.f;
        if (symOn) {
            processSym(symIn_.data(), symOut_.data(), n);
            symToBody = 1.f / std::sqrt((float)std::max(1, players_n_));
        }
        std::fill(mixL_.begin(), mixL_.begin() + n, 0.f);
        std::fill(mixR_.begin(), mixR_.begin() + n, 0.f);
        for (int p = 0; p < kMaxPlayers; ++p) {
            Player& pl = players_[p];
            if (p < players_n_ && symOn) pl.active = true;
            if (!pl.active) continue;
            float* in = pl.in.data();
            if (symOn && p < players_n_)
                for (int i = 0; i < n; ++i) in[i] += symToBody * symOut_[(size_t)i];
            pl.body.process(in, pl.bl.data(), pl.br.data(), n);
            const float gl = pl.gl, gr = pl.gr, sd = pl.side, a = pl.lpA;
            float lpL = pl.lpL, lpR = pl.lpR;
            for (int i = 0; i < n; ++i) {
                const float l = pl.bl[(size_t)i], r = pl.br[(size_t)i];
                const float m = 0.5f * (l + r), s = 0.5f * (l - r) * sd;
                lpL += a * (m * gl + s - lpL);
                lpR += a * (m * gr - s - lpR);
                if (pl.dL == 0 && pl.dR == 0) {
                    mixL_[(size_t)i] += lpL;
                    mixR_[(size_t)i] += lpR;
                } else {
                    const int dm = pl.dmask, w = pl.dw;
                    float* dl = pl.del.data();
                    float* dr = dl + dm + 1;
                    dl[w] = lpL;
                    dr[w] = lpR;
                    mixL_[(size_t)i] += dl[(w - pl.dL) & dm];
                    mixR_[(size_t)i] += dr[(w - pl.dR) & dm];
                    pl.dw = (w + 1) & dm;
                }
            }
            pl.lpL = flushDenorm(lpL);
            pl.lpR = flushDenorm(lpR);
            bool slotOn = false;
            for (const auto& s : slots_)
                if (s.on && s.player == p) { slotOn = true; break; }
            const bool fed = slotOn || (symOn && p < players_n_);  // (players of a former, larger section may leave)
            pl.quiet = (!fed && pl.body.level() < 1e-6f && std::fabs(lpL) + std::fabs(lpR) < 1e-6f) ? pl.quiet + dt : 0.f;
            if (pl.quiet > 0.15f) { pl.active = false; pl.quiet = 0.f; }
        }
        // output: DC, level, safety limiter (a full section chord never clips)
        float lim = limG_;
        const float rel = 1.f - limRel_;
        for (int i = 0; i < n; ++i) {
            levelS_ += levelA_ * (levelGain_ - levelS_);
            const float l = dcL_.tick(mixL_[(size_t)i]) * levelS_;
            const float r = dcR_.tick(mixR_[(size_t)i]) * levelS_;
            const float pk = std::max(std::fabs(l), std::fabs(r));
            if (pk * lim > kLimit) lim = kLimit / pk;
            else lim += rel * (1.f - lim);
            outL[off + i] += l * lim;
            outR[off + i] += r * lim;
        }
        limG_ = lim;
        off += n;
    }
}

}  // namespace pnb
