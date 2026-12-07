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
     0.325f, 1.10f, 4000.f, 1.0f, false, 5.5f, 1.0f, 1.00f, 0.38f, 440.f, 0.52f, kBodyViolin, 0.44f, 0.12f},
    // viola C G D A
    {{{130.81f, 0.42f, 9e-5f}, {196.00f, 0.33f, 7e-5f}, {293.66f, 0.26f, 6e-5f}, {440.00f, 0.21f, 8e-5f}},
     0.375f, 1.25f, 3300.f, 1.1f, false, 5.2f, 1.1f, 0.95f, 0.33f, 440.f, 0.60f, kBodyViola, 0.60f, 0.12f},
    // cello C G D A
    {{{65.41f, 1.20f, 1.2e-4f}, {98.00f, 0.90f, 1e-4f}, {146.83f, 0.70f, 8e-5f}, {220.00f, 0.55f, 7e-5f}},
     0.69f, 1.60f, 2000.f, 1.5f, false, 5.0f, 1.4f, 0.95f, 0.28f, 294.f, 0.71f, kBodyCello, 0.555f, 0.12f},
    // double bass E A D G
    {{{41.20f, 3.00f, 1.5e-4f}, {55.00f, 2.40f, 1.2e-4f}, {73.42f, 1.90f, 1e-4f}, {98.00f, 1.50f, 1e-4f}},
     1.06f, 2.00f, 1000.f, 2.2f, false, 4.6f, 2.0f, 0.90f, 0.18f, 196.f, 0.50f, kBodyBass, 0.70f, 0.12f},
    // bare string (no body): one open string tuned to every note
    {{{55.00f, 0.30f, 8e-5f}, {55.00f, 0.30f, 8e-5f}, {55.00f, 0.30f, 8e-5f}, {55.00f, 0.30f, 8e-5f}},
     0.60f, 2.20f, 2500.f, 1.0f, true, 5.5f, 1.2f, 1.00f, 0.21f, 330.f, 0.70f, kBodyNone, 0.395f, 0.12f},
};
// eta, B multiplier, T60 multiplier, loss jitter, friction scale
const MaterialSpec kMaterials[kNumMaterials] = {
    {1.2e-3f, 0.7f, 0.80f, 0.12f, 1.05f},  // gut: lossy, flexible, warm
    {5.0e-4f, 1.0f, 1.00f, 0.08f, 1.00f},  // synthetic core
    {8.0e-5f, 2.2f, 1.70f, 0.05f, 0.85f},  // steel: stiff, bright, long sustain, slipperier
};
constexpr float kBetaRef = 0.0866f;  // positionToBeta(0.5) = sqrt(0.03 * 0.25)
constexpr float kDmuRef = 0.45f;     // nominal mu_s - mu_d used to scale the force
constexpr float kSustain = 0.45f;    // sustain force at Force 0.5, relative to the attack (cold-start band) centre
constexpr float kVelRef = 1.09f;     // force factor 0.85 + 0.3 vel of a velocity-0.8 stroke
constexpr float kPickupX = 0.11f;    // magnetic (velocity) pickup position / L
constexpr float kLimit = 0.8f;       // safety limiter ceiling (-1.9 dBFS, leaves room for the decimator overshoot)
constexpr float kHairK = 1e4f;       // tangential stiffness of the bow at the contact (N/m)
constexpr float kHairR = 1.f;        // and its damping (N s/m)
constexpr float kSymGain = 1.5f;     // sympathetic strings at Sympathie = 1 (relative bridge force)
// output calibration of the exciters relative to the bow (-12 dBFS peak at velocity 0.8), external force scale
constexpr float kExcGain[Friction::kNumExciters] = {1.f, 0.6f, 1.4f, 1.f, 1.f};
constexpr float kBareExcGain = 0.6f;  // the bare string (no body filter) is brighter / louder with the other exciters
constexpr float kExtForce[Friction::kNumExciters] = {0.f, 0.f, 0.f, 0.25f, 2.5f};

inline float smoothstep01(float x) { x = clampf(x, 0.f, 1.f); return x * x * (3.f - 2.f * x); }
inline bool struckExc(int e) { return e == Friction::kPluck || e == Friction::kStrike; }
inline uint32_t hashMix(uint32_t h, uint32_t v) { h ^= v + 0x9E3779B9u + (h << 6) + (h >> 2); return h; }
}  // namespace

const ModelSpec& modelSpec(int m) { return kModels[std::max(0, std::min(m, kNumModels - 1))]; }
const MaterialSpec& materialSpec(int m) { return kMaterials[std::max(0, std::min(m, kNumMaterials - 1))]; }

float betaLaw(float beta) {
    // measured centre of the cold-start band: Phi ~ beta^-0.75 up to beta = 0.13 (F ~ beta^-1.75), then about constant
    return std::pow(kBetaRef / clampf(beta, 0.005f, 0.13f), 0.75f);
}

float attackNumber(const ModelSpec& md, float beta, float f0) {
    const float c = md.phiC * std::pow(std::min(1.f, std::max(f0, 1.f) / md.phiKnee), md.phiSlope);
    return c * betaLaw(beta);
}

float forceNumber(const ModelSpec& md, float force, float beta, float f0) {
    return kSustain * attackNumber(md, beta, f0) * std::pow(8.f, 2.f * (clampf(force, 0.f, 1.f) - 0.5f));
}

}  // namespace friction

// ===========================================================================
using namespace friction;

