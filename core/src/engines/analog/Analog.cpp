// Penombre — "Analog": analog synthesizers at the component level. See Analog.h and docs/analog/README.md.
#include "Analog.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "../Macros.h"

namespace pnb {

using namespace analog;

float Analog::measureTrim = 1.f;

namespace {
constexpr int kCtl = Analog::kStep;
// output calibration of the models (velocity 0.8, defaults: about -15 dBFS peak), measured by the tests
const float kModelTrim[Analog::kNumModels] = {0.19f, 0.17f, 0.19f, 1.f};
// card positions in the stereo image (Card spread 100 %)
const float kCardPan[Analog::kCards] = {-0.85f, 0.85f, -0.45f, 0.45f, -0.15f, 0.15f, -0.65f, 0.65f, -0.3f, 0.3f, -1.f, 1.f};

inline float softLimit(float x) {
    const float a = std::fabs(x);
    if (a < 0.8f) return x;
    const float y = 0.8f + 0.2f * fastTanh((a - 0.8f) * 5.f);
    return x < 0.f ? -y : y;
}
/// 2-pole damping R = 1/(2Q) for a resonance 0..1 (slightly negative at the top: soft self-oscillation).
inline float svfDamping(float res) {
    const float r = clampf(res, 0.f, 1.f);
    return std::pow(1.f - r, 1.3f) - 0.015f * r * r * r * r;
}
/// One filter core over a control step: x already scaled by Drive, g per sample, k (or R) and mode ramped.
/// The core is copied to locals so that its state stays in registers.
template <int F>
inline void filterRun(Card& c, const float* x, float* y, int n, const float* g, float k, float dk, float mode, float dmode) {
    if (F == kCascade) {
        OtaCascade f = c.cas;
        for (int i = 0; i < n; ++i) { k += dk; y[i] = f.tick(x[i], g[i], k, 0.3f); }
        c.cas = f;
    } else if (F == kLadder) {
        Ladder f = c.lad;
        for (int i = 0; i < n; ++i) { k += dk; y[i] = f.tick(x[i], g[i], k, 0.45f); }
        c.lad = f;
    } else {
        TwoPole f = c.svf;
        for (int i = 0; i < n; ++i) { k += dk; mode += dmode; y[i] = f.tick(x[i], g[i], k, mode, 0.f); }
        c.svf = f;
    }
}

/// The OTA VCA's input pair: transparent at normal levels, rounds the peaks of a hot filter.
inline float vcaSat(float x) {
    const float xc = 0.5f * (std::fabs(x * 0.625f + 3.f) - std::fabs(x * 0.625f - 3.f));  // clamp to +-3
    const float x2 = xc * xc;
    return 1.6f * xc * (27.f + x2) / (27.f + 9.f * x2);
}
}  // namespace

/// Shared settings of one control step (values at the first sample and increments per sample).
struct Analog::Blk {
    int n = kCtl;
    float saw = 0.f, dSaw = 0.f, pulse = 0.f, dPulse = 0.f, tri = 0.f, dTri = 0.f, sub = 0.f, dSub = 0.f;
    float v2 = 0.f, dV2 = 0.f, noise = 0.f, dNoise = 0.f, th = 0.5f, dTh = 0.f;
    float cut = 10.f, dCut = 0.f, res = 0.f, dRes = 0.f, drive = 0.3f, dDrive = 0.f, mode = 0.f, dMode = 0.f;
    float envOct = 0.f, vib = 0.f, bleed = 0.f, makeup = 1.f, noiseFloor = 1e-5f;
    bool moving = true;  // some oscillator / mixer setting is still gliding
    int wave2 = 0, filter = kCascade;
    bool sync = false;
    float glideA = 1.f;
};

// -----------------------------------------------------------------------------------------------------------------
void Analog::addParams(ParamBuilder& b) {
    b.setSection("Model");
    b.choice("model", "Model", {"Poly 4-Pole", "Poly 2-Pole", "Mono Synth", "String Machine"}, 0);
    b.choice("filter", "Filter", {"Model", "OTA Cascade", "Ladder", "2-Pole"}, 0);
    b.setSection("Oscillators");
    b.choice("range", "Octave", {"32'", "16'", "8'", "4'"}, 2);
    b.f("saw", "Saw", 0.f, 100.f, 100.f, 1.f, "%");
    b.f("pulse", "Pulse", 0.f, 100.f, 0.f, 1.f, "%");
    b.f("tri", "Triangle", 0.f, 100.f, 0.f, 1.f, "%");
    b.f("sub", "Sub", 0.f, 100.f, 0.f, 1.f, "%");
    b.f("pw", "Pulse width", 0.f, 100.f, 0.f, 1.f, "%");
    b.f("pwm", "PWM", 0.f, 100.f, 0.f, 1.f, "%");
    b.f("vco2", "VCO 2", 0.f, 100.f, 60.f, 1.f, "%");
    b.choice("wave2", "VCO 2 wave", {"Saw", "Pulse", "Triangle"}, 0);
    b.i("interval", "Interval", -24, 24, 0, "st");
    b.f("detune", "Detune", 0.f, 50.f, 6.f, 0.6f, "ct");
    b.toggle("sync", "Sync", false);
    b.f("noise", "Noise", 0.f, 100.f, 0.f, 1.f, "%");
    b.setSection("Filter");
    b.f("cutoff", "Cutoff", 20.f, 20000.f, 1800.f, 0.25f, "Hz");
    b.f("res", "Resonance", 0.f, 100.f, 15.f, 1.f, "%");
    b.f("envamt", "Env amount", -100.f, 100.f, 35.f, 1.f, "%");
    b.f("keytrack", "Key track", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("velcut", "Vel > cutoff", 0.f, 100.f, 30.f, 1.f, "%");
    b.f("drive", "Drive", 0.f, 100.f, 30.f, 1.f, "%");
    b.f("mode2p", "2-Pole mode", 0.f, 100.f, 0.f, 1.f, "%");
    b.f("lowcut", "Low cut", 10.f, 1000.f, 10.f, 0.4f, "Hz");
    b.setSection("Filter envelope");
    b.f("fattack", "F. attack", 0.0005f, 10.f, 0.004f, 0.3f, "s");
    b.f("fdecay", "F. decay", 0.002f, 15.f, 1.0f, 0.3f, "s");
    b.f("fsustain", "F. sustain", 0.f, 100.f, 35.f, 1.f, "%");
    b.f("frelease", "F. release", 0.002f, 15.f, 0.8f, 0.3f, "s");
    b.setSection("Amp envelope");
    b.f("attack", "Attack", 0.0005f, 10.f, 0.006f, 0.3f, "s");
    b.f("decay", "Decay", 0.002f, 15.f, 1.5f, 0.3f, "s");
    b.f("sustain", "Sustain", 0.f, 100.f, 80.f, 1.f, "%");
    b.f("release", "Release", 0.002f, 15.f, 0.8f, 0.3f, "s");
    b.f("velamp", "Velocity", 0.f, 100.f, 40.f, 1.f, "%");
    b.setSection("LFO");
    b.f("lforate", "LFO rate", 0.05f, 20.f, 4.5f, 0.4f, "Hz");
    b.choice("lfowave", "LFO wave", {"Triangle", "Sine", "Square", "Random"}, 0);
    b.f("lfodelay", "LFO delay", 0.f, 5.f, 0.6f, 0.5f, "s");
    b.f("vibrato", "Vibrato", 0.f, 100.f, 0.f, 1.f, "%");
    b.f("lfocut", "LFO > cutoff", 0.f, 100.f, 0.f, 1.f, "%");
    b.setSection("Glide / Mono");
    b.f("glide", "Glide", 0.f, 2.f, 0.f, 0.4f, "s");
    b.choice("glidemode", "Glide mode", {"Legato", "Always"}, 0);
    b.choice("trigger", "Trigger", {"Single", "Multi"}, 0);
    b.f("accent", "Accent", 0.f, 100.f, 40.f, 1.f, "%");
    b.setSection("String machine");
    b.f("violin", "Violin", 0.f, 100.f, 100.f, 1.f, "%");
    b.f("viola", "Viola", 0.f, 100.f, 0.f, 1.f, "%");
    b.f("cello", "Cello", 0.f, 100.f, 0.f, 1.f, "%");
    b.f("horn", "Horn", 0.f, 100.f, 0.f, 1.f, "%");
    b.setSection("Voices");
    b.i("voices", "Polyphony", 1, kCards, 8);
    b.f("spread", "Card spread", 0.f, 100.f, 30.f, 1.f, "%");
    b.f("level", "Level", -24.f, 12.f, 0.f, 1.f, "dB");
    Organic::addParams(b, 50.f, 30.f);
    static const LayerItem kLayer[8] = {
        {"model", nullptr, {}},
        {"cutoff", nullptr, {}},
        {"res", nullptr, {}},
        {"m_contour", "Contour", {{"envamt", 0.3f}, {"fdecay", 0.25f}, {"velcut", 0.2f}, {"accent", 0.3f}, {"fsustain", -0.1f}}},
        {"m_thick", "Thickness", {{"vco2", 0.4f}, {"detune", 0.3f}, {"sub", 0.4f}, {"cello", 0.4f}, {"drive", 0.25f}}},
        {"m_length", "Length", {{"attack", 0.4f}, {"release", 0.45f}, {"decay", 0.3f}, {"fattack", 0.25f}, {"frelease", 0.35f}}},
        {"m_motion", "Motion", {{"vibrato", 0.25f}, {"lfocut", 0.35f}, {"pwm", 0.4f}, {"lforate", 0.15f}, {"life", 0.25f}}},
        {"m_age", "Age", {{"wear", 0.6f}, {"noise", 0.08f}, {"drive", 0.15f}, {"life", 0.2f}}},
    };
    addLayer(b, kLayer);
}

// -----------------------------------------------------------------------------------------------------------------
Analog::Analog() {
    ParamLayout l;
    ParamBuilder b(l, "", "", "");
    addParams(b);
    for (int i = 0; i < kNumParams; ++i) p_[i] = l.def(i).def;
    for (int i = 0; i < kCards; ++i) cards_[i].index = i;
    for (int& c : lastCardOf_) c = -1;
    for (int i = 0; i < kStep; ++i) {
        idleRun_.x[i] = idleRun_.y[i] = idleRun_.a[i] = scratchY_[i] = 0.f;
        idleRun_.g[i] = 0.1f;
    }
}

void Analog::setInstanceSeed(uint32_t seed) {
    seed_ = seed;
    organic_.setInstrument(seed);
    // the components of every card (unit Gaussians, fixed for this instrument; Wear scales them)
    for (int i = 0; i < kCards; ++i) {
        CardTol& t = cards_[i].tol;
        const float k = (float)i;
        t.offset1 = organic_.keyGauss(k, 101u);
        t.scale1 = organic_.keyGauss(k, 102u);
        t.offset2 = organic_.keyGauss(k, 103u);
        t.scale2 = organic_.keyGauss(k, 104u);
        t.reset1 = organic_.keyGauss(k, 105u);
        t.reset2 = organic_.keyGauss(k, 106u);
        t.cut = organic_.keyGauss(k, 107u);
        t.res = organic_.keyGauss(k, 108u);
        t.envA = organic_.keyGauss(k, 109u);
        t.envD = organic_.keyGauss(k, 110u);
        t.envR = organic_.keyGauss(k, 111u);
        t.vca = organic_.keyGauss(k, 112u);
        t.bleed = organic_.keyGauss(k, 113u);
        t.pw = organic_.keyGauss(k, 114u);
        t.drift = organic_.keyGauss(k, 115u);
        t.lfo = organic_.keyGauss(k, 116u);
        t.keyCut = organic_.keyGauss(k, 117u);
    }
    if (prepared_) {
        for (int i = 0; i < kCards; ++i) {
            Card& c = cards_[i];
            const float r = 0.045f * std::exp(0.3f * c.tol.drift);
            c.drift1.prepare(fs_, r, seed ^ (0xD1F70000u + 2u * (uint32_t)i));
            c.drift2.prepare(fs_, r * 1.13f, seed ^ (0xD1F70001u + 2u * (uint32_t)i));
        }
        tog_.prepare(fs_, 0.03f, seed ^ 0x7067u);
    }
}

void Analog::prepare(double sampleRate, int maxBlock) {
    (void)maxBlock;
    fs_ = (float)sampleRate;
    invFs_ = 1.f / fs_;
    blep_.design(sampleRate);
    for (int i = 0; i < kCards; ++i) {
        Card& c = cards_[i];
        c.fenv.prepare(fs_);
        c.aenv.prepare(fs_);
        c.rng.seed(0x9E3779B9u * (uint32_t)(i + 1) ^ seed_);
    }
    strings_.prepare(fs_, &blep_);
    dcL_.prepare(fs_, 5.f);
    dcR_.prepare(fs_, 5.f);
    humC_ = std::cos(kTwoPi * 50.f * invFs_);
    humS_ = std::sin(kTwoPi * 50.f * invFs_);
    humSin_ = 0.f;
    humCos_ = 1.f;
    sLowCut_ = clampf(p_[kLowCut], 5.f, 2000.f);
    for (auto& lp : lowCut_) { lp[0].setCutoff(sLowCut_, fs_); lp[1].setCutoff(sLowCut_, fs_); }
    prepared_ = true;
    setInstanceSeed(seed_);
    reset();
}

void Analog::reset() {
    for (Card& c : cards_) {
        c.active = c.held = c.pending = c.dying = false;
        c.holds = 0;
        c.fenv.kill();
        c.aenv.kill();
        c.ring.clear();
        c.cas.reset();
        c.lad.reset();
        c.svf.reset();
        c.duck = 1.f;
        c.duckStep = 0.f;
        c.dtValid = c.cutValid = false;
        c.cv = c.cvTarget = c.lastPitch = 60.f;
    }
    strings_.reset();
    for (auto& a : lowCut_) { a[0].reset(); a[1].reset(); }
    dcL_.reset();
    dcR_.reset();
    stackN_ = 0;
    monoGate_ = false;
    accCap_ = 0.f;
    lfoPhase_ = 0.f;
    lfoClock_ = 1e9;
    snap_ = true;
    tail_ = 0.f;
    for (int& c : lastCardOf_) c = -1;
}

int Analog::filterOf(int model) const {
    const int f = (int)p_[kFilter];
    if (f > 0) return std::min(f - 1, kNumFilters - 1);
    return model == kPoly2 ? kTwoPole : (model == kMono ? kLadder : kCascade);
}

void Analog::applyModelChange(int m) {
    // the previous instrument fades out in 10 ms while the new one starts
    for (Card& c : cards_) {
        if (!c.active) continue;
        c.held = false;
        c.holds = 0;
        c.pending = false;
        c.dying = true;
        c.duckStep = 1.f / (0.01f * fs_);
    }
    strings_.allNotesOff(true);
    stackN_ = 0;
    monoGate_ = false;
    model_ = m;
}

void Analog::setParams(const float* p) {
    for (int i = 0; i < kNumParams; ++i) {
        if (p[i] != p_[i] && i >= kFAttack && i <= kRelease) envDirty_ = true;
        p_[i] = p[i];
    }
    const int m = std::clamp((int)p_[kModel], 0, kNumModels - 1);
    if (m != model_) applyModelChange(m);
    const float oldWear = organic_.wear();
    organic_.setParams(p_[kLife], p_[kWear]);
    if (organic_.wear() != oldWear) envDirty_ = true;
}

float Analog::velGain(float v) const {
    const float s = clampf(p_[kVelAmp] * 0.01f, 0.f, 1.f);
    const float num = (1.f - s) + s * std::pow(clampf(v, 0.f, 1.2f), 1.4f);
    const float den = (1.f - s) + s * 0.73169f;  // 0.8^1.4
    return num / den;
}

// -----------------------------------------------------------------------------------------------------------------
// Voice assignment
void Analog::noteOn(float note, float velocity) {
    if (!(velocity > 0.f)) { noteOff(note); return; }
    velocity = clampf(velocity, 0.f, 1.f);
    note = clampf(note, 0.f, 127.f);
    const float life = organic_.life();
    NoteVariation v = organic_.note(note, velocity);
    if (life <= 0.f) v.seed = 0x9E3779B9u * (uint32_t)(note * 64.f + 4096.f) + 1u;
    // the LFO delay restarts with a new phrase
    bool anyHeld = monoGate_;
    for (const Card& c : cards_) anyHeld = anyHeld || (c.held && !c.dying);
    if (model_ == kStrings) anyHeld = strings_.activeKeys() > 0;
    if (!anyHeld) lfoClock_ = 0.0;
    if (model_ == kStrings) strings_.noteOn(note, velocity, v, organic_, life);
    else if (model_ == kMono) monoNoteOn(note, velocity, v);
    else polyNoteOn(note, velocity, v);
}

void Analog::polyNoteOn(float note, float vel, const NoteVariation& v) {
    const int N = std::clamp((int)p_[kVoices], 1, kCards);
    // the same note still held: its card again
    for (int i = 0; i < kCards; ++i) {
        Card& c = cards_[i];
        if (c.active && c.held && !c.dying && c.note == note) {
            ++c.holds;
            schedule(c, note, vel, v, false);
            return;
        }
    }
    int pick = -1;
    const int key = std::clamp((int)std::lround(note), 0, 127);
    // Life 0 (a machine): a repeated note returns to the card that played it
    if (organic_.life() <= 0.f) {
        const int c = lastCardOf_[key];
        if (c >= 0 && c < N && !cards_[c].held) pick = c;
    }
    // rotating assignment: the next free card after the last one used
    for (int j = 0; j < N && pick < 0; ++j) {
        const int i = (rot_ + j) % N;
        if (!cards_[i].active) pick = i;
    }
    // else the quietest released card, else the oldest held one
    if (pick < 0) {
        float best = 1e9f;
        for (int i = 0; i < N; ++i) {
            const Card& c = cards_[i];
            if (c.held) continue;
            const float l = c.pending ? 2.f : c.aenv.level * c.duck;
            if (l < best) { best = l; pick = i; }
        }
    }
    if (pick < 0) {
        unsigned oldest = ~0u;
        for (int i = 0; i < N; ++i)
            if (cards_[i].order < oldest) { oldest = cards_[i].order; pick = i; }
    }
    if (pick < 0) pick = 0;
    rot_ = (pick + 1) % N;
    lastCardOf_[key] = pick;
    Card& c = cards_[pick];
    c.holds = 1;
    schedule(c, note, vel, v, true);
}

void Analog::schedule(Card& c, float note, float vel, const NoteVariation& v, bool steal) {
    const bool sounding = c.active && !c.pending && (c.aenv.level * c.duck > 1e-3f || c.dying);
    const bool sameNote = c.active && !c.dying && c.note == note;
    int delay = (int)(v.delay * fs_);
    if (sounding && steal && !sameNote) {
        // the card is still sounding another note: it fades out in 4 ms, then starts the new one (a real poly's
        // assigner scans its keys every few milliseconds anyway)
        const int st = std::max(1, (int)(0.004f * fs_));
        c.countdown = std::max(st, delay);
        c.duckStep = 1.f / (float)st;
        c.stolen = true;
    } else {
        c.countdown = delay;
        c.stolen = c.stolen && c.pending;
    }
    // portamento: from the card's previous pitch (rotating cards: every note glides from somewhere else)
    bool otherHeld = false;
    for (const Card& o : cards_) otherHeld = otherHeld || (&o != &c && o.held && !o.dying);
    const bool glide = p_[kGlide] > 0.0005f;
    c.wantGlide = glide && (p_[kGlideMode] >= 0.5f || otherHeld);
    c.pending = true;
    c.pNote = note;
    c.pVel = vel;
    pendVar_[c.index] = v;
    c.active = true;
    c.held = true;
    c.dying = false;
    c.note = note;
    c.model = model_;
    c.order = ++counter_;
}

void Analog::beginNote(Card& c) {
    const NoteVariation& v = pendVar_[c.index];
    const bool fresh = !c.aenv.active() || c.stolen;
    c.pending = false;
    if (c.stolen) {
        c.aenv.kill();
        c.fenv.kill();
        c.stolen = false;
    }
    c.duck = 1.f;
    c.duckStep = 0.f;
    c.dying = false;
    const float life = organic_.life();
    c.vel = clampf(c.pVel * v.velocity, 0.f, 1.2f);
    c.velGain = velGain(c.vel);
    c.noteCents = 0.8f * v.pitchCents;
    c.noteCut = 1.6f * v.brightness;
    c.spread = v.spread;
    c.noiseMul = std::max(0.f, 1.f + v.noise);
    c.pan = v.pan;
    c.atkMul = std::exp(-4.f * v.hardness);
    c.decMul = v.decay;
    c.mpe = false;
    c.bendT = c.bend = 0.f;
    c.pressT = c.press = 0.f;
    c.timbreT = c.timbre = 0.5f;
    if (c.model != kMono) c.accent = 0.f;
    c.cvTarget = c.pNote;
    if (!c.wantGlide) c.cv = c.pNote;
    else if (fresh) c.cv = c.lastPitch;
    setCardEnvelopes(c);
    if (fresh) {
        c.dtValid = false;
        c.cutValid = false;
        c.gPrev = 0.f;
        // free-running cores: wherever they are when the key goes down (Life 0: a fixed start)
        if (life > 0.f) {
            Rng r(v.seed * 0x2C1B3C6Du + 0x51u);
            c.o1.ph = r.uni();
            c.o2.ph = r.uni();
            c.sub = r.uni() < 0.5f ? 1.f : -1.f;
        } else {
            c.o1.ph = 0.f;
            c.o2.ph = 0.37f;
            c.sub = 1.f;
        }
        c.o1.hi = c.o2.hi = false;
        c.cas.reset();
        c.lad.reset();
        c.svf.reset();
        primeCard(c);
    }
    c.fenv.gateOn();
    c.aenv.gateOn();
    c.tail = 0.25f;
    if (!c.held) {
        c.fenv.gateOff();
        c.aenv.gateOff();
    }
}

void Analog::setCardEnvelopes(Card& c) {
    const float wear = organic_.wear();
    const float sg = 0.03f + 0.15f * wear;  // capacitor and resistor tolerances (log sigma)
    const float ka = std::exp(sg * c.tol.envA) * c.atkMul;
    const float kd = std::exp(sg * c.tol.envD) * c.decMul;
    const float kr = std::exp(sg * c.tol.envR) * c.decMul;
    const float acc = c.model == kMono ? c.accent : 0.f;
    c.fenv.set(p_[kFAttack] * ka, p_[kFDecay] * kd * (1.f - 0.45f * acc), p_[kFSustain] * 0.01f, p_[kFRelease] * kr);
    c.aenv.set(p_[kAttack] * ka, p_[kDecay] * kd, p_[kSustain] * 0.01f, p_[kRelease] * kr);
}

void Analog::primeCard(Card& c) {
    // fill the band-limiting look-ahead with the oscillators' own waveform: the first output sample is already
    // the running VCO, never a step from silence
    c.ring.clear();
    float dt1, dt2;
    cardPitch(c, 0.f, dt1, dt2);
    const float tol = (0.004f + 0.03f * organic_.wear()) * c.tol.pw;
    const float th = clampf(sTh_ + tol, 0.03f, 0.97f);
    const VcoGains g1{sSaw_, sPulse_, sTri_};
    const int w2 = (int)p_[kWave2];
    const VcoGains g2{w2 == 0 ? sVco2_ : 0.f, w2 == 1 ? sVco2_ : 0.f, w2 == 2 ? sVco2_ : 0.f};
    const int D = blep_.half();
    const bool sync = p_[kSync] >= 0.5f;
    for (int i = 0; i < D; ++i) {
        const float w = advanceVco(c.o1, dt1, 1.f, 0.f, th, g1, &c.sub, sSub_, c.ring, blep_);
        if (sync && w >= 0.f) {
            advanceVco(c.o2, dt2, 1.f - w, w, th, g2, nullptr, 0.f, c.ring, blep_);
            syncVco(c.o2, dt2, w, g2, c.ring, blep_);
            if (w > 0.f) advanceVco(c.o2, dt2, w, 0.f, th, g2, nullptr, 0.f, c.ring, blep_);
        } else {
            advanceVco(c.o2, dt2, 1.f, 0.f, th, g2, nullptr, 0.f, c.ring, blep_);
        }
        const float naive = vcoNaive(c.o1, th, g1) + sSub_ * c.sub + vcoNaive(c.o2, th, g2);
        c.ring.tick(naive, D);
    }
}

void Analog::noteOff(float note) {
    if (model_ == kStrings) { strings_.noteOff(note); return; }
    if (model_ == kMono) { monoNoteOff(note); return; }
    for (Card& c : cards_) {
        if (!c.active || !c.held || c.dying || c.note != note) continue;
        if (--c.holds > 0) return;
        c.held = false;
        if (!c.pending) {
            c.fenv.gateOff();
            c.aenv.gateOff();
        }
        return;
    }
}

// ---- monophonic: last-note priority, legato, glide, accent
void Analog::monoNoteOn(float note, float vel, const NoteVariation& v) {
    Card& c = cards_[0];
    const bool legato = monoGate_ && stackN_ > 0;
    for (int i = 0; i < stackN_; ++i)
        if (stack_[i] == note) {
            for (int j = i; j + 1 < stackN_; ++j) stack_[j] = stack_[j + 1];
            --stackN_;
            break;
        }
    if (stackN_ >= 16) {
        for (int j = 0; j + 1 < stackN_; ++j) stack_[j] = stack_[j + 1];
        --stackN_;
    }
    stack_[stackN_++] = note;
    const bool multi = p_[kTrigger] >= 0.5f;
    const float accent = clampf(p_[kAccent] * 0.01f, 0.f, 1.f) * clampf((vel * v.velocity - 0.55f) / 0.45f, 0.f, 1.f);
    if (legato && c.active && !c.dying) {
        // the key changes under a held gate: the pitch CV moves (glides), the contours go on
        c.note = note;
        c.cvTarget = note;
        if (p_[kGlide] <= 0.0005f) c.cv = note;
        c.noteCents = 0.8f * v.pitchCents;
        if (c.pending) { c.pNote = note; return; }
        if (multi) {
            c.vel = clampf(vel * v.velocity, 0.f, 1.2f);
            c.velGain = velGain(c.vel);
            c.accent = accent;
            accCap_ = std::min(1.5f, accCap_ + 0.6f * accent);
            setCardEnvelopes(c);
            c.fenv.gateOn();
            c.aenv.gateOn();
        }
        return;
    }
    monoGate_ = true;
    c.accent = accent;
    accCap_ = std::min(1.5f, accCap_ + 0.6f * accent);
    c.holds = 1;
    c.stolen = false;
    const bool glide = p_[kGlide] > 0.0005f;
    c.wantGlide = glide && p_[kGlideMode] >= 0.5f && (c.active || c.lastPitch != 60.f);
    c.pending = true;
    c.countdown = (int)(v.delay * fs_);
    c.pNote = note;
    c.pVel = vel;
    pendVar_[0] = v;
    c.active = true;
    c.held = true;
    c.dying = false;
    c.note = note;
    c.model = model_;
    c.order = ++counter_;
}

void Analog::monoNoteOff(float note) {
    Card& c = cards_[0];
    int at = -1;
    for (int i = 0; i < stackN_; ++i)
        if (stack_[i] == note) at = i;
    if (at < 0) return;
    const bool top = at == stackN_ - 1;
    for (int j = at; j + 1 < stackN_; ++j) stack_[j] = stack_[j + 1];
    --stackN_;
    if (stackN_ == 0) {
        monoGate_ = false;
        c.held = false;
        c.holds = 0;
        if (!c.pending) {
            c.fenv.gateOff();
            c.aenv.gateOff();
        }
        return;
    }
    if (!top) return;
    // back to the previous key still held (legato)
    const float t = stack_[stackN_ - 1];
    c.note = t;
    c.cvTarget = t;
    if (p_[kGlide] <= 0.0005f) c.cv = t;
    if (c.pending) { c.pNote = t; return; }
    if (p_[kTrigger] >= 0.5f) {
        c.fenv.gateOn();
        c.aenv.gateOn();
    }
}

void Analog::allNotesOff(bool hard) {
    strings_.allNotesOff(hard);
    stackN_ = 0;
    monoGate_ = false;
    for (Card& c : cards_) {
        if (!c.active) continue;
        c.held = false;
        c.holds = 0;
        if (c.pending && !hard) {
            c.pending = false;
            if (!c.aenv.active()) { c.active = false; continue; }
        }
        c.fenv.gateOff();
        c.aenv.gateOff();
        if (hard) {
            c.pending = false;
            c.dying = true;
            c.duckStep = 1.f / (0.01f * fs_);
        }
    }
}

void Analog::noteExpression(float note, float pressure, float timbre, float bend) {
    if (model_ == kStrings) { strings_.expression(note, pressure, timbre, bend); return; }
    for (Card& c : cards_) {
        if (!c.active || c.dying || c.note != note) continue;
        c.mpe = true;
        c.pressT = clampf(pressure, 0.f, 1.f);
        c.timbreT = clampf(timbre, 0.f, 1.f);
        c.bendT = clampf(bend, -48.f, 48.f);
    }
}

int Analog::activeCards() const {
    int n = 0;
    for (const Card& c : cards_) n += c.active ? 1 : 0;
    return n;
}
int Analog::cardOf(float note) const {
    for (const Card& c : cards_)
        if (c.active && c.held && !c.dying && c.note == note) return c.index;
    for (const Card& c : cards_)
        if (c.active && !c.dying && c.note == note) return c.index;
    return -1;
}

bool Analog::isSilent() const {
    for (const Card& c : cards_)
        if (c.active) return false;
    return strings_.silent() && tail_ < 1e-6f;
}

// -----------------------------------------------------------------------------------------------------------------
// Per-card pitch and cutoff
float Analog::cardCents(int ci, float pitch) const {
    const Card& c = cards_[ci];
    const float wear = organic_.wear();
    const float oct = (pitch - 60.f) / 12.f;
    float cents = (0.25f + 2.5f * wear) * c.tol.offset1 + (0.1f + 1.4f * wear) * c.tol.scale1 * oct;
    const float f = midiToHz(pitch + cents * 0.01f);
    const float dtr = wear * 0.5e-6f * c.tol.reset1;
    cents += -1200.f * std::log2(1.f + f * dtr);
    return cents;
}

float Analog::cardCutOffset(int ci) const {
    return (0.02f + 0.12f * organic_.wear()) * cards_[ci].tol.cut;
}

void Analog::cardPitch(const Card& c, float vib, float& dt1, float& dt2) const {
    const float wear = organic_.wear(), life = organic_.life();
    const float range = (p_[kRange] - 2.f) * 12.f;
    const float base = c.cv + range + c.bend + vib * (1.f + 0.04f * c.tol.lfo);
    const float oct = (base - 60.f) / 12.f;
    const float driftAmt = life * (0.4f + 1.6f * wear);
    // VCO 1: offset and V/oct scale errors of the exponential converter, its temperature, the note's own deviation
    const float c1 = (0.25f + 2.5f * wear) * c.tol.offset1 + (0.1f + 1.4f * wear) * c.tol.scale1 * oct +
                     c.noteCents + driftAmt * c.drift1v * (1.f + 0.15f * oct);
    float f1 = midiToHz(base + c1 * 0.01f);
    // the capacitor's reset time lengthens every period; the HF-track trim compensates the nominal part, the
    // card's own deviation remains (flat or sharp at the top of the keyboard)
    f1 = f1 / (1.f + f1 * (wear * 0.5e-6f * c.tol.reset1));
    dt1 = clampf(f1 * invFs_, 0.f, 0.45f);
    const float iv = p_[kInterval] + p_[kDetune] * 0.01f * c.spread;
    const float oct2 = oct + iv / 12.f;
    const float c2 = (0.25f + 2.5f * wear) * c.tol.offset2 + (0.1f + 1.4f * wear) * c.tol.scale2 * oct2 +
                     c.noteCents + driftAmt * c.drift2v * (1.f + 0.15f * oct2);
    float f2 = midiToHz(base + iv + c2 * 0.01f);
    f2 = f2 / (1.f + f2 * (wear * 0.5e-6f * c.tol.reset2));
    dt2 = clampf(f2 * invFs_, 0.f, 0.45f);
}

float Analog::cardCut(const Card& c) const {
    const float wear = organic_.wear(), life = organic_.life();
    const float range = (p_[kRange] - 2.f) * 12.f;
    const float key = (c.cv + range + c.bend - 60.f) / 12.f;
    float o = p_[kKeyTrack] * 0.01f * key;
    o += p_[kVelCut] * 0.01f * 2.5f * (c.vel - 0.8f);
    o += (0.02f + 0.12f * wear) * c.tol.cut + c.noteCut;
    o += life * (0.01f + 0.04f * wear) * c.drift1v;  // the OTAs' temperature
    o += 1.5f * c.press + 3.f * (c.timbre - 0.5f);    // MPE
    if (c.model == kMono) o += 1.4f * accCap_;          // the accent capacitor
    return o;
}

// -----------------------------------------------------------------------------------------------------------------
float Analog::lfoTick(int n) {
    const float rate = clampf(p_[kLfoRate], 0.01f, 50.f);
    const float ph0 = lfoPhase_;
    lfoPhase_ += rate * (float)n * invFs_;
    const bool wrapped = lfoPhase_ >= 1.f;
    if (wrapped) lfoPhase_ -= std::floor(lfoPhase_);
    const float ph = lfoPhase_;
    float v;
    switch ((int)p_[kLfoWave]) {
        case 1: v = std::sin(kTwoPi * ph); break;
        case 2: v = fastTanh(10.f * std::sin(kTwoPi * ph)) * 1.0001f; break;  // a square with RC-rounded edges
        case 3: {
            // sample and hold of the noise source, through a small RC
            if (wrapped || (ph0 < 0.5f && ph >= 0.5f)) lfoRandTarget_ = lfoRng_.bi();
            const float a = 1.f - std::exp(-(float)n * invFs_ * rate * 12.f);
            lfoRand_ += a * (lfoRandTarget_ - lfoRand_);
            v = lfoRand_;
        } break;
        default: v = 1.f - 4.f * std::fabs(ph - 0.5f); break;
    }
    lfoClock_ = std::min(1e9, lfoClock_ + (double)n * (double)invFs_);
    const double d = (double)p_[kLfoDelay];
    const float amp = d < 1e-3 ? 1.f : (float)std::min(1.0, std::max(0.0, (lfoClock_ - 0.4 * d) / (0.6 * d)));
    lfoValue_ = clampf(v, -1.f, 1.f) * amp;
    return lfoValue_;
}

// -----------------------------------------------------------------------------------------------------------------
bool Analog::prepCard(Card& c, const Blk& b) {
    const int n = b.n;
    Run& run = run_[c.index];
    run.live = false;
    if (c.pending && c.countdown <= 0) beginNote(c);
    if (c.pending && !c.stolen && !c.aenv.active()) {  // waiting for its micro-delay, silent
        c.countdown -= n;
        return false;
    }
    if (c.envDirty) {
        setCardEnvelopes(c);
        c.envDirty = false;
    }
    // glide (RC on the pitch CV), MPE smoothing
    c.cv += b.glideA * (c.cvTarget - c.cv);
    if (std::fabs(c.cvTarget - c.cv) < 1e-4f) c.cv = c.cvTarget;
    c.lastPitch = c.cv;
    if (c.mpe) {
        const float a = 1.f - std::exp(-(float)n / (0.004f * fs_));
        c.bend += a * (c.bendT - c.bend);
        c.press += a * (c.pressT - c.press);
        c.timbre += a * (c.timbreT - c.timbre);
    }
    float dt1e, dt2e;
    cardPitch(c, b.vib, dt1e, dt2e);
    if (!c.dtValid) { c.dt1 = dt1e; c.dt2 = dt2e; c.dtValid = true; }
    const float invN = 1.f / (float)n;
    const float ddt1 = (dt1e - c.dt1) * invN, ddt2 = (dt2e - c.dt2) * invN;
    const float cutE = cardCut(c);
    if (!c.cutValid) { c.cutOct = cutE; c.cutValid = true; }
    const float dCutC = (cutE - c.cutOct) * invN;
    // a change of filter type: the new core fades in over 12 ms while the old one fades out
    if (b.filter != c.ftype && !c.dying) {  // (a card fading out with its model keeps its own filter)
        c.fprev = c.ftype;
        c.ftype = b.filter;
        c.fx = 0.f;
        if (c.ftype == kCascade) c.cas.reset();
        else if (c.ftype == kLadder) c.lad.reset();
        else c.svf.reset();
    }
    const float fxStep = 1.f / (0.012f * fs_);
    const float wear = organic_.wear();
    const float resTol = 1.f + (0.02f + 0.1f * wear) * c.tol.res;
    const float pwTol = (0.004f + 0.03f * wear) * c.tol.pw;
    if (c.vcaWear != wear) {
        c.vcaWear = wear;
        c.vcaTol = dbToGain((0.15f + 0.9f * wear) * c.tol.vca);
    }
    const float vcaTol = c.vcaTol * kModelTrim[c.model];
    // VCA bleed (the control-voltage offset never quite closes the OTA); it fades with the card's tail
    const float bleed = b.bleed * (1.f + 0.3f * c.tol.bleed) * (c.aenv.active() ? 1.f : std::max(0.f, c.tail * 4.f));
    const float acc = c.model == kMono ? c.accent : 0.f;
    const float envOct = b.envOct * (1.f + 0.5f * acc) + (b.envOct >= 0.f ? 1.f : -1.f) * 0.6f * acc;
    const float vg = c.velGain * vcaTol * (1.f + 0.6f * acc) * (1.f + 0.5f * c.press);
    const float noiseG = c.noiseMul;
    // card position
    const int N = std::clamp((int)p_[kVoices], 1, kCards);
    const float pos = (c.model == kMono || N == 1) ? 0.f : kCardPan[c.index] * p_[kSpread] * 0.01f;
    float pl, pr;
    panGains(clampf(pos + c.pan, -1.f, 1.f), pl, pr);
    pl *= 1.41421f;
    pr *= 1.41421f;
    const int D = blep_.half();
    const float piFs = kPi * invFs_;
    const float octMax = std::log2(0.45f * fs_), octMin = 3.9f;
    // resonance trims of the current core: tracking (octaves at full resonance) and output gain
    const float trackTrim = c.ftype == kCascade ? 4.5f / 1200.f : (c.ftype == kLadder ? 6.f / 1200.f : 0.f);
    const float resGain = c.ftype == kTwoPole ? 0.f : 0.8f;
    float dt1 = c.dt1, dt2 = c.dt2;
    float gs = b.saw, gp = b.pulse, gt = b.tri, gsub = b.sub, g2 = b.v2, gn = b.noise, th = b.th, dr = b.drive;
    const int w2 = b.wave2;
    const bool sync = b.sync;
    // ---- pass 1: the two cores, the noise, the contours (the filter input already scaled by Drive)
    float* xb = run.x;
    float* aeb = run.a;
    float feb[kCtl];
    for (int i = 0; i < n; ++i) {
        dt1 += ddt1; dt2 += ddt2;
        if (b.moving) {
            gs += b.dSaw; gp += b.dPulse; gt += b.dTri; gsub += b.dSub; g2 += b.dV2; gn += b.dNoise; th += b.dTh;
            dr += b.dDrive;
        }
        const float thc = clampf(th + pwTol, 0.03f, 0.97f);
        const VcoGains g1{gs, gp, gt};
        VcoGains gv2;
        if (w2 == 0) gv2.saw = g2; else if (w2 == 1) gv2.pulse = g2; else gv2.tri = g2;
        const float w = advanceVco(c.o1, dt1, 1.f, 0.f, thc, g1, &c.sub, gsub, c.ring, blep_);
        if (sync && w >= 0.f) {
            advanceVco(c.o2, dt2, 1.f - w, w, thc, gv2, nullptr, 0.f, c.ring, blep_);
            syncVco(c.o2, dt2, w, gv2, c.ring, blep_);
            if (w > 0.f) advanceVco(c.o2, dt2, w, 0.f, thc, gv2, nullptr, 0.f, c.ring, blep_);
        } else {
            advanceVco(c.o2, dt2, 1.f, 0.f, thc, gv2, nullptr, 0.f, c.ring, blep_);
        }
        const float naive = vcoNaive(c.o1, thc, g1) + gsub * c.sub + vcoNaive(c.o2, thc, gv2);
        xb[i] = (c.ring.tick(naive, D) + (gn * noiseG + b.noiseFloor) * c.rng.bi()) * dr;
    }
    c.fenv.render(feb, n);
    c.aenv.render(aeb, n);
    // ---- pass 2: the filter coefficient every 4 samples, linearly interpolated (near full resonance the saturated
    // stages pull the self-oscillation a few cents flat: the tracking trim raises the cutoff by that measured amount)
    float* gb = run.g;
    {
        float g = c.gPrev;
        for (int i0 = 0; i0 < n; i0 += 4) {
            const int m = std::min(4, n - i0);
            const float fi = (float)(i0 + m);
            const float rEnd = b.res + b.dRes * fi;
            const float r4 = rEnd * rEnd * rEnd * rEnd;
            const float oct = clampf(b.cut + b.dCut * fi + c.cutOct + dCutC * fi + envOct * feb[i0 + m - 1] + trackTrim * r4 * r4,
                                     octMin, octMax);
            const float gEnd = tanPade(exp2Fast(oct) * piFs);
            const float dg = (gEnd - g) / (float)m;
            for (int k = 0; k < m; ++k) { g += dg; gb[i0 + k] = g; }
            g = gEnd;
        }
        c.gPrev = g;
    }
    // ---- pass 3 (filter cores) runs for all cards together (filterStage); a card crossfading between two
    // types runs both of its cores here
    const float r0 = b.res, r1 = b.res + b.dRes * (float)n;
    run.k0 = c.ftype == kTwoPole ? svfDamping(r0 * resTol) : 4.12f * r0 * resTol;
    run.dk = ((c.ftype == kTwoPole ? svfDamping(r1 * resTol) : 4.12f * r1 * resTol) - run.k0) / (float)n;
    run.m0 = b.mode;
    run.dm = b.dMode;
    run.done = false;
    if (c.fx < 1.f) {
        auto runCore = [&](int type, float* out) {
            if (type == kCascade) filterRun<kCascade>(c, xb, out, n, gb, 4.12f * r0 * resTol, 4.12f * (r1 - r0) * resTol / (float)n, 0.f, 0.f);
            else if (type == kLadder) filterRun<kLadder>(c, xb, out, n, gb, 4.12f * r0 * resTol, 4.12f * (r1 - r0) * resTol / (float)n, 0.f, 0.f);
            else {
                const float R0 = svfDamping(r0 * resTol), R1 = svfDamping(r1 * resTol);
                filterRun<kTwoPole>(c, xb, out, n, gb, R0, (R1 - R0) / (float)n, b.mode, b.dMode);
            }
        };
        float yo[kCtl];
        runCore(c.ftype, run.y);
        runCore(c.fprev, yo);
        for (int i = 0; i < n; ++i) {
            c.fx = std::min(1.f, c.fx + fxStep);
            run.y[i] = c.fx * run.y[i] + (1.f - c.fx) * yo[i];
        }
        run.done = true;
    }
    run.outG = b.makeup * (1.f + resGain * r1 * r1 * r1);
    run.vg = vg;
    run.bleed = bleed;
    run.pl = pl;
    run.pr = pr;
    run.live = true;
    c.dt1 = dt1e;
    c.dt2 = dt2e;
    c.cutOct = cutE;
    return true;
}

void Analog::finishCard(Card& c, int n, float* L, float* R) {
    const Run& run = run_[c.index];
    if (run.live) {
        // ---- pass 4: the VCA and the card's place in the image
        for (int i = 0; i < n; ++i) {
            float gain = run.a[i] * run.vg + run.bleed;
            if (c.duckStep > 0.f) {
                c.duck = std::max(0.f, c.duck - c.duckStep);
                gain *= c.duck;
            }
            const float o = vcaSat(run.y[i] * run.outG) * gain;
            L[i] += o * run.pl;
            R[i] += o * run.pr;
        }
    } else {
        return;
    }
    c.level = c.aenv.level;
    if (c.pending) c.countdown -= n;
    // end of life: faded out for good, or the contour finished and the bleed tail is over
    if (c.dying && c.duck <= 0.f) {
        c.active = c.dying = c.pending = c.held = false;
        c.aenv.kill();
        c.fenv.kill();
        c.duck = 1.f;
        c.duckStep = 0.f;
        return;
    }
    if (!c.pending && !c.aenv.active()) {
        c.tail -= (float)n * invFs_;
        if (c.tail <= 0.f || run.bleed <= 0.f) {
            c.active = false;
            c.held = false;
        }
    }
}

void Analog::filterStage(int n) {
    // the cards that use each core type (a crossfading card has already run its cores)
    int list[kNumFilters][kCards];
    int cnt[kNumFilters] = {0, 0, 0};
    for (const Card& c : cards_) {
        const Run& r = run_[c.index];
        if (c.active && r.live && !r.done) list[c.ftype][cnt[c.ftype]++] = c.index;
    }
    static const OtaCascade kIdleCas{};
    static const Ladder kIdleLad{};
    static const TwoPole kIdleSvf{};
    for (int type = 0; type < kNumFilters; ++type) {
        for (int g0 = 0; g0 < cnt[type]; g0 += 4) {
            int id[4];
            for (int l = 0; l < 4; ++l) id[l] = g0 + l < cnt[type] ? list[type][g0 + l] : -1;
            float x[4], g[4], k[4], m[4], y[4], dk[4], dm[4];
            const float* xp[4];
            const float* gp[4];
            float* yp[4];
            for (int l = 0; l < 4; ++l) {
                const Run& r = id[l] >= 0 ? run_[id[l]] : idleRun_;
                xp[l] = r.x;
                gp[l] = r.g;
                yp[l] = id[l] >= 0 ? run_[id[l]].y : scratchY_;
                k[l] = id[l] >= 0 ? r.k0 : (type == kTwoPole ? 1.f : 0.f);
                dk[l] = r.dk;
                m[l] = r.m0;
                dm[l] = r.dm;
            }
            auto gather = [&](int i) {
                for (int l = 0; l < 4; ++l) {
                    x[l] = xp[l][i];
                    g[l] = gp[l][i];
                    k[l] += dk[l];
                    m[l] += dm[l];
                }
            };
            auto scatter = [&](int i) {
                for (int l = 0; l < 4; ++l) yp[l][i] = y[l];
            };
            if (type == kCascade) {
                CascadeLanes f;
                for (int l = 0; l < 4; ++l) f.load(l, id[l] >= 0 ? cards_[id[l]].cas : kIdleCas);
                for (int i = 0; i < n; ++i) { gather(i); f.tick(x, g, k, 0.3f, y); scatter(i); }
                for (int l = 0; l < 4; ++l) if (id[l] >= 0) f.store(l, cards_[id[l]].cas);
            } else if (type == kLadder) {
                LadderLanes f;
                for (int l = 0; l < 4; ++l) f.load(l, id[l] >= 0 ? cards_[id[l]].lad : kIdleLad);
                for (int i = 0; i < n; ++i) { gather(i); f.tick(x, g, k, 0.45f, y); scatter(i); }
                for (int l = 0; l < 4; ++l) if (id[l] >= 0) f.store(l, cards_[id[l]].lad);
            } else {
                TwoPoleLanes f;
                for (int l = 0; l < 4; ++l) f.load(l, id[l] >= 0 ? cards_[id[l]].svf : kIdleSvf);
                for (int i = 0; i < n; ++i) { gather(i); f.tick(x, g, k, m, y); scatter(i); }
                for (int l = 0; l < 4; ++l) if (id[l] >= 0) f.store(l, cards_[id[l]].svf);
            }
        }
    }
}

// -----------------------------------------------------------------------------------------------------------------
void Analog::process(float* outL, float* outR, int numSamples) {
    ScopedNoDenormals noDenormals;
    // temperature of every running core (slow: once per call)
    const float life = organic_.life(), wear = organic_.wear();
    for (Card& c : cards_) {
        if (!c.active) continue;
        c.drift1v = c.drift1.tick(numSamples);
        c.drift2v = c.drift2.tick(numSamples);
    }
    const float togDrift = tog_.tick(numSamples);
    organic_.advance(numSamples, fs_);
    if (envDirty_) {
        for (Card& c : cards_)
            if (c.active) c.envDirty = true;
        envDirty_ = false;
    }
    int pos = 0;
    while (pos < numSamples) {
        const int n = std::min(kCtl, numSamples - pos);
        const float fn = (float)n;
        const float lfo = lfoTick(n);
        // ---- smoothed globals
        Blk b;
        b.n = n;
        const float a = snap_ ? 1.f : 1.f - std::exp(-fn / (0.005f * fs_));
        snap_ = false;
        auto ramp = [&](float& st, float target, float& v0, float& dv) {
            v0 = st;
            st += a * (target - st);
            dv = (st - v0) / fn;
        };
        // (the values given are those BEFORE the first sample's increment: the loop adds dv first)
        ramp(sSaw_, p_[kSaw] * 0.01f, b.saw, b.dSaw);
        ramp(sPulse_, p_[kPulse] * 0.01f, b.pulse, b.dPulse);
        ramp(sTri_, p_[kTri] * 0.01f, b.tri, b.dTri);
        ramp(sSub_, p_[kSub] * 0.01f, b.sub, b.dSub);
        ramp(sVco2_, p_[kVco2] * 0.01f, b.v2, b.dV2);
        const float nz = p_[kNoise] * 0.01f;
        ramp(sNoise_, 0.9f * nz * nz, b.noise, b.dNoise);
        const float pwm = p_[kPwm] * 0.01f;
        ramp(sTh_, 0.5f + 0.45f * p_[kPw] * 0.01f + 0.42f * pwm * lfo, b.th, b.dTh);
        const float lc = p_[kLfoCut] * 0.01f;
        ramp(sCut_, std::log2(clampf(p_[kCutoff], 10.f, 30000.f)) + 2.5f * lc * std::sqrt(lc) * lfo, b.cut, b.dCut);
        ramp(sRes_, clampf(p_[kRes] * 0.01f, 0.f, 1.f), b.res, b.dRes);
        ramp(sDrive_, 0.22f * std::exp2(3.5f * clampf(p_[kDrive] * 0.01f, 0.f, 1.f)), b.drive, b.dDrive);
        ramp(sMode_, clampf(p_[kMode2p] * 0.01f, 0.f, 1.f), b.mode, b.dMode);
        if (sDrive_ != makeupFor_) {
            makeupFor_ = sDrive_;
            makeup_ = std::pow(std::max(sDrive_, 0.05f), -0.8f);
        }
        b.makeup = makeup_;
        b.moving = b.dSaw != 0.f || b.dPulse != 0.f || b.dTri != 0.f || b.dSub != 0.f || b.dV2 != 0.f || b.dNoise != 0.f ||
                   b.dTh != 0.f || b.dDrive != 0.f;
        b.envOct = p_[kEnvAmt] * 0.01f * 6.f;
        const float vd = p_[kVibrato] * 0.01f;
        b.vib = vd * vd * lfo;
        b.wave2 = std::clamp((int)p_[kWave2], 0, 2);
        b.sync = p_[kSync] >= 0.5f;
        b.filter = filterOf(model_);
        if (wear != floorsFor_) {
            floorsFor_ = wear;
            bleed_ = dbToGain(-86.f + 26.f * wear);
            noiseFloor_ = dbToGain(-96.f + 8.f * wear);
            hum_ = dbToGain(-108.f + 18.f * wear);
            outFloor_ = dbToGain(-104.f + 8.f * wear);
        }
        b.bleed = bleed_;
        b.noiseFloor = noiseFloor_;
        const float gt = p_[kGlide];
        b.glideA = gt <= 0.0005f ? 1.f : 1.f - std::exp(-fn * 2.3f / (gt * fs_));
        // the accent capacitor discharges (0.35 s)
        accCap_ *= std::exp(-fn / (0.35f * fs_));
        std::fill(mixL_, mixL_ + n, 0.f);
        std::fill(mixR_, mixR_ + n, 0.f);
        bool any = false;
        bool anyCard = false;
        for (Card& c : cards_) {
            run_[c.index].live = false;
            if (!c.active) continue;
            prepCard(c, b);
            anyCard = true;
        }
        if (anyCard) {
            filterStage(n);
            for (Card& c : cards_)
                if (c.active) finishCard(c, n, mixL_, mixR_);
            any = true;
        }
        if (!strings_.silent()) {
            StringMachine::Settings s;
            s.attack = p_[kAttack];
            s.release = p_[kRelease];
            s.reg[0] = p_[kViolin] * 0.01f;
            s.reg[1] = p_[kViola] * 0.01f;
            s.reg[2] = p_[kCello] * 0.01f;
            s.reg[3] = p_[kHorn] * 0.01f;
            s.velSens = p_[kVelAmp] * 0.01f;
            // the tone filter sits two octaves above the Cutoff knob: its middle range is the strings' useful one
            s.cutHz = 4.f * p_[kCutoff] * std::exp2(2.5f * lc * std::sqrt(lc) * lfo);
            s.res = p_[kRes] * 0.01f;
            s.clockSemis = b.vib + life * (0.3f + 1.5f * wear) * togDrift * 0.01f;
            s.life = life;
            s.wear = wear;
            s.range = (p_[kRange] - 2.f) * 12.f;
            strings_.render(n, mixL_, mixR_, s);
            any = true;
        }
        // ---- post: low cut (12 dB/oct), DC, hum and noise floor of the power supply and output stage, level
        const float lcHz = clampf(p_[kLowCut], 5.f, 2000.f);
        if (std::fabs(lcHz - sLowCut_) > 0.01f) {
            sLowCut_ += a * (lcHz - sLowCut_);
            for (auto& lp : lowCut_) { lp[0].setCutoff(sLowCut_, fs_); lp[1].setCutoff(sLowCut_, fs_); }
        }
        const float l0 = level_;
        if (p_[kLevel] != levelFor_) {
            levelFor_ = p_[kLevel];
            levelGain_ = dbToGain(p_[kLevel]);
        }
        level_ += a * (levelGain_ - level_);
        const float dl = (level_ - l0) / fn;
        float lv = l0;
        const float hum = any ? hum_ : 0.f;
        const float floorN = any ? outFloor_ : 0.f;
        float peak = 0.f;
        const float trim = measureTrim;
        for (int i = 0; i < n; ++i) {
            lv += dl;
            float l = mixL_[i], r = mixR_[i];
            l = lowCut_[0][1].hp(lowCut_[0][0].hp(l));
            r = lowCut_[1][1].hp(lowCut_[1][0].hp(r));
            if (any) {
                // mains hum (a 50 Hz phasor turned each sample) and its full-wave-rectified ripple
                const float hc = humC_ * humCos_ - humS_ * humSin_;
                humSin_ = humS_ * humCos_ + humC_ * humSin_;
                humCos_ = hc;
                const float s = humSin_;
                const float h = hum * (0.35f * s + (std::fabs(s) - 0.6366f));
                l += h + floorN * noiseRng_.bi();
                r += h + floorN * noiseRng_.bi();
            }
            l = dcL_.tick(l) * lv * trim;
            r = dcR_.tick(r) * lv * trim;
            peak = std::max(peak, std::max(std::fabs(l), std::fabs(r)));
            outL[pos + i] += softLimit(l);
            outR[pos + i] += softLimit(r);
        }
        tail_ = any ? 1.f : peak;
        {  // keep the hum phasor on the unit circle
            const float r = 1.f / std::sqrt(humSin_ * humSin_ + humCos_ * humCos_);
            humSin_ *= r;
            humCos_ *= r;
        }
        pos += n;
    }
    if (tail_ < 1e-6f) {
        bool any = !strings_.silent();
        for (const Card& c : cards_) any = any || c.active;
        if (!any) {
            for (auto& lp : lowCut_) { lp[0].reset(); lp[1].reset(); }
            dcL_.reset();
            dcR_.reset();
        }
    }
}

}  // namespace pnb
