// Penombre — "Friction" bowed-string engine (Instrument wrapper). See Friction.h and friction/ModalBowedString.h.
#include "Friction.h"

namespace pnb {
namespace friction {

namespace {
// Open strings: frequency, characteristic impedance (order of magnitude of real strings: sqrt(T mu)),
// inharmonicity of the open string. Stopped notes shorten the string: B grows with (f / f_open)^2.
const ModelSpec kModels[kNumModels] = {
    // violin G D A E
    {{{196.00f, 0.30f, 8e-5f}, {293.66f, 0.24f, 6e-5f}, {440.00f, 0.19f, 5e-5f}, {659.26f, 0.15f, 1.2e-4f}},
     0.325f, 1.10f, 4000.f, 1.0f, false, 5.5f, 1.0f, 1.00f, 0.55f, 0.00f, 150.f, kBodyViolin, 0.51f, 0.12f},
    // viola C G D A
    {{{130.81f, 0.42f, 9e-5f}, {196.00f, 0.33f, 7e-5f}, {293.66f, 0.26f, 6e-5f}, {440.00f, 0.21f, 8e-5f}},
     0.375f, 1.25f, 3300.f, 1.1f, false, 5.2f, 1.1f, 0.95f, 0.55f, 0.10f, 150.f, kBodyViola, 0.63f, 0.12f},
    // cello C G D A
    {{{65.41f, 1.20f, 1.2e-4f}, {98.00f, 0.90f, 1e-4f}, {146.83f, 0.70f, 8e-5f}, {220.00f, 0.55f, 7e-5f}},
     0.69f, 1.60f, 2000.f, 1.5f, false, 5.0f, 1.4f, 0.95f, 0.52f, 0.11f, 150.f, kBodyCello, 0.555f, 0.12f},
    // double bass E A D G
    {{{41.20f, 3.00f, 1.5e-4f}, {55.00f, 2.40f, 1.2e-4f}, {73.42f, 1.90f, 1e-4f}, {98.00f, 1.50f, 1e-4f}},
     1.06f, 2.00f, 1000.f, 2.2f, false, 4.6f, 2.0f, 0.90f, 0.42f, 0.10f, 100.f, kBodyBass, 0.80f, 0.12f},
    // bare string (no body): one open string tuned to every note
    {{{55.00f, 0.30f, 8e-5f}, {55.00f, 0.30f, 8e-5f}, {55.00f, 0.30f, 8e-5f}, {55.00f, 0.30f, 8e-5f}},
     0.60f, 2.20f, 2500.f, 1.0f, true, 5.5f, 1.2f, 1.00f, 0.52f, 0.10f, 150.f, kBodyNone, 0.395f, 0.12f},
};
// eta, B multiplier, T60 multiplier, loss jitter, friction scale
const MaterialSpec kMaterials[kNumMaterials] = {
    {1.2e-3f, 0.7f, 0.80f, 0.12f, 1.05f},  // gut: lossy, flexible, warm
    {5.0e-4f, 1.0f, 1.00f, 0.08f, 1.00f},  // synthetic core
    {8.0e-5f, 2.2f, 1.70f, 0.05f, 0.85f},  // steel: stiff, bright, long sustain, slipperier
};
constexpr float kBetaRef = 0.0866f;  // positionToBeta(0.5) = sqrt(0.03 * 0.25)
constexpr float kDmuRef = 0.45f;     // nominal mu_s - mu_d used to scale the force
constexpr float kPhiCentre = 0.11f;  // force number at the centre of the measured Helmholtz band (beta = kBetaRef)
constexpr float kPickupX = 0.11f;    // magnetic (velocity) pickup position / L
constexpr float kLimit = 0.8f;       // safety limiter ceiling (-1.9 dBFS, leaves room for the decimator overshoot)

inline float smoothstep01(float x) { x = clampf(x, 0.f, 1.f); return x * x * (3.f - 2.f * x); }
inline uint32_t hashMix(uint32_t h, uint32_t v) { h ^= v + 0x9E3779B9u + (h << 6) + (h >> 2); return h; }
}  // namespace

const ModelSpec& modelSpec(int m) { return kModels[std::max(0, std::min(m, kNumModels - 1))]; }
const MaterialSpec& materialSpec(int m) { return kMaterials[std::max(0, std::min(m, kNumMaterials - 1))]; }

float forceNumber(const ModelSpec& md, float force, float beta, float f0) {
    const float centre = md.fcBase - md.fcSlope * std::max(0.f, std::log2(md.fcKnee / std::max(f0, 1.f)));
    const float cal = std::pow(20.f, 2.f * (centre - 0.5f));
    return kPhiCentre * cal * std::pow(kBetaRef / clampf(beta, 0.005f, 0.5f), 0.4f) * std::pow(8.f, 2.f * (clampf(force, 0.f, 1.f) - 0.5f));
}

}  // namespace friction

// ===========================================================================
using namespace friction;

void Friction::addParams(ParamBuilder& b) {
    // Indices are checked against the Param enum (tests/engines/test_friction.cpp).
    b.setSection("Modèle");
    b.choice("model", "Modèle", {"Violon", "Alto", "Violoncelle", "Contrebasse", "Corde nue"}, 0);
    b.setSection("Archet");
    b.f("force", "Force", 0.f, 1.f, 0.5f);
    b.f("speed", "Vitesse", 0.f, 1.f, 0.5f);
    b.f("position", "Position", 0.f, 1.f, 0.5f);
    b.f("width", "Largeur", 0.f, 1.f, 0.4f);
    b.f("attack", "Attaque", 5.f, 1500.f, 80.f, 0.35f, "ms");
    b.f("release", "Relâche", 20.f, 3000.f, 250.f, 0.35f, "ms");
    b.setSection("Friction");
    b.f("rosin", "Colophane", 0.f, 1.f, 0.5f);
    b.f("thermal", "Thermique", 0.f, 1.f, 0.5f);
    b.f("grain", "Grain", 0.f, 1.f, 0.3f);
    b.setSection("Corde");
    b.choice("material", "Matériau", {"Boyau", "Synthétique", "Acier"}, 1);
    b.f("stiffness", "Raideur", 0.f, 1.f, 0.3f);
    b.f("damping", "Amorti", 0.f, 1.f, 0.4f);
    b.f("hfdamping", "Amorti aigu", 0.f, 1.f, 0.4f);
    b.i("modes", "Modes", 8, kMaxModes, 64);
    b.setSection("Corps");
    b.f("body", "Corps", 0.f, 1.f, 0.6f);
    b.f("pickup", "Micro", 0.f, 1.f, 0.f);
    b.setSection("Jeu");
    b.f("vibrato", "Vibrato", 0.f, 1.f, 0.4f);
    b.f("vibrate", "Vib. vitesse", 4.f, 8.f, 5.5f, 1.f, "Hz");
    b.f("glide", "Glissando", 0.f, 1000.f, 80.f, 0.4f, "ms");
    b.choice("mode", "Mode", {"Poly", "Mono legato"}, 0);
    b.i("voices", "Voix", 1, kMaxVoices, 6);
}

Friction::Friction() {
    p_[kModel] = 0.f; p_[kForce] = 0.5f; p_[kSpeed] = 0.5f; p_[kPosition] = 0.5f; p_[kWidth] = 0.4f;
    p_[kAttack] = 80.f; p_[kRelease] = 250.f; p_[kRosin] = 0.5f; p_[kThermal] = 0.5f; p_[kGrain] = 0.3f;
    p_[kMaterial] = 1.f; p_[kStiffness] = 0.3f; p_[kDamping] = 0.4f; p_[kHfDamping] = 0.4f; p_[kModes] = 64.f;
    p_[kBody] = 0.6f; p_[kPickup] = 0.f; p_[kVibrato] = 0.4f; p_[kVibRate] = 5.5f; p_[kGlide] = 80.f;
    p_[kMode] = 0.f; p_[kVoices] = 6.f;
}

void Friction::prepare(double sampleRate, int maxBlock) {
    fs_ = sampleRate;
    fsf_ = (float)sampleRate;
    maxBlock_ = std::max(1, maxBlock);
    uint32_t seed = 0xF41C7u;
    const float cr = fsf_ / (float)kSub;
    for (int i = 0; i < kMaxVoices; ++i) {
        Voice& v = voices_[i];
        v.s.prepare(fsf_);
        v.s.setPickup(kPickupX);
        seed = seed * 1664525u + 1013904223u;
        v.rng.seed(seed ^ 0x5bd1e995u);
        v.nF.setup(0.7f, cr);
        v.nV.setup(0.9f, cr);
        v.nP.setup(0.3f, cr);
        v.nVib.setup(0.8f, cr);
    }
    body_.prepare(fsf_);
    bodyIn_.assign((size_t)maxBlock_, 0.f);
    pickIn_.assign((size_t)maxBlock_, 0.f);
    mixL_.assign((size_t)maxBlock_, 0.f);
    mixR_.assign((size_t)maxBlock_, 0.f);
    pkA_ = 1.f - std::exp(-kTwoPi * std::min(7000.f, 0.4f * fsf_) / fsf_);
    limRel_ = std::exp(-1.f / (0.15f * fsf_));
    dcL_.prepare(fsf_, 8.f);
    dcR_.prepare(fsf_, 8.f);
    prepared_ = true;
    reset();
}

void Friction::reset() {
    for (auto& v : voices_) {
        if (prepared_) v.s.reset();
        v.active = v.gate = false;
        v.stage = 0;
        v.fm = v.speed = 0.f;
        v.pendStroke = false;
        v.stealState = 0;
        v.stealGain = 1.f;
        v.level = v.quiet = 0.f;
        v.rampInit = false;
        v.curV = v.curF = v.curG = v.curPG = 0.f;
        v.nzLp = v.nzHp = 0.f;
        v.designKey = 0;
    }
    alloc_ = VoiceAllocator<kMaxVoices>();
    stackN_ = 0;
    body_.reset();
    pkLp1_ = pkLp2_ = 0.f;
    limEnv_ = 0.f;
    dcL_.reset();
    dcR_.reset();
    tail_ = 100.f;
    outLevel_ = 0.f;
    sForce_ = p_[kForce]; sSpeed_ = p_[kSpeed]; sPos_ = p_[kPosition]; sWidth_ = p_[kWidth];
    sRosin_ = p_[kRosin]; sThermal_ = p_[kThermal]; sGrain_ = p_[kGrain]; sStiff_ = p_[kStiffness];
    sDamp_ = p_[kDamping]; sHf_ = p_[kHfDamping]; sBody_ = p_[kBody]; sPick_ = p_[kPickup];
}

void Friction::setParams(const float* p) {
    for (int i = 0; i < kNumParams; ++i) p_[i] = p[i];
    model_ = std::max(0, std::min((int)(p_[kModel] + 0.5f), kNumModels - 1));
    material_ = std::max(0, std::min((int)(p_[kMaterial] + 0.5f), kNumMaterials - 1));
    modes_ = std::max(8, std::min((int)(p_[kModes] + 0.5f), kMaxModes));
    maxVoices_ = std::max(1, std::min((int)(p_[kVoices] + 0.5f), kMaxVoices));
    const bool mono = p_[kMode] >= 0.5f;
    if (mono != mono_) {
        mono_ = mono;
        allNotesOff(false);
    }
}

// ---------------------------------------------------------------------------
float Friction::voiceLevel(int i) const {
    const Voice& v = voices_[i];
    return v.active ? v.s.level() * std::max(v.curG, 1e-4f) : 0.f;
}

int Friction::activeVoices() const {
    int n = 0;
    for (const auto& v : voices_) n += v.active ? 1 : 0;
    return n;
}

bool Friction::isSilent() const {
    for (const auto& v : voices_) if (v.active) return false;
    return tail_ > 3.f || (tail_ > 0.3f && outLevel_ < 2e-7f);
}

int Friction::stringFor(int model, float f0) {
    const ModelSpec& md = modelSpec(model);
    int s = 0;
    for (int i = 1; i < kStrings; ++i) if (f0 >= md.str[i].f * 0.999f) s = i;
    return s;
}

uint32_t Friction::designKey() const {
    uint32_t h = 0x811C9DC5u;
    h = hashMix(h, (uint32_t)model_);
    h = hashMix(h, (uint32_t)material_);
    h = hashMix(h, (uint32_t)modes_);
    h = hashMix(h, (uint32_t)std::lround(sStiff_ * 200.f));
    h = hashMix(h, (uint32_t)std::lround(sDamp_ * 200.f));
    h = hashMix(h, (uint32_t)std::lround(sHf_ * 200.f));
    h = hashMix(h, (uint32_t)std::lround(fsf_));
    return h | 1u;
}

friction::StringDesign Friction::stringDesignFor(int model, int material, int str, float f0, float stiffness,
                                                 float damping, float hfDamping, int modes, float fs) {
    const ModelSpec& md = modelSpec(model);
    const MaterialSpec& mat = materialSpec(material);
    const OpenString& os = md.str[std::max(0, std::min(str, kStrings - 1))];
    StringDesign d;
    d.f0 = f0;
    d.Z0 = os.z0;
    const float stop = md.tuned ? 1.f : clampf(f0 / os.f, 1.f, 8.f);  // stopped length L_open / L
    d.B = os.B * mat.Bmul * std::pow(10.f, 2.f * (clampf(stiffness, 0.f, 1.f) - 0.3f)) * stop * stop;
    d.t60Lo = std::min(md.t60 * mat.t60mul * std::pow(0.06f, clampf(damping, 0.f, 1.f) - 0.4f) * std::pow(220.f / f0, 0.4f), 12.f);
    d.t60Hi = d.t60Lo * 0.5f * std::pow(0.08f, clampf(hfDamping, 0.f, 1.f));
    d.fHi = md.fHi;
    d.eta = mat.eta;
    d.jitter = mat.jitter;
    d.seed = 0x1234u + 77u * (uint32_t)str;
    d.maxModes = modes;
    d.fMax = 0.25f * fs;  // Nyquist / 2 of the internal rate (host Nyquist when running 2x)
    d.torsion = md.torsion;
    d.torsionRho = 0.3f;
    d.torsionQ = 45.f;
    return d;
}

friction::FrictionDesign Friction::frictionDesignFor(int material, float rosin, float thermal, float Z0) {
    const MaterialSpec& mat = materialSpec(material);
    const float col = clampf(rosin, 0.f, 1.f);
    FrictionDesign f;
    f.muS = (0.55f + 0.45f * col) * mat.muMul;
    f.muD = (0.30f + 0.10f * col) * mat.muMul;
    f.v0 = 0.22f - 0.12f * col;
    f.eps = 1e-4f;
    f.soften = 0.6f * clampf(thermal, 0.f, 1.f);
    f.tauFast = 7e-4f;
    f.tauSlow = 0.25f;
    f.slowShare = 0.4f;
    f.pRef = 0.35f * Z0;
    return f;
}

float Friction::widthFor(int model, int str, float f0, float width) {
    const ModelSpec& md = modelSpec(model);
    const OpenString& os = md.str[std::max(0, std::min(str, kStrings - 1))];
    const float len = md.tuned ? md.length : md.length * clampf(os.f / f0, 0.05f, 1.f);
    return md.width * widthMetres(width) / len;
}

void Friction::designString(Voice& v, float f0, bool keepState) {
    StringDesign d = stringDesignFor(model_, material_, v.str, f0, sStiff_, sDamp_, sHf_, modes_, fsf_);
    d.seed += 1009u * (uint32_t)(&v - voices_);
    if (!keepState) v.s.reset();
    v.s.design(d);
    v.designKey = designKey_;
}

friction::FrictionDesign Friction::frictionDesign(const Voice& v) const {
    return frictionDesignFor(material_, sRosin_, sThermal_, v.s.stringDesign().Z0);
}

// ---------------------------------------------------------------------------
void Friction::startStroke(Voice& v, float vel, bool bowChange) {
    const float A = std::max(p_[kAttack] * 0.001f, 0.012f) * modelSpec(model_).speak;
    if (bowChange && (v.stage == 1 || v.stage == 2)) {
        v.prevSpeed = v.speed;
        v.dir = v.speed >= 0.f ? -1 : 1;
        v.bcDur = clampf(0.3f * A, 0.02f, 0.08f);
    } else {
        v.prevSpeed = 0.f;
        v.bcDur = 0.f;
        v.dir = v.stage == 0 ? 1 : -v.dir;  // fresh note: down-bow; re-bowing a ringing string: alternate
        v.speed = 0.f;
        v.fm = 0.f;
    }
    v.stage = 1;
    v.t = 0.f;
    v.pendStroke = false;
    v.compG = -1.f;
    v.vel = vel;
    v.velSpeed = 0.3f + 0.7f * std::pow(vel, 1.2f);
    // accent ("bite"): extra force at the start of the stroke, stronger for loud notes
    v.bite = (0.1f + 0.8f * vel * vel) * (bowChange ? 0.5f : 1.f);
    v.biteTau = clampf(0.03f + 0.15f * A, 0.03f, 0.25f);
}

void Friction::startNote(int vi, float note, float vel, bool fresh) {
    Voice& v = voices_[vi];
    v.active = true;
    v.gate = true;
    v.note = note;
    v.vel = vel;
    v.pitchCur = v.pitchFrom = v.pitchTo = note;
    v.glideT = 1.f;
    v.glideDur = 0.f;
    v.stealState = 0;
    v.stealGain = 1.f;
    const float f0 = clampf(midiToHz(note), 20.f, 0.2f * fsf_);
    if (fresh) {
        v.stage = 0;
        v.fm = v.speed = 0.f;
        v.str = stringFor(model_, f0);
        v.s.reset();
        const int k = std::max(0, std::min(127, (int)std::lround(note)));
        v.ear = learned_[k];
        designString(v, f0 * std::exp2(v.ear / 1200.f), false);
        v.earSeen = v.s.slipCount();
        v.rampInit = false;
        v.compG = -1.f;
        v.level = v.quiet = 0.f;
        v.nzLp = v.nzHp = 0.f;
        v.calF0 = -1.f;
        v.frictionKey = 0;
        v.dying = false;
        v.nF.reset(); v.nV.reset(); v.nP.reset(); v.nVib.reset();
    }
    Rng& r = v.rng;
    v.vibPhase = kTwoPi * r.uni();
    v.vibT = 0.f;
    v.vibRateVar = 1.f + 0.04f * r.bi();
    v.pendStroke = true;
    v.pendDelay = 0.004f * r.uni();
    v.pendVel = vel;
    v.pendBowChange = false;
}

void Friction::restrike(Voice& v, float note, float vel, bool legato) {
    v.gate = true;
    v.pitchFrom = v.pitchCur;
    v.pitchTo = note;
    v.glideT = 0.f;
    const float minGlide = 0.012f;
    v.glideDur = legato ? std::max(p_[kGlide] * 0.001f, minGlide) : (std::fabs(note - v.pitchCur) > 0.01f ? minGlide : 0.f);
    v.note = note;
    v.stealState = 0;
    v.stealGain = 1.f;
    // a string change when the new note lies below the current open string
    const float f0 = midiToHz(note);
    if (f0 < modelSpec(model_).str[v.str].f * 0.999f) {
        v.str = stringFor(model_, f0);
        v.designKey = 0;
    }
    if (legato) {
        if (v.stage == 0 || v.stage == 3) {
            v.pendStroke = true; v.pendDelay = 0.f; v.pendVel = vel; v.pendBowChange = false;
        }
        v.vibT = std::min(v.vibT, 0.15f);
    } else {
        const bool bowOn = v.stage == 1 || v.stage == 2;
        if (std::fabs(note - v.pitchFrom) > 0.01f) v.vibT = 0.f;
        v.pendStroke = true;
        v.pendBowChange = bowOn;
        v.pendVel = vel;
        v.pendDelay = 0.f;
        v.vel = vel;
    }
}

void Friction::releaseVoice(Voice& v) {
    v.gate = false;
    if (v.pendStroke) {
        v.pendStroke = false;
        if (v.stage == 0) { v.active = false; return; }
    }
    if (v.stage == 1) {
        // the hand remembers where this note ended up (intonation learnt while bowing)
        if (v.t > 0.25f) {
            const int k = std::max(0, std::min(127, (int)std::lround(v.pitchTo)));
            learned_[k] = v.ear;
        }
        v.stage = 2;
        v.tRel = 0.f;
        v.relSpeed0 = v.speed;
    }
}

void Friction::noteOn(float note, float velocity) {
    if (!prepared_) return;
    velocity = clampf(velocity, 0.f, 1.f);
    if (mono_) {
        int j = 0;
        for (int i = 0; i < stackN_; ++i) if (stack_[i] != note) stack_[j++] = stack_[i];
        stackN_ = j;
        if (stackN_ >= 16) { for (int i = 1; i < 16; ++i) stack_[i - 1] = stack_[i]; stackN_ = 15; }
        stack_[stackN_++] = note;
        Voice& v = voices_[0];
        if (v.active && v.gate) restrike(v, note, velocity, true);   // legato: finger slide, the bow continues
        else if (v.active) restrike(v, note, velocity, false);       // re-bow the ringing string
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
        restrike(v, note, velocity, false);  // same note again: bow change
    } else if (voiceLevel(vi) < 1e-5f) {
        startNote(vi, note, velocity, true);
    } else {
        v.stealState = 1;  // short fade-out, then the new note on a fresh string
        v.pendNote = note;
        v.pendNoteVel = velocity;
        v.gate = true;
    }
}

void Friction::noteOff(float note) {
    if (!prepared_) return;
    if (mono_) {
        int j = 0;
        for (int i = 0; i < stackN_; ++i) if (stack_[i] != note) stack_[j++] = stack_[i];
        const bool wasTop = stackN_ > 0 && stack_[stackN_ - 1] == note;
        stackN_ = j;
        Voice& v = voices_[0];
        if (!v.active) return;
        if (stackN_ > 0) {
            if (wasTop || std::fabs(v.note - note) < 1e-4f) restrike(v, stack_[stackN_ - 1], v.vel, true);
        } else {
            releaseVoice(v);
        }
        return;
    }
    const int vi = alloc_.release(note);
    if (vi < 0) return;
    Voice& v = voices_[vi];
    if (v.stealState == 1 && std::fabs(v.pendNote - note) < 1e-4f) {
        v.gate = false;  // released before the steal completed: start, then release at once
        return;
    }
    if (std::fabs(v.note - note) < 1e-4f) releaseVoice(v);
}

void Friction::allNotesOff(bool hard) {
    stackN_ = 0;
    alloc_.releaseAll();
    for (auto& v : voices_) {
        if (hard) {
            v.active = v.gate = false;
            v.stealState = 0;
            v.pendStroke = false;
            v.stage = 0;
            v.fm = v.speed = 0.f;
            v.level = 0.f;
            if (prepared_) v.s.reset();
        } else if (v.active) {
            if (v.stealState == 1) v.stealState = 0;
            releaseVoice(v);
        }
    }
    if (hard) {
        body_.reset();
        pkLp1_ = pkLp2_ = 0.f;
    }
}

// ---------------------------------------------------------------------------
void Friction::earUpdate(Voice& v, float fTarget) {
    // The player's ear: the stick-slip period is measured from the slip onsets (sub-sample accurate) and the
    // finger slowly corrects the pitch (stiffness sharpening, bow-force flattening). Only Helmholtz-like periods
    // are trusted; attacks, bow changes and raucous strokes leave the hand where it is.
    const unsigned cnt = v.s.slipCount();
    unsigned fresh = cnt - v.earSeen;
    v.earSeen = cnt;
    if (v.stage != 1 || v.fm < 0.5f || std::fabs(v.speed) < 0.6f || fresh == 0) return;
    fresh = std::min(fresh, (unsigned)(ModalBowedString::kSlipRing - 1));
    const float P = fsf_ / fTarget;
    float sum = 0.f;
    int k = 0;
    for (unsigned i = 0; i < fresh; ++i) {
        const float iv = v.s.slipInterval((int)i);
        if (iv <= 0.f || std::fabs(iv / P - 1.f) > 0.05f) continue;
        sum += 1731.234f * fastLog(P / iv);  // cents (positive: sharp)
        ++k;
    }
    if (k == 0) return;
    const float err = clampf(sum / (float)k, -50.f, 50.f);
    const float dt = (float)fresh * P / fsf_;
    v.ear = clampf(v.ear - err * (1.f - std::exp(-dt / 0.12f)), -60.f, 60.f);
}

void Friction::control(Voice& v, float dt, float& targV, float& targF, float& targG, float& targPG) {
    const ModelSpec& md = modelSpec(model_);
    // a real bow cannot reach its speed in less than ~12 ms (beyond ~50 m/s^2 no attack reaches Helmholtz motion)
    const float A = std::max(p_[kAttack] * 0.001f, 0.012f) * md.speak;
    const float R = std::max(p_[kRelease] * 0.001f, 0.02f);

    // ---- bow stroke envelope (speed and force)
    if (v.stage == 1) {
        v.t += dt;
        const float x = v.t / A;
        const float e = x < 1.f ? x * (2.f - x) : 1.f;  // constant acceleration easing into the sustain speed
        float sp = (float)v.dir * e;
        const bool changing = v.bcDur > 0.f && v.t < v.bcDur;
        if (changing) {
            const float r = 1.f - v.t / v.bcDur;
            sp += v.prevSpeed * r * r;
        }
        v.speed = sp;
        const float tf = clampf(0.2f * A, 0.003f, 0.03f);
        float target = 1.f + v.bite * std::exp(-v.t / v.biteTau);
        if (changing) target *= 1.f - 0.15f * std::sin(kPi * v.t / v.bcDur);
        v.fm += (target - v.fm) * (1.f - std::exp(-dt / tf));
    } else if (v.stage == 2) {
        v.tRel += dt;
        v.speed = v.relSpeed0 * std::exp(-v.tRel / (0.8f * R));
        v.fm *= std::exp(-dt / (0.3f * R));
        if (v.fm < 0.01f) { v.fm = 0.f; v.stage = 3; }
    } else {
        v.fm = 0.f;
        v.speed = 0.f;
    }

    // ---- humanisation: slow wander of force, speed and contact point
    const float nF = v.nF.tick(v.rng), nV = v.nV.tick(v.rng), nP = v.nP.tick(v.rng);

    // ---- left hand: glide + vibrato (mostly below the note) + intonation
    v.vibT += dt;
    const float venv = smoothstep01((v.vibT - 0.25f) / 0.45f);
    const float rate = clampf(p_[kVibRate], 3.f, 9.f) * v.vibRateVar * (1.f + 0.04f * v.nVib.tick(v.rng));
    v.vibPhase += kTwoPi * rate * dt;
    if (v.vibPhase > kTwoPi) v.vibPhase -= kTwoPi;
    const float depth = 36.f * clampf(p_[kVibrato], 0.f, 1.f);
    const float vibC = depth * venv * (0.5f * std::sin(v.vibPhase) - 0.2f);
    const float fT = clampf(midiToHz(v.pitchCur + 0.01f * vibC), 20.f, 0.2f * fsf_);
    earUpdate(v, fT);
    const float f0 = fT * std::exp2(v.ear * (1.f / 1200.f));

    // ---- string: (re)design when the string settings changed, else a fast retune
    if (v.designKey != designKey_) designString(v, f0, true);
    else v.s.setPitch(f0);
    const OpenString& os = md.str[v.str];
    const float beta = positionToBeta(sPos_) * (1.f + 0.025f * nP);
    v.s.setBow(beta, widthFor(model_, v.str, f0, sWidth_));
    if (v.frictionKey != frictionKey_) {
        v.s.setFriction(frictionDesign(v));
        v.frictionKey = frictionKey_;
    }

    // ---- bow speed and force (velocity: faster, slightly heavier bow; the force follows the speed so that the
    // stroke stays in the same Schelleng regime)
    const float vel = v.vel;
    const float vParam = vParam_;
    const float vs = vParam * v.velSpeed * (1.f + 0.03f * nV);
    targV = vs * v.speed;
    const float Y = std::max(v.s.admittance(), 1e-6f);
    if (std::fabs(fT - v.calF0) > 0.03f * v.calF0) {  // pitch-dependent force calibration (cached)
        v.calF0 = fT;
        v.calPhi = forceNumber(md, 0.5f, kBetaRef, fT);
    }
    const float phi = v.calPhi * forceScale_ * std::pow(kBetaRef / beta, 0.4f) * (0.85f + 0.3f * vel) * (1.f + 0.05f * nF);
    targF = std::max(0.f, v.fm * phi * vs / (Y * kDmuRef * beta));

    // ---- output gain: partial compensation of the v / beta amplitude law and of the string impedance; frozen
    // once the bow leaves so a ringing string does not follow later parameter moves
    // raucous strokes stay louder than the Helmholtz centre, but not by the +12 dB of the raw string
    const float comp = std::pow(beta / kBetaRef, 0.9f) * std::pow(0.164f / vParam, 0.65f) * forceComp_;
    const float liveG = md.gain * comp * std::pow(0.25f / os.z0, 0.85f);
    const float livePG = md.pickGain * comp;
    if (v.stage == 1 || v.compG < 0.f) {
        v.compG = liveG;
        v.compPG = livePG;
    } else {
        const float a = clampf(v.fm, 0.f, 1.f) * (1.f - std::exp(-dt / 0.02f));
        v.compG += a * (liveG - v.compG);
        v.compPG += a * (livePG - v.compPG);
    }
    targG = v.compG;
    targPG = v.compPG;
}

void Friction::renderVoice(Voice& v, int n, bool usePick) {
    float vb[kSub], fb[kSub], nz[kSub], br[kSub], pk[kSub];
    const float fs = fsf_;
    const float aLp = 1.f - std::exp(-kTwoPi * std::min(5000.f, 0.4f * fs) / fs);
    const float aHp = 1.f - std::exp(-kTwoPi * 300.f / fs);
    // band-limited rosin noise, normalised to a unit deviation at 48 kHz-like bandwidths
    const float sigma = 0.08f * clampf(sGrain_, 0.f, 1.f) * std::sqrt((2.f - aLp) / aLp) * 0.577f * 3.f;
    int off = 0;
    while (off < n) {
        const int m = std::min(kSub, n - off);
        const float dt = (float)m / fs;
        // glide
        if (v.glideT < 1.f && v.glideDur > 0.f) {
            v.glideT = std::min(1.f, v.glideT + dt / v.glideDur);
            v.pitchCur = v.pitchFrom + (v.pitchTo - v.pitchFrom) * smoothstep01(v.glideT);
        } else {
            v.pitchCur = v.pitchTo;
            v.glideT = 1.f;
        }
        float gEnd = v.stealGain;
        if (v.stealState == 1) gEnd = std::max(0.f, v.stealGain - dt / 0.010f);
        if (v.pendStroke) {
            v.pendDelay -= dt;
            if (v.pendDelay <= 0.f) startStroke(v, v.pendVel, v.pendBowChange);
        }
        float tV, tF, tG, tPG;
        control(v, dt, tV, tF, tG, tPG);
        const float gOut = v.dying ? 0.f : gEnd;
        tG *= gOut;
        tPG *= gOut;
        if (!v.rampInit) {
            v.curV = tV; v.curF = tF; v.curG = tG; v.curPG = tPG;
            v.rampInit = true;
        }
        const float inv = 1.f / (float)m;
        const float dV = (tV - v.curV) * inv, dF = (tF - v.curF) * inv;
        const float dG = (tG - v.curG) * inv, dPG = (tPG - v.curPG) * inv;
        float cV = v.curV, cF = v.curF;
        float lp = v.nzLp, hp = v.nzHp;
        Rng& r = v.rng;
        for (int j = 0; j < m; ++j) {
            cV += dV;
            cF += dF;
            vb[j] = cV;
            fb[j] = cF;
            lp += aLp * (r.bi() - lp);
            hp += aHp * (lp - hp);
            nz[j] = clampf(sigma * (lp - hp), -0.5f, 0.5f);
        }
        v.nzLp = flushDenorm(lp);
        v.nzHp = flushDenorm(hp);
        v.s.process(vb, fb, nz, br, usePick ? pk : nullptr, m);
        if (!usePick) std::fill(pk, pk + m, 0.f);
        float cG = v.curG, cPG = v.curPG;
        float* bin = bodyIn_.data() + off;
        float* pin = pickIn_.data() + off;
        for (int j = 0; j < m; ++j) {
            cG += dG;
            cPG += dPG;
            bin[j] += br[j] * cG;
            pin[j] += pk[j] * cPG;
        }
        v.curV = cV; v.curF = cF; v.curG = cG; v.curPG = cPG;
        // safety: never let a pathological state propagate
        if (!v.s.finite()) {
            v.s.reset();
            v.active = false;
            v.stage = 0;
            v.fm = v.speed = 0.f;
            for (int j = 0; j < m; ++j) { bin[j] = 0.f; pin[j] = 0.f; }
            return;
        }
        v.level = v.s.level() * std::max(v.curG, 1e-4f);
        if (v.stage == 3 && !v.pendStroke) {
            if (v.dying) {
                v.active = false;  // the gain reached 0 over the previous sub-block: no step into the body
                v.stage = 0;
                v.dying = false;
            } else if (v.level < 1e-5f) {
                v.quiet += dt;
                if (v.quiet > 0.05f) v.dying = true;
            } else {
                v.quiet = 0.f;
            }
        } else {
            v.quiet = 0.f;
            v.dying = false;
        }
        v.stealGain = gEnd;
        off += m;
        if (v.stealState == 1 && gEnd <= 0.f) {
            const int vi = (int)(&v - voices_);
            const bool gate = v.gate;
            v.active = false;
            v.stage = 0;
            startNote(vi, v.pendNote, v.pendNoteVel, true);
            if (!gate) releaseVoice(v);
            continue;
        }
        if (!v.active) break;
    }
}

void Friction::process(float* outL, float* outR, int numSamples) {
    if (!prepared_ || numSamples <= 0) return;
    if (numSamples > maxBlock_) {
        for (int off = 0; off < numSamples; off += maxBlock_)
            process(outL + off, outR + off, std::min(maxBlock_, numSamples - off));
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
    sForce_ += a * (p_[kForce] - sForce_);
    sSpeed_ += a * (p_[kSpeed] - sSpeed_);
    sPos_ += a * (p_[kPosition] - sPos_);
    sWidth_ += a * (p_[kWidth] - sWidth_);
    sRosin_ += a * (p_[kRosin] - sRosin_);
    sThermal_ += a * (p_[kThermal] - sThermal_);
    sGrain_ += a * (p_[kGrain] - sGrain_);
    sStiff_ += a * (p_[kStiffness] - sStiff_);
    sDamp_ += a * (p_[kDamping] - sDamp_);
    sHf_ += a * (p_[kHfDamping] - sHf_);
    sBody_ += a * (p_[kBody] - sBody_);
    sPick_ += a * (p_[kPickup] - sPick_);
    body_.design(modelSpec(model_).body, sBody_);
    designKey_ = designKey();
    {
        uint32_t h = 0x9E3779B9u;
        h = hashMix(h, (uint32_t)material_);
        h = hashMix(h, (uint32_t)std::lround(sRosin_ * 500.f));
        h = hashMix(h, (uint32_t)std::lround(sThermal_ * 500.f));
        frictionKey_ = h | 1u;
    }
    vParam_ = speedToVelocity(sSpeed_) * modelSpec(model_).speed;
    forceScale_ = std::pow(8.f, 2.f * (clampf(sForce_, 0.f, 1.f) - 0.5f));
    forceComp_ = forceScale_ > 1.f ? std::pow(forceScale_, -0.35f) : 1.f;
    const bool usePick = sPick_ > 1e-3f || p_[kPickup] > 0.f;

    std::fill(bodyIn_.begin(), bodyIn_.begin() + n, 0.f);
    std::fill(pickIn_.begin(), pickIn_.begin() + n, 0.f);
    for (auto& v : voices_) if (v.active) renderVoice(v, n, usePick);

    std::fill(mixL_.begin(), mixL_.begin() + n, 0.f);
    std::fill(mixR_.begin(), mixR_.begin() + n, 0.f);
    body_.process(bodyIn_.data(), mixL_.data(), mixR_.data(), n);
    const float pm = clampf(sPick_, 0.f, 1.f);
    const float gb = std::cos(0.5f * kPi * pm), gp = std::sin(0.5f * kPi * pm);
    float peak = 0.f;
    for (int j = 0; j < n; ++j) {
        pkLp1_ += pkA_ * (pickIn_[(size_t)j] - pkLp1_);
        pkLp2_ += pkA_ * (pkLp1_ - pkLp2_);
        float l = gb * mixL_[(size_t)j] + gp * pkLp2_;
        float r = gb * mixR_[(size_t)j] + gp * pkLp2_;
        // safety peak limiter (never reached in normal playing: extreme Force / Position / Vitesse combinations),
        // before the DC blocker so that limiting an asymmetric (raucous) waveform leaves no offset
        const float x = std::max(std::fabs(l), std::fabs(r));
        limEnv_ = x > limEnv_ ? x : limEnv_ * limRel_;
        if (limEnv_ > kLimit) {
            const float g = kLimit / limEnv_;
            l *= g;
            r *= g;
        }
        l = dcL_.tick(l);
        r = dcR_.tick(r);
        outL[j] += l;
        outR[j] += r;
        peak = std::max(peak, std::max(std::fabs(l), std::fabs(r)));
    }
    pkLp1_ = flushDenorm(pkLp1_);
    pkLp2_ = flushDenorm(pkLp2_);
    limEnv_ = flushDenorm(limEnv_);
    outLevel_ = std::max(peak, outLevel_ * 0.95f);
    if (anyActive) tail_ = 0.f; else tail_ += (float)n / fsf_;
}

}  // namespace pnb
