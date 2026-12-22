// Penombre — "Winds" engine. See Winds.h, WindsDsp.h, WindsModels.h and docs/winds/README.md.
#include "Winds.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>

#include "../Macros.h"

namespace pnb {

using namespace winds;

namespace {

constexpr double kC = 343.0;          // speed of sound (m/s)
constexpr float kLimit = 0.79f;       // safety limiter ceiling (-2 dBFS)
constexpr float kStealFade = 0.015f;  // s

inline float onePole(float dt, float tau) { return tau <= 0.f ? 1.f : 1.f - std::exp(-dt / tau); }
inline float smooth01(float x) { x = clampf(x, 0.f, 1.f); return x * x * (3.f - 2.f * x); }

/// Ranks: octave offset (semitones), pipe kind for the organ, relative wind demand.
struct RankSpec { float octave; int stopped; float radiusC2; float y0; float level; float chiff; float demand; };
// organ: 16' Bourdon (stopped), 8' Principal, 8' Gedackt (stopped), 8' Salicional (narrow, celeste), 4' Octave, 2' Fifteenth
const RankSpec kOrganRanks[kRanks] = {
    {-12.f, 1, 0.095f, 0.15f, 0.80f, 0.4f, 2.0f},
    {0.f, 0, 0.075f, 0.30f, 1.00f, 1.0f, 1.0f},
    {0.f, 1, 0.085f, 0.15f, 0.85f, 0.5f, 0.9f},
    {0.f, 0, 0.040f, 0.45f, 0.70f, 0.8f, 0.6f},
    {12.f, 0, 0.075f, 0.30f, 0.80f, 1.0f, 0.6f},
    {24.f, 0, 0.075f, 0.30f, 0.62f, 1.0f, 0.35f},
};
// free reeds: octave offset, detune sign (x Detune), set (tone offset), level
struct ReedRank { float octave; float detSign; float set; float level; };
const ReedRank kHarmoniumRanks[kRanks] = {
    {-12.f, 0.f, -0.05f, 0.85f}, {0.f, 0.f, 0.f, 1.f}, {0.f, 0.f, -0.12f, 0.7f},
    {0.f, 1.f, 0.f, 0.9f}, {12.f, 0.f, 0.f, 0.75f}, {24.f, 0.f, 0.f, 0.6f}};
const ReedRank kAccordionRanks[kRanks] = {
    {-12.f, 0.f, 0.05f, 0.85f}, {0.f, 0.f, 0.f, 1.f}, {0.f, -1.f, 0.f, 0.95f},
    {0.f, 1.f, 0.f, 0.95f}, {12.f, 0.f, 0.05f, 0.75f}, {24.f, 0.f, 0.05f, 0.6f}};

// ---- calibration (tests/engines/winds/test_winds.cpp "calibrate"): output level of each model across its range
// (dB at 7 points from lo to hi, velocity 0.8 -> about -15 dBFS peak), residual pitch of the organ pipes and of the
// free reeds (cents at reed pitches 24, 38, 52, 66, 80, 94, 108; organ pipes 24, 35 .. 90), removed when the
// pipe / reed is voiced.
const float kCalDb[kNumModels][7] = {
    {40.1, 38.2, 34, 24.7, 20.9, 15.9, 9},
    {43.1, 41, 36.9, 27.7, 23.9, 18.7, 12},
    {46.9, 45, 41.2, 31.8, 28.1, 23.9, 18.6},
    {32.8, 32.3, 32, 34.2, 32.4, 31.7, 29.6},
    {36.9, 35.6, 35.2, 37.3, 36.9, 35.9, 34.9},
    {29.6, 29.1, 29, 29.2, 31.9, 29.1, 29.1},
    {31.5, 30.9, 30.7, 30.5, 34, 31.3, 30.8},
    {34, 34.2, 34.1, 35, 34.6, 36.3, 35},
    {39.9, 37.8, 34.5, 25.6, 23.2, 20.1, 15.7},
    {36.9, 33.6, 30.2, 25.9, 21.8, 16.8, 11.8},
    {38.7, 37.1, 34.2, 25.8, 23.3, 19.6, 14.8},
    {42.4, 40.3, 37.9, 28.4, 24.9, 22, 15},
    {20.5, 17.9, 14.8, 11.8, 8.5, 5.3, 2.3},
    {-37.4, -29.1, -20, -9.8, -0.4, 6.8, 11.3},
    {-34.7, -27.8, -20.4, -12.4, -7.2, -1.6, 1.7},
    {48.9, 43.5, 39.3, 33.9, 28, 22, 23.1},
};
const float kOrganCal[kRanks][7] = {
    {1.1, 0.9, 2.1, 2.4, 5.4, 9.8, 21.7},
    {3.1, 1.6, 2.8, 2.8, 5.3, 8, 15.7},
    {0.8, 1.8, 1.4, 2.7, 5, 9.6, 19.5},
    {3.9, 4.1, 3.7, 4.9, 6.6, 9.3, 13.6},
    {1.9, 1.9, 1.9, 3.1, 4.9, 8.4, 15.6},
    {2.8, 2.8, 2.8, 2.8, 5, 8.3, 16},
};
const float kFreeCal[2][7] = {
    {7.1, 6.5, 6.4, 5.6, 3.7, 4.1, 5.9},
    {6.5, 6.5, 6.4, 5.6, 3.7, 4.1, 5.9},
};

float interp7(const float* t, float x) {  // x in 0..6
    x = clampf(x, 0.f, 6.f);
    const int i = std::min(5, (int)x);
    const float f = x - (float)i;
    return t[i] + (t[i + 1] - t[i]) * f;
}
float pitchCal(const float* t, float pitch) { return interp7(t, (pitch - 24.f) / 14.f); }
float organCal(const float* t, float pitch) { return interp7(t, (pitch - 24.f) / 11.f); }  // pipes 24..90

/// The reed opening the player uses for a dynamic u (0 pp .. ~1 ff): a little more closed for soft notes (within the
/// oscillation threshold), more open for loud ones.
float reedDyn(float u, bool cone) {
    static const float kLo = getenv("ZLO") ? (float)std::atof(getenv("ZLO")) : 0.3f;
    static const float kHi = getenv("ZHI") ? (float)std::atof(getenv("ZHI")) : 1.2f;
    const float d = u - 0.55f;
    return std::exp2((d < 0.f ? kLo : kHi) * d * (cone ? 1.3f : 1.f));
}

double wrapPi(double e) {
    while (e > kPiD) e -= 2.0 * kPiD;
    while (e < -kPiD) e += 2.0 * kPiD;
    return e;
}

}  // namespace

float Winds::levelCal(int model, float pitch) {
    const ModelSpec& s = modelSpec(model);
    return s.levelDb + interp7(kCalDb[model], (pitch - s.lo) / std::max(1.f, s.hi - s.lo) * 6.f);
}

bool Winds::measureNoEar = false;
bool Winds::debugNan = false;
bool Winds::bypassLimiter = false;
float Winds::measureTrim = 1.f;

// ---------------------------------------------------------------------------------------------------------------
void Winds::addParams(ParamBuilder& b) {
    // Indices are checked against the Param enum (tests/engines/winds/test_winds.cpp).
    b.setSection("Instrument");
    b.choice("model", "Model",
             {"Flute", "Alto Flute", "Bass Flute", "Clarinet", "Bass Clarinet", "Oboe", "English Horn", "Bassoon",
              "Recorder", "Pan Flute", "Shakuhachi", "Bansuri", "Ocarina", "Harmonium", "Accordion", "Pipe Organ"},
             kFlute);
    b.choice("mode", "Mode", {"Poly", "Legato"}, 0);
    b.i("voices", "Voices", 1, kMaxNotes, 8);
    b.f("glide", "Glide", 0.005f, 1.f, 0.06f, 0.5f, "s");
    b.setSection("Breath");
    b.f("breath", "Pressure", 0.f, 100.f, 55.f, 1.f, "%");
    b.f("dynamics", "Velocity", 0.f, 100.f, 60.f, 1.f, "%");
    b.f("air", "Air", 0.f, 100.f, 35.f, 1.f, "%");
    b.f("attack", "Attack", 0.005f, 2.f, 0.05f, 0.4f, "s");
    b.f("release", "Release", 0.02f, 4.f, 0.25f, 0.4f, "s");
    b.f("tongue", "Tongue", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("overblow", "Overblow", 0.f, 100.f, 0.f, 1.f, "%");
    b.setSection("Embouchure");
    b.f("tone", "Embouchure", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("edge", "Edge", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("holes", "Holes", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("chiff", "Chiff", 0.f, 100.f, 30.f, 1.f, "%");
    b.f("bendin", "Bend in", 0.f, 100.f, 0.f, 1.f, "%");
    b.setSection("Vibrato");
    b.f("vibrato", "Vibrato", 0.f, 100.f, 40.f, 1.f, "%");
    b.f("vibrate", "Vib rate", 2.f, 8.f, 5.f, 1.f, "Hz");
    b.f("vibdelay", "Vib delay", 0.f, 2.f, 0.45f, 0.6f, "s");
    b.f("wander", "Wander", 0.f, 100.f, 40.f, 1.f, "%");
    b.setSection("Ranks");
    b.f("r16", "16'", 0.f, 100.f, 0.f, 1.f, "%");
    b.f("r8", "8'", 0.f, 100.f, 100.f, 1.f, "%");
    b.f("r8b", "8' II", 0.f, 100.f, 0.f, 1.f, "%");
    b.f("r8c", "8' Celeste", 0.f, 100.f, 0.f, 1.f, "%");
    b.f("r4", "4'", 0.f, 100.f, 0.f, 1.f, "%");
    b.f("r2", "2'", 0.f, 100.f, 0.f, 1.f, "%");
    b.f("detune", "Detune", 0.f, 40.f, 8.f, 1.f, "ct");
    b.setSection("Wind");
    b.f("wind", "Wind", 0.f, 100.f, 30.f, 1.f, "%");
    b.f("tremolo", "Tremolo", 0.f, 100.f, 0.f, 1.f, "%");
    b.f("tremrate", "Trem rate", 2.f, 9.f, 5.5f, 1.f, "Hz");
    b.setSection("Output");
    b.f("width", "Width", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("level", "Level", -24.f, 6.f, 0.f, 1.f, "dB");
    Organic::addParams(b);
    static const LayerItem kLayer[8] = {
        {"model", nullptr, {}},
        {"m_breath", "Breath", {{"breath", 0.4f}, {"dynamics", 0.1f}}},
        {"m_tone", "Tone", {{"tone", 0.4f}, {"holes", 0.3f}, {"edge", 0.15f}}},
        {"m_air", "Air", {{"air", 0.45f}, {"chiff", 0.3f}}},
        {"m_expr", "Expression", {{"vibrato", 0.45f}, {"vibdelay", -0.3f}, {"wander", 0.25f}, {"bendin", 0.2f}}},
        {"m_attack", "Articulation", {{"tongue", 0.4f}, {"attack", -0.3f}, {"chiff", 0.15f}}},
        {"m_length", "Length", {{"release", 0.45f}, {"attack", 0.2f}}},
        {"m_wind", "Wind", {{"wind", 0.4f}, {"detune", 0.3f}, {"tremolo", 0.25f}, {"width", 0.2f}}},
    };
    addLayer(b, kLayer);
}

Winds::Winds() {
    ParamLayout lay;
    ParamBuilder b(lay, "x.", "T", "S");
    addParams(b);
    for (int i = 0; i < kNumParams; ++i) p_[i] = lay.def(i).def;
    organic_.setInstrument(seed_);
    organic_.setParams(p_[kLife], p_[kWear]);
}

void Winds::setInstanceSeed(uint32_t seed) {
    seed_ = seed;
    organic_.setInstrument(seed);
}

void Winds::prepare(double sampleRate, int maxBlock) {
    fs_ = (float)sampleRate;
    rate_ = fs_;
    maxChunk_ = std::max(8, std::min(maxBlock, 64));
    const int maxD = (int)(0.024f * fs_) + 16;
    const int maxJ = (int)(0.026f * fs_) + 16;
    for (auto& v : pool_) {
        for (int k = 0; k < kRanks; ++k) {
            v.pipe[k].bore.init(maxD, k == 0);
            v.pipe[k].jet.init(maxJ);
        }
    }
    buf_.assign((size_t)maxChunk_ * 2 + 8, 0.f);
    bufL_.assign((size_t)maxChunk_ + 8, 0.f);
    bufR_.assign((size_t)maxChunk_ + 8, 0.f);
    dcL_.prepare(fs_, 12.f);
    dcR_.prepare(fs_, 12.f);
    limRel_ = std::exp(-1.f / (0.2f * fs_));
    prepared_ = true;
    reset();
}

void Winds::reset() {
    for (auto& v : pool_) {
        v.active = false;
        v.held = false;
        v.owner = -1;
        for (auto& p : v.pipe) {
            p.bore.clear();
            p.jet.clear();
            p.on = false;
        }
    }
    for (int i = 0; i < kMaxNotes; ++i) slot_[i].phys = i;
    alloc_ = VoiceAllocator<kMaxNotes>();
    numHeld_ = 0;
    dcL_.reset();
    dcR_.reset();
    limEnv_ = 0.f;
    wind_ = Wind();
    wind_.drift.prepare(fs_, 0.08f, seed_ ^ 0x77u);
    levelS_ = dbToGain(p_[kLevel]);
    bodyModel_ = -1;
}

void Winds::setParams(const float* p) {
    for (int i = 0; i < kNumParams; ++i) p_[i] = p[i];
    maxVoices_ = std::max(1, std::min((int)(p_[kVoices] + 0.5f), kMaxNotes));
    legato_ = p_[kMode] > 0.5f;
    organic_.setParams(p_[kLife], p_[kWear]);
}

bool Winds::isSilent() const {
    for (const auto& v : pool_)
        if (v.active) return false;
    return true;
}

int Winds::activeVoices() const {
    int n = 0;
    for (const auto& v : pool_) n += v.active ? 1 : 0;
    return n;
}

int Winds::poolIndexOf(float note) const {
    for (int i = 0; i < kPool; ++i)
        if (pool_[i].active && pool_[i].note == note && pool_[i].owner >= 0) return i;
    return -1;
}

int Winds::freePhys() const {
    for (int i = 0; i < kPool; ++i)
        if (!pool_[i].active) return i;
    int best = 0;
    float lo = 1e9f;
    for (int i = 0; i < kPool; ++i) {
        const float l = pool_[i].owner >= 0 ? 1e6f + pool_[i].level : pool_[i].fade * pool_[i].level;
        if (l < lo) { lo = l; best = i; }
    }
    return best;
}

float Winds::foldNote(float note, int model) const {
    const ModelSpec& s = modelSpec(model);
    // the instrument is extended by an octave each side; beyond, octaves fold back
    const float lo = s.lo - 12.f, hi = s.hi + (s.family == kReed ? 0.f : 12.f);  // reeds: no notes above their top
    while (note < lo) note += 12.f;
    while (note > hi) note -= 12.f;
    return note;
}

float Winds::rankLevel(int r) const { return clampf(p_[kR16 + r] * 0.01f, 0.f, 1.f); }

// ---------------------------------------------------------------------------------------------------------------
void Winds::noteOn(float note, float velocity) {
    if (!prepared_) return;
    velocity = clampf(velocity, 0.f, 1.f);
    if (legato_) {
        if (numHeld_ < 16) held_[numHeld_++] = note;
        Voice& cur = pool_[slot_[0].phys];
        if (cur.active && cur.held && alloc_.held[0] && cur.owner == 0) {
            // slur: same register and model family -> the fingers change, the breath goes on
            const int m = (int)(p_[kModel] + 0.5f);
            const float fn = foldNote(note, m);
            const ModelSpec& s = modelSpec(m);
            const int reg = fn < s.reg2 ? 0 : (fn < s.reg3 ? 1 : 2);
            if (m == cur.model && reg == cur.reg && (cur.family == kJet || cur.family == kReed || cur.family == kVessel) &&
                std::fabs(fn - cur.pitch) <= 12.f) {
                const float d = fn - cur.pitch;
                cur.note = note;
                cur.pitch = fn;
                cur.f0 = midiToHz(fn);
                cur.scoop -= d * 100.f;  // the sounding pitch is continuous: the glide carries it to the new note
                alloc_.notes[0] = note;
                cur.var.pitchCents = organic_.note(note, velocity).pitchCents;
                return;
            }
            // across registers: a new voice takes over, slurred (no tongue), the old one fades
            cur.held = false;
            cur.owner = -1;
            cur.fadeStep = 1.f / (0.03f * fs_);
            const int ph = freePhys();
            slot_[0].phys = ph;
            pool_[ph].active = false;
            alloc_.notes[0] = note;
            alloc_.held[0] = true;
            startNote(ph, note, velocity, true);
            pool_[ph].owner = 0;
            pool_[ph].tongueT = 0.f;
            pool_[ph].env1 = pool_[ph].env2 = 0.6f;
            return;
        }
    }
    const int nv = legato_ ? 1 : maxVoices_;
    auto owned = [&](int i) { const Voice& v = pool_[slot_[i].phys]; return v.active && v.owner == i; };
    const int sl = alloc_.allocate(note, nv, owned, [&](int i) { const Voice& v = pool_[slot_[i].phys]; return v.fade * v.level; });
    Voice& old = pool_[slot_[sl].phys];
    if (owned(sl)) {  // re-attack or stolen: fades out while the new note starts elsewhere
        old.held = false;
        old.owner = -1;
        old.fadeStep = 1.f / ((old.note == note ? 0.008f : kStealFade) * fs_);
    }
    const int ph = freePhys();
    slot_[sl].phys = ph;
    pool_[ph].active = false;
    startNote(ph, note, velocity, true);
    pool_[ph].owner = sl;
}

void Winds::noteOff(float note) {
    if (legato_) {
        for (int i = 1; i < kMaxNotes; ++i)
            if (alloc_.held[i] && alloc_.notes[i] == note) {
                alloc_.held[i] = false;
                Voice& v = pool_[slot_[i].phys];
                if (v.owner == i && v.note == note) v.held = false;
            }
        int k = -1;
        for (int i = 0; i < numHeld_; ++i)
            if (held_[i] == note) k = i;
        if (k >= 0) {
            for (int i = k; i + 1 < numHeld_; ++i) held_[i] = held_[i + 1];
            --numHeld_;
        }
        Voice& cur = pool_[slot_[0].phys];
        if (cur.active && cur.held && cur.note == note && cur.owner == 0) {
            if (numHeld_ > 0) {  // back to the previous held note
                const float back = held_[numHeld_ - 1];
                --numHeld_;  // noteOn pushes it again
                noteOn(back, cur.vel);
                return;
            }
            cur.held = false;
            alloc_.held[0] = false;
        }
        return;
    }
    const int sl = alloc_.release(note);
    if (sl >= 0) {
        Voice& v = pool_[slot_[sl].phys];
        if (v.owner == sl && v.note == note) v.held = false;
    }
}

void Winds::allNotesOff(bool hard) {
    alloc_.releaseAll();
    numHeld_ = 0;
    for (auto& v : pool_) {
        v.held = false;
        if (hard && v.active) v.fadeStep = 1.f / (0.02f * fs_);
    }
}

void Winds::noteExpression(float note, float pressure, float timbre, float bend) {
    for (auto& v : pool_) {
        if (!v.active || !v.held || v.note != note || v.owner < 0) continue;
        v.expr = true;
        v.xP = clampf(pressure, 0.f, 1.f);
        v.xT = clampf(timbre, 0.f, 1.f);
        v.xB = clampf(bend, -24.f, 24.f);
    }
}

// ---------------------------------------------------------------------------------------------------------------
/// Air column for a sounding frequency fSound played on mode `mult` of the column: losses, lattice, vent, exact
/// tuning of the loop (and its slope for small pitch changes).
void Winds::setupColumn(Voice& v, Pipe& p, int model, float fSound, int mult, int reg, bool reedEnd, bool stopped,
                        float radius, float openRad, float cutoff, bool vent) {
    const ModelSpec& s = modelSpec(model);
    const double fs = rate_, T = 1.0 / fs;
    const double fb = fSound / (double)mult;              // fundamental of the column
    const bool cone = reedEnd && s.cone;
    (void)0;
    // round trip of the column (samples) and its geometric length
    double rt;
    if (reedEnd) rt = cone ? fs / fb : fs / (2.0 * fb);  // cone ~ complete cone; cylinder closed at the reed
    else rt = stopped ? fs / (2.0 * fb) : fs / fb;       // jet: open mouth; stopped or open far end
    double Lb = rt / fs * kC * 0.5;
    if (reedEnd) Lb = cone ? std::max(0.02, Lb - s.x0) : std::max(0.02, Lb - s.lv);
    Bore& b = p.bore;
    b.endSign = stopped ? 1.f : -1.f;
    // losses of the round trip: wall (Fletcher & Rossing: alpha = 3e-5 sqrt(f) / a per m) and radiation
    const double ah = std::max(1e-3, (double)openRad);
    auto mag = [&](double f) {
        const double al = 3e-5 * std::sqrt(f) / std::max(1e-3, (double)radius);
        const double ka = kTwoPi * f / kC * ah;
        double r = std::exp(-al * 2.0 * Lb) * std::exp(-0.5 * ka * ka);
        if (!reedEnd && !stopped) r *= std::exp(-0.25 * ka * ka);  // the mouth radiates too
        return r;
    };
    // second design point: 6 x the fundamental, at most 0.3 fs (a short column at a low rate would otherwise get a
    // loss filter whose phase delay exceeds its round trip)
    const double f2 = std::max(1.5 * fb, std::min(6.0 * fb, 0.3 * fs));
    b.loss = designLoss(mag(fb), kTwoPi * fb / fs, mag(f2), kTwoPi * f2 / fs, fb > 0.02 * fs ? 0.75 : 0.995);
    b.loss.y = 0.f;
    b.useLattice = cutoff > 0.f;
    if (b.useLattice) {
        const double holes = std::pow(2.0, (p_[kHoles] - 50.f) * 0.01f * 1.2f + 1.2f * organic_.keyBrightness(v.pitch));
        b.lattice.lowpass(std::max((double)cutoff * holes, 1.4 * fSound), 0.7, fs);
        b.lattice.reset();
    }
    // register vent at the pressure node of the sounding mode nearest the excitation
    b.l1 = 0;
    b.setVent(1e9f, 0.f, 0.f, (float)T);
    if (vent && mult > 1) {
        double l1;
        const double oneway = Lb / kC * fs;
        if (cone) l1 = ((Lb + s.x0) / mult - s.x0) / kC * fs;
        else if (reedEnd) l1 = (Lb + s.lv) / mult / kC * fs;
        else l1 = oneway / mult;
        b.l1 = std::max(2, (int)std::lround(l1));
        // the hole's inertance scaled to the column (constant w mu at its fundamental), resistive (a narrow chimney)
        static const float kVw = getenv("VWM") ? (float)std::atof(getenv("VWM")) : 0.5f;
        static const float kVr = getenv("VRH") ? (float)std::atof(getenv("VRH")) : 2.f;
        const float mu = clampf((float)(kVw / (kTwoPi * fb)), 4e-5f, 1.2e-3f);
        b.setVent(mu, kVr, 1.f, (float)T);
    }
    (void)reg;
    // exact tuning: phase condition of the loop at the sounding frequency
    double kCv = 0.0, kMv = 0.0;
    if (reedEnd) {
        kCv = 2.0 * (cone ? s.x0 / 3.0 : s.lv) / (kC * T);
        kMv = cone ? kC * T / (2.0 * s.x0) : 0.0;
    }
    auto target = [&](double w) {
        if (!reedEnd) return kPiD;  // open mouth: R = -1 (impedance minimum)
        const double t = std::tan(w * 0.5);
        const double beta = kCv * t - (kMv > 0.0 ? kMv / std::max(t, 1e-9) : 0.0);
        return 2.0 * std::atan(beta);  // closed reed end + lumped elements: impedance maximum
    };
    auto solve = [&](double w, double D) {
        for (int it = 0; it < 40; ++it) {
            D = std::max(3.0, D);
            const double e = wrapPi(std::arg(b.loopResponse(w, D)) - target(w));
            const double dd = 1e-3;
            const double e2 = wrapPi(std::arg(b.loopResponse(w, D + dd)) - target(w));
            const double sl = (e2 - e) / dd;
            if (std::fabs(sl) < 1e-12) break;
            double step = -e / sl;
            step = std::max(-8.0, std::min(8.0, step));
            D += step;
            if (std::fabs(step) < 1e-6) break;
        }
        return std::max(3.0, D);
    };
    const double w0 = kTwoPi * fSound / fs;
    const double Dg = std::max(3.0, 2.0 * Lb / kC * fs - 2.0 * b.l1);
    const double D0 = solve(w0, Dg);
    const double w1 = w0 * 1.002;
    const double D1 = solve(w1, D0 / 1.002);
    p.w0 = (float)w0;
    p.D0 = (float)D0;
    p.slope = (float)((w1 * D1 - w0 * D0) / (w1 - w0));
    p.fNom = fSound;
    b.D = b.Dt = (float)D0;
    b.tapD = std::max(1, (int)(D0 * 0.5));
    b.clear();
    b.loss.y = 0.f;
    // keep the vent coefficients after clear (clear resets only the states)
}

void Winds::setupJet(Voice& v, Pipe& p, float f, float xi, float y0, float gainT) {
    (void)v;
    const float fs = rate_;
    p.K = 2.f;
    p.y0 = y0;
    p.dGain = fs / (kTwoPi * f);
    const float jlpm = 2.f;
    p.ajl = 1.f - std::exp(-kTwoPi * jlpm * f / fs);
    const double w0 = kTwoPi * f / fs;
    const float g = (float)std::abs(p.bore.loopResponse(w0, p.bore.D));
    const float lp = 1.f / (1.f + 1.f / (jlpm * jlpm));
    p.Ag = gainT * std::max(0.002f, 1.f - g) / (2.f * p.K * lp);
    p.cv = std::max(0.002f, 1.f - g);  // vortex losses scaled like the column's own losses
    // the discrete loop adds a fixed latency (derivative, low-pass, read-before-write): taken out of the jet delay
    static const float kLat = getenv("JLAT") ? (float)std::atof(getenv("JLAT")) : 0.f;
    p.tau0 = std::max(2.f, xi / f * fs - kLat);
    p.tauNom = p.tau0;
    p.tau = p.tau0;
    p.v1 = p.lp1 = p.lp2 = p.out1 = p.u1 = p.outc = 0.f;
    p.s1 = fastTanh(-p.y0);  // the jet at rest: no step at the first sample
    p.nz1 = p.nz2 = 0.f;
    p.jet.clear();
}

void Winds::setupReed(Voice& v) {
    const ModelSpec& s = modelSpec(v.model);
    const double T = 1.0 / fs_;
    v.rkC = (float)(2.0 * (s.cone ? s.x0 / 3.0 : s.lv) / (kC * T));
    v.rkM = (float)(s.cone ? kC * T / (2.0 * s.x0) : 0.0);
    v.rInv1k = 1.f / (1.f + v.rkC + v.rkM);
    // reed: hardness (Edge) moves the resonance, the lips (Embouchure) the damping and the opening
    const float hard = (p_[kEdge] - 50.f) * 0.01f;
    const float lips = (p_[kTone] - 50.f) * 0.01f;
    // the player tightens the lips in the high register (the reed's resonance rises with the note)
    static const float kLipT = getenv("LIPT") ? (float)std::atof(getenv("LIPT")) : 0.6f;
    const float top = clampf((v.pitch - (s.lo + 0.55f * (s.hi - s.lo))) / (s.hi - s.lo), 0.f, 0.5f);
    const float fr = s.reedF * std::pow(2.f, 0.5f * hard + 1.2f * v.var.hardness + kLipT * top);
    // a warmed (recently played) reed is a little softer and more damped
    const float warm = std::min(1.f, v.memory) * organic_.life() * 2.f;
    const float qr = s.reedQ * (1.f - 0.25f * lips) * (1.f + 0.06f * warm);
    const double wr = kTwoPi * fr, A = 1.0 / ((wr * T) * (wr * T)), B = qr / (2.0 * wr * T);
    v.rc0 = (float)(1.0 / (A + B));
    v.rc1 = (float)(2.0 * A - 1.0);
    v.rc2 = (float)(A - B);
    v.zeta = v.zetaT = s.zeta * std::pow(2.f, 0.6f * lips + 3.5f * v.var.brightness + organic_.keyBrightness(v.pitch));
    v.psi = s.psi;
    {
        const float u0 = clampf(p_[kBreath] * 0.01f + p_[kDynamics] * 0.012f * (v.vel - 0.8f) + 0.6f * v.var.hardness, 0.02f, 1.25f);
        v.zeta = v.zetaT * reedDyn(u0, s.cone != 0);
        v.absGain = std::pow((0.35f + u0) / 0.9f, 1.6f);
    }
    v.ry1 = v.ry2 = v.rF1 = v.rhC = v.rhM = 0.f;
    if (v.tongueT > 0.f) v.ry1 = v.ry2 = v.rF1 = -1.6f;  // the tongue is on the reed before the breath comes
}

void Winds::setupVessel(Voice& v) {
    const ModelSpec& s = modelSpec(v.model);
    Pipe& p = v.pipe[0];
    p.K = 2.f;
    p.y0 = s.y0;
    p.dGain = fs_ / (kTwoPi * v.f0);
    const float jlpm = 2.f;
    p.ajl = 1.f - std::exp(-kTwoPi * jlpm * v.f0 / fs_);
    const float lp = 1.f / (1.f + 1.f / (jlpm * jlpm));
    v.vesselG = 1.f;
    p.Ag = s.loopGain / (p.K * lp * v.vesselG);
    p.tau0 = s.xi / v.f0 * fs_;
    p.tau = p.tau0;
    p.v1 = p.lp1 = p.lp2 = p.out1 = p.u1 = 0.f;
    p.s1 = fastTanh(-p.y0);
    p.jet.clear();
    v.vessel.bandpass(v.f0, s.vesselQ, fs_);
    v.vessel.reset();
}

void Winds::setupRanks(Voice& v) {
    const int m = v.model;
    v.nPipes = v.nReeds = 0;
    const float lifeK = organic_.life() * 2.f;
    if (v.family == kPipes) {
        rate_ = fs_ > 70000.f ? 0.5f * fs_ : fs_;  // organ pipes are computed at <= 48 kHz
        v.halfPh = false;
        for (int r = 0; r < kRanks; ++r) {
            Pipe& p = v.pipe[r];
            p.on = false;
            const float lv = rankLevel(r);
            if (lv <= 0.001f) continue;
            const RankSpec& rs = kOrganRanks[r];
            float pitch = v.pitch + rs.octave;
            // repetition: open pipes above G#6 break back an octave (the smallest open pipes do not speak in the
            // model); stopped pipes keep their compass
            while (pitch > (rs.stopped ? 96.f : 92.f)) pitch -= 12.f;
            const float cents = (r == 3 ? p_[kDetune] : 0.f) + organic_.keyCents(pitch + 0.37f * (float)r) * 0.6f +
                                1.2f * organic_.wear() * organic_.keyGauss(v.pitch, 40u + (uint32_t)r);
            const float f = midiToHz(pitch + (cents - organCal(kOrganCal[r], pitch)) * 0.01f);
            // Toepfer scaling: the diameter halves every ~16.5 semitones
            const float radius = rs.radiusC2 * std::pow(2.f, -(pitch - 36.f) / 16.5f);
            setupColumn(v, p, m, f, 1, 0, false, rs.stopped != 0, radius * 0.25f + 0.004f, radius, 0.f, false);
            const float y0 = rs.y0 + 0.25f * (p_[kEdge] - 50.f) * 0.01f + 0.08f * organic_.keyBrightness(pitch) +
                             2.5f * v.var.brightness;
            static const float kOxi = getenv("OXI") ? (float)std::atof(getenv("OXI")) : 0.6f;
            setupJet(v, p, f, kOxi, y0, 7.0f);
            p.on = true;
            p.rank = r;
            p.level = lv * rs.level;
            p.mouthOut = rs.stopped != 0;
            // the wind chest: C and C# sides, pipes of a rank spread across the case
            const int key = (int)std::lround(v.pitch);
            const float side = (key % 2 == 0 ? -1.f : 1.f) * (0.25f + 0.6f * (float)((key / 2) % 12) / 11.f);
            panGains(clampf(side * p_[kWidth] * 0.01f * 0.9f + v.var.pan, -1.f, 1.f), p.gL, p.gR);
            ++v.nPipes;
        }
        rate_ = fs_;
        (void)lifeK;
        return;
    }
    // free reeds
    const ReedRank* rr = m == kAccordion ? kAccordionRanks : kHarmoniumRanks;
    for (int r = 0; r < kRanks; ++r) {
        FreeReedState& f = v.fr[r];
        f.on = false;
        const float lv = rankLevel(r);
        if (lv <= 0.001f) continue;
        float pitch = v.pitch + rr[r].octave;
        while (pitch > 108.f) pitch -= 12.f;
        // each reed has its own tuning error (Wear) and set; the musette / celeste ranks are detuned
        f.cents = rr[r].detSign * p_[kDetune] + organic_.keyCents(pitch + 0.29f * (float)r) * 0.7f +
                  0.4f * organic_.keyGauss(v.pitch, 60u + (uint32_t)r) * organic_.wear() +
                  (m == kAccordion && wind_.dir < 0.f ? 1.5f * organic_.keyGauss(v.pitch, 80u + (uint32_t)r) : 0.f);
        const float fr = midiToHz(pitch + (f.cents - pitchCal(kFreeCal[m == kAccordion ? 1 : 0], pitch)) * 0.01f);
        f.w = kTwoPi * fr;
        // tongues are computed at <= 48 kHz (half rate when the engine runs at 88.2 / 96 kHz and above)
        const float reedRate = fs_ > 70000.f ? fs_ * 0.5f : fs_;
        const float dt = 1.f / reedRate;
        const float ws = (2.f / dt) * std::sin(std::min(1.4f, f.w * dt * 0.5f));
        f.ws2 = ws * ws;
        f.half = false;
        f.out1 = f.outL = f.outR = 0.f;
        f.damp = f.w / 200.f;
        f.X0 = -0.3f + rr[r].set + 0.25f * (p_[kTone] - 50.f) * 0.01f + 0.1f * organic_.keyBrightness(pitch) +
               1.2f * v.var.brightness;
        static const float kNu = getenv("NU") ? (float)std::atof(getenv("NU")) : 0.1f;
        f.nu = kNu * clampf(std::pow(440.f / fr, 0.4f), 0.7f, 2.5f);
        f.X = f.X0;
        f.V = 0.f;
        f.Pi = 0.f;
        f.q1 = 0.f;
        f.ch = 0.f;
        f.level = lv * rr[r].level;
        f.rank = r;
        f.on = true;
        const float spread = m == kAccordion ? 0.35f : 0.6f;
        const float pn = clampf(((v.pitch - 66.f) / 30.f) * spread * p_[kWidth] * 0.01f * 1.6f +
                                    0.12f * (float)(r - 2) * p_[kWidth] * 0.01f + v.var.pan, -1.f, 1.f);
        panGains(pn, f.gL, f.gR);
        ++v.nReeds;
    }
}

// ---------------------------------------------------------------------------------------------------------------
void Winds::startNote(int ph, float note, float vel, bool fresh) {
    (void)fresh;
    Voice& v = pool_[ph];
    const int m = std::max(0, std::min((int)(p_[kModel] + 0.5f), kNumModels - 1));
    const ModelSpec& s = modelSpec(m);
    v.model = m;
    v.family = s.family;
    v.memory = organic_.memory(note);
    v.var = organic_.note(note, vel);
    const float lifeK = organic_.life() * 2.f;
    v.note = note;
    v.pitch = foldNote(note, m);
    v.vel = clampf(vel * v.var.velocity, 0.02f, 1.f);
    v.held = true;
    v.time = 0.f;
    v.relTime = 0.f;
    v.fade = v.fadePrev = 1.f;
    v.fadeStep = 0.f;
    v.expr = false;
    v.xP = 0.f;
    v.xT = 0.5f;
    v.xB = v.xBs = 0.f;
    v.bendApplied = 0.f;
    v.env1 = v.env2 = 0.f;
    v.blow = v.blowPrev = 0.f;
    v.energy = 0.f;
    v.level = 0.f;
    v.reg = v.pitch < s.reg2 ? 0 : (v.pitch < s.reg3 ? 1 : 2);
    v.mult = s.mult[v.reg];
    v.f0 = midiToHz(v.pitch);
    // seeds: Life 0 = a machine (identical notes, noise included)
    const uint32_t seed = organic_.life() > 0.f ? v.var.seed : (uint32_t)(note * 64.f) * 2654435761u + 77u;
    v.rng.seed(seed);
    v.noise.seed(seed * 2246822519u + 1u);
    v.drift.prepare(fs_, 0.35f, seed ^ 0xB5297A4Du);
    v.drift2.prepare(fs_, 0.12f, seed ^ 0x68E31DA4u);
    // the player: attack and release of this note, tongue, vibrato, scoop
    v.attackK = std::exp(0.22f * lifeK * v.rng.gauss() - 2.5f * v.var.hardness);
    v.releaseK = std::exp(0.15f * lifeK * v.rng.gauss()) * v.var.decay;
    const float tg = p_[kTongue] * 0.01f;
    v.tongueT = (v.family == kReed || v.family == kJet || v.family == kVessel) && tg > 0.03f
                    ? (0.004f + 0.016f * (1.f - tg)) * v.attackK
                    : 0.f;
    v.tongue = v.tongueT > 0.f && v.family == kReed ? 1.6f : 0.f;
    v.vibPh = lifeK > 0.f ? kTwoPi * v.rng.uniform() : 0.f;
    v.vibAmt = 0.f;
    v.vibRate = p_[kVibRate] * (s.vibRate / 5.f) * (1.f + 0.04f * lifeK * v.rng.gauss());
    v.vibDelay = p_[kVibDelay] * std::exp(0.25f * lifeK * v.rng.gauss());
    const float bendIn = p_[kBendIn] * 0.01f;
    const float scoopRange = m == kShakuhachi ? 140.f : (m == kBansuri ? 100.f : 45.f);
    v.scoop = -bendIn * scoopRange * std::exp(0.25f * lifeK * v.rng.gauss());
    // a repeated note is attacked more directly
    v.scoop *= 1.f - 0.4f * std::min(1.f, v.memory) * std::min(1.f, lifeK);
    v.chiffAmt = p_[kChiff] * 0.01f * s.chiff * (1.f + 0.6f * v.var.noise * 4.f) * 2.f;
    // ear
    v.earCorr = 1.f;
    v.earX1 = 0.f;
    v.earLast = -1.f;
    v.earSum = 0.f;
    v.earT = 0.f;
    v.earCount = 0;
    v.earAge = 0.f;
    v.earH = 1.f;
    v.earBp.bandpass(v.f0, 1.5, fs_);
    v.earBp.reset();
    v.lpOut = 0.f;
    v.nzLp = v.nzHp = 0.f;
    const float wd = p_[kWidth] * 0.01f;
    panGains(clampf((v.pitch - 66.f) / 36.f * wd * 0.5f + v.var.pan * 2.f, -1.f, 1.f), v.gL, v.gR);
    v.nPipes = v.nReeds = 0;
    for (auto& p : v.pipe) p.on = false;
    for (auto& f : v.fr) f.on = false;
    const float cents0 = organic_.keyCents(v.pitch) + v.var.pitchCents;
    const float fStart = v.f0 * std::pow(2.f, cents0 / 1200.f);
    if (v.family == kJet || v.family == kReed) {
        Pipe& p = v.pipe[0];
        const bool reed = v.family == kReed;
        setupColumn(v, p, m, fStart, v.mult, v.reg, reed, s.stopped != 0, s.radius, s.openRad, s.cutoff, true);
        p.on = true;
        p.level = 1.f;
        p.mouthOut = s.stopped != 0;
        if (reed) setupReed(v);
        else {
            // the lips' place on the edge for this note: offset of the jet (even harmonics, brightness)
            const float y0 = s.y0 * (1.f + 0.8f * (p_[kEdge] - 50.f) * 0.01f) + 5.f * v.var.brightness + 4.f * v.var.position;
            static const float kGF = getenv("GF") ? (float)std::atof(getenv("GF")) : 1.f;
            setupJet(v, p, fStart, s.xi, y0, s.loopGain * kGF);
        }
        v.nPipes = 1;
    } else if (v.family == kVessel) {
        v.pipe[0].on = true;
        setupVessel(v);
        v.nPipes = 1;
    } else {
        setupRanks(v);
    }
    v.tuneF = v.tuneFPrev = fStart;
    v.D = v.Dprev = v.pipe[0].D0;
    v.tauNow = v.tauPrev = v.pipe[0].tau0;
    v.gam = v.gamPrev = 0.f;
    if (v.family != kReed) v.absGain = 1.f;
    v.aperture = 0.3f + 1.3f * clampf(p_[kBreath] * 0.01f + p_[kDynamics] * 0.012f * (v.vel - 0.8f), 0.02f, 1.25f);
    v.nzAmt = v.nzPrev = 0.f;
    v.airAmt = v.airPrev = 0.f;
    v.active = true;
}

// ---------------------------------------------------------------------------------------------------------------
void Winds::windUpdate(float dt) {
    const int m = std::max(0, std::min((int)(p_[kModel] + 0.5f), kNumModels - 1));
    const ModelSpec& s = modelSpec(m);
    Wind& w = wind_;
    const float wp = p_[kWindP] * 0.01f, trem = p_[kTremolo] * 0.01f;
    const float lifeK = organic_.life() * 2.f;
    // demand: pipes / reeds speaking
    float demand = 0.f;
    for (const auto& v : pool_) {
        if (!v.active || (v.family != kPipes && v.family != kFree)) continue;
        const float e = v.env2 * v.fade;
        if (v.family == kPipes) {
            for (int r = 0; r < kRanks; ++r)
                if (v.pipe[r].on) demand += e * kOrganRanks[r].demand * std::pow(2.f, -(v.pitch - 60.f) / 24.f);
        } else {
            demand += e * 0.5f * (float)v.nReeds;
        }
    }
    demand_ = demand;
    // reservoir + wind trunk: a damped oscillator around the regulated pressure; the more flexible the wind, the
    // deeper the sag and the slower and less damped the sway
    const float sag = (s.family == kPipes ? 0.0045f : 0.006f) * wp * wp + 0.0006f;
    const float target = -sag * demand;
    const float Om = kTwoPi * (1.6f + 2.4f * (1.f - wp));
    const float ze = 0.55f - 0.35f * wp;
    const float acc = Om * Om * (target - w.x) - 2.f * ze * Om * w.xv;
    w.xv += acc * dt;
    w.x += w.xv * dt;
    w.x = clampf(w.x, -0.6f, 0.4f);
    float p = 1.f + w.x;
    // blower / bellows: slow drift (Life)
    p *= 1.f + 0.006f * lifeK * wp * w.drift.tick((int)(dt * fs_ + 0.5f));
    const float tr = p_[kTremRate];
    w.trPh += kTwoPi * tr * dt;
    if (w.trPh > kTwoPi) w.trPh -= kTwoPi;
    if (m == kOrgan) {
        // tremulant: a valve on the wind trunk -> pressure modulation (pitch and loudness waver)
        p *= 1.f + 0.07f * trem * std::sin(w.trPh);
    } else if (m == kHarmonium) {
        // two pedals pumping in turn: a slight periodic swell of the reservoir; "Vox humana" fan: tremolo
        w.pumpPh += kTwoPi * 0.55f * dt;
        if (w.pumpPh > kTwoPi) w.pumpPh -= kTwoPi;
        const float pump = std::fabs(std::sin(w.pumpPh));
        p *= 1.f + 0.05f * wp * (pump - 0.64f) + 0.10f * trem * std::sin(w.trPh);
    } else if (m == kAccordion) {
        // bellows: travel while reeds speak; at the end the player turns them (a short breath, the other reeds)
        if (wp > 0.01f && demand > 0.f) w.travel += dt * demand * (0.02f + 0.12f * wp * wp) / (1.f + 0.25f * demand);
        if (w.travel > 1.f && w.reversal <= 0.f) {
            w.reversal = 0.14f;
            w.travel = 0.f;
            w.dir = -w.dir;
        }
        if (w.reversal > 0.f) {
            const float t = 0.14f - w.reversal;  // 0 .. 0.14 s
            const float dip = t < 0.045f ? t / 0.045f : 1.f - (t - 0.045f) / 0.095f;
            p *= 1.f - 0.75f * smooth01(dip);
            w.reversal -= dt;
        }
        // bellows shake: the hand jerks the bellows (strong pressure modulation)
        p *= 1.f + 0.45f * trem * std::sin(w.trPh);
    }
    w.p = clampf(p, 0.1f, 1.6f);
}

// ---------------------------------------------------------------------------------------------------------------
void Winds::earUpdate(Voice& v, float dt) {
    // the player's ear: the mean period of the tone (zero crossings of the fundamental) against the intended pitch
    v.earAge += dt;
    if (v.earCount < 3 || measureNoEar || v.earAge < 0.02f) return;
    const float Tm = v.earSum / (float)(v.earCount - 1);
    v.earCount = 1;
    v.earSum = 0.f;
    const float age = v.earAge;
    v.earAge = 0.f;
    const float fm = fs_ / std::max(Tm, 1.f);
    const float intended = v.tuneF / v.earCorr;
    float ratio = fm / std::max(intended, 1.f);
    // an overblown harmonic of the fingering is lipped into tune with the harmonic series
    if (p_[kOverblow] > 1.f && ratio > 1.5f) ratio /= std::round(ratio);
    if (v.env2 < 0.35f || !v.held || ratio < 0.85f || ratio > 1.18f) return;
    if (p_[kOverblow] > 1.f) {
        const float h = std::max(1.f, std::round(fm / std::max(intended, 1.f)));
        if (std::fabs(h - v.earH) > 0.5f) { v.earH = h; v.earBp.bandpass(v.f0 * h, 1.5, fs_); }
    }
    const float tau = v.time < 0.35f ? 0.10f : 0.30f;
    const float k = std::min(1.f, age / tau);
    v.earCorr *= std::pow(1.f / ratio, k);
    v.earCorr = clampf(v.earCorr, 0.93f, 1.075f);
}

void Winds::control(Voice& v, float dt, int n) {
    const ModelSpec& s = modelSpec(v.model);
    const float lifeK = organic_.life() * 2.f;
    v.time += dt;
    v.fadePrev = v.fade;
    if (v.fadeStep > 0.f) {
        if (v.fade <= 0.f) { v.active = false; return; }
        v.fade = std::max(0.f, v.fade - v.fadeStep * (float)n);
    }
    if (!v.held) v.relTime += dt;
    // ---- breath envelope
    const float tg = p_[kTongue] * 0.01f;
    const float attack = std::max(0.003f, p_[kAttack] * (1.f - 0.6f * tg)) * v.attackK + 0.3f * s.speak * 0.f;
    const float release = std::max(0.015f, p_[kRelease]) * v.releaseK;
    const bool gate = v.held && v.time >= v.var.delay;
    float tau = gate ? attack / 3.f : release / 4.f;
    if (gate && v.tongueT > 0.f && v.time < v.tongueT + v.var.delay) tau = 0.003f;  // pressure builds behind the tongue
    const float a = onePole(dt, tau);
    const bool behind = gate && v.tongueT > 0.f && v.time < v.tongueT + v.var.delay;
    v.env1 += a * ((gate ? (behind ? 0.85f : 1.f) : 0.f) - v.env1);
    v.env2 += a * (v.env1 - v.env2);
    // tongue releases the reed
    if (v.tongueT > 0.f && v.family == kReed) {
        const float t = v.time - v.var.delay - v.tongueT;
        const float rel = 0.003f + 0.010f * (1.f - tg);  // a soft tongue leaves the reed more slowly
        v.tongue = t < 0.f ? 1.6f : 1.6f * (1.f - smooth01(t / rel));
    } else v.tongue = 0.f;
    // jets: the tongue holds the air; the breath reaches the edge when it is released
    const float tongueGate = (v.family == kJet || v.family == kVessel) && v.tongueT > 0.f
                                 ? smooth01((v.time - v.var.delay - v.tongueT) / 0.006f)
                                 : 1.f;
    // ---- dynamics
    const float dyn = p_[kDynamics] * 0.01f;
    float u = p_[kBreath] * 0.01f + dyn * 1.2f * (v.vel - 0.8f) + 0.6f * v.var.hardness;
    if (v.expr) u += (v.xP - 0.5f) * 0.9f;
    const float drv = v.drift.tick(n), drv2 = v.drift2.tick(n);
    u += 0.03f * lifeK * drv;  // breath fluctuation (1/f)
    // vibrato: arrives late, wanders (Drift), depth from the instrument's idiom
    const float local = v.time - v.var.delay;
    if (v.held && local > v.vibDelay) v.vibAmt = std::min(1.f, v.vibAmt + dt / 0.6f);
    const float wander = p_[kWander] * 0.01f;
    v.vibPh += kTwoPi * v.vibRate * (1.f + 0.08f * wander * drv2) * dt;
    if (v.vibPh > kTwoPi) v.vibPh -= kTwoPi;
    const float vibDepth = p_[kVibrato] * 0.01f * v.vibAmt * (1.f + 0.4f * wander * drv) * (v.expr ? 0.5f + v.xP : 1.f);
    const float vib = std::sin(v.vibPh) + 0.08f * std::sin(2.f * v.vibPh + 0.7f);
    u = clampf(u, 0.02f, 1.25f);
    const float overblow = p_[kOverblow] * 0.01f;
    // ---- pitch (cents): the player's intonation, bends, scoop, head-shake vibrato
    v.xBs += (v.xB - v.xBs) * onePole(dt, 0.008f);
    const float glide = std::max(0.005f, p_[kGlide]);
    v.scoop *= std::exp(-dt / (v.time < 0.02f ? 0.15f + 0.5f * p_[kBendIn] * 0.01f : std::max(0.03f, glide * 0.5f + 0.25f * p_[kBendIn] * 0.01f)));
    if (std::fabs(v.scoop) < 0.05f) v.scoop = 0.f;
    float cents = organic_.keyCents(v.pitch) + v.var.pitchCents + v.xBs * 100.f + v.scoop +
                  s.vibCents * vibDepth * 2.f * vib + 1.2f * lifeK * drv2;
    const float vb = 1.f + s.vibBreath * 2.f * vibDepth * vib;
    // ---- per family
    v.blowPrev = v.blow;
    v.blow = v.env2 * vb * tongueGate;
    v.gamPrev = v.gam;
    v.nzPrev = v.nzAmt;
    v.airPrev = v.airAmt;
    v.Dprev = v.D;
    v.tauPrev = v.tauNow;
    v.tuneFPrev = v.tuneF;
    const float air = p_[kAir] * 0.01f;
    const float chiffEnv = v.chiffAmt * std::exp(-std::max(0.f, local) / 0.035f) * (gate ? 1.f : 0.f);
    if (v.family == kReed) {
        const float pos = (v.pitch - s.lo) / std::max(1.f, s.hi - s.lo);
        const float gLo = s.gLo + 0.15f * clampf((pos - 0.55f) / 0.45f, 0.f, 1.f);  // high notes need more breath
        const float gHi = s.gHi - (s.cone ? 0.04f * clampf(1.f - pos / 0.12f, 0.f, 1.f) : 0.f);
        float g = gLo + (gHi - gLo) * u + 0.25f * overblow;
        v.gam = g * v.blow;
        // the embouchure follows the dynamic: a more closed reed for pp, more open for ff (the reed's flow)
        const float zDyn = reedDyn(u, s.cone != 0);
        // absolute scale: the mouth pressure and the reed's closing pressure (lips) follow the dynamic together,
        // gamma = p_mouth / p_closing stays in its narrow playable band (1 at the calibration dynamic u = 0.55)
        v.absGain += (std::pow((0.35f + u) / 0.9f, 1.6f) - v.absGain) * onePole(dt, 0.02f);
        v.zeta += (v.zetaT * zDyn * (v.expr ? std::pow(2.f, (v.xT - 0.5f) * 0.8f) : 1.f) - v.zeta) * onePole(dt, 0.02f);
        v.nzAmt = (0.25f * air + 0.05f) * s.noise * 4.f * (1.f + v.var.noise * 4.f) + chiffEnv;
        v.airAmt = 0.f;
    } else if (v.family == kJet || v.family == kVessel) {
        // articulation: a short pressure peak on a tongued note
        const float burst = 1.f + 0.35f * tg * std::exp(-std::max(0.f, local) / 0.03f) * (gate ? 1.f : 0.f);
        const float P = (s.pLo + (s.pHi - s.pLo) * u) * burst;
        // lip aperture: the dynamics, and this note's embouchure (brightness)
        v.aperture += ((0.3f + 1.3f * u) * (1.f + 6.f * v.var.brightness) - v.aperture) * onePole(dt, 0.03f);
        v.gam = P * v.blow;
        const float U = std::sqrt(std::max(v.gam, 1e-4f));
        // jet travel time: the player keeps the jet near its optimum (lips follow the dynamics: only 35 % of the
        // change of jet speed shows); Overblow pushes the jet past it (next register); Embouchure covers the hole
        const float tone = (p_[kTone] - 50.f) * 0.01f + (v.expr ? (v.xT - 0.5f) * 0.6f : 0.f);
        static const float kXiF = getenv("XIF") ? (float)std::atof(getenv("XIF")) : 1.f;
        const float xi = kXiF * s.xi * (1.f - 0.12f * tone) * (1.f - 0.48f * overblow) * (1.f + 0.03f * v.var.position * 10.f);
        v.tauNow = xi / v.f0 * fs_ * std::pow(std::max(U, 0.05f), -0.35f);
        // turbulence: the radiated tone grows with frequency, the noise band does not: even breathiness across
        // the range needs a turbulence that follows the note
        static const float kNzE = getenv("NZE") ? (float)std::atof(getenv("NZE")) : 2.0f;
        static const float kNzG = getenv("NZG") ? (float)std::atof(getenv("NZG")) : 0.5f;
        const float fk = std::pow(clampf(v.f0 / 523.f, 0.1f, 4.f), kNzE) * kNzG;
        v.nzAmt = ((air * 1.4f + 0.1f) * s.noise * (1.f + 3.f * v.var.noise) * 0.5f + chiffEnv * 1.5f) * fk;
        v.airAmt = (air * s.noise * 0.12f * (1.f + 3.f * v.var.noise) + chiffEnv * 0.15f) * fk;
        // shakuhachi meri: the bend is partly a shadowing of the edge (darker)
    } else if (v.family == kPipes) {
        // the pallet opens (velocity: slightly faster speech); the pipe's foot pressure follows the wind chest
        v.gam = wind_.p * v.blow * (1.f + 1.0f * v.var.hardness);
        v.nzAmt = (0.4f * air + 0.05f) * s.noise + chiffEnv * 1.2f;
        v.airAmt = chiffEnv * 0.05f;
    } else {  // free reeds: the wind supply, the player's attack of each key
        // velocity matters little on a reed organ (the bellows make the dynamics): a narrow range
        const float pk = (0.92f + 0.3f * u) * (1.f + 4.f * v.var.hardness + 3.f * v.var.brightness);
        v.gam = wind_.p * pk * v.blow;
        v.nzAmt = air * s.noise;
        v.airAmt = 0.f;
    }
    // ---- tuning of the main air column
    if (v.family == kJet || v.family == kReed || v.family == kVessel) {
        earUpdate(v, dt);
        v.tuneF = v.f0 * std::pow(2.f, cents / 1200.f) * v.earCorr;
        Pipe& p = v.pipe[0];
        if (v.family != kVessel) {
            const float w = kTwoPi * v.tuneF * (float)v.mult / (float)v.mult / fs_;
            v.D = std::max(3.f, (p.w0 * p.D0 + p.slope * (w - p.w0)) / w);
        }
    } else if (v.family == kPipes || v.family == kFree) {
        // pitch bend (MPE): the pipes' loops / the reeds' stiffness follow (a player's bend, not a physical gesture)
        const float bend = v.xBs;
        if (std::fabs(bend - v.bendApplied) > 1e-4f) {
            v.bendApplied = bend;
            const float k = std::exp2(bend / 12.f);
            if (v.family == kPipes) {
                for (auto& p : v.pipe) {
                    if (!p.on) continue;
                    const float w = p.w0 * k;
                    p.bore.D = std::max(3.f, (p.w0 * p.D0 + p.slope * (w - p.w0)) / w);
                    p.tau0 = p.tauNom / k;
                }
            } else {
                const float rr = fs_ > 70000.f ? fs_ * 0.5f : fs_;
                for (auto& f : v.fr) {
                    if (!f.on) continue;
                    const float ws = 2.f * rr * std::sin(std::min(1.4f, f.w * k * 0.5f / rr));
                    f.ws2 = ws * ws;
                }
            }
        }
        v.tuneF = v.f0;
    }
    // ---- end of the voice
    v.energy = 0.f;
    if (!v.held && v.env2 < 1e-4f && v.relTime > 0.05f) {
        if (v.level < 3e-6f) v.active = false;
    }
}

// ---------------------------------------------------------------------------------------------------------------
void Winds::renderReed(Voice& v, float* buf, int n) {
    Pipe& pp = v.pipe[0];
    Bore& b = pp.bore;
    const float inv = 1.f / (float)n;
    const float dg = (v.gam - v.gamPrev) * inv, dD = (v.D - v.Dprev) * inv, dn = (v.nzAmt - v.nzPrev) * inv;
    float g = v.gamPrev, D = v.Dprev, nz = v.nzPrev;
    float y1 = v.ry1, y2 = v.ry2, F1 = v.rF1, hC = v.rhC, hM = v.rhM;
    const float c0 = v.rc0, c1 = v.rc1, c2 = v.rc2, kC2 = 2.f * v.rkC, kM2 = 2.f * v.rkM, inv1k = v.rInv1k;
    const float zeta = v.zeta, psi = v.psi, tongue = v.tongue;
    float nlp = v.nzLp, nhp = v.nzHp;
    float ex1 = v.earX1;
    for (int i = 0; i < n; ++i) {
        g += dg;
        D += dD;
        nz += dn;
        b.D = D;
        const float y = (F1 + c1 * y1 - c2 * y2) * c0;
        y2 = y1;
        y1 = y;
        float W = 1.f + y;
        if (W < 0.f) W = 0.f;
        float ze = zeta * W;
        if (psi > 0.f) ze /= std::sqrt(1.f + psi * W * W);
        const float pr = b.ret();
        const float h = hM - hC;
        const float bb = g - (2.f * pr - h) * inv1k;
        const float aa = ze * inv1k;
        const float sq = 0.5f * (-aa + std::sqrt(aa * aa + 4.f * std::fabs(bb)));
        const float x = bb >= 0.f ? sq * sq : -sq * sq;
        const float p = g - x;
        hC = kC2 * p - hC;
        hM = kM2 * p + hM;
        // turbulence in the reed channel: a flow noise proportional to the flow
        const float wn = v.noise.bi();
        nlp += 0.35f * (wn - nlp);
        nhp += 0.03f * (nlp - nhp);
        const float turb = nz * ze * sq * (nlp - nhp);
        const float pin = p - pr + turb;
        b.push(pin);
        F1 = -(g - p) - tongue;
        // ear: zero crossings of the fundamental of the mouthpiece pressure
        const float e = v.earBp.tick(p);
        if (ex1 <= 0.f && e > 0.f) {
            const float tc = v.earT + (float)i - 1.f + ex1 / (ex1 - e);
            if (v.earLast >= 0.f) { v.earSum += tc - v.earLast; ++v.earCount; }
            else v.earCount = 1;
            v.earLast = tc;
        }
        ex1 = e;
        buf[i] = b.tapOut - b.tapPrev;
    }
    v.earT += (float)n;
    if (v.earLast >= 0.f && v.earT > 1e6f) { v.earLast -= v.earT; v.earT = 0.f; }
    v.earX1 = ex1;
    v.ry1 = y1; v.ry2 = y2; v.rF1 = F1; v.rhC = hC; v.rhM = flushDenorm(hM);
    v.nzLp = nlp; v.nzHp = nhp;
    if (!std::isfinite(hM) || !std::isfinite(y1)) {  // never expected: a safety net
        v.ry1 = v.ry2 = v.rF1 = v.rhC = v.rhM = 0.f;
        b.clear();
    }
}

void Winds::renderJet(Voice& v, Pipe& p, float* buf, int n, bool solo) {
    Bore& b = p.bore;
    const float inv = 1.f / (float)n;
    const float dg = (v.gam - v.gamPrev) * inv, dn = (v.nzAmt - v.nzPrev) * inv;
    float g = v.gamPrev, nz = v.nzPrev;
    float D = solo ? v.Dprev : b.D;
    const float dD = solo ? (v.D - v.Dprev) * inv : 0.f;
    float tau = solo ? v.tauPrev : p.tau;
    float dtau = solo ? (v.tauNow - v.tauPrev) * inv : 0.f;
    if (!solo) {  // organ pipe: its own jet time follows the wind
        const float U0 = std::sqrt(std::max(v.gamPrev, 1e-4f)), U1 = std::sqrt(std::max(v.gam, 1e-4f));
        const float t0 = p.tau0 * std::pow(std::max(U0, 0.05f), -0.5f), t1 = p.tau0 * std::pow(std::max(U1, 0.05f), -0.5f);
        tau = t0;
        dtau = (t1 - t0) * inv;
        p.tau = t1;
    }
    const float K = p.K, Ag = p.Ag, y0 = p.y0, dGain = p.dGain, ajl = p.ajl;
    static const float kCv = getenv("CV") ? (float)std::atof(getenv("CV")) : 2.f;
    const float cv = kCv * p.cv;
    // lip aperture (jet cross-section): the flow of the jet, hence the loudness (solo jets; organ pipes: fixed)
    const float ap = solo ? v.aperture : 1.f;
    float s1 = p.s1, v1 = p.v1, lp1 = p.lp1, lp2 = p.lp2, out1 = p.out1, u1 = p.u1;
    float nlp = p.nz1, nhp = p.nz2;
    float ex1 = v.earX1;
    const float maxTau = (float)(p.jet.capacity() - 4);
    for (int i = 0; i < n; ++i) {
        g += dg;
        nz += dn;
        D += dD;
        tau += dtau;
        b.D = D;
        const float U = std::sqrt(std::max(g, 1e-6f));
        const float r = b.ret();
        const float vd = p.jet.linear(clampf(tau, 2.f, maxTau));
        // turbulence of the jet (shaped by the jet: it moves the jet across the edge)
        const float wn = v.noise.bi();
        nlp += 0.3f * (wn - nlp);
        nhp += 0.02f * (nlp - nhp);
        const float eta = K * vd / std::max(U, 0.05f) + nz * 3.f * (nlp - nhp);
        lp1 += ajl * (eta - lp1);
        lp2 += ajl * (lp1 - lp2);
        // jet-drive: dipole source ~ d/dt of the flow entering the pipe, U (1 + tanh(...)) / 2. The oscillating
        // part (U dtanh) drives the column; the establishment of the mean flow (dU) gives the onset impulse, here
        // spread over the few ms the jet takes to form (x 0.1)
        const float th = fastTanh(lp2 - y0);
        const float us = u1 + ajl * (U - u1);  // the jet forms over its own travel time
        const float src = -Ag * ap * (U * (th - s1) + 0.25f * (1.f + th) * (us - u1)) * dGain;
        s1 = th;
        u1 = us;
        // vortex shedding at the edge: a quadratic loss (Fabre, Hirschberg & Wijnands 1996)
        const float av = std::fabs(v1);
        const float pin = -r + src - cv * v1 * av / (1.f + 0.5f * cv * av);  // saturating: never over-corrects
        const float vel = pin - r;
        p.jet.push(vel);
        b.push(pin);
        if (solo) {
            const float e = v.earBp.tick(vel);
            if (ex1 <= 0.f && e > 0.f) {
                const float tc = v.earT + (float)i - 1.f + ex1 / (ex1 - e);
                if (v.earLast >= 0.f) { v.earSum += tc - v.earLast; ++v.earCount; }
                else v.earCount = 1;
                v.earLast = tc;
            }
            ex1 = e;
        }
        float o;
        if (p.mouthOut) { o = vel - v1; }
        else o = b.tapOut - b.tapPrev + 0.35f * (vel - v1);
        v1 = vel;
        buf[i] += o * p.level;
        (void)out1;
    }
    if (solo) {
        v.earT += (float)n;
        if (v.earLast >= 0.f && v.earT > 1e6f) { v.earLast -= v.earT; v.earT = 0.f; }
        v.earX1 = ex1;
    }
    p.s1 = s1; p.v1 = v1; p.lp1 = flushDenorm(lp1); p.lp2 = flushDenorm(lp2); p.out1 = out1; p.u1 = u1;
    p.nz1 = nlp; p.nz2 = nhp;
    if (!std::isfinite(lp2) || !std::isfinite(s1)) {
        p.s1 = p.v1 = p.lp1 = p.lp2 = 0.f;
        b.clear();
        p.jet.clear();
    }
}

void Winds::renderVessel(Voice& v, float* buf, int n) {
    Pipe& p = v.pipe[0];
    const ModelSpec& s = modelSpec(v.model);
    // the resonator follows the intended pitch (fingering) and the ear
    v.vessel.bandpass(v.tuneF, s.vesselQ, fs_);
    const float inv = 1.f / (float)n;
    const float dg = (v.gam - v.gamPrev) * inv, dn = (v.nzAmt - v.nzPrev) * inv, dtau = (v.tauNow - v.tauPrev) * inv;
    float g = v.gamPrev, nz = v.nzPrev, tau = v.tauPrev;
    const float K = p.K, Ag = p.Ag, y0 = p.y0, dGain = p.dGain, ajl = p.ajl, G = v.vesselG;
    float s1 = p.s1, v1 = p.v1, lp1 = p.lp1, lp2 = p.lp2, u1 = p.u1;
    float nlp = p.nz1, nhp = p.nz2, ex1 = v.earX1;
    const float maxTau = (float)(p.jet.capacity() - 4);
    for (int i = 0; i < n; ++i) {
        g += dg;
        nz += dn;
        tau += dtau;
        const float U = std::sqrt(std::max(g, 1e-6f));
        const float vd = p.jet.linear(clampf(tau, 2.f, maxTau));
        const float wn = v.noise.bi();
        nlp += 0.3f * (wn - nlp);
        nhp += 0.02f * (nlp - nhp);
        const float eta = K * vd / std::max(U, 0.05f) + nz * 3.f * (nlp - nhp);
        lp1 += ajl * (eta - lp1);
        lp2 += ajl * (lp1 - lp2);
        const float th = fastTanh(lp2 - y0);
        const float us = u1 + ajl * (U - u1);
        const float src = -Ag * v.aperture * (U * (th - s1) + 0.25f * (1.f + th) * (us - u1)) * dGain;
        s1 = th;
        u1 = us;
        const float vel = G * v.vessel.tick(src);
        p.jet.push(vel);
        const float e = v.earBp.tick(vel);
        if (ex1 <= 0.f && e > 0.f) {
            const float tc = v.earT + (float)i - 1.f + ex1 / (ex1 - e);
            if (v.earLast >= 0.f) { v.earSum += tc - v.earLast; ++v.earCount; }
            else v.earCount = 1;
            v.earLast = tc;
        }
        ex1 = e;
        buf[i] = vel - v1;
        v1 = vel;
    }
    v.earT += (float)n;
    if (v.earLast >= 0.f && v.earT > 1e6f) { v.earLast -= v.earT; v.earT = 0.f; }
    v.earX1 = ex1;
    p.s1 = s1; p.v1 = v1; p.lp1 = flushDenorm(lp1); p.lp2 = flushDenorm(lp2); p.u1 = u1;
    p.nz1 = nlp; p.nz2 = nhp;
    if (!std::isfinite(lp2) || !std::isfinite(v1)) {
        p.s1 = p.v1 = p.lp1 = p.lp2 = 0.f;
        v.vessel.reset();
        p.jet.clear();
    }
}

namespace {
/// max(0, x) with its corner rounded over |x| < e (quadratic blend): the tongue's tip is not a knife edge
inline float softPos(float x, float e) {
    if (x >= e) return x;
    if (x <= -e) return 0.f;
    const float t = x + e;
    return t * t * (0.25f / e);
}
}  // namespace

void Winds::renderFree(Voice& v, float* L, float* R, int n) {
    const bool halfRate = fs_ > 70000.f;
    const float rr = halfRate ? fs_ * 0.5f : fs_;
    const float dt = 1.f / rr;
    const float inv = 1.f / (float)n;
    const float dg = (v.gam - v.gamPrev) * inv;
    const float fade0 = v.fadePrev, dfade = (v.fade - v.fadePrev) * inv;
    static const float kUpw = getenv("UPW") ? (float)std::atof(getenv("UPW")) : 0.1f;
    // breath noise of the note: the hiss of the air through the slots, one source for all its reeds
    float* qsum = buf_.data();
    std::fill(qsum, qsum + n, 0.f);
    // the note's reeds side by side (independent chains: the processor overlaps them)
    int idx[kRanks], m = 0;
    for (int r = 0; r < kRanks; ++r) if (v.fr[r].on) idx[m++] = r;
    if (m == 0) return;
    float X[kRanks], V[kRanks], Pi[kRanks], q1[kRanks], ch[kRanks], o1[kRanks], oc[kRanks], qc[kRanks];
    float ws2[kRanks], damp[kRanks], nuw[kRanks], X0[kRanks], kk[kRanks], ach[kRanks], gl[kRanks], gr[kRanks], qk[kRanks];
    for (int j = 0; j < m; ++j) {
        const FreeReedState& f = v.fr[idx[j]];
        X[j] = f.X; V[j] = f.V; Pi[j] = f.Pi; q1[j] = f.q1; ch[j] = f.ch; o1[j] = f.out1; oc[j] = f.outL; qc[j] = f.outR;
        ws2[j] = f.ws2; damp[j] = f.damp; nuw[j] = f.nu * f.w; X0[j] = f.X0;
        kk[j] = f.w * dt;  // reed cell: dPi/dt = w (supply - slot flow)
        const float outK = rr / f.w * f.level * v.gain;
        // reed cell / reed block: its volume and openings low-pass the radiated flow
        const float fch = (v.model == kAccordion ? 1400.f : 700.f) * std::sqrt(std::max(1.f, f.w / kTwoPi / 440.f));
        ach[j] = 1.f - std::exp(-kTwoPi * std::min(fch, 0.4f * rr) / rr);
        const float chG = kTwoPi * fch / f.w;  // the level of the band below the chamber is kept
        gl[j] = f.gL * outK * chG;
        gr[j] = f.gR * outK * chG;
        qk[j] = f.level * 0.5f;
    }
    bool half = v.fr[idx[0]].half;
    float g = v.gamPrev, fd = fade0;
    for (int i = 0; i < n; ++i) {
        g += dg;
        fd += dfade;
        float sl = 0.f, sr = 0.f, sq = 0.f;
        if (halfRate) {
            half = !half;
            if (!half) {  // between two computed samples: linear interpolation (one sample of latency)
                for (int j = 0; j < m; ++j) {
                    const float o = 0.5f * (o1[j] + oc[j]);
                    sl += o * gl[j];
                    sr += o * gr[j];
                    sq += qc[j] * qk[j];
                }
                L[i] += sl;
                R[i] += sr;
                qsum[i] += sq;
                continue;
            }
        }
        for (int j = 0; j < m; ++j) {
            // tongue: spring, mechanical and aerodynamic damping (negative while it covers the slot), air drag
            const float x = X[j], vv = V[j], pi = Pi[j];
            const float outS = std::max(0.f, -x) + std::max(0.f, x - 1.f);
            const float cov = 1.f / (1.f + outS * outS * 4.f);
            const float F = ws2[j] * (X0[j] + 0.15f * pi - x) - damp[j] * vv + nuw[j] * pi * cov * vv - 0.03f * std::fabs(vv) * vv;
            const float nv = vv + dt * F;
            const float nx = x + dt * nv;
            // flow through the slot (opening on each side of the plate), reed cell fed by the wind
            const float A = 0.03f + kUpw * softPos(-nx, 0.06f) + softPos(nx - 1.f, 0.06f);
            const float up = std::max(g - pi, 1e-6f), dn = std::max(pi, 1e-6f);
            const float su = std::sqrt(up), sd = std::sqrt(dn);
            const float fl = 1.5f * su - A * sd, d = -0.75f / su - 0.5f * A / sd;
            float np = pi + kk[j] * fl / (1.f - kk[j] * d);
            if (np < 0.f) np = 0.f;
            const float q = A * sd;
            const float raw = (q - q1[j]) * fd;
            q1[j] = q;
            ch[j] += ach[j] * (raw - ch[j]);
            X[j] = nx; V[j] = nv; Pi[j] = np;
            float o = ch[j];
            if (halfRate) {
                o1[j] = oc[j];
                oc[j] = ch[j];
                qc[j] = q;
                o = o1[j];
            }
            sl += o * gl[j];
            sr += o * gr[j];
            sq += q * qk[j];
        }
        L[i] += sl;
        R[i] += sr;
        qsum[i] += sq;
    }
    for (int j = 0; j < m; ++j) {
        FreeReedState& f = v.fr[idx[j]];
        f.X = X[j]; f.V = V[j]; f.Pi = Pi[j]; f.q1 = q1[j]; f.ch = flushDenorm(ch[j]);
        f.half = half; f.out1 = o1[j]; f.outL = oc[j]; f.outR = qc[j];
        if (!std::isfinite(f.X) || !std::isfinite(f.V) || std::fabs(f.X) > 1e3f) { f.X = f.X0; f.V = 0.f; f.Pi = 0.f; }
    }
    // the hiss, modulated by the flow of the note's reeds (centred: no DC)
    float wMain = kTwoPi * v.f0;
    for (int r = 0; r < kRanks; ++r) if (v.fr[r].on) { wMain = v.fr[r].w; break; }
    const float nz = v.nzAmt * 40.f * v.gain * std::pow(kTwoPi * 220.f / wMain, 1.5f), nl = v.gL * nz, nr = v.gR * nz;
    if (nz > 0.f) {
        float nlp = v.nzLp, nhp = v.nzHp;
        for (int i = 0; i < n; ++i) {
            const float wn = v.noise.bi();
            nlp += 0.3f * (wn - nlp);
            nhp += 0.04f * (nlp - nhp);
            const float o = qsum[i] * (nlp - nhp) * (fade0 + dfade * (float)(i + 1));
            L[i] += o * nl;
            R[i] += o * nr;
        }
        v.nzLp = nlp;
        v.nzHp = nhp;
    }
}

void Winds::renderVoice(Voice& v, float* L, float* R, int n) {
    float* buf = buf_.data();
    if (v.family == kFree) {
        float* tl = bufL_.data();
        float* tr = bufR_.data();
        std::fill(tl, tl + n, 0.f);
        std::fill(tr, tr + n, 0.f);
        renderFree(v, tl, tr, n);
        float acc = 0.f;
        for (int i = 0; i < n; ++i) acc += tl[i] * tl[i] + tr[i] * tr[i];
        if (!std::isfinite(acc) || acc > 1e6f) {
            for (auto& f : v.fr) { f.X = f.X0; f.V = 0.f; f.Pi = 0.f; f.q1 = 0.f; f.ch = 0.f; }
            v.active = false;
            return;
        }
        float lv = 0.f;
        for (int i = 0; i < n; ++i) {
            L[i] += tl[i];
            R[i] += tr[i];
            lv = std::max(lv, std::fabs(tl[i]) + std::fabs(tr[i]));
        }
        v.level = 0.9f * v.level + 0.1f * lv;
        return;
    }
    std::fill(buf, buf + n, 0.f);
    if (v.family == kReed) renderReed(v, buf, n);
    else if (v.family == kVessel) renderVessel(v, buf, n);
    else if (v.family == kJet) renderJet(v, v.pipe[0], buf, n, true);
    if (v.family != kPipes) {
        float acc = 0.f;
        for (int i = 0; i < n; ++i) acc += buf[i] * buf[i];
        if (!std::isfinite(acc) || acc > 1e6f) {  // never expected: a voice that diverges is silenced and cleared
            std::fill(buf, buf + n, 0.f);
            for (auto& p : v.pipe) { p.bore.clear(); p.jet.clear(); p.s1 = p.v1 = p.lp1 = p.lp2 = p.u1 = 0.f; }
            v.ry1 = v.ry2 = v.rF1 = v.rhC = v.rhM = 0.f;
            v.vessel.reset();
            v.lpOut = 0.f;
            v.active = false;
            return;
        }
    }
    else {  // organ: pipes, each to its place on the chest
        float* tl = bufL_.data();
        float* tr = bufR_.data();
        float lv = 0.f;
        const float fade0 = v.fadePrev, dfade = (v.fade - v.fadePrev) / (float)n;
        const bool hr = fs_ > 70000.f;
        int nh = n;
        bool ph = v.halfPh;
        if (hr) { nh = 0; for (int i = 0; i < n; ++i) { ph = !ph; nh += ph ? 1 : 0; } }
        for (int r = 0; r < kRanks; ++r) {
            Pipe& p = v.pipe[r];
            if (!p.on) continue;
            std::fill(buf, buf + n, 0.f);
            if (hr) {
                float* hb = buf + n;  // half-rate samples after the chunk (buf_ has room for 2 chunks)
                std::fill(hb, hb + nh, 0.f);
                if (nh > 0) renderJet(v, p, hb, nh, false);
                bool q = v.halfPh;
                int k = 0;
                for (int i = 0; i < n; ++i) {
                    q = !q;
                    if (q) { p.out1 = p.outc; p.outc = hb[k++]; buf[i] = p.out1; }
                    else buf[i] = 0.5f * (p.out1 + p.outc);
                }
            } else renderJet(v, p, buf, n, false);
            float acc = 0.f;
            for (int i = 0; i < n; ++i) acc += buf[i] * buf[i];
            if (!std::isfinite(acc) || acc > 1e6f) {
                p.bore.clear(); p.jet.clear(); p.s1 = p.v1 = p.lp1 = p.lp2 = p.u1 = 0.f; p.on = false;
                continue;
            }
            const float gl = p.gL * v.gain, gr = p.gR * v.gain;
            float fd = fade0;
            for (int i = 0; i < n; ++i) {
                fd += dfade;
                const float o = buf[i] * fd;
                L[i] += o * gl;
                R[i] += o * gr;
                lv = std::max(lv, std::fabs(o));
            }
        }
        v.halfPh = ph;
        (void)tl;
        (void)tr;
        // the pipes' mouths and the wind: a faint hiss of air at the speech
        v.level = 0.9f * v.level + 0.1f * lv * v.gain;
        return;
    }
    // solo instruments: radiation (gentle top roll-off of the distance to the listener), breath noise, pan
    const float inv = 1.f / (float)n;
    const float fade0 = v.fadePrev, dfade = (v.fade - v.fadePrev) * inv;
    const float da = (v.airAmt - v.airPrev) * inv;
    float fd = fade0, air = v.airPrev;
    float lv = 0.f;
    float nlp = v.nzLp, nhp = v.nzHp;
    const float aOut = v.aOut;
    for (int i = 0; i < n; ++i) {
        fd += dfade;
        air += da;
        float o = buf[i];
        if (v.family != kReed && air > 0.f) {  // the breath on the edge, heard directly
            const float wn = v.noise.bi();
            nlp += 0.25f * (wn - nlp);
            nhp += 0.05f * (nlp - nhp);
            o += air * (nlp - nhp) * std::sqrt(std::max(v.gam, 0.f));
        }
        v.lpOut += aOut * (o - v.lpOut);
        const float y = v.lpOut * fd * v.gain * v.absGain;
        L[i] += y * v.gL;
        R[i] += y * v.gR;
        lv = std::max(lv, std::fabs(y));
    }
    if (v.family != kReed) { v.nzLp = nlp; v.nzHp = nhp; }
    v.level = 0.9f * v.level + 0.1f * lv;
}

// ---------------------------------------------------------------------------------------------------------------
void Winds::process(float* outL, float* outR, int numSamples) {
    if (!prepared_) return;
    ScopedNoDenormals nd;
    organic_.advance(numSamples, fs_);
    int done = 0;
    float* L = bufL_.data();  // reused inside renderVoice for organ/free: use local mix arrays
    (void)L;
    float mixL[64], mixR[64];
    while (done < numSamples) {
        const int n = std::min(maxChunk_, numSamples - done);
        const float dt = (float)n / fs_;
        windUpdate(dt);
        std::fill(mixL, mixL + n, 0.f);
        std::fill(mixR, mixR + n, 0.f);
        const float cutoffOut = 16000.f;
        for (auto& v : pool_) {
            if (!v.active) continue;
            control(v, dt, n);
            if (!v.active) continue;
            v.gain = dbToGain(levelCal(v.model, v.pitch)) * 0.25f;
            v.aOut = 1.f - std::exp(-kTwoPi * std::min(cutoffOut, 0.45f * fs_) / fs_);
            renderVoice(v, mixL, mixR, n);
            if (debugNan && !std::isfinite(mixL[0] + mixL[n - 1] + mixR[n / 2])) {
                std::fprintf(stderr, "NaN: model %d family %d note %.2f pitch %.2f reg %d D %.2f tau %.2f gam %.3f tuneF %.2f earCorr %.4f nPipes %d nReeds %d\n",
                             v.model, v.family, v.note, v.pitch, v.reg, v.D, v.tauNow, v.gam, v.tuneF, v.earCorr, v.nPipes, v.nReeds);
                debugNan = false;
            }
        }
        // output: level, DC, safety limiter
        const float lvT = dbToGain(p_[kLevel]) * measureTrim;
        const float lv0 = levelS_;
        levelS_ += (lvT - levelS_) * onePole(dt, 0.03f);
        const float dl = (levelS_ - lv0) / (float)n;
        float g = lv0;
        for (int i = 0; i < n; ++i) {
            g += dl;
            float l = dcL_.tick(mixL[i]) * g, r = dcR_.tick(mixR[i]) * g;
            const float pk = std::max(std::fabs(l), std::fabs(r));
            limEnv_ = pk > limEnv_ ? pk : pk + (limEnv_ - pk) * limRel_;
            if (limEnv_ > kLimit && !bypassLimiter) {
                const float k = kLimit / limEnv_;
                l *= k;
                r *= k;
            }
            outL[done + i] += l;
            outR[done + i] += r;
        }
        done += n;
    }
}

}  // namespace pnb
