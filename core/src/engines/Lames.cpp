// Penombre — "Lames" engine (Instrument wrapper). See Lames.h and lames/*.h.
#include "Lames.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace pnb {

using namespace lames;

namespace {
constexpr float kLimit = 0.8f;        // safety limiter ceiling (-1.9 dBFS)
constexpr float kOutCal = 1.0f;       // global output calibration
constexpr float kNoiseCal = 0.01f;    // contact noise level relative to the note
constexpr float kFade = 0.008f;       // fade of a stolen voice (s)

inline uint32_t noteSeed(float note) { return (uint32_t)(std::lround(note * 16.f) + 4096) * 2654435761u; }
}  // namespace

float Lames::measureTrim = 1.f;

void Lames::addParams(ParamBuilder& b) {
    // Indices are checked against the Param enum (tests/engines/test_lames.cpp).
    std::vector<std::string> models;
    for (int m = 0; m < kNumModels; ++m) models.push_back(modelSpec(m).name);
    std::vector<std::string> modelsB = {"Auto"};
    for (int m = 0; m < kNumModels; ++m) modelsB.push_back(modelSpec(m).name);
    b.setSection("Modèle");
    b.choice("model", "Modèle", models, kGlock);
    b.choice("modelb", "Modèle B", modelsB, 0);
    b.f("blend", "Mélange", 0.f, 1.f, 0.f);
    b.choice("blendmode", "Type mélange", {"Parallèle", "Morphose"}, 0);
    b.setSection("Excitation");
    b.choice("exciter", "Excitateur",
             {"Auto", "Laiton", "Plastique", "Caoutchouc", "Laine", "Feutre", "Bois", "Doigt", "Pouce", "Ergot"}, 0);
    b.f("hardness", "Dureté", 0.f, 1.f, 0.5f);
    b.f("position", "Position", 0.f, 1.f, 0.3f);
    b.f("dynamics", "Dynamique", 0.f, 1.f, 0.5f);
    b.f("variation", "Variation", 0.f, 1.f, 0.25f);
    b.f("damper", "Étouffoir", 0.f, 1.f, 0.3f);
    b.setSection("Objet");
    b.f("shape", "Forme", -1.f, 1.f, 0.f);
    b.f("decay", "Résonance", 0.f, 1.f, 0.5f);
    b.f("hfdamp", "Amorti aigu", 0.f, 1.f, 0.5f);
    b.f("detune", "Désaccord", 0.f, 1.f, 0.f);
    b.f("beat", "Battement", 0.f, 1.f, 0.5f);
    b.f("nonlin", "Couplage", 0.f, 1.f, 0.5f);
    b.i("modes", "Modes", 8, kMaxSet, 28);
    b.setSection("Corps");
    b.f("body", "Corps", 0.f, 1.f, 0.5f);
    b.f("resonator", "Résonateur", 0.f, 1.f, 0.5f);
    b.f("resotune", "Accord réso", -12.f, 12.f, 0.f, 1.f, "st");
    b.f("buzz", "Grésillement", 0.f, 1.f, 0.3f);
    b.f("mech", "Mécanique", 0.f, 1.f, 0.3f);
    b.f("sympathy", "Sympathie", 0.f, 1.f, 0.3f);
    b.setSection("Espace");
    b.f("width", "Largeur", 0.f, 1.f, 0.6f);
    b.f("proximity", "Proximité", 0.f, 1.f, 0.5f);
    b.setSection("Jeu");
    b.i("voices", "Voix", 1, kMaxVoices, kMaxVoices);
}

