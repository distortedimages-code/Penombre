// Penombre — "Lames" (Mallets) engine (Instrument wrapper). See Lames.h, lames/*.h and docs/lames/README.md.
#include "Lames.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "Macros.h"

namespace pnb {

using namespace lames;

namespace {
constexpr float kLimit = 0.8f;        // safety limiter ceiling (-1.9 dBFS)
constexpr float kOutCal = 1.0f;       // global output calibration
constexpr float kNoiseCal = 0.01f;    // contact noise level relative to the note
constexpr float kFade = 0.008f;       // fade of a stolen voice (s)
// vibraphone discs: a closed disc leaves this much of the coupling (the disc is a little smaller than the tube), and
// lowers the tube by this much (the narrowed mouth adds to the end correction: an estimate)
constexpr float kDiscMin = 0.15f;
constexpr float kDiscDetune = -0.35f;  // semitones

inline uint32_t noteSeed(float note) { return (uint32_t)(std::lround(note * 16.f) + 4096) * 2654435761u; }
/// The tube's radiation load relative to the bar's own losses: smaller in the treble, where the wood's internal
/// friction (proportional to frequency) dominates the fundamental's decay.
inline float tubeLoadOf(const ModelSpec& S, float f1) {
    return S.tubeLoad * std::min(1.f, std::pow(S.fRef / std::max(f1, 20.f), 0.4f));
}
inline bool accidental(float key) {
    const int pc = (((int)std::lround(key)) % 12 + 12) % 12;
    return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
}
}  // namespace

float Lames::measureTrim = 1.f;

void Lames::addParams(ParamBuilder& b) {
    // Indices are checked against the Param enum (tests/engines/lames/test_lames.cpp).
    std::vector<std::string> models;
    for (int m = 0; m < kNumModels; ++m) models.push_back(modelSpec(m).name);
    std::vector<std::string> modelsB = {"Auto"};
    for (int m = 0; m < kNumModels; ++m) modelsB.push_back(modelSpec(m).name);
    b.setSection("Model");
    b.choice("model", "Model", models, kMarimba);
    b.choice("modelb", "Model B", modelsB, 0);
    b.f("blend", "Blend", 0.f, 1.f, 0.f);
    b.choice("blendmode", "Blend type", {"Parallel", "Morph"}, 0);
    b.i("octave", "Octave", -2, 3, 0);
    b.setSection("Mallet");
    b.choice("exciter", "Mallet", {"Auto", "Brass", "Plastic", "Rubber", "Yarn", "Felt", "Wood", "Finger", "Thumb", "Pin"}, 0);
    b.f("hardness", "Hardness", 0.f, 1.f, 0.5f);
    b.f("position", "Strike point", 0.f, 1.f, 0.3f);
    b.f("dynamics", "Dynamics", 0.f, 1.f, 0.5f);
    b.f("roll", "Roll", 0.f, 1.f, 0.f);
    b.setSection("Bar");
    b.f("shape", "Shape", -1.f, 1.f, 0.f);
    b.f("decay", "Sustain", 0.f, 1.f, 0.5f);
    b.f("hfdamp", "HF damping", 0.f, 1.f, 0.5f);
    b.f("detune", "Detune", 0.f, 1.f, 0.f);
    b.f("beat", "Beat", 0.f, 1.f, 0.5f);
    b.f("nonlin", "Coupling", 0.f, 1.f, 0.5f);
    b.i("modes", "Modes", 8, kMaxSet, 28);
    b.setSection("Damper");
    b.f("damper", "Damper", 0.f, 1.f, 0.3f);
    b.f("pedal", "Pedal", 0.f, 1.f, 0.f);
    b.setSection("Body");
    b.f("body", "Body", 0.f, 1.f, 0.5f);
    b.f("resonator", "Resonator", 0.f, 1.f, 0.5f);
    b.f("resotune", "Reso tuning", -12.f, 12.f, 0.f, 1.f, "st");
    b.f("buzz", "Buzz", 0.f, 1.f, 0.3f);
    b.f("mech", "Mechanics", 0.f, 1.f, 0.3f);
    b.f("sympathy", "Sympathy", 0.f, 1.f, 0.3f);
    b.setSection("Motor");
    b.choice("motor", "Motor", {"Off", "On"}, 0);
    b.f("motorspeed", "Motor speed", 0.5f, 12.f, 4.5f, 0.6f, "Hz");
    b.setSection("Space");
    b.f("width", "Width", 0.f, 1.f, 0.6f);
    b.f("proximity", "Proximity", 0.f, 1.f, 0.5f);
    b.f("level", "Level", -24.f, 12.f, 0.f, 1.f, "dB");
    b.setSection("Play");
    b.i("voices", "Polyphony", 1, kMaxVoices, 10);
    Organic::addParams(b, 50.f, 30.f);
    // First layer (docs/MOTEURS_V2.md). "m_strike" keeps its id and depths (scenes and tests use it).
    static const LayerItem kLayer[8] = {
        {"model", nullptr, {}},
        {"m_strike", "Mallet", {{"hardness", 0.4f}, {"dynamics", 0.1f}, {"proximity", 0.15f}}},
        {"position", nullptr, {}},
        {"m_ring", "Sustain", {{"decay", 0.4f}, {"hfdamp", -0.3f}, {"damper", -0.35f}, {"pedal", 0.5f}, {"sympathy", 0.2f}}},
        {"m_body", "Resonators", {{"resonator", 0.45f}, {"body", 0.4f}, {"mech", 0.25f}}},
        {"m_motion", "Motion", {{"motorspeed", 0.45f}, {"beat", 0.3f}, {"life", 0.3f}}},
        {"m_char", "Character", {{"wear", 0.4f}, {"buzz", 0.45f}, {"detune", 0.2f}, {"nonlin", 0.3f}, {"shape", 0.15f}}},
        {"m_space", "Space", {{"width", 0.4f}, {"proximity", -0.35f}}},
    };
    addLayer(b, kLayer);
}

Lames::Lames() {
    p_[kModel] = (float)kMarimba; p_[kModelB] = 0.f; p_[kBlend] = 0.f; p_[kBlendMode] = 0.f; p_[kOctave] = 0.f;
    p_[kExciter] = 0.f; p_[kHardness] = 0.5f; p_[kPosition] = 0.3f; p_[kDynamics] = 0.5f; p_[kRoll] = 0.f;
    p_[kShape] = 0.f; p_[kDecay] = 0.5f; p_[kHfDamp] = 0.5f; p_[kDetune] = 0.f; p_[kBeat] = 0.5f; p_[kNonlin] = 0.5f;
    p_[kModes] = 28.f; p_[kDamper] = 0.3f; p_[kPedal] = 0.f;
    p_[kBody] = 0.5f; p_[kResonator] = 0.5f; p_[kResoTune] = 0.f; p_[kBuzz] = 0.3f; p_[kMech] = 0.3f; p_[kSympathy] = 0.3f;
    p_[kMotor] = 0.f; p_[kMotorSpeed] = 4.5f; p_[kWidth] = 0.6f; p_[kProximity] = 0.5f; p_[kLevel] = 0.f; p_[kVoices] = 10.f;
    p_[kLife] = 50.f; p_[kWear] = 30.f;
    organic_.setInstrument(seed_);
    organic_.setParams(p_[kLife], p_[kWear]);
}

void Lames::setInstanceSeed(uint32_t seed) {
    seed_ = seed;
    organic_.setInstrument(seed);
    rowPhase_ = 0.4f + 0.8f * (float)((seed * 2654435761u) >> 8) * (1.f / 16777216.f);
    if (prepared_) {
        motorDrift_.prepare(fs_, 0.08f, seed ^ 0x307Bu);
        tempDrift_.prepare(fs_, 0.01f, seed ^ 0x7E3Bu);
    }
}

void Lames::prepare(double sampleRate, int maxBlock) {
    fs_ = (float)sampleRate;
    const int mb = std::max(1, maxBlock);
    for (auto& v : pool_) v.prepare(fs_);
    shared_[0].prepare(fs_);
    shared_[1].prepare(fs_);
    shared_[0].setModel(model_);
    shared_[1].setModel(resolvedModelB());
    mixL_.assign((size_t)mb, 0.f);
    mixR_.assign((size_t)mb, 0.f);
    force_.assign((size_t)kMaxBlock, 0.f);
    vol_.assign((size_t)kMaxBlock, 0.f);
    dcL_.prepare(fs_, 6.f);
    dcR_.prepare(fs_, 6.f);
    limRel_ = std::exp(-1.f / (0.15f * fs_));
    motorDrift_.prepare(fs_, 0.08f, seed_ ^ 0x307Bu);
    tempDrift_.prepare(fs_, 0.01f, seed_ ^ 0x7E3Bu);
    prepared_ = true;
    reset();
}

void Lames::reset() {
    for (auto& v : pool_) v.reset();
    for (int i = 0; i < kMaxVoices; ++i) {
        slot_[i] = Slot{};
        slot_[i].phys = i;
    }
    alloc_ = VoiceAllocator<kMaxVoices>();
    shared_[0].reset();
    shared_[1].reset();
    dcL_.reset();
    dcR_.reset();
    limEnv_ = 0.f;
    cover_ = 0.f;
    sDecay_ = p_[kDecay]; sHf_ = p_[kHfDamp]; sWidth_ = p_[kWidth]; sReso_ = p_[kResonator]; sTune_ = p_[kResoTune];
    pedalApplied_ = damperApplied_ = -1.f;
    level_ = dbToGain(clampf(p_[kLevel], -24.f, 12.f)) * measureTrim;
    motorHz_ = p_[kMotor] >= 0.5f ? p_[kMotorSpeed] : 0.f;
    shaft_ = 1.5707963f;  // discs open
}

int Lames::resolvedModelB() const {
    const int b = (int)(p_[kModelB] + 0.5f);
    return b <= 0 ? blendPartner(model_) : std::min(b - 1, kNumModels - 1);
}

void Lames::setParams(const float* p) {
    for (int i = 0; i < kNumParams; ++i) p_[i] = p[i];
    model_ = std::max(0, std::min((int)(p_[kModel] + 0.5f), kNumModels - 1));
    modes_ = std::max(8, std::min((int)(p_[kModes] + 0.5f), kMaxSet));
    maxVoices_ = std::max(1, std::min((int)(p_[kVoices] + 0.5f), kMaxVoices));
    organic_.setParams(p_[kLife], p_[kWear]);
    if (prepared_) {
        if (shared_[0].model() != model_) shared_[0].setModel(model_);
        const int mb = resolvedModelB();
        if (shared_[1].model() != mb) shared_[1].setModel(mb);
    }
}

float Lames::modelGain(int m, float f1) {
    return kOutCal * modelSpec(m).gain * std::pow(10.f, levelTrimDb(m, f1) / 20.f);
}

float Lames::beatFor(int m) const {
    // Beat 0.5 = the model's own pairing (gender ombak, double comb teeth); 0 = single objects; 1 = 8 Hz
    const float nom = modelSpec(m).beatHz;
    const float b = clampf(p_[kBeat], 0.f, 1.f);
    return b <= 0.5f ? nom * 2.f * b : nom + (b - 0.5f) * 2.f * (8.f - nom);
}

float Lames::releaseDamping() const {
    // the damper acts on released keys; the pedal lifts it (a vibraphone's damper bar, a celesta's dampers)
    return clampf(p_[kDamper], 0.f, 1.f) * (1.f - clampf(p_[kPedal], 0.f, 1.f));
}

float Lames::discOpening(float phaseOffset) const {
    const float s = std::sin(shaft_ + phaseOffset);
    return kDiscMin + (1.f - kDiscMin) * s * s;
}

ContactDesign Lames::contactFor(int m, float f1, float velocity, float& scale, float hardOffset) const {
    const int ex = (int)(p_[kExciter] + 0.5f);
    const ExciterSpec& e = ex <= 0 ? autoExciterOf(m) : exciterSpec(ex);
    ContactDesign c;
    c.kind = e.kind;
    const float h = clampf(p_[kHardness] + hardOffset, -0.2f, 1.2f) - 0.5f;
    c.mass = e.mass;
    c.K = e.K * std::pow(10.f, 2.f * h);            // Hardness: +-1 decade of contact stiffness
    if (ex <= 0 && (m == kToyPiano || m == kCelesta)) {
        // keyboard actions: the hammers are graded, lighter and harder towards the treble (as in a piano)
        const float r = std::max(f1, 20.f) / 523.25f;
        c.mass *= std::pow(r, -0.5f);
        c.K *= std::pow(r, 1.5f);
    } else if (ex <= 0 && m == kMarimba) {
        // a marimbist's graded mallets: softer and heavier for the bass bars, harder towards the treble
        const float r = std::max(f1, 20.f) / 262.f;
        c.mass *= std::pow(r, -0.15f);
        c.K *= std::pow(r, 1.0f);
    }
    c.p = e.p;
    c.lambda = e.lambda * std::pow(2.f, -1.5f * h);  // harder heads are less lossy
    c.v = e.v;
    c.lift = e.lift;
    c.slip = e.slip * std::pow(4.f, -2.f * h);       // a hard plucker snaps off faster
    c.noise = e.noise;
    c.noiseHz = e.noiseHz * std::pow(2.f, 2.f * h);
    // velocity -> striking speed / pluck depth: exponent 0.6 .. 2 (Dynamics)
    const float dyn = 0.6f + 1.4f * clampf(p_[kDynamics], 0.f, 1.f);
    scale = std::pow(std::max(velocity, 0.01f) / 0.8f, dyn);
    return c;
}

SharedSettings Lames::sharedSettings(float weight) const {
    SharedSettings s;
    s.weight = weight;
    s.body = p_[kBody];
    s.resonator = sReso_;
    s.resoTune = sTune_;
    s.cover = cover_;
    s.buzz = p_[kBuzz];
    s.mech = p_[kMech];
    s.sympathy = p_[kSympathy];
    s.decay = sDecay_;
    s.hfDamp = sHf_;
    s.width = sWidth_;
    return s;
}

// ---------------------------------------------------------------------------------------------------------------
Lames::NoteDesign Lames::noteDesign(float key, float pitch, const NoteVariation& nv) const {
    NoteDesign nd;
    const float wear = organic_.wear(), life = organic_.life();
    nd.pitch = pitch;
    static const float kPosVar[kNumModels] = {0.15f, 2.5f, 0.3f, 0.4f, 0.9f, 1.4f, 0.25f, 1.4f, 2.5f, 1.0f, 3.f, 2.5f};
    // the player: where the mallet lands along the bar (model coordinate), and across it (torsion). A hand-held mallet
    // wanders by about 1 % of the bar at Life 50 %; a keyboard action (toy piano, celesta) or a cylinder's pins strike
    // where the mechanism puts them; a stick on a glass, a thumb on a tine, a mallet on a tongue near a node of the
    // second mode are in between; the stroke across the bar (torsion) wanders in proportion
    const float pv = kPosVar[std::max(0, std::min(model_, kNumModels - 1))];
    nd.posJitter = pv * nv.position;
    const float g = (float)((nv.seed >> 8) & 0xFFFF) * (1.f / 65535.f) * 2.f - 1.f;
    nd.lateral = life * 0.3f * std::min(1.f, pv / 2.5f) * g;
    // the maker: overtones tuned within a few cents on a new instrument, more on an old one; the tube under the bar
    // (bars, rods, tines, tongues: a handpan field's octave and fifth are locked by the shell's nonlinearity)
    const bool beam = modelSpec(model_).geom <= kGeomTongue;
    nd.partialCents[0] = beam ? (2.f + 12.f * wear) * organic_.keyGauss(key, 41u) : 0.f;
    nd.partialCents[1] = beam ? (3.f + 18.f * wear) * organic_.keyGauss(key, 42u) : 0.f;
    nd.tubeRatio = 1.f + (0.002f + 0.008f * wear) * organic_.keyGauss(key, 43u);
    // paired keys / twin teeth: each pair beats at its own rate (fixed by the two keys' tuning, not by the stroke; the
    // gamelan tuner aims at one rate across the range)
    (void)nv;
    nd.beatMul = std::max(0.3f, 1.f + (0.02f + 0.25f * wear) * organic_.keyGauss(key, 45u));
    return nd;
}

void Lames::design(LamesVoice& v, const NoteDesign& nd, bool keep, float posOffset) {
    const float f1 = midiToHz(nd.pitch);
    DesignParams dp;
    dp.shape = p_[kShape];
    dp.position = clampf(p_[kPosition] + posOffset, 0.f, 1.f);
    dp.posJitter = nd.posJitter;
    dp.lateral = nd.lateral;
    dp.detune = p_[kDetune];
    dp.proximity = p_[kProximity];
    dp.nonlin = p_[kNonlin];
    dp.maxModes = modes_;
    dp.seed = noteSeed(nd.pitch);
    dp.partialCents[0] = nd.partialCents[0];
    dp.partialCents[1] = nd.partialCents[1];
    const float beta = clampf(p_[kBlend], 0.f, 1.f);
    const int mA = model_, mB = resolvedModelB();
    const int mode = (int)(p_[kBlendMode] + 0.5f);
    ModalSet sa, sb;
    v.beginDesign();
    auto addModel = [&](const ModalSet& s, int m, float w) {
        const ModelSpec& S = modelSpec(m);
        const float g = modelGain(m, f1);
        v.addLayer(s, w, g, g / (kOutCal * S.gain), beatFor(m) * nd.beatMul, s.damperR, S.tube, S.tubeQ, S.tubeGain,
                   tubeLoadOf(S, f1), nd.tubeRatio);
    };
    if (beta < 0.005f || (mA == mB && mode == kParallel)) {
        designSet(mA, f1, dp, sa);
        addModel(sa, mA, 1.f);
    } else if (mode == kParallel) {
        designSet(mA, f1, dp, sa);
        designSet(mB, f1, dp, sb);
        if (beta < 0.995f) addModel(sa, mA, 1.f - beta);
        addModel(sb, mB, beta);
    } else {
        designSet(mA, f1, dp, sa);
        designSet(mB, f1, dp, sb);
        ModalSet sm;
        morphSets(sa, sb, beta, sm);
        const ModelSpec& A = modelSpec(mA);
        const ModelSpec& B = modelSpec(mB);
        const float gain = std::exp(lerpf(std::log(modelGain(mA, f1)), std::log(modelGain(mB, f1)), beta));
        const float beat = lerpf(beatFor(mA), beatFor(mB), beta) * nd.beatMul;
        const ModelSpec& T = beta < 0.5f ? A : B;
        const float tubeGain = T.tubeGain * (beta < 0.5f ? 1.f - beta : beta);
        const float drive = std::exp(lerpf(std::log(modelGain(mA, f1) / (kOutCal * A.gain)),
                                           std::log(modelGain(mB, f1) / (kOutCal * B.gain)), beta));
        v.addLayer(sm, 1.f, gain, drive, beat, sm.damperR, T.tube, T.tubeQ, tubeGain, tubeLoadOf(T, f1), nd.tubeRatio);
    }
    v.endDesign(keep);
}

void Lames::excite(LamesVoice& v, float pitch, float vel, bool ringing, float hardOff, float noiseMul, int delay) {
    const float beta = clampf(p_[kBlend], 0.f, 1.f);
    const int mode = (int)(p_[kBlendMode] + 0.5f);
    float scale = 1.f;
    const float f1 = midiToHz(pitch);
    ContactDesign c = contactFor(model_, f1, vel, scale, hardOff);
    if (mode == kMorph && beta > 0.005f && (int)(p_[kExciter] + 0.5f) == 0) {
        // morph: the exciter moves with the object (both models' own strikers, geometrically interpolated)
        float sb;
        const ContactDesign cb = contactFor(resolvedModelB(), f1, vel, sb, hardOff);
        if (cb.kind == c.kind) {
            auto gi = [beta](float a, float b) { return std::exp(lerpf(std::log(std::max(a, 1e-12f)), std::log(std::max(b, 1e-12f)), beta)); };
            c.mass = gi(c.mass, cb.mass); c.K = gi(c.K, cb.K); c.p = lerpf(c.p, cb.p, beta); c.lambda = gi(c.lambda, cb.lambda);
            c.v = gi(c.v, cb.v); c.lift = gi(std::max(c.lift, 1e-6f), std::max(cb.lift, 1e-6f)); c.slip = gi(c.slip, cb.slip);
        } else if (beta > 0.5f) {
            c = cb;
            scale = sb;
        }
    }
    c.noise *= std::max(0.f, noiseMul);
    v.setNoiseScale(kNoiseCal * modelGain(model_, f1) * scale);
    if (ringing && model_ == kMusicBox && c.kind == kPluck) {
        // the comb's damper touches the ringing tooth just before the pin plucks it again (the "damper buzz")
        ContactDesign stop;
        stop.kind = kStop;
        stop.K = 3e7f;
        stop.p = 1.5f;
        stop.lambda = 1.5f;
        stop.lift = -2e-5f;  // the damper sits 20 um under the tooth
        v.damperThenPluck(stop, c, scale, 0.012f, delay);
    } else {
        v.strike(c, scale, delay);
    }
    // the instrument's mechanism and shared parts hear the note
    const ModelSpec& S = modelSpec(model_);
    if (S.body.thump > 0.f) shared_[0].thump(0.35f + 0.65f * vel, 0.006f + (float)delay / fs_);
    shared_[0].noteActivity();
    shared_[1].noteActivity();
}

int Lames::freePhys() const {
    bool used[kPool] = {};
    for (int i = 0; i < kMaxVoices; ++i)
        if (pool_[slot_[i].phys].active() && !pool_[slot_[i].phys].fading()) used[slot_[i].phys] = true;
    for (int k = 0; k < kPool; ++k)
        if (!pool_[k].active() && !used[k]) return k;
    // all busy: the quietest fading voice
    int best = -1;
    float lv = 1e9f;
    for (int k = 0; k < kPool; ++k)
        if (!used[k] && pool_[k].level() < lv) { lv = pool_[k].level(); best = k; }
    return best;
}

void Lames::noteOn(float note, float velocity) {
    if (!prepared_) return;
    velocity = clampf(velocity, 0.f, 1.f);
    auto isActive = [this](int i) { return pool_[slot_[i].phys].active() && !pool_[slot_[i].phys].fading(); };
    auto level = [this](int i) { return pool_[slot_[i].phys].level(); };
    const int si = alloc_.allocate(note, maxVoices_, isActive, level);
    if (si < 0) return;
    Slot& s = slot_[si];
    LamesVoice* v = &pool_[s.phys];
    bool keep = false;
    const bool wasActive = v->active() && !v->fading();
    if (wasActive && std::fabs(s.note - note) < 1e-4f) {
        keep = true;  // the same bar struck again while it rings: it keeps its motion (the mallet meets a moving bar)
    } else if (wasActive) {
        v->startFade(kFade);  // stolen: fades out while the new note starts on another physical voice
        const int k = freePhys();
        if (k < 0) return;
        if (pool_[k].active()) pool_[k].reset();
        s.phys = k;
        v = &pool_[k];
    }
    const bool ringing = keep && v->level() > 1e-4f;
    // ---- the organic layer: how this key was played lately (a hammer action not yet reset), then this note
    const float life = organic_.life();
    const float mem = organic_.memory(note);
    NoteVariation nv = organic_.note(note, velocity);
    if (life <= 0.f) nv.seed = 0x9E3779B9u * (uint32_t)(note * 64.f + 4096.f) + 1u;
    float vel = velocity * nv.velocity;
    if (model_ == kToyPiano || model_ == kCelesta) vel *= 1.f - 0.12f * life * clampf(mem - 0.6f, 0.f, 0.9f);
    // pitch: the octave, the key's own tuning error (wear), a slow common drift (temperature) and a trace of the
    // note's own (a bar has one pitch: a ringing bar struck again keeps it)
    const float octave = std::round(clampf(p_[kOctave], -2.f, 3.f));
    const float drift = 0.6f * life * tempDrift_.value();
    float pitch = note + 12.f * octave + (organic_.keyCents(note) + 0.15f * nv.pitchCents + drift) * 0.01f;
    if (keep) pitch = s.pitch;
    s.note = note;
    s.pitch = pitch;
    s.vel = velocity;
    s.held = true;
    s.expr = false;
    s.xP = 0.f; s.xT = 0.5f; s.xB = 0.f;
    s.roll = 0.f;
    s.hand = 0;
    // losses: this note (nv.decay) and this key (keyDecay) as Sustain offsets (T60 x D <=> +log2(D) / 4), voicing as HF
    s.decayOff = 0.25f * std::log2(std::max(0.2f, nv.decay * organic_.keyDecay(note)));
    s.hfOff = -1.2f * (nv.brightness + organic_.keyBrightness(note));
    // the bar's disc on the motor shaft: one shaft per row (naturals, accidentals), each disc a little off
    s.disc = (accidental(note) ? rowPhase_ : 0.f) + 0.05f * (0.3f + organic_.wear()) * organic_.keyGauss(note, 44u);
    const NoteDesign nd = noteDesign(note, pitch, nv);
    design(*v, nd, keep, 0.f);
    v->setBend(0.f);
    v->setPanOffset(nv.pan);
    v->setNoiseSeed(nv.seed);
    applyLive(si);
    v->setDamping(0.f, 0.f);
    if (v->hasTubes()) {
        const float o = discOpening(s.disc);
        v->setDisc(o, o, kDiscDetune * (1.f - (o - kDiscMin) / (1.f - kDiscMin)));
    }
    const int delay = (int)(nv.delay * fs_);
    // how much the contact itself changes from stroke to stroke (the same mallet, landing a little flatter or sharper):
    // Hardness spans two decades of stiffness, a soft rubber ball on a light tongue is the most sensitive (measured:
    // centroid spread of 8 identical notes, tests/engines/lames/test_lames.cpp "organic")
    static const float kHardVar[kNumModels] = {1.f, 1.f, 1.f, 1.f, 0.5f, 1.f, 0.1f, 0.5f, 0.8f, 0.8f, 1.f, 0.8f};
    excite(*v, pitch, vel, ringing, kHardVar[std::max(0, std::min(model_, kNumModels - 1))] * nv.hardness, 1.f + nv.noise, delay);
}

void Lames::restrike(int si, float vel, float posOffset, float hardOff, int delay) {
    Slot& s = slot_[si];
    LamesVoice& v = pool_[s.phys];
    NoteVariation nv;  // (no new per-note draw: the roll's own irregularity is given by the caller)
    nv.seed = 0x51u + (uint32_t)s.hand;
    NoteDesign nd = noteDesign(s.note, s.pitch, nv);
    nd.posJitter = 0.f;
    design(v, nd, true, posOffset);
    applyLive(si);
    excite(v, s.pitch, vel, true, hardOff, 1.f, delay);
}

void Lames::noteOff(float note) {
    if (!prepared_) return;
    const int si = alloc_.release(note);
    if (si < 0) return;
    Slot& s = slot_[si];
    s.held = false;
    const ModelSpec& S = modelSpec(model_);
    if (S.body.thump > 0.f) shared_[0].thump(0.25f * s.vel, 0.f);
    applyLive(si);
}

void Lames::allNotesOff(bool hard) {
    alloc_.releaseAll();
    for (int i = 0; i < kMaxVoices; ++i) {
        slot_[i].held = false;
        applyLive(i);
    }
    if (hard) {
        for (auto& v : pool_) v.reset();
        shared_[0].reset();
        shared_[1].reset();
    }
}

void Lames::applyLive(int si) {
    Slot& s = slot_[si];
    LamesVoice& v = pool_[s.phys];
    if (!v.active()) return;
    v.setLosses(clampf(sDecay_ + s.decayOff, 0.f, 1.f), clampf(sHf_ + s.hfOff, 0.f, 1.f));
    v.setStereo(sWidth_);
    // damping: released keys get the damper unless the pedal lifts it; a held note under hand pressure gets a hand mute
    float d = s.held ? 0.f : releaseDamping();
    if (s.expr && model_ != kKalimba) d = std::max(d, 0.8f * s.xP * s.xP);
    v.setDamping(d, s.held ? 0.03f : 0.015f);
    const float tune = sTune_ + (s.expr ? (s.xT - 0.5f) * 10.f : 0.f);
    v.setTubeLevel(2.f * sReso_, tune);
    if (s.expr) v.setBend(s.xB);
}

int Lames::activeVoices() const {
    int n = 0;
    for (const auto& v : pool_) n += v.active() ? 1 : 0;
    return n;
}

int Lames::poolIndexOf(float note) const {
    for (int i = 0; i < kMaxVoices; ++i)
        if (std::fabs(slot_[i].note - note) < 1e-4f && pool_[slot_[i].phys].active()) return slot_[i].phys;
    return -1;
}

bool Lames::isSilent() const {
    for (const auto& v : pool_)
        if (v.active()) return false;
    return shared_[0].silent() && shared_[1].silent();
}

void Lames::setHarmony(const int* chordPcs, int numChordPcs, const int* scalePcs, int numScalePcs) {
    float c[12], s[16];
    const int nc = std::min(numChordPcs, 12), ns = std::min(numScalePcs, 16);
    for (int i = 0; i < nc; ++i) c[i] = (float)chordPcs[i];
    for (int i = 0; i < ns; ++i) s[i] = (float)scalePcs[i];
    setHarmonyPitches(c, nc, s, ns, 12.f);
}

void Lames::setHarmonyPitches(const float* chord, int numChord, const float* scale, int numScale, float period) {
    shared_[0].setHarmonyPitches(chord, numChord, scale, numScale, period);
    shared_[1].setHarmonyPitches(chord, numChord, scale, numScale, period);
}

void Lames::noteExpression(float note, float pressure, float timbre, float bend) {
    for (int i = 0; i < kMaxVoices; ++i) {
        Slot& s = slot_[i];
        if (std::fabs(s.note - note) > 1e-4f) continue;
        s.expr = true;
        s.xP = clampf(pressure, 0.f, 1.f);
        s.xT = clampf(timbre, 0.f, 1.f);
        s.xB = clampf(bend, -48.f, 48.f);
        applyLive(i);
    }
}

void Lames::setLiveGesture(const LiveGesture& g) { gest_ = g; }

// ---------------------------------------------------------------------------------------------------------------
void Lames::process(float* outL, float* outR, int numSamples) {
    if (!prepared_ || numSamples <= 0) return;
    const float beta = clampf(p_[kBlend], 0.f, 1.f);
    const int mode = (int)(p_[kBlendMode] + 0.5f);
    const bool useB = beta > 0.005f && !(model_ == resolvedModelB() && mode == kParallel);
    const float wA = useB ? 1.f - beta : 1.f, wB = useB ? beta : 0.f;
    const float life = organic_.life();
    // hand over the kalimba's sound hole: the strongest pressure among the held notes
    float cover = 0.f;
    if (model_ == kKalimba)
        for (int i = 0; i < kMaxVoices; ++i)
            if (slot_[i].expr && slot_[i].held) cover = std::max(cover, slot_[i].xP);
    // the pedal / damper moved: the released keys feel it at once (each voice smooths its own damping)
    const float rd = releaseDamping();
    if (std::fabs(rd - damperApplied_) > 1e-3f) {
        damperApplied_ = rd;
        for (int i = 0; i < kMaxVoices; ++i)
            if (!slot_[i].held) applyLive(i);
    }
    const float rollAmt = clampf(p_[kRoll], 0.f, 1.f);
    int pos = 0;
    while (pos < numSamples) {
        const int n = std::min(kMaxBlock, numSamples - pos);
        const float dt = (float)n / fs_;
        organic_.advance(n, fs_);
        tempDrift_.tick(n);
        // smoothed live settings (time constant ~30 ms)
        const float a = 1.f - std::exp(-(float)n / (0.03f * fs_));
        sDecay_ += a * (p_[kDecay] - sDecay_);
        sHf_ += a * (p_[kHfDamp] - sHf_);
        sWidth_ += a * (p_[kWidth] - sWidth_);
        sReso_ += a * (p_[kResonator] - sReso_);
        sTune_ += a * (p_[kResoTune] - sTune_);
        cover_ += a * (cover - cover_);
        // ---- vibraphone motor: the shaft spins up / coasts down (~0.6 s); stopped, the discs are turned open
        const bool motorOn = p_[kMotor] >= 0.5f;
        const float target = motorOn ? clampf(p_[kMotorSpeed], 0.1f, 20.f) : 0.f;
        motorHz_ += (1.f - std::exp(-dt / 0.6f)) * (target - motorHz_);
        const float speed = motorHz_ * (1.f + 0.012f * (0.3f + life) * motorDrift_.tick(n));
        const float shaft0 = shaft_;
        if (motorOn || motorHz_ > 0.15f) {
            shaft_ += kPi * speed * dt;  // two openings per turn: the tremolo rate is the speed
            if (shaft_ > 1000.f) shaft_ -= 318.f * kPi;
        } else {
            // the player turns the discs open (vertical): the nearest open angle, smoothly
            const float open = std::round((shaft_ - 1.5707963f) / kPi) * kPi + 1.5707963f;
            shaft_ += (1.f - std::exp(-dt / 0.3f)) * (open - shaft_);
        }
        // ---- live gesture (touch pad): a roll on the held notes; the Roll parameter: rolled sustained notes
        const bool gesture = gest_.active && gest_.speed > 0.05f;
        if (gesture || rollAmt > 0.001f) {
            const float rate = gesture ? 2.f + 18.f * clampf(gest_.speed, 0.f, 1.f) : 4.f + 14.f * rollAmt;
            for (int i = 0; i < kMaxVoices; ++i) {
                Slot& s = slot_[i];
                if (!s.held || !pool_[s.phys].active()) continue;
                s.roll += rate * dt;
                if (s.roll < 1.f) continue;
                // two mallets: alternate hands, a little irregular in time, force and spot (more so with Life)
                OrganicRng& r = organic_.rng();
                s.roll -= 1.f + 0.25f * (0.2f + life) * 0.4f * r.gauss();
                s.hand ^= 1;
                float vel, off;
                if (gesture) {
                    vel = 0.2f + 0.75f * clampf(gest_.pressure, 0.f, 1.f);
                    off = clampf(gest_.position, 0.f, 1.f) - p_[kPosition];
                } else {
                    vel = s.vel * (0.74f + (s.hand ? -0.04f : 0.04f)) * (1.f + 0.06f * (0.2f + life) * r.gauss());
                    off = (s.hand ? 0.04f : -0.04f) + 0.02f * (0.2f + life) * r.gauss();
                }
                restrike(i, clampf(vel, 0.02f, 1.f), off, 0.03f * life * r.gauss(), 0);
            }
        }
        for (int i = 0; i < kMaxVoices; ++i) {
            const Slot& s = slot_[i];
            LamesVoice& v = pool_[s.phys];
            if (!v.active()) continue;
            v.setLosses(clampf(sDecay_ + s.decayOff, 0.f, 1.f), clampf(sHf_ + s.hfOff, 0.f, 1.f));
            v.setStereo(sWidth_);
            v.setTubeLevel(2.f * sReso_, sTune_ + (s.expr ? (s.xT - 0.5f) * 10.f : 0.f));
            if (v.hasTubes()) {
                const float s0 = std::sin(shaft0 + s.disc), s1 = std::sin(shaft_ + s.disc);
                const float o0 = kDiscMin + (1.f - kDiscMin) * s0 * s0, o1 = kDiscMin + (1.f - kDiscMin) * s1 * s1;
                const float shut = 1.f - (0.5f * (o0 + o1) - kDiscMin) / (1.f - kDiscMin);
                v.setDisc(o0, o1, kDiscDetune * shut);
            }
        }
        // (stolen voices fading out keep their last settings)
        float* L = mixL_.data();
        float* R = mixR_.data();
        std::memset(L, 0, sizeof(float) * (size_t)n);
        std::memset(R, 0, sizeof(float) * (size_t)n);
        std::memset(force_.data(), 0, sizeof(float) * (size_t)n);
        std::memset(vol_.data(), 0, sizeof(float) * (size_t)n);
        const VoiceBus bus{L, R, force_.data(), vol_.data()};
        for (auto& v : pool_)
            if (v.active()) v.render(n, bus);
        shared_[0].setSettings(sharedSettings(wA));
        shared_[0].process(force_.data(), vol_.data(), n, L, R, nzRng_);
        if (useB || !shared_[1].silent()) {  // without the blend, B's parts still ring out (no new input)
            shared_[1].setSettings(sharedSettings(wB));
            shared_[1].process(force_.data(), vol_.data(), n, L, R, nzRng_);
        }
        // output level (smoothed), DC blocker and a safety limiter (inactive at normal levels)
        const float lvTarget = dbToGain(clampf(p_[kLevel], -24.f, 12.f)) * measureTrim;
        const float lv0 = level_;
        level_ += a * (lvTarget - level_);
        const float dlv = (level_ - lv0) / (float)n;
        for (int t = 0; t < n; ++t) {
            const float g = lv0 + dlv * (float)(t + 1);
            float l = dcL_.tick(L[t] * g), r = dcR_.tick(R[t] * g);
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