void Friction::addParams(ParamBuilder& b) {
    // Indices are checked against the Param enum (tests/engines/test_friction.cpp).
    b.setSection("Modèle");
    b.choice("model", "Modèle", {"Violon", "Alto", "Violoncelle", "Contrebasse", "Corde nue"}, 0);
    b.setSection("Excitation");
    b.choice("exciter", "Excitateur", {"Archet", "Pincé", "Frappé", "Souffle", "Entrée"}, 0);
    b.f("force", "Force", 0.f, 1.f, 0.5f);
    b.f("speed", "Vitesse", 0.f, 1.f, 0.5f);
    b.f("position", "Position", 0.f, 1.f, 0.5f);
    b.f("width", "Largeur", 0.f, 1.f, 0.4f);
    b.f("attack", "Attaque", 5.f, 1500.f, 80.f, 0.35f, "ms");
    b.f("release", "Relâche", 20.f, 3000.f, 250.f, 0.35f, "ms");
    b.setSection("Contact");
    b.f("rosin", "Colophane", 0.f, 1.f, 0.5f);
    b.f("thermal", "Thermique", 0.f, 1.f, 0.5f);
    b.f("grain", "Grain", 0.f, 1.f, 0.3f);
    b.f("hardness", "Dureté", 0.f, 1.f, 0.5f);
    b.setSection("Corde");
    b.choice("material", "Matériau", {"Boyau", "Synthétique", "Acier"}, 1);
    b.f("stiffness", "Raideur", 0.f, 1.f, 0.3f);
    b.f("damping", "Amorti", 0.f, 1.f, 0.4f);
    b.f("hfdamping", "Amorti aigu", 0.f, 1.f, 0.4f);
    b.i("modes", "Modes", 8, kMaxModes, 64);
    b.setSection("Corps");
    b.f("body", "Corps", 0.f, 1.f, 0.6f);
    b.f("pickup", "Micro", 0.f, 1.f, 0.f);
    b.f("sympathy", "Sympathie", 0.f, 1.f, 0.35f);
    b.f("halo", "Halo", 0.f, 1.f, 0.6f);
    b.setSection("Jeu");
    b.f("vibrato", "Vibrato", 0.f, 1.f, 0.4f);
    b.f("glide", "Glissando", 0.f, 1000.f, 80.f, 0.4f, "ms");
    b.choice("harmonic", "Flageolet", {"Non", "2", "3", "4"}, 0);
    b.choice("mode", "Mode", {"Poly", "Mono legato"}, 0);
    b.i("voices", "Voix", 1, kMaxVoices, 6);
}

Friction::Friction() {
    p_[kModel] = 0.f; p_[kExciter] = 0.f; p_[kHardness] = 0.5f; p_[kForce] = 0.5f; p_[kSpeed] = 0.5f; p_[kPosition] = 0.5f; p_[kWidth] = 0.4f;
    p_[kAttack] = 80.f; p_[kRelease] = 250.f; p_[kRosin] = 0.5f; p_[kThermal] = 0.5f; p_[kGrain] = 0.3f;
    p_[kMaterial] = 1.f; p_[kStiffness] = 0.3f; p_[kDamping] = 0.4f; p_[kHfDamping] = 0.4f; p_[kModes] = 64.f;
    p_[kBody] = 0.6f; p_[kPickup] = 0.f; p_[kSympathy] = 0.35f; p_[kHalo] = 0.6f;
    p_[kVibrato] = 0.4f; p_[kGlide] = 80.f; p_[kHarmonic] = 0.f; p_[kMode] = 0.f; p_[kVoices] = 6.f;
}

void Friction::prepare(double sampleRate, int maxBlock) {
    fs_ = sampleRate;
    fsf_ = (float)sampleRate;
    maxBlock_ = std::max(1, maxBlock);
    os_ = oversampling(quality_);  // the host asked oversampling(quality) just before preparing at that rate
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
    sym_.prepare(fsf_);
    symDirty_ = true;
    bodyIn_.assign((size_t)maxBlock_, 0.f);
    pickIn_.assign((size_t)maxBlock_, 0.f);
    mixL_.assign((size_t)maxBlock_, 0.f);
    mixR_.assign((size_t)maxBlock_, 0.f);
    inBuf_.assign((size_t)maxBlock_, 0.f);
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
        v.designKey = v.bridgeKey = 0;
        v.expr = false;
        v.gw = 0.f;
    }
    alloc_ = VoiceAllocator<kMaxVoices>();
    stackN_ = 0;
    body_.reset();
    sym_.reset();
    pkLp1_ = pkLp2_ = 0.f;
    limEnv_ = 0.f;
    dcL_.reset();
    dcR_.reset();
    tail_ = 100.f;
    outLevel_ = 0.f;
    gSpeed_ = 0.f;
    gArmed_ = false;
    sForce_ = p_[kForce]; sSpeed_ = p_[kSpeed]; sPos_ = p_[kPosition]; sWidth_ = p_[kWidth];
    sRosin_ = p_[kRosin]; sThermal_ = p_[kThermal]; sGrain_ = p_[kGrain]; sStiff_ = p_[kStiffness];
    sDamp_ = p_[kDamping]; sHf_ = p_[kHfDamping]; sBody_ = p_[kBody]; sPick_ = p_[kPickup];
    sSym_ = p_[kSympathy]; sHalo_ = p_[kHalo]; sHard_ = p_[kHardness];
    extPos_ = 0.0;
}