Lames::Lames() {
    p_[kModel] = (float)kGlock; p_[kModelB] = 0.f; p_[kBlend] = 0.f; p_[kBlendMode] = 0.f;
    p_[kExciter] = 0.f; p_[kHardness] = 0.5f; p_[kPosition] = 0.3f; p_[kDynamics] = 0.5f; p_[kVariation] = 0.25f;
    p_[kDamper] = 0.3f; p_[kShape] = 0.f; p_[kDecay] = 0.5f; p_[kHfDamp] = 0.5f; p_[kDetune] = 0.f; p_[kBeat] = 0.5f;
    p_[kNonlin] = 0.5f; p_[kModes] = 28.f; p_[kBody] = 0.5f; p_[kResonator] = 0.5f; p_[kResoTune] = 0.f; p_[kBuzz] = 0.3f;
    p_[kMech] = 0.3f; p_[kSympathy] = 0.3f; p_[kWidth] = 0.6f; p_[kProximity] = 0.5f; p_[kVoices] = (float)kMaxVoices;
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
    prepared_ = true;
    reset();
}

void Lames::reset() {
    for (auto& v : pool_) v.reset();
    for (int i = 0; i < kMaxVoices; ++i) slot_[i] = Slot{i, 60.f, 0.8f, false, false, 0.f, 0.5f, 0.f, 0.f};
    alloc_ = VoiceAllocator<kMaxVoices>();
    shared_[0].reset();
    shared_[1].reset();
    dcL_.reset();
    dcR_.reset();
    limEnv_ = 0.f;
    cover_ = 0.f;
    sDecay_ = p_[kDecay]; sHf_ = p_[kHfDamp]; sWidth_ = p_[kWidth]; sReso_ = p_[kResonator]; sTune_ = p_[kResoTune];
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
    // Battement 0.5 = the model's own pairing (gender ombak, double comb teeth); 0 = single objects; 1 = 8 Hz
    const float nom = modelSpec(m).beatHz;
    const float b = clampf(p_[kBeat], 0.f, 1.f);
    return b <= 0.5f ? nom * 2.f * b : nom + (b - 0.5f) * 2.f * (8.f - nom);
}