void Friction::setParams(const float* p) {
    for (int i = 0; i < kNumParams; ++i) p_[i] = p[i];
    model_ = std::max(0, std::min((int)(p_[kModel] + 0.5f), kNumModels - 1));
    material_ = std::max(0, std::min((int)(p_[kMaterial] + 0.5f), kNumMaterials - 1));
    modes_ = std::max(8, std::min((int)(p_[kModes] + 0.5f), kMaxModes));
    maxVoices_ = std::max(1, std::min((int)(p_[kVoices] + 0.5f), kMaxVoices));
    harmonic_ = 1 + std::max(0, std::min((int)(p_[kHarmonic] + 0.5f), 3));
    exciter_ = std::max(0, std::min((int)(p_[kExciter] + 0.5f), (int)kNumExciters - 1));
    const bool mono = p_[kMode] >= 0.5f;
    if (mono != mono_) {
        mono_ = mono;
        allNotesOff(false);
    }
    if (model_ != symModel_) symDirty_ = true;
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
    // the sympathetic strings may ring on for many seconds: silent once the output is below -100 dBFS
    if (tail_ > 0.3f && outLevel_ < 1e-5f) return true;
    return sym_.silent() ? tail_ > 3.f : tail_ > 40.f;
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
    // a stopped string ends on the fingertip, not on the nut: a lossy termination (soft flesh) that shortens the
    // sustain, more in the treble; open strings ring on (reached within the first semitone above the open string)
    if (!md.tuned) {
        const float s = smoothstep01((stop - 1.f) / 0.06f);
        d.t60Lo *= 1.f - 0.25f * s;
        d.t60Hi *= 1.f - 0.4f * s;
    }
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

friction::FrictionDesign Friction::frictionDesignFor(int material, float rosin, float thermal, float Z0, int points) {
    const MaterialSpec& mat = materialSpec(material);
    const float col = clampf(rosin, 0.f, 1.f);
    points = std::max(1, std::min(points, kMaxBowPoints));
    FrictionDesign f;
    f.muS = (0.55f + 0.45f * col) * mat.muMul;
    f.muD = (0.30f + 0.10f * col) * mat.muMul;
    // hyperbolic law: the friction drop happens within ~0.2 m/s of sliding; heavier strings are played with softer
    // rosin (cello, double bass), whose drop is spread over higher sliding speeds
    f.v0 = (0.26f - 0.12f * col) * clampf(std::pow(Z0 / 0.3f, 0.3f), 1.f, 2.f);
    f.eps = 1e-4f;
    f.soften = 0.6f * clampf(thermal, 0.f, 1.f);
    f.tauFast = 7e-4f;
    f.tauSlow = 0.25f;
    f.slowShare = 0.4f;
    f.pRef = 0.35f * Z0;
    // tangential compliance of the ribbon at the contact (hair + rosin layer), shared by the contact points
    f.hairK = kHairK / (float)points;
    f.hairR = kHairR / (float)points;
    return f;
}

void Friction::harmonicFinger(float Z0, float f0, float& K, float& R) {
    // a fingertip resting lightly on the string: a damper close to the matched impedance (absorbs the partials that
    // move at the touch point within a few periods), very little stiffness (it does not stop the string)
    R = 1.2f * Z0;
    K = 0.02f * Z0 * f0;
}

int Friction::sympatheticTunings(int model, const int* chord, int nChord, const int* scale, int nScale, float* hz) {
    float c[12], sc[12];
    nChord = std::max(0, std::min(nChord, 12));
    nScale = std::max(0, std::min(nScale, 12));
    for (int i = 0; i < nChord; ++i) c[i] = (float)chord[i];
    for (int i = 0; i < nScale; ++i) sc[i] = (float)scale[i];
    return sympatheticTunings(model, c, nChord, sc, nScale, 12.f, hz);
}

int Friction::sympatheticTunings(int model, const float* chord, int nChord, const float* scale, int nScale, float period,
                                 float* hz) {
    const ModelSpec& md = modelSpec(model);
    float midi[SympatheticBank::kMaxStrings];
    int n = 0;
    auto add = [&](float m) {
        for (int i = 0; i < n; ++i) if (std::fabs(midi[i] - m) < 1e-3f) return;
        if (n < SympatheticBank::kMaxStrings) midi[n++] = m;
    };
    auto toMidi = [](float f) { return (float)std::lround(69.f + 12.f * std::log2(f / 440.f)); };
    // the instrument's own open strings, which ring along with every note they share partials with
    if (!md.tuned) for (int s = 0; s < kStrings; ++s) add(toMidi(md.str[s].f));
    // extra sympathetic strings (viola d'amore): chord tones over two periods (octaves) from the lowest open string,
    // then the other scale tones in the upper period (the bass and the bare string get them an octave higher / at C3).
    // Pitches are those of the tuning in use (microtonal), folded by its period (12 semitones = octave).
    float base = md.tuned ? 48.f : toMidi(md.str[0].f);
    if (model == Friction::kBass) base += 12.f;
    const float P = period > 0.5f ? period : 12.f;
    auto place = [base, P](float pitch, int oct) {
        float r = std::fmod(pitch - base, P);
        if (r < 0.f) r += P;
        return base + r + P * (float)oct;
    };
    if (nChord > 0) {
        for (int oct = 0; oct < 2; ++oct)
            for (int i = 0; i < nChord; ++i) add(place(chord[i], oct));
        for (int i = 0; i < nScale; ++i) add(place(scale[i], 1));
    }
    for (int i = 0; i < n; ++i) hz[i] = midiToHz(midi[i]);
    return n;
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

void Friction::chooseString(Voice& v, float note) {
    // natural harmonics: the string sounds at note / m with the finger lightly on the node at 1 - 1/m of its length
    v.harm = harmonic_;
    const float fs = midiToHz(note) / (float)v.harm;
    v.str = stringFor(model_, fs);
    const ModelSpec& md = modelSpec(model_);
    v.open = !md.tuned && v.harm == 1 && std::fabs(std::log2(fs / md.str[v.str].f)) < 0.02f;
}

friction::FrictionDesign Friction::frictionDesign(const Voice& v) const {
    if (v.exc == kPluck) return pluckDesignFor(sHard_, 1);
    FrictionDesign f = frictionDesignFor(material_, sRosin_, sThermal_, v.s.stringDesign().Z0, bowPoints());
    // Dureté on the bow: slack .. tight hair (tangential stiffness x0.5 .. x2)
    const float h = std::pow(2.f, 2.f * (clampf(sHard_, 0.f, 1.f) - 0.5f));
    f.hairK *= h;
    return f;
}

friction::FrictionDesign Friction::pluckDesignFor(float hardness, int points) {
    // the fingertip / plectrum grips the string (static friction of skin or plastic), its compliance and damping
    // in series: soft flesh (2 kN/m, 3 N s/m) .. a stiff plectrum (100 kN/m, 0.06 N s/m)
    const float h = clampf(hardness, 0.f, 1.f);
    points = std::max(1, points);
    FrictionDesign f;
    f.muS = 0.9f;
    f.muD = 0.6f;
    f.v0 = 0.1f;
    f.eps = 1e-4f;
    f.soften = 0.f;
    f.pRef = 1.f;
    f.hairK = 2e3f * std::pow(50.f, h) / (float)points;
    f.hairR = 3.f * std::pow(0.02f, h) / (float)points;
    return f;
}

friction::HammerDesign Friction::hammerDesignFor(float hardness, float Z0, float f0, float x, float w) {
    // felt (contact ~2.5 ms against a rigid surface, exponent 2.8, lossy) .. hard wood / metal (0.12 ms, 1.6)
    const float h = clampf(hardness, 0.f, 1.f);
    HammerDesign d;
    const float M = Z0 / (2.f * std::max(f0, 10.f));  // string mass
    d.mass = (1.2f - 1.f * h) * M;  // felt hammers are heavier than a hard stick
    const float tau = 2.5e-3f * std::pow(0.048f, h);
    const float klin = d.mass * (kPi / tau) * (kPi / tau);
    d.p = 2.8f - 1.2f * h;
    d.K = klin / (d.p * std::pow(3e-4f, d.p - 1.f));  // that stiffness at 0.3 mm of compression
    d.lambda = 0.05f + 0.5f * (1.f - h);
    d.x = clampf(x, 0.01f, 0.5f);
    d.width = clampf(w, 0.f, 0.1f);
    return d;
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
    v.lift = 0.f;
    v.pendStroke = false;
    v.compG = -1.f;
    v.vel = vel;
    v.velSpeed = 0.3f + 0.7f * std::pow(vel, 1.2f);
    // accent ("bite"): extra force at the start of the stroke, stronger for loud notes
    v.bite = (0.05f + 0.35f * vel * vel) * (bowChange ? 0.5f : 1.f);
    v.biteTau = clampf(0.03f + 0.15f * A, 0.03f, 0.25f);
    if (v.exc == kPluck || v.exc == kStrike) {
        const StringDesign& d = v.s.stringDesign();
        float beta = exciterBeta(sPos_);
        if (v.harm > 1) beta = std::min(beta, 0.16f / (float)v.harm);
        const float strength = std::sqrt(forceScale_);  // Force: a firmer pluck / a faster hammer (+-9 dB)
        if (v.exc == kPluck) {
            // the finger / plectrum takes the string and lets go when the string pulls back with mu_s times the grip:
            // release displacement 0.4 .. 3 mm with the velocity (static stiffness 2 Z0 f0 / (beta (1 - beta)))
            // (lower strings are plucked wider: the release displacement grows as ~1 / f0, 1 mm at A4 .. 6 mm on a bass)
            const float Ks = 2.f * d.Z0 * d.f0 / (beta * (1.f - beta));
            const float ur = std::min((0.4e-3f + 2.6e-3f * vel * vel) * strength * std::pow(220.f / d.f0, 0.9f), 8e-3f);
            v.pluckF = Ks * ur / pluckDesignFor(sHard_).muS;
            v.pluckV = 0.3f + 0.5f * vel;
            v.dir = bowChange ? -v.dir : v.dir;
            // the fingertip rolls off the string (~1.5 ms), a plectrum snaps off (~30 us)
            v.s.setReleaseOnSlip(true, 1.5e-3f * std::pow(0.02f, clampf(sHard_, 0.f, 1.f)));
            v.s.rearm();
        } else {
            v.s.setHammer(true, hammerDesignFor(sHard_, d.Z0, d.f0, beta,
                                                widthFor(model_, v.str, d.f0, sWidth_) * (1.5f - 1.3f * clampf(sHard_, 0.f, 1.f))));
            v.s.strike((0.3f + 2.7f * std::pow(vel, 1.5f)) * strength * std::pow(d.f0 / 220.f, 0.5f), 0.5e-3f);
            v.stage = 3;  // the hammer flies back by itself: the string rings
            v.fm = 0.f;
            v.speed = 0.f;
        }
    }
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
    v.exprNote = note;
    v.expr = false;
    v.xP = 0.f; v.xT = 0.5f; v.xB = 0.f;
    v.sP = 1.f; v.sT = 0.5f;
    if (fresh) {
        v.stage = 0;
        v.fm = v.speed = 0.f;
        v.sB = 0.f;
        chooseString(v, note);
        v.exc = exciter_;
        v.s.reset();
        if (v.exc != kStrike) v.s.setHammer(false, HammerDesign());
        v.s.setReleaseOnSlip(v.exc == kPluck, 1e-3f);
        v.frictionKey = 0;
        const int k = std::max(0, std::min(127, (int)std::lround(note)));
        v.ear = v.exc == kBow ? learned_[k] : 0.f;
        v.bLp1 = v.bLp2 = v.bHp = 0.f;
        v.curE = 0.f;
        const float f0 = clampf(midiToHz(note), 20.f, 0.2f * fsf_) / (float)v.harm;
        designString(v, f0 * std::exp2(v.ear / 1200.f), false);
        v.earSeen = v.s.slipCount();
        v.rampInit = false;
        v.compG = -1.f;
        v.level = v.quiet = 0.f;
        v.nzLp = v.nzHp = 0.f;
        v.calF0 = -1.f;
        v.frictionKey = 0;
        v.dying = false;
        v.lift = 0.f;
        v.damp = 1.f;
        v.s.setExtraDamping(1.f);
        v.finger = false;
        v.s.setFinger(false, 0.5f, 0.f, 0.f);
        v.gw = gest_.active ? 1.f : 0.f;
        if (gest_.active) v.dir = gDir_;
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
    // expression belongs to the new note (its bend glides back to 0)
    v.exprNote = note;
    v.expr = false;
    v.xB = 0.f;
    v.sP = 1.f;
    v.sT = 0.5f;
    // a string change when the new note lies below the current open string, or a change of harmonic
    const float fsNew = midiToHz(note) / (float)harmonic_;
    if (harmonic_ != v.harm || fsNew < modelSpec(model_).str[v.str].f * 0.999f) {
        chooseString(v, note);
        v.designKey = 0;
    } else {
        const ModelSpec& md = modelSpec(model_);
        v.open = !md.tuned && v.harm == 1 && std::fabs(std::log2(fsNew / md.str[v.str].f)) < 0.02f;
    }
    if (legato) {
        // (plucked / struck strings: a left-hand slur, no new attack while the string still rings)
        const bool ringing = (v.exc == kPluck || v.exc == kStrike) && v.level > 1e-4f;
        if ((v.stage == 0 || v.stage == 3) && !ringing) {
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

void Friction::control(Voice& v, float dt, float& targV, float& targF, float& targG, float& targPG, float& targE) {
    const ModelSpec& md = modelSpec(model_);
    // a real bow cannot reach its speed in less than ~12 ms (beyond ~50 m/s^2 no attack reaches Helmholtz motion)
    const float A = std::max(p_[kAttack] * 0.001f, 0.012f) * md.speak;
    const float R = std::max(p_[kRelease] * 0.001f, 0.02f);

    // ---- live gesture: weight of the hand on the bow (fast in, smooth return to the player's own stroke)
    {
        const float tgt = gest_.active ? 1.f : 0.f;
        v.gw += (tgt - v.gw) * (1.f - std::exp(-dt / (tgt > v.gw ? 0.01f : 0.15f)));
        if (!gest_.active && v.gw < 1e-3f) v.gw = 0.f;
        if (gest_.active) {  // the player's own stroke follows the hand's direction (no reversal on return)
            v.dir = gDir_;
            v.bcDur = 0.f;
        }
    }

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

    // ---- per-note expression: pressure -> bow dynamics (speed and force together), timbre -> contact point
    {
        const float a = 1.f - std::exp(-dt / 0.025f);
        if (v.expr) {
            const float dyn = 0.12f + 1.1f * std::pow(clampf(v.xP, 0.f, 1.f), 0.75f);
            v.sP += a * (dyn - v.sP);
            v.sT += a * (v.xT - v.sT);
        }
        v.sB += (1.f - std::exp(-dt / 0.006f)) * (v.xB - v.sB);
    }

    // ---- humanisation: slow wander of force, speed and contact point
    const float nF = v.nF.tick(v.rng), nV = v.nV.tick(v.rng), nP = v.nP.tick(v.rng);

    // ---- left hand: glide + bend + vibrato (mostly below the note; none on an open string, little on a harmonic)
    v.vibT += dt;
    const float venv = smoothstep01((v.vibT - 0.25f) / 0.45f);
    const float vibAmt = clampf(p_[kVibrato], 0.f, 1.f) * (v.open ? 0.f : (v.harm > 1 ? 0.3f : 1.f));
    const float rate = (5.f + 1.2f * clampf(p_[kVibrato], 0.f, 1.f)) * v.vibRateVar * (1.f + 0.04f * v.nVib.tick(v.rng));
    v.vibPhase += kTwoPi * rate * dt;
    if (v.vibPhase > kTwoPi) v.vibPhase -= kTwoPi;
    const float vibC = 36.f * vibAmt * venv * (0.5f * std::sin(v.vibPhase) - 0.2f);
    const float fT = clampf(midiToHz(v.pitchCur + v.sB + 0.01f * vibC), 20.f, 0.2f * fsf_);
    if (v.exc == kBow) earUpdate(v, fT);  // the ear follows the stick-slip period: bowed notes only
    const float f0 = fT * std::exp2(v.ear * (1.f / 1200.f)) / (float)v.harm;  // the string's fundamental

    // ---- string: (re)design when the string settings changed, else a fast retune; two-way bridge
    if (v.designKey != designKey_) designString(v, f0, true);
    else v.s.setPitch(f0);
    if (v.bridgeKey != bridgeKey_) {
        v.s.setBridge(bridge_);
        v.bridgeKey = bridgeKey_;
    }
    const OpenString& os = md.str[v.str];
    // timbre (MPE brightness): towards the bridge and relatively heavier (brighter), or towards the fingerboard and
    // lighter (sweeter)
    float pos = sPos_;
    if (v.expr) pos -= 0.6f * (v.sT - 0.5f);
    pos = v.gw * gPos_ + (1.f - v.gw) * pos;
    float beta = v.exc == kBow ? positionToBeta(clampf(pos, 0.f, 1.f)) * (1.f + 0.025f * nP)
                               : std::round(exciterBeta(pos) * 1000.f) / 1000.f;
    // harmonics: the bow plays the segment between the bridge and the first node, close to its end
    if (v.harm > 1) beta = std::min(beta, 0.16f / (float)v.harm);
    // (pluck / strike: a soft fingertip or felt touches a wider stretch of string than a plectrum or a hard stick)
    const float width = widthFor(model_, v.str, f0, sWidth_) * (struckExc(v.exc) ? 1.5f - 1.3f * clampf(sHard_, 0.f, 1.f) : 1.f);
    v.s.setBow(beta, width, v.exc == kBow ? bowPoints() : 1);
    const uint32_t fkey = hashMix(frictionKey_, (uint32_t)v.exc) | 1u;
    if (v.frictionKey != fkey) {
        v.s.setFriction(frictionDesign(v));
        v.frictionKey = fkey;
    }
    if (v.exc == kStrike) {
        const StringDesign& sd = v.s.stringDesign();
        v.s.setHammer(true, hammerDesignFor(sHard_, sd.Z0, sd.f0, beta, std::round(width * 500.f) / 500.f));
    }

    // ---- left-hand finger: a light touch on the node for harmonics; once the bow has left, the finger stays a
    // moment, then relaxes (stopped notes: the string is damped by the soft fingertip; harmonics: released)
    const bool struck = v.exc == kPluck || v.exc == kStrike;  // free vibration: the hand mutes after the key
    if (struck ? !v.gate : v.stage >= 2) v.lift += dt;
    else v.lift = 0.f;
    const float relax = 0.2f + R;
    if (v.harm > 1 && v.lift < relax) {
        float K, Rf;
        harmonicFinger(os.z0, v.s.stringDesign().f0, K, Rf);
        v.s.setFinger(true, 1.f - 1.f / (float)v.harm, K, Rf);
        v.finger = true;
    } else if (v.finger) {
        v.s.setFinger(false, 0.5f, 0.f, 0.f);
        v.finger = false;
    }
    {
        float damp = 1.f;
        if (struck) damp = 1.f + 6.f * smoothstep01((v.lift - R) / 0.15f);
        else if (!v.open && !md.tuned && v.harm == 1) damp = 1.f + 0.8f * smoothstep01((v.lift - relax) / 0.3f);
        damp = std::round(damp * 40.f) / 40.f;
        if (damp != v.damp) {
            v.damp = damp;
            v.s.setExtraDamping(damp);
        }
    }

    // ---- bow speed and force (velocity: faster, slightly heavier bow; the force follows the speed so that the
    // stroke stays in the same Schelleng regime)
    const float vel = v.vel;
    const float vParam = vParam_;
    const float vs = vParam * v.velSpeed * (1.f + 0.03f * nV);
    const float dynV = v.expr ? v.sP : 1.f;
    const float dynF = v.expr ? v.sP * (0.85f + 0.3f * clampf(v.xP, 0.f, 1.f)) * std::pow(1.8f, 2.f * (v.sT - 0.5f)) : 1.f;
    const float vOwn = vs * v.speed * dynV;
    const float Y = std::max(v.s.admittance(), 1e-6f);
    if (std::fabs(f0 - v.calF0) > 0.03f * v.calF0) {  // pitch-dependent force calibration (cached)
        v.calF0 = f0;
        v.calPhi = attackNumber(md, kBetaRef, f0);
    }
    // force per unit bow speed at the centre of the cold-start band (attack)
    // (harmonics: the bow position counts relative to the vibrating segment, bridge to first node)
    const float law = v.calPhi * betaLaw(beta * (float)v.harm) / (Y * kDmuRef * beta);
    // the player attacks inside the cold-start band (the Force setting only colours it), then settles on the
    // sustain force of the setting while the Helmholtz motion holds (much wider band)
    if (v.stage == 1) {
        const float att = std::pow(forceScale_, 0.2f), sus = kSustain * forceScale_;
        v.fset = att + (sus - att) * smoothstep01((v.t - 0.5f * A) / (A + 0.25f));
    }
    const float FOwn = std::max(0.f, v.fm * law * v.fset * ((0.85f + 0.3f * vel) / kVelRef) * (1.f + 0.05f * nF) * vs * dynF);
    // an arm and a bow cannot press harder than a few newtons (heavier on the larger instruments)
    const float fCap = 6.f * std::pow(md.str[0].z0 / 0.3f, 0.7f);
    targV = vOwn;
    targF = std::min(FOwn, fCap);
    targE = 0.f;
    float fComp = forceComp_;
    // the hand of a live gesture: speed curve (fine control of slow bowing), force from the pressure, following the
    // speed in part (an arm keeps a slow stroke lighter) so that the stroke stays inside the Helmholtz band
    const float vMax = 0.6f * md.speed, vRef = vMax * 0.379f;  // gesture speed 0.5
    const float gEnv = v.stage == 1 ? 1.f : (v.stage == 2 ? std::exp(-v.tRel / (0.8f * R)) : 0.f);
    const float gF = std::pow(8.f, 2.f * (clampf(gPress_, 0.f, 1.f) - 0.5f));
    if (v.exc == kBow && v.gw > 0.f) {
        const float vG = (float)gDir_ * vMax * std::pow(clampf(gSpeed_, 0.f, 1.f), 1.4f) * gEnv;
        // like the player: a stroke starts in the cold-start band and settles on the sustain force (pressure 0.5)
        const float gSet = kSustain + (1.f - kSustain) * std::exp(-gStrokeT_ / 0.12f);
        const float FG = std::min(v.fm, 1.f) * law * gF * gSet * vRef * std::max(0.15f, std::pow(std::fabs(vG) / vRef, 0.6f)) * (1.f + 0.05f * nF);
        targV = v.gw * vG + (1.f - v.gw) * vOwn;
        targF = std::min(v.gw * FG + (1.f - v.gw) * FOwn, fCap);
        fComp = v.gw * (gF > 1.f ? std::pow(gF, -0.35f) : 1.f) + (1.f - v.gw) * forceComp_;
    } else if (v.exc == kPluck) {
        // the finger / plectrum moves across, the string follows until it slips away (then the core lets go)
        targV = v.stage == 1 ? (float)v.dir * v.pluckV * std::min(1.f, v.t / 0.002f) : 0.f;
        targF = v.stage == 1 ? v.pluckF : 0.f;
    } else if (v.exc == kStrike) {
        targV = targF = 0.f;
    } else if (v.exc == kBreath || v.exc == kInput) {
        // a force at the excitation point: breath noise or the audio input, with the stroke's envelope (attack,
        // sustain, release), the note velocity, per-note pressure and the Force setting; a live gesture blows / bows
        targV = targF = 0.f;
        float env = std::fabs(v.speed) * dynV * (0.3f + 0.7f * vel) * std::sqrt(forceScale_);
        if (v.gw > 0.f) env = v.gw * std::pow(clampf(gSpeed_, 0.f, 1.f), 1.4f) * 2.6f * std::sqrt(gF) * gEnv + (1.f - v.gw) * env;
        targE = env * kExtForce[v.exc] * os.z0 * (1.f + 0.05f * nF);
    }

    // ---- output gain: partial compensation of the v / beta amplitude law and of the string impedance; frozen
    // once the bow leaves so a ringing string does not follow later parameter moves
    // raucous strokes stay louder than the Helmholtz centre, but not by the +12 dB of the raw string
    const float comp = v.exc == kBow ? std::pow(beta / kBetaRef, 0.9f) * std::pow(0.164f / vParam, 0.65f) * fComp
                                     : kExcGain[v.exc] * (md.tuned ? kBareExcGain : 1.f);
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
    float vb[kSub], fb[kSub], nz[kSub], br[kSub], pk[kSub], ex[kSub];
    const float fs = fsf_;
    const float aLp = 1.f - std::exp(-kTwoPi * std::min(5000.f, 0.4f * fs) / fs);
    const float aHp = 1.f - std::exp(-kTwoPi * 300.f / fs);
    // band-limited rosin noise, normalised to a unit deviation at 48 kHz-like bandwidths (bowed notes only)
    const float sigma = v.exc == kBow ? 0.08f * clampf(sGrain_, 0.f, 1.f) * std::sqrt((2.f - aLp) / aLp) * 0.577f * 3.f : 0.f;
    // breath: white noise through two low-pass poles (Dureté: 400 Hz .. 12 kHz) and a high-pass under the note
    const bool useExt = v.exc == kBreath || v.exc == kInput;
    const float aB = 1.f - std::exp(-kTwoPi * std::min(400.f * std::pow(30.f, clampf(sHard_, 0.f, 1.f)), 0.4f * fs) / fs);
    const float aBh = 1.f - std::exp(-kTwoPi * std::min(0.5f * v.s.pitch(), 0.4f * fs) / fs);
    const float gB = std::sqrt(12.f / aB);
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
        float tV, tF, tG, tPG, tE;
        control(v, dt, tV, tF, tG, tPG, tE);
        const float gOut = v.dying ? 0.f : gEnd;
        tG *= gOut;
        tPG *= gOut;
        if (!v.rampInit) {
            v.curV = tV; v.curF = tF; v.curG = tG; v.curPG = tPG;
            v.rampInit = true;
        }
        if (useExt) {
            const float dE = (tE - v.curE) / (float)m;
            float cE = v.curE;
            if (v.exc == kBreath) {
                float l1 = v.bLp1, l2 = v.bLp2, h = v.bHp;
                Rng& rb = v.rng;
                for (int j = 0; j < m; ++j) {
                    cE += dE;
                    l1 += aB * (rb.bi() - l1);
                    l2 += aB * (l1 - l2);
                    h += aBh * (l2 - h);
                    ex[j] = cE * gB * (l2 - h);
                }
                v.bLp1 = flushDenorm(l1); v.bLp2 = flushDenorm(l2); v.bHp = flushDenorm(h);
            } else {
                const float* in = inBuf_.data() + off;
                for (int j = 0; j < m; ++j) {
                    cE += dE;
                    ex[j] = cE * in[j];
                }
            }
            v.curE = tE;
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
        v.s.process(vb, fb, nz, br, usePick ? pk : nullptr, m, useExt ? ex : nullptr);
        if (v.exc == kPluck && v.stage == 1 && (v.s.released() || v.t > 0.08f)) {
            v.stage = 3;  // the string got away from the finger (or the finger gives up): it rings
            v.fm = 0.f;
            v.speed = 0.f;
        }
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
        updateGesture((float)n / fsf_);
        // nothing sounds: the smoothed parameters go straight to their values (the next note starts with them)
        sForce_ = p_[kForce]; sSpeed_ = p_[kSpeed]; sPos_ = p_[kPosition]; sWidth_ = p_[kWidth];
        sRosin_ = p_[kRosin]; sThermal_ = p_[kThermal]; sGrain_ = p_[kGrain]; sStiff_ = p_[kStiffness];
        sDamp_ = p_[kDamping]; sHf_ = p_[kHfDamping]; sBody_ = p_[kBody]; sPick_ = p_[kPickup];
        sSym_ = p_[kSympathy]; sHalo_ = p_[kHalo]; sHard_ = p_[kHardness];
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
    sSym_ += a * (p_[kSympathy] - sSym_);
    sHalo_ += a * (p_[kHalo] - sHalo_);
    sHard_ += a * (p_[kHardness] - sHard_);
    updateGesture((float)n / fsf_);
    const ModelSpec& md = modelSpec(model_);
    body_.design(md.body, sBody_);
    designKey_ = designKey();
    {
        uint32_t h = 0x9E3779B9u;
        h = hashMix(h, (uint32_t)material_);
        h = hashMix(h, (uint32_t)std::lround(sRosin_ * 500.f));
        h = hashMix(h, (uint32_t)std::lround(sThermal_ * 500.f));
        h = hashMix(h, (uint32_t)bowPoints());
        h = hashMix(h, (uint32_t)std::lround(sHard_ * 200.f));
        frictionKey_ = h | 1u;
    }
    {
        uint32_t h = 0x7F4A7C15u;
        h = hashMix(h, (uint32_t)md.body);
        h = hashMix(h, (uint32_t)std::lround(sBody_ * 40.f));
        if ((h | 1u) != bridgeKey_) {
            bridgeKey_ = h | 1u;
            bridge_ = bridgeCouplingFor(md.body, std::round(sBody_ * 40.f) / 40.f);
        }
    }
    vParam_ = speedToVelocity(sSpeed_) * md.speed;
    forceScale_ = std::pow(8.f, 2.f * (clampf(sForce_, 0.f, 1.f) - 0.5f));
    forceComp_ = forceScale_ > 1.f ? std::pow(forceScale_, -0.35f) : 1.f;
    const bool usePick = sPick_ > 1e-3f || p_[kPickup] > 0.f;
    if (symDirty_) retuneSympathetic();
    sym_.setDecay(0.8f * std::pow(12.5f, clampf(sHalo_, 0.f, 1.f)));

    std::fill(bodyIn_.begin(), bodyIn_.begin() + n, 0.f);
    std::fill(pickIn_.begin(), pickIn_.begin() + n, 0.f);
    // audio input at the internal rate (linear interpolation of the host-rate samples; silence past their end)
    {
        const double step = 1.0 / (double)os_;
        for (int j = 0; j < n; ++j) {
            float x = 0.f;
            if (extIn_ && extN_ > 0) {
                const int i0 = (int)extPos_;
                const float fr = (float)(extPos_ - (double)i0);
                const float a0 = i0 < extN_ ? extIn_[i0] : 0.f, a1 = i0 + 1 < extN_ ? extIn_[i0 + 1] : a0;
                x = a0 + (a1 - a0) * fr;
            }
            inBuf_[(size_t)j] = x;
            extPos_ += step;
        }
    }
    for (auto& v : voices_) if (v.active) renderVoice(v, n, usePick);
    // sympathetic strings: driven by the bowed strings' bridge force, their own bridge force joins it (each sample
    // reads its input before adding to it: no feedback)
    const float symLevel = kSymGain * std::pow(clampf(sSym_, 0.f, 1.f), 1.5f);
    if (symLevel > 1e-5f) sym_.process(bodyIn_.data(), bodyIn_.data(), n, symLevel);
    else if (!sym_.silent()) sym_.reset();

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

// ---------------------------------------------------------------------------
void Friction::updateGesture(float dt) {
    if (!gest_.active) {
        gArmed_ = false;
        return;
    }
    gSpeed_ += (1.f - std::exp(-dt / 0.008f)) * (clampf(gest_.speed, 0.f, 1.f) - gSpeed_);
    gPress_ += (1.f - std::exp(-dt / 0.015f)) * (clampf(gest_.pressure, 0.f, 1.f) - gPress_);
    gPos_ += (1.f - std::exp(-dt / 0.02f)) * (clampf(gest_.position, 0.f, 1.f) - gPos_);
    // the gesture speed has no sign: a stroke that comes to rest and moves again is a bow change
    gStrokeT_ += dt;
    if (gSpeed_ > 0.06f) {
        if (!gArmed_) gStrokeT_ = 0.f;  // a new stroke starts
        gArmed_ = true;
    } else if (gArmed_ && gSpeed_ < 0.025f) {
        gDir_ = -gDir_;
        gArmed_ = false;
    }
}

void Friction::setExternalInput(const float* in, int numSamples) {
    extIn_ = numSamples > 0 ? in : nullptr;
    extN_ = std::max(0, numSamples);
    extPos_ = 0.0;
}

void Friction::setLiveGesture(const LiveGesture& g) {
    if (g.active && !gest_.active) {
        // the hand takes the bow where it is: start from the current values, the stroke continues
        gPress_ = clampf(g.pressure, 0.f, 1.f);
        gPos_ = clampf(g.position, 0.f, 1.f);
        gArmed_ = false;
        for (const auto& v : voices_)
            if (v.active && v.gate && v.stage == 1) { gDir_ = v.dir; break; }
    }
    gest_ = g;
}

void Friction::noteExpression(float note, float pressure, float timbre, float bend) {
    for (auto& v : voices_) {
        if (!v.active || std::fabs(v.exprNote - note) > 1e-3f) continue;
        v.expr = true;
        v.xP = clampf(pressure, 0.f, 1.f);
        v.xT = clampf(timbre, 0.f, 1.f);
        v.xB = clampf(bend, -48.f, 48.f);
    }
}

void Friction::setHarmony(const int* chordPcs, int numChordPcs, const int* scalePcs, int numScalePcs) {
    float c[12], sc[12];
    const int nc = std::max(0, std::min(numChordPcs, 12)), ns = std::max(0, std::min(numScalePcs, 12));
    for (int i = 0; i < nc; ++i) c[i] = (float)chordPcs[i];
    for (int i = 0; i < ns; ++i) sc[i] = (float)scalePcs[i];
    setHarmonyPitches(c, nc, sc, ns, 12.f);
}

void Friction::setHarmonyPitches(const float* chord, int numChord, const float* scale, int numScale, float period) {
    nChord_ = std::max(0, std::min(numChord, 12));
    nScale_ = std::max(0, std::min(numScale, 12));
    for (int i = 0; i < nChord_; ++i) harmChord_[i] = chord[i];
    for (int i = 0; i < nScale_; ++i) harmScale_[i] = scale[i];
    harmPeriod_ = period;
    symDirty_ = true;
}

void Friction::retuneSympathetic() {
    float hz[SympatheticBank::kMaxStrings];
    const int n = sympatheticTunings(model_, harmChord_, nChord_, harmScale_, nScale_, harmPeriod_, hz);
    sym_.setTuning(hz, n);
    symModel_ = model_;
    symDirty_ = false;
}

}  // namespace pnb