ContactDesign Lames::contactFor(int m, float f1, float velocity, float& scale) const {
    const int ex = (int)(p_[kExciter] + 0.5f);
    const ExciterSpec& e = ex <= 0 ? autoExciterOf(m) : exciterSpec(ex);
    ContactDesign c;
    c.kind = e.kind;
    const float h = clampf(p_[kHardness], 0.f, 1.f) - 0.5f;
    c.mass = e.mass;
    c.K = e.K * std::pow(10.f, 2.f * h);            // Dureté: +-1 decade of contact stiffness
    if (ex <= 0 && (m == kToyPiano || m == kCelesta)) {
        // keyboard actions: the hammers are graded, lighter and harder towards the treble (as in a piano)
        const float r = std::max(f1, 20.f) / 523.25f;
        c.mass *= std::pow(r, -0.5f);
        c.K *= std::pow(r, 1.5f);
    }
    c.p = e.p;
    c.lambda = e.lambda * std::pow(2.f, -1.5f * h);  // harder heads are less lossy
    c.v = e.v;
    c.lift = e.lift;
    c.slip = e.slip * std::pow(4.f, -2.f * h);       // a hard plucker snaps off faster
    c.noise = e.noise;
    c.noiseHz = e.noiseHz * std::pow(2.f, 2.f * h);
    // velocity -> striking speed / pluck depth: exponent 0.6 .. 2 (Dynamique)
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
void Lames::design(LamesVoice& v, float note, float vel, bool keep, float posOffset, Rng& r) {
    (void)vel;
    const float f1 = midiToHz(note);
    DesignParams dp;
    const float var = clampf(p_[kVariation], 0.f, 1.f);
    dp.shape = p_[kShape];
    dp.position = clampf(p_[kPosition] + posOffset + 0.08f * var * r.bi(), 0.f, 1.f);
    dp.lateral = var * r.bi();
    dp.detune = p_[kDetune];
    dp.proximity = p_[kProximity];
    dp.nonlin = p_[kNonlin];
    dp.maxModes = modes_;
    dp.seed = noteSeed(note);
    const float beta = clampf(p_[kBlend], 0.f, 1.f);
    const int mA = model_, mB = resolvedModelB();
    const int mode = (int)(p_[kBlendMode] + 0.5f);
    ModalSet sa, sb;
    v.beginDesign();
    auto addModel = [&](const ModalSet& s, int m, float w) {
        const ModelSpec& S = modelSpec(m);
        const float g = modelGain(m, f1);
        v.addLayer(s, w, g, g / (kOutCal * S.gain), beatFor(m), s.damperR, S.tube, S.tubeQ, S.tubeGain);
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
        const float beat = lerpf(beatFor(mA), beatFor(mB), beta);
        const ModelSpec& T = beta < 0.5f ? A : B;
        const float tubeGain = T.tubeGain * (beta < 0.5f ? 1.f - beta : beta);
        const float drive = std::exp(lerpf(std::log(modelGain(mA, f1) / (kOutCal * A.gain)),
                                           std::log(modelGain(mB, f1) / (kOutCal * B.gain)), beta));
        v.addLayer(sm, 1.f, gain, drive, beat, sm.damperR, T.tube, T.tubeQ, tubeGain);
    }
    v.endDesign(keep);
}

void Lames::excite(LamesVoice& v, float note, float vel, float posOffset, bool ringing, Rng& r) {
    const float beta = clampf(p_[kBlend], 0.f, 1.f);
    const int mode = (int)(p_[kBlendMode] + 0.5f);
    float scale = 1.f;
    const float f1 = midiToHz(note);
    ContactDesign c = contactFor(model_, f1, vel, scale);
    if (mode == kMorph && beta > 0.005f && (int)(p_[kExciter] + 0.5f) == 0) {
        // morph: the exciter moves with the object (both models' own strikers, geometrically interpolated)
        float sb;
        const ContactDesign cb = contactFor(resolvedModelB(), f1, vel, sb);
        if (cb.kind == c.kind) {
            auto gi = [beta](float a, float b) { return std::exp(lerpf(std::log(std::max(a, 1e-12f)), std::log(std::max(b, 1e-12f)), beta)); };
            c.mass = gi(c.mass, cb.mass); c.K = gi(c.K, cb.K); c.p = lerpf(c.p, cb.p, beta); c.lambda = gi(c.lambda, cb.lambda);
            c.v = gi(c.v, cb.v); c.lift = gi(std::max(c.lift, 1e-6f), std::max(cb.lift, 1e-6f)); c.slip = gi(c.slip, cb.slip);
        } else if (beta > 0.5f) {
            c = cb;
            scale = sb;
        }
    }
    const float var = clampf(p_[kVariation], 0.f, 1.f);
    scale *= 1.f + 0.12f * var * r.bi();
    (void)posOffset;
    v.setNoiseScale(kNoiseCal * modelGain(model_, f1) * scale);
    if (ringing && model_ == kMusicBox && c.kind == kPluck) {
        // the comb's damper touches the ringing tooth just before the pin plucks it again (the "damper buzz")
        ContactDesign stop;
        stop.kind = kStop;
        stop.K = 3e7f;
        stop.p = 1.5f;
        stop.lambda = 1.5f;
        stop.lift = -2e-5f;  // the damper sits 20 um under the tooth
        v.damperThenPluck(stop, c, scale, 0.012f);
    } else {
        v.strike(c, scale);
    }
    // the instrument's mechanism and shared parts hear the note
    const ModelSpec& S = modelSpec(model_);
    if (S.body.thump > 0.f) shared_[0].thump(0.35f + 0.65f * vel, 0.006f);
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
        keep = true;  // the same object struck again while it rings
    } else if (wasActive) {
        v->startFade(kFade);  // stolen: fades out while the new note starts on another physical voice
        const int k = freePhys();
        if (k < 0) return;
        if (pool_[k].active()) pool_[k].reset();
        s.phys = k;
        v = &pool_[k];
    }
    const bool ringing = keep && v->level() > 1e-4f;
    s.note = note;
    s.vel = velocity;
    s.held = true;
    s.expr = false;
    s.xP = 0.f; s.xT = 0.5f; s.xB = 0.f;
    s.roll = 0.f;
    design(*v, note, velocity, keep, 0.f, rng_);
    v->setBend(0.f);
    applyLive(si);
    v->setDamping(0.f, 0.f);
    excite(*v, note, velocity, 0.f, ringing, rng_);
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
    v.setLosses(sDecay_, sHf_);
    v.setStereo(sWidth_, v.fading() ? 0.f : 0.f);
    // damping: released keys get the damper (Étouffoir); a held note under hand pressure gets a hand mute
    float d = s.held ? 0.f : clampf(p_[kDamper], 0.f, 1.f);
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
    shared_[0].setHarmony(chordPcs, numChordPcs, scalePcs, numScalePcs);
    shared_[1].setHarmony(chordPcs, numChordPcs, scalePcs, numScalePcs);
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
    // hand over the kalimba's sound hole: the strongest pressure among the held notes
    float cover = 0.f;
    if (model_ == kKalimba)
        for (int i = 0; i < kMaxVoices; ++i)
            if (slot_[i].expr && slot_[i].held) cover = std::max(cover, slot_[i].xP);
    int pos = 0;
    while (pos < numSamples) {
        const int n = std::min(kMaxBlock, numSamples - pos);
        // smoothed live settings (time constant ~30 ms)
        const float a = 1.f - std::exp(-(float)n / (0.03f * fs_));
        sDecay_ += a * (p_[kDecay] - sDecay_);
        sHf_ += a * (p_[kHfDamp] - sHf_);
        sWidth_ += a * (p_[kWidth] - sWidth_);
        sReso_ += a * (p_[kResonator] - sReso_);
        sTune_ += a * (p_[kResoTune] - sTune_);
        cover_ += a * (cover - cover_);
        // live gesture: a roll (repeated strokes) on the held notes
        if (gest_.active && gest_.speed > 0.05f) {
            const float rate = 2.f + 18.f * clampf(gest_.speed, 0.f, 1.f);
            for (int i = 0; i < kMaxVoices; ++i) {
                Slot& s = slot_[i];
                if (!s.held || !pool_[s.phys].active()) continue;
                s.roll += rate * (float)n / fs_;
                if (s.roll >= 1.f) {
                    s.roll -= 1.f;
                    const float vel = 0.2f + 0.75f * clampf(gest_.pressure, 0.f, 1.f);
                    const float off = clampf(gest_.position, 0.f, 1.f) - p_[kPosition];
                    design(pool_[s.phys], s.note, vel, true, off, rng_);
                    applyLive(i);
                    excite(pool_[s.phys], s.note, vel, off, true, rng_);
                }
            }
        }
        for (int i = 0; i < kMaxVoices; ++i) {
            const Slot& s = slot_[i];
            LamesVoice& v = pool_[s.phys];
            if (!v.active()) continue;
            v.setLosses(sDecay_, sHf_);
            v.setStereo(sWidth_, 0.f);
            v.setTubeLevel(2.f * sReso_, sTune_ + (s.expr ? (s.xT - 0.5f) * 10.f : 0.f));
        }
        float* L = mixL_.data();
        float* R = mixR_.data();
        std::memset(L, 0, sizeof(float) * (size_t)n);
        std::memset(R, 0, sizeof(float) * (size_t)n);
        std::memset(force_.data(), 0, sizeof(float) * (size_t)n);
        std::memset(vol_.data(), 0, sizeof(float) * (size_t)n);
        const VoiceBus bus{L, R, force_.data(), vol_.data()};
        for (auto& v : pool_)
            if (v.active()) v.render(n, bus, nzRng_);
        shared_[0].setSettings(sharedSettings(wA));
        shared_[0].process(force_.data(), vol_.data(), n, L, R, nzRng_);
        if (useB || !shared_[1].silent()) {  // without the blend, B's parts still ring out (no new input)
            shared_[1].setSettings(sharedSettings(wB));
            shared_[1].process(force_.data(), vol_.data(), n, L, R, nzRng_);
        }
        // DC blocker and a safety limiter (inactive at normal levels)
        for (int t = 0; t < n; ++t) {
            float l = dcL_.tick(L[t] * measureTrim), r = dcR_.tick(R[t] * measureTrim);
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
