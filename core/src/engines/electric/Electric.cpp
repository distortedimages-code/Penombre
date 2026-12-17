// Penombre — "Electric": electric and electronic keyboards. See Electric.h and docs/electric/README.md.
#include "Electric.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "../Macros.h"
#include "ElectricTables.h"

namespace pnb {

using namespace electric;

float Electric::measureTrim = 1.f;

namespace {

const BeamKey* tableFor(int model) {
    if (model == Electric::kReedPiano) return kReedKeys;
    if (model == Electric::kBellTines) return kBellKeys;
    return kTineKeys;
}

/// Interpolated entry of a table at a (fractional) MIDI pitch.
void keyAt(const BeamKey* T, float pitch, BeamKey& out) {
    const float x = clampf((pitch - T[0].note) / 3.f, 0.f, (float)(kBeamKeys - 1) - 1e-4f);
    const int i = (int)x;
    const float t = x - (float)i;
    const BeamKey& a = T[i];
    const BeamKey& b = T[i + 1];
    out.note = pitch;
    out.length = a.length * std::pow(b.length / a.length, t);
    out.mass = a.mass * std::pow(b.mass / a.mass, t);
    out.omega1 = lerpf(a.omega1, b.omega1, t);
    for (int m = 0; m < kBeamModes; ++m) {
        out.ratio[m] = lerpf(a.ratio[m], b.ratio[m], t);
        out.mmass[m] = lerpf(a.mmass[m], b.mmass[m], t);
        for (int k = 0; k < kBeamPts; ++k) out.shape[m][k] = lerpf(a.shape[m][k], b.shape[m][k], t);
    }
}
float shapeAt(const BeamKey& K, int m, float xi) {
    const float x = clampf(xi, 0.f, 1.f) * (float)(kBeamPts - 1);
    const int i = std::min((int)x, kBeamPts - 2);
    const float t = x - (float)i;
    return lerpf(K.shape[m][i], K.shape[m][i + 1], t);
}
inline float t60ToSigma(float t60) { return 6.9078f / std::max(t60, 1e-3f); }

// amplifier and loudspeaker of each model
const AmpVoicing kAmpTine{30.f, 0.12f, 26.f, 180.f, 2500.f, 75.f, 0.85f, 2200.f, 1.0f, 2.5f, 5200.f, 0.75f, 1.2f};
const AmpVoicing kAmpBell{30.f, 0.10f, 22.f, 180.f, 3000.f, 70.f, 0.8f, 2600.f, 1.0f, 2.0f, 7500.f, 0.7f, 1.0f};
const AmpVoicing kAmpReed{60.f, 0.35f, 30.f, 250.f, 3000.f, 140.f, 1.0f, 1300.f, 0.9f, 4.5f, 6200.f, 0.8f, 1.5f};
const AmpVoicing kAmpOrgan{40.f, 0.18f, 30.f, 150.f, 3500.f, 55.f, 0.8f, 1600.f, 0.8f, 1.5f, 7000.f, 0.7f, 1.6f};

// output calibration of the struck models (velocity 0.8, defaults: about -15 dBFS peak)
constexpr float kTineGain = 0.21f, kBellGain = 0.25f, kReedGain = 0.4f;

inline float softLimit(float x) {
    const float a = std::fabs(x);
    if (a < 0.8f) return x;
    const float y = 0.8f + 0.2f * fastTanh((a - 0.8f) * 5.f);
    return x < 0.f ? -y : y;
}
}  // namespace

// -----------------------------------------------------------------------------------------------------------------
void Electric::addParams(ParamBuilder& b) {
    b.setSection("Model");
    b.choice("model", "Model", {"Tine Piano", "Reed Piano", "Tonewheel Organ", "Ondes", "Bell Tines"}, 0);
    b.setSection("Hammer");
    b.f("hardness", "Hardness", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("strike", "Strike point", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("dynamics", "Dynamics", 0.f, 100.f, 60.f, 1.f, "%");
    b.f("mech", "Mechanics", 0.f, 100.f, 20.f, 1.f, "%");
    b.setSection("Tine / Reed");
    b.f("decay", "Sustain", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("bell", "Bell", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("bar", "Tone bar", 0.f, 100.f, 35.f, 1.f, "%");
    b.f("damper", "Damper", 0.f, 100.f, 50.f, 1.f, "%");
    b.setSection("Pickup");
    b.f("pickup", "Pickup", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("voicing", "Voicing", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("coil", "Coil tone", 0.f, 100.f, 50.f, 1.f, "%");
    b.setSection("Amp");
    b.f("drive", "Drive", 0.f, 100.f, 15.f, 1.f, "%");
    b.f("tone", "Tone", -100.f, 100.f, 0.f, 1.f, "%");
    b.f("speaker", "Speaker", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("level", "Level", -24.f, 12.f, 0.f, 1.f, "dB");
    b.setSection("Drawbars");
    b.i("db16", "16'", 0, 8, 8);
    b.i("db513", "5⅓'", 0, 8, 8);
    b.i("db8", "8'", 0, 8, 8);
    b.i("db4", "4'", 0, 8, 0);
    b.i("db223", "2⅔'", 0, 8, 0);
    b.i("db2", "2'", 0, 8, 0);
    b.i("db135", "1⅗'", 0, 8, 0);
    b.i("db113", "1⅓'", 0, 8, 0);
    b.i("db1", "1'", 0, 8, 0);
    b.setSection("Organ");
    b.f("click", "Key click", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("leakage", "Leakage", 0.f, 100.f, 30.f, 1.f, "%");
    b.choice("tuning", "Tuning", {"Gears", "Exact"}, 0);
    b.setSection("Percussion");
    b.choice("perc", "Percussion", {"Off", "On"}, 0);
    b.choice("percharm", "Harmonic", {"Second", "Third"}, 1);
    b.choice("percdecay", "Perc. decay", {"Fast", "Slow"}, 0);
    b.choice("percvol", "Perc. volume", {"Normal", "Soft"}, 0);
    b.setSection("Vibrato");
    b.choice("scanner", "Scanner", {"Off", "V1", "V2", "V3", "C1", "C2", "C3"}, 0);
    b.setSection("Ondes");
    b.choice("wave", "Wave", {"Sine", "Peak", "Square", "Creux", "Nasal"}, 0);
    b.f("bright", "Brightness", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("breath", "Breath", 0.f, 100.f, 3.f, 1.f, "%");
    b.f("touch", "Touch", 0.f, 100.f, 35.f, 1.f, "%");
    b.f("release", "Release", 0.f, 100.f, 40.f, 1.f, "%");
    b.choice("hands", "Players", {"Solo", "Duo"}, 0);
    b.setSection("Ribbon");
    b.choice("play", "Play", {"Ribbon", "Keyboard"}, 0);
    b.f("glide", "Glide", 0.f, 100.f, 40.f, 1.f, "%");
    b.f("vibdepth", "Vibrato", 0.f, 100.f, 35.f, 1.f, "%");
    b.f("vibrate", "Vibrato rate", 3.f, 8.f, 5.6f, 1.f, "Hz");
    b.f("vibdelay", "Vibrato delay", 0.f, 100.f, 35.f, 1.f, "%");
    b.setSection("Speakers");
    b.f("principal", "Principal", 0.f, 100.f, 85.f, 1.f, "%");
    b.f("palme", "Palme", 0.f, 100.f, 30.f, 1.f, "%");
    b.f("metal", "Métallique", 0.f, 100.f, 0.f, 1.f, "%");
    b.choice("palmetuning", "Palme tuning", {"Chromatic", "Harmony"}, 1);
    b.f("palmering", "Palme ring", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("gong", "Gong", 0.f, 100.f, 40.f, 1.f, "%");
    b.setSection("Voices");
    b.i("voices", "Polyphony", 1, kMaxVoices, 12);
    Organic::addParams(b, 50.f, 30.f);
    static const LayerItem kLayer[8] = {
        {"model", nullptr, {}},
        {"m_tone", "Tone", {{"voicing", 0.35f}, {"coil", 0.3f}, {"tone", 0.25f}, {"bright", 0.4f}}},
        {"m_bark", "Bark", {{"pickup", 0.4f}, {"drive", 0.35f}, {"hardness", 0.25f}, {"gong", 0.3f}}},
        {"m_decay", "Decay", {{"decay", 0.4f}, {"damper", -0.35f}, {"release", 0.4f}, {"palmering", 0.3f}}},
        {"m_bell", "Bell", {{"bell", 0.45f}, {"hardness", 0.15f}, {"click", 0.4f}, {"leakage", 0.2f}, {"breath", 0.2f}}},
        {"m_drawbars", "Drawbars", {{"db4", 0.5f}, {"db223", 0.4f}, {"db2", 0.4f}, {"db135", 0.3f}, {"db1", 0.3f}}},
        {"m_speakers", "Speakers", {{"palme", 0.45f}, {"metal", 0.4f}, {"principal", -0.3f}, {"speaker", 0.35f}}},
        {"m_motion", "Motion", {{"vibdepth", 0.4f}, {"vibdelay", -0.25f}, {"life", 0.3f}, {"glide", 0.2f}}},
    };
    addLayer(b, kLayer);
}

// -----------------------------------------------------------------------------------------------------------------
Electric::Electric() {
    for (int i = 0; i < kNumParams; ++i) p_[i] = 0.f;
}

void Electric::setInstanceSeed(uint32_t seed) {
    seed_ = seed;
    organic_.setInstrument(seed);
    organ_.setInstance(seed * 0x9E3779B9u + 0x0A6Au);
    ondes_.setInstance(seed * 0x85EBCA6Bu + 0x0DE5u);
    if (prepared_) {
        tube_.prepare(fs_, 0.07f, seed ^ 0x7B0Eu);
        motor_.prepare(fs_, 0.05f, seed ^ 0x307Bu);
        osc_.prepare(fs_, 0.03f, seed ^ 0x05C1u);
    }
}

void Electric::prepare(double sampleRate, int maxBlock) {
    (void)maxBlock;
    fs_ = (float)sampleRate;
    eco_ = fs_ < 60000.f;
    for (auto& v : pool_) v.prepare(fs_);
    organ_.prepare(fs_);
    scanner_.prepare(fs_);
    ondes_.prepare(fs_);
    post_[0].prepare(fs_);
    post_[1].prepare(fs_);
    post_[0].model = post_[1].model = -1;
    postX_ = 1.f;
    dcL_.prepare(fs_, 8.f);
    dcR_.prepare(fs_, 8.f);
    tube_.prepare(fs_, 0.07f, seed_ ^ 0x7B0Eu);
    motor_.prepare(fs_, 0.05f, seed_ ^ 0x307Bu);
    osc_.prepare(fs_, 0.03f, seed_ ^ 0x05C1u);
    organ_.setInstance(seed_ * 0x9E3779B9u + 0x0A6Au);
    ondes_.setInstance(seed_ * 0x85EBCA6Bu + 0x0DE5u);
    prepared_ = true;
    reset();
}

void Electric::reset() {
    for (auto& v : pool_) v.reset();
    for (auto& s : slot_) s = Slot{};
    alloc_ = VoiceAllocator<kMaxVoices>{};
    organ_.reset();
    scanner_.reset();
    ondes_.reset();
    post_[0].reset();
    post_[1].reset();
    dcL_.reset();
    dcR_.reset();
}

float Electric::decayScale() const { return std::pow(3.f, 2.f * p_[kDecay] * 0.01f - 1.f); }
float Electric::damperSigma() const {
    const float d = clampf(p_[kDamper] * 0.01f, 0.f, 1.f);
    const float t60 = 0.035f + 0.9f * (1.f - d) * (1.f - d);
    return t60ToSigma(t60);
}

void Electric::applyModelChange(int m) {
    // the previous instrument stops quickly; its tail still plays through while the new one starts
    if (model_ == kOrgan) organ_.allNotesOff(true);
    else if (model_ == kOndes) ondes_.allNotesOff(true);
    else
        for (auto& v : pool_)
            if (v.active()) v.startFade(0.01f);
    for (auto& s : slot_) s = Slot{};
    alloc_.releaseAll();
    model_ = m;
}

void Electric::setParams(const float* p) {
    for (int i = 0; i < kNumParams; ++i) p_[i] = p[i];
    const int m = std::clamp((int)p_[kModel], 0, kNumModels - 1);
    if (m != model_) applyModelChange(m);
    organic_.setParams(p_[kLife], p_[kWear]);
    // live settings of the ringing tines
    const float ds = decayScale();
    for (int s = 0; s < kMaxVoices; ++s) {
        const Slot& sl = slot_[s];
        if (sl.phys >= 0 && pool_[sl.phys].active()) pool_[sl.phys].setLive(ds, 1.f);
    }
    // organ
    OrganSettings os;
    for (int j = 0; j < kBars; ++j) os.bars[j] = p_[kDb16 + j];
    os.click = p_[kClick] * 0.01f;
    os.leakage = p_[kLeakage] * 0.01f;
    os.exact = p_[kTuning] >= 0.5f;
    os.perc = p_[kPerc] >= 0.5f;
    os.percThird = p_[kPercHarm] >= 0.5f;
    os.percFast = p_[kPercDecay] < 0.5f;
    os.percSoft = p_[kPercVol] >= 0.5f;
    os.life = organic_.life();
    os.wear = organic_.wear();
    organ_.set(os);
    scanner_.setMode(std::clamp((int)p_[kScanner], 0, 6));
    // ondes
    OndesSettings on;
    on.wave = std::clamp((int)p_[kWave], 0, 4);
    on.bright = p_[kBright] * 0.01f;
    on.breath = p_[kBreath] * 0.01f;
    on.touch = p_[kTouch] * 0.01f;
    on.release = p_[kRelease] * 0.01f;
    on.duo = p_[kHands] >= 0.5f;
    on.keyboard = p_[kPlay] >= 0.5f;
    on.glide = p_[kGlide] * 0.01f;
    on.vibDepth = p_[kVibDepth] * 0.01f;
    on.vibRate = p_[kVibRate];
    on.vibDelay = p_[kVibDelay] * 0.01f;
    on.principal = p_[kPrincipal] * 0.01f;
    on.palme = p_[kPalme] * 0.01f;
    on.metal = p_[kMetal] * 0.01f;
    on.palmeHarmony = p_[kPalmeTuning] >= 0.5f;
    on.palmeDecay = p_[kPalmeRing] * 0.01f;
    on.gong = p_[kGong] * 0.01f;
    on.drive = p_[kDrive] * 0.01f;
    on.tone = p_[kTone] * 0.01f;
    on.life = organic_.life();
    on.wear = organic_.wear();
    on.eco = eco_;
    ondes_.set(on);
    levelTarget_ = dbToGain(p_[kLevel]);
}

// -----------------------------------------------------------------------------------------------------------------
float Electric::tineTrim(int model, float pitch) {
    // level across the range, measured (tests/engines/electric/test_electric.cpp "calib"): dB at C1 .. C8 in octaves
    static const float kTine[8] = {-8.0f, -7.4f, -3.9f, -1.4f, -1.9f, -2.9f, -0.9f, 5.7f};
    static const float kBell[8] = {5.8f, 1.3f, -1.9f, 0.3f, 1.9f, 2.3f, 1.6f, 1.9f};
    static const float kReed[8] = {0.5f, -1.2f, -4.6f, 0.6f, 1.8f, 4.0f, 8.5f, 13.2f};
    const float* T = model == kReedPiano ? kReed : (model == kBellTines ? kBell : kTine);
    const float x = clampf((pitch - 24.f) / 12.f, 0.f, 6.999f);
    const int i = (int)x;
    return dbToGain(lerpf(T[i], T[i + 1], x - (float)i));
}

void Electric::designStrike(TineSetup& S, int model, float note, float velocity, const NoteVariation& v) const {
    const BeamKey* T = tableFor(model);
    BeamKey K;
    const float wear = organic_.wear();
    const float uneven = 0.3f + wear;  // how unevenly the instrument is voiced
    const float pitch = note + (organic_.keyCents(note) + v.pitchCents * 0.4f) * 0.01f;
    keyAt(T, pitch, K);
    const float f0 = midiToHz(pitch);
    const float w1 = kTwoPi * f0;
    const float hard = p_[kHardness] * 0.01f, strike = p_[kStrike] * 0.01f, dyn = p_[kDynamics] * 0.01f;
    const float bell = p_[kBell] * 0.01f, bar = p_[kBar] * 0.01f;
    const float pick = p_[kPickup] * 0.01f, voic = p_[kVoicing] * 0.01f;
    const float keyDecay = organic_.keyDecay(note) * v.decay;
    const bool reed = model == kReedPiano, bellM = model == kBellTines;
    // ---- strike point along the tine / reed (from the clamp)
    float xi = reed ? 0.25f + 0.4f * strike : (bellM ? 0.2f + 0.4f * strike : 0.07f + 0.2f * strike);
    xi = clampf(xi + (bellM ? 0.8f : 0.5f) * v.position, 0.03f, 0.92f);
    float phi[kBeamModes], M[kBeamModes];
    for (int m = 0; m < kBeamModes; ++m) {
        phi[m] = shapeAt(K, m, xi);
        M[m] = K.mmass[m] * K.mass;
    }
    // ---- losses (T60 of each mode, seconds)
    const float oct = std::log2(f0 / 261.63f);
    float T1, T2, T3, T4;
    if (reed) {
        T1 = clampf(4.0f * std::exp2(-0.6f * oct), 0.7f, 12.f);
        T2 = 0.35f; T3 = 0.12f; T4 = 0.06f;
    } else if (bellM) {
        T1 = clampf(6.5f * std::exp2(-0.5f * (oct - 1.f)), 1.f, 18.f);
        T2 = clampf(2.2f * std::exp2(-0.5f * oct), 0.4f, 4.f); T3 = 0.5f; T4 = 0.15f;
    } else {
        T1 = clampf(8.0f * std::exp2(-0.65f * oct), 1.2f, 25.f);
        T2 = clampf(0.6f * std::exp2(-0.6f * oct), 0.12f, 1.5f); T3 = 0.22f; T4 = 0.08f;
    }
    T1 *= keyDecay;
    // ---- modes
    int n = 0;
    auto add = [&](float f, float t60, float mass, float phiS, float side, float cx, float cy, float tine) {
        if (n >= kTMax) return;
        S.f[n] = f; S.sigma[n] = t60ToSigma(t60); S.mass[n] = mass; S.phiS[n] = phiS; S.side[n] = side;
        S.cx[n] = cx; S.cy[n] = cy; S.tine[n] = tine;
        ++n;
    };
    const float obliq = (0.05f + 0.05f * wear) * clampf(1.f + 10.f * v.brightness, 0.3f, 2.f);
    const float polSplit = (0.0012f + 0.002f * wear) * organic_.keySpread(note) * (1.f + 0.3f * organic_.keyGauss(note, 24));
    if (!reed) {
        // tine + tone bar: normal modes A (the tine's, at the pitch) and B (the bar's)
        const float st = clampf((bellM ? 0.25f : 0.18f) + 0.32f * bar, 0.05f, 0.7f);
        const float ct = std::sqrt(1.f - st * st);
        // the bar sits a few tenths of a percent above or below the tine (per key): a slow beat
        const float delta = (0.002f + 0.006f * bar) * std::max(0.2f, 1.f + 0.4f * uneven * organic_.keyGauss(note, 10)) *
                            (organic_.keyGauss(note, 26) > -0.4f ? 1.f : -1.f);
        add(f0, T1, M[0], phi[0] * ct, 0.f, ct, 0.f, ct);
        add(f0 * (1.f + delta), T1 * 1.1f, M[0], phi[0] * st, 0.f, st, 0.f, std::max(st, 0.6f));  // damping the tine drains the bar through the weld
        add(f0 * K.ratio[1], T2 * keyDecay, M[1], phi[1], 0.f, 1.f, 0.f, 1.f);
        add(f0 * K.ratio[2], T3, M[2], phi[2], 0.f, 1.f, 0.f, 1.f);
        // the tone bar's own overtone, heard through the weld: the "bell" of the attack
        const float rtb = bellM ? 4.0f * (1.f + 0.0015f * organic_.keyGauss(note, 23))
                                : 5.1f + 0.5f * std::tanh(oct * 0.5f) + 0.15f * uneven * organic_.keyGauss(note, 23);
        const float ctb = (bellM ? 0.35f : 0.3f) * (0.15f + 1.7f * bell);
        add(f0 * rtb, (bellM ? 3.f : 0.9f) * std::exp2(-0.4f * oct), M[0] * 0.8f, phi[0] * ctb * 2.f, 0.f, ctb, 0.f, bellM ? 0.6f : 0.3f);
        // the sideways polarisation
        add(f0 * (1.f + polSplit), T1 * 0.9f, M[0], 0.f, phi[0] * obliq, 0.f, 1.f, 1.f);
        add(f0 * K.ratio[1] * (1.f + 2.f * polSplit), T2 * 0.8f, M[1], 0.f, phi[1] * obliq, 0.f, 1.f, 1.f);
        add(f0 * K.ratio[3], T4, M[3], phi[3], 0.f, 1.f, 0.f, 1.f);
    } else {
        add(f0, T1, M[0], phi[0], 0.f, 1.f, 0.f, 1.f);
        add(f0 * K.ratio[1], T2 * keyDecay, M[1], phi[1], 0.f, 1.f, 0.f, 1.f);
        add(f0 * K.ratio[2], T3, M[2], phi[2], 0.f, 1.f, 0.f, 1.f);
        // first torsional mode of the flat reed (twisted by an off-centre blow; the pickup sees its edges)
        const float rt = clampf(1.92f * K.length / 0.004f * 0.45f, 4.f, 24.f) * (1.f + 0.02f * organic_.keyGauss(note, 25));
        add(f0 * rt, 0.25f, M[0] * 0.5f, 0.f, phi[0] * obliq * 3.f, 0.f, 1.f, 1.f);
        add(f0 * K.ratio[3], T4, M[3], phi[3], 0.f, 1.f, 0.f, 1.f);
    }
    S.n = n;
    // ---- hammer
    const float hardF = std::pow(4.f, 2.f * hard - 1.f) * std::exp(1.5f * v.hardness);
    if (reed) {
        S.hMass = clampf(0.008f * std::exp2(-0.25f * oct), 0.003f, 0.02f);
        S.K = 2e8f * std::exp2(0.8f * oct) * hardF;   // felt
        S.p = 2.3f;
        S.lambda = 0.5f;
    } else if (bellM) {
        S.hMass = clampf(0.008f * std::exp2(-0.25f * oct), 0.003f, 0.02f);
        S.K = 2.5e10f * std::exp2(0.8f * oct) * hardF;
        S.p = 2.3f;
        S.lambda = 0.25f;
    } else {
        S.hMass = clampf(0.011f * std::exp2(-0.25f * oct), 0.004f, 0.03f);
        S.K = 5e8f * std::exp2(0.9f * oct) * hardF;  // neoprene: a rubber tip whose contact area grows (p = 2)
        S.p = 2.0f;
        S.lambda = 0.35f;
    }
    const float vmax = 4.f;
    const float vmin = 0.35f - 0.3f * dyn, gam = 1.f + 0.6f * dyn;
    auto speedOf = [&](float vel) { return vmax * (vmin + (1.f - vmin) * std::pow(clampf(vel, 0.f, 1.2f), gam)); };
    S.speed = speedOf(velocity * v.velocity);
    S.delay = (int)(v.delay * fs_);
    // ---- pickup, set per key as a technician would (relative to the tip's swing at a medium-loud note)
    const float aRef = 1.7f * S.hMass * speedOf(0.8f) * std::fabs(phi[0]) / (M[0] * w1);
    const float keyGap = std::exp(0.15f * uneven * organic_.keyGauss(note, 21) + 0.6f * organic_.keyBrightness(note));
    const float keyOff = 0.05f * uneven * organic_.keyGauss(note, 22);
    // the technician sets the treble pickups a little closer than the swing alone would ask
    const float treble = std::exp2((reed ? -0.5f : -0.25f) * std::max(0.f, oct));
    if (reed) {
        S.pickup = kElectrostatic;
        S.d = aRef * 1.0f * std::exp(-1.0f * (2.f * pick - 1.f)) * keyGap * treble;
        S.soft = 0.4f * S.d;
        S.x0 = S.d * (0.5f + 0.6f * voic + keyOff);
        S.gain = kReedGain * fs_ / w1;
    } else {
        S.pickup = kMagnetic;
        S.d = aRef * (bellM ? 0.5f : 1.4f) * std::exp(-1.4f * (2.f * pick - 1.f)) * keyGap * treble;
        S.soft = 0.f;
        // (the bass is voiced a little more towards the fundamental)
        S.x0 = S.d * clampf((bellM ? 0.02f + 0.5f * voic : 0.04f + 0.6f * voic + 0.06f * std::max(0.f, -oct)) + keyOff, 0.f, 2.f);
        S.gain = (bellM ? kBellGain : kTineGain) * fs_ / w1;
    }
    S.gain *= tineTrim(model, note);
    S.pan = clampf(0.4f * (note - 64.f) / 30.f, -0.45f, 0.45f) + v.pan;
    S.thump = p_[kMech] * 0.01f * (0.3f + velocity) * (1.f + v.noise);
    S.seed = v.seed;
}

int Electric::freePhys() const {
    for (int i = 0; i < kPool; ++i)
        if (!pool_[i].active()) return i;
    // all busy (fades in progress): the quietest fading one
    int best = 0;
    float bl = 1e30f;
    for (int i = 0; i < kPool; ++i) {
        const float l = pool_[i].level() * (pool_[i].fading() ? 0.1f : 1.f);
        if (l < bl) { bl = l; best = i; }
    }
    return best;
}

void Electric::noteOn(float note, float velocity) {
    velocity = clampf(velocity, 0.f, 1.f);
    const float life = organic_.life();
    NoteVariation v = organic_.note(note, velocity);
    if (life <= 0.f) v.seed = 0x9E3779B9u * (uint32_t)(note * 64.f + 4096.f) + 1u;
    if (model_ == kOrgan) {
        organ_.noteOn(note, v, life, v.seed);
        return;
    }
    if (model_ == kOndes) {
        ondes_.noteOn(note, velocity, v);
        return;
    }
    const int maxV = std::clamp((int)p_[kVoices], 1, kMaxVoices);
    const int s = alloc_.allocate(
        note, maxV,
        [&](int i) { return slot_[i].phys >= 0 && pool_[slot_[i].phys].active() && !pool_[slot_[i].phys].fading(); },
        [&](int i) { return slot_[i].phys >= 0 ? pool_[slot_[i].phys].level() : 0.f; });
    Slot& sl = slot_[s];
    TineSetup S;
    designStrike(S, model_, note, velocity, v);
    int phys = sl.phys;
    bool keep = false;
    if (phys >= 0 && pool_[phys].active() && !pool_[phys].fading()) {
        if (pool_[phys].note() == note) {
            keep = true;  // the same tine, still ringing: struck again
        } else {
            pool_[phys].startFade(0.006f);  // stolen
            phys = -1;
        }
    }
    if (phys < 0) phys = freePhys();
    if (pool_[phys].active() && !keep) pool_[phys].kill();
    TineVoice& tv = pool_[phys];
    tv.setLive(decayScale(), 1.f);
    tv.strike(S, keep);
    tv.setNote(note);
    sl.phys = phys;
    sl.note = note;
    sl.held = true;
    sl.d = S.d;
    sl.x0 = S.x0;
    sl.soft = S.soft;
}

void Electric::noteOff(float note) {
    if (model_ == kOrgan) { organ_.noteOff(note); return; }
    if (model_ == kOndes) { ondes_.noteOff(note); return; }
    const int s = alloc_.release(note);
    if (s < 0) return;
    slot_[s].held = false;
    const int ph = slot_[s].phys;
    if (ph >= 0 && pool_[ph].active() && pool_[ph].note() == note) pool_[ph].setDamper(true, damperSigma());
}

void Electric::allNotesOff(bool hard) {
    organ_.allNotesOff(hard);
    ondes_.allNotesOff(hard);
    alloc_.releaseAll();
    for (int s = 0; s < kMaxVoices; ++s) {
        slot_[s].held = false;
        const int ph = slot_[s].phys;
        if (ph < 0 || !pool_[ph].active()) continue;
        if (hard) pool_[ph].startFade(0.01f);
        else pool_[ph].setDamper(true, damperSigma());
    }
}

void Electric::noteExpression(float note, float pressure, float timbre, float bend) {
    (void)pressure;
    if (model_ == kOndes) { ondes_.expression(note, pressure, timbre, bend); return; }
    if (model_ == kOrgan) { organ_.setBend(note, bend); return; }
    for (int s = 0; s < kMaxVoices; ++s) {
        Slot& sl = slot_[s];
        if (sl.note != note || sl.phys < 0 || !pool_[sl.phys].active()) continue;
        TineVoice& tv = pool_[sl.phys];
        tv.setLive(decayScale(), std::exp2(bend / 12.f));
        // timbre moves the pickup across the tine (voicing)
        const float k = 1.f + 0.8f * (timbre - 0.5f);
        tv.setPickup(sl.d, sl.x0 * k, sl.soft);
    }
}

void Electric::setHarmonyPitches(const float* chord, int numChord, const float* scale, int numScale, float period) {
    ondes_.setHarmony(chord, numChord, scale, numScale, period);
}

int Electric::activeVoices() const {
    int c = 0;
    for (const auto& v : pool_) c += v.active() ? 1 : 0;
    return c;
}
int Electric::poolIndexOf(float note) const {
    for (int s = 0; s < kMaxVoices; ++s)
        if (slot_[s].note == note && slot_[s].phys >= 0) return slot_[s].phys;
    return -1;
}

bool Electric::isSilent() const {
    for (const auto& v : pool_)
        if (v.active()) return false;
    return organ_.silent() && ondes_.silent() && tailL_ < 1e-6f;
}

// -----------------------------------------------------------------------------------------------------------------
void Electric::Post::setModel(int m, float fs) {
    model = m;
    const AmpVoicing& av = m == kReedPiano ? kAmpReed : (m == kOrgan ? kAmpOrgan : (m == kBellTines ? kAmpBell : kAmpTine));
    amp[0].setVoicing(av);
    amp[1].setVoicing(av);
    coil = -1.f;
    setCoil(0.5f, fs);
}

void Electric::Post::setCoil(float c, float fs) {
    if (std::fabs(c - coil) < 5e-4f) return;
    coil = c;
    const bool rd = model == kReedPiano;
    const float fc = rd ? 5000.f * std::exp2(2.f * (c - 0.5f)) : 4200.f * std::exp2(2.2f * (c - 0.5f));
    for (int k = 0; k < 2; ++k) {
        coilLp[k].set(fc, rd ? 0.7f : 1.1f, fs);
        coilHp[k].set(Biquad::HighPass, rd ? 90.f : 30.f, 0.7f, 0.f, fs);
    }
}

// -----------------------------------------------------------------------------------------------------------------
void Electric::process(float* outL, float* outR, int numSamples) {
    ScopedNoDenormals noDenormals;
    // post chain of the current model (Ondes has its own loudspeakers): a new voicing fades in on the other chain
    const int m = model_;
    if (m != kOndes && post_[postCur_].model != m) {
        if (post_[postCur_].model < 0) {
            post_[postCur_].setModel(m, fs_);
            post_[postCur_].reset();
            postX_ = 1.f;
        } else {
            postCur_ ^= 1;
            post_[postCur_].setModel(m, fs_);
            post_[postCur_].reset();
            postX_ = 0.f;
        }
    }
    const float sm = 1.f - std::exp(-(float)numSamples / (0.012f * fs_));  // knobs glide (12 ms)
    sDrive_ += sm * (p_[kDrive] * 0.01f - sDrive_);
    sTone_ += sm * (p_[kTone] * 0.01f - sTone_);
    sSpeaker_ += sm * (p_[kSpeaker] * 0.01f - sSpeaker_);
    sCoil_ += sm * (p_[kCoil] * 0.01f - sCoil_);
    int pos = 0;
    while (pos < numSamples) {
        const int n = std::min(64, numSamples - pos);
        organic_.advance(n, fs_);
        const float life = organic_.life();
        const float warm = tube_.tick(n) * life;
        organ_.setMotor(2.5e-4f * motor_.tick(n) * life);
        ondes_.setDrift((0.4f + 2.5f * organic_.wear()) * osc_.tick(n) * life);
        const bool fadingPost = postX_ < 1.f;
        for (int c = 0; c < 2; ++c) {
            if (c != postCur_ && !fadingPost) continue;
            Post& po = post_[c];
            if (po.model < 0) continue;
            po.setCoil(sCoil_, fs_);
            po.amp[0].set(sDrive_, sTone_, sSpeaker_, 0.06f * warm, n);
            po.amp[1].set(sDrive_, sTone_, sSpeaker_, 0.06f * warm, n);
        }
        std::fill(mixL_, mixL_ + n, 0.f);
        std::fill(mixR_, mixR_ + n, 0.f);
        std::fill(orgBuf_, orgBuf_ + n, 0.f);
        bool anyTine = false;
        for (auto& v : pool_)
            if (v.active()) { v.render(n, mixL_, mixR_); anyTine = true; }
        const bool anyOrgan = !organ_.silent();
        if (anyOrgan) {
            organ_.render(n, orgBuf_);
            scanner_.process(orgBuf_, n);
        }
        const bool anyAmp = anyTine || anyOrgan;
        if (anyAmp || tailL_ > 1e-6f) {
            float t = 0.f;
            const float x0 = postX_;
            postX_ = std::min(1.f, postX_ + (float)n / (0.02f * fs_));
            const float dx = (postX_ - x0) / (float)n;
            Post& A = post_[postCur_];
            Post& B = post_[postCur_ ^ 1];
            const bool useB = x0 < 1.f && B.model >= 0;
            float x = x0;
            for (int i = 0; i < n; ++i) {
                x += dx;
                const float tl = mixL_[i], tr = mixR_[i], o = orgBuf_[i];
                float l = A.amp[0].tick(A.coilLp[0].tick(A.coilHp[0].tick(tl)).lp + o);
                float r = A.amp[1].tick(A.coilLp[1].tick(A.coilHp[1].tick(tr)).lp + o);
                if (useB) {
                    const float lb = B.amp[0].tick(B.coilLp[0].tick(B.coilHp[0].tick(tl)).lp + o);
                    const float rb = B.amp[1].tick(B.coilLp[1].tick(B.coilHp[1].tick(tr)).lp + o);
                    const float xc = clampf(x, 0.f, 1.f);
                    const float ga = std::sqrt(xc), gb = std::sqrt(1.f - xc);
                    l = l * ga + lb * gb;
                    r = r * ga + rb * gb;
                }
                mixL_[i] = l;
                mixR_[i] = r;
                t = std::max(t, std::fabs(l) + std::fabs(r));
            }
            tailL_ = anyAmp ? 1.f : t;
        }
        if (!ondes_.silent()) ondes_.render(n, mixL_, mixR_);
        const float l0 = level_;
        level_ += (1.f - std::exp(-(float)n / (0.01f * fs_))) * (levelTarget_ - level_);
        const float dl = (level_ - l0) / (float)n;
        float lv = l0;
        const float trim = measureTrim;
        for (int i = 0; i < n; ++i) {
            lv += dl;
            outL[pos + i] += softLimit(dcL_.tick(mixL_[i]) * lv * trim);
            outR[pos + i] += softLimit(dcR_.tick(mixR_[i]) * lv * trim);
        }
        pos += n;
    }
    // everything has died away: the post chain starts the next note from rest (no stale filter state)
    if (tailL_ <= 1e-6f) {
        bool any = !organ_.silent() || !ondes_.silent();
        for (const auto& v : pool_) any = any || v.active();
        if (!any) {
            post_[0].reset();
            post_[1].reset();
            dcL_.reset(); dcR_.reset();
        }
    }
}

// -----------------------------------------------------------------------------------------------------------------
const std::vector<Preset>& Electric::presets() {
    // vfx ids: chorus 0 Off 1 Chorus I 2 Chorus II 3 Ensemble 4 Dimension 5 Vibrato; color 0 Off 1 Tape 2 Dust 3 Rotary
    // 4 Tremolo 5 Halo 6 Swell; reverb 0 Off 1 Plate 2 Hall 3 Chamber 4 Wood Room 5 Cloud 6 Shimmer 7 Spring
    static const std::vector<Preset> kPresets = {
        // ---- tine piano
        {"Lullaby Tines", "Keys", "Soft, warm tines: far pickups, round voicing, a slow tremolo; lullabies and quiet chords",
         {{"model", 0}, {"level", 7}, {"hardness", 30}, {"pickup", 28}, {"voicing", 64}, {"coil", 38}, {"drive", 8}, {"tone", -22},
          {"speaker", 45}, {"decay", 64}, {"bell", 38}, {"damper", 42}, {"mech", 12}, {"life", 55}, {"wear", 35},
          {"vfx.color", 4}, {"vfx.coloramt", 22}, {"vfx.colorrate", 25}, {"vfx.reverb", 1}, {"vfx.rvmix", 18},
          {"vfx.rvdecay", 2.2f}, {"vfx.rvsize", 45}}},
        {"Velvet Stage", "Keys", "The stage tine piano: sweet when soft, it barks when you dig in",
         {{"model", 0}, {"level", 2}, {"hardness", 50}, {"pickup", 58}, {"voicing", 50}, {"coil", 52}, {"drive", 22}, {"tone", 0},
          {"speaker", 60}, {"decay", 55}, {"bell", 50}, {"life", 50}, {"wear", 40},
          {"vfx.reverb", 3}, {"vfx.rvmix", 14}, {"vfx.rvdecay", 1.6f}, {"vfx.rvsize", 40}}},
        {"Dream Tines", "Pads", "Long-ringing tines through a slow chorus and a large hall: suspended, weightless chords",
         {{"model", 0}, {"level", 6}, {"hardness", 34}, {"pickup", 36}, {"voicing", 58}, {"coil", 44}, {"drive", 10}, {"tone", -10},
          {"speaker", 50}, {"decay", 78}, {"bell", 46}, {"damper", 30}, {"bar", 45}, {"life", 55},
          {"vfx.chorus", 1}, {"vfx.chrate", 0.45f}, {"vfx.chdepth", 45}, {"vfx.chmix", 40},
          {"vfx.reverb", 2}, {"vfx.rvmix", 24}, {"vfx.rvdecay", 4.2f}, {"vfx.rvsize", 70}}},
        {"Suitcase Tremolo", "Keys", "A tine piano in its own cabinet, the stereo tremolo swinging gently",
         {{"model", 0}, {"level", 3}, {"hardness", 48}, {"pickup", 55}, {"voicing", 46}, {"coil", 50}, {"drive", 28}, {"tone", 5},
          {"speaker", 75}, {"decay", 55}, {"bell", 48}, {"wear", 45},
          {"vfx.color", 4}, {"vfx.coloramt", 55}, {"vfx.colorrate", 45}, {"vfx.reverb", 3}, {"vfx.rvmix", 12},
          {"vfx.rvdecay", 1.4f}}},
        {"Night Bark", "Keys", "Close pickups and a hot amp: a growling, gritty tine piano for dark grooves",
         {{"model", 0}, {"level", -2}, {"hardness", 66}, {"pickup", 82}, {"voicing", 40}, {"coil", 60}, {"drive", 45}, {"tone", 8},
          {"speaker", 70}, {"decay", 50}, {"bell", 55}, {"mech", 30}, {"wear", 55},
          {"vfx.reverb", 1}, {"vfx.rvmix", 12}, {"vfx.rvdecay", 1.4f}}},
        // ---- bell tines
        {"Glass Bells", "Bells", "Bare tines tuned for bells: a clear octave shimmer over a glassy, ringing bar",
         {{"model", 4}, {"level", 8}, {"hardness", 58}, {"bell", 70}, {"decay", 66}, {"pickup", 55}, {"voicing", 48}, {"coil", 55},
          {"tone", 5}, {"speaker", 35}, {"damper", 40}, {"life", 50},
          {"vfx.chorus", 1}, {"vfx.chrate", 0.3f}, {"vfx.chdepth", 30}, {"vfx.chmix", 25},
          {"vfx.reverb", 1}, {"vfx.rvmix", 25}, {"vfx.rvdecay", 3.0f}, {"vfx.rvsize", 55}}},
        {"Music Box Tines", "Bells", "Small, hard-struck tines that ring on after the key: a music box in a quiet room",
         {{"model", 4}, {"level", 10}, {"hardness", 78}, {"strike", 70}, {"bell", 85}, {"decay", 46}, {"damper", 22}, {"pickup", 55},
          {"voicing", 40}, {"coil", 62}, {"speaker", 25}, {"drive", 5},
          {"vfx.color", 5}, {"vfx.coloramt", 20}, {"vfx.reverb", 2}, {"vfx.rvmix", 28}, {"vfx.rvdecay", 3.5f},
          {"vfx.rvsize", 60}}},
        // ---- reed piano
        {"Gritty Reeds", "Keys", "The reed piano pushed: close pickup, small amplifier biting at every accent",
         {{"model", 1}, {"level", 0}, {"hardness", 60}, {"pickup", 70}, {"voicing", 45}, {"coil", 55}, {"drive", 50}, {"tone", 10},
          {"speaker", 75}, {"decay", 50}, {"wear", 50},
          {"vfx.reverb", 3}, {"vfx.rvmix", 12}, {"vfx.rvdecay", 1.3f}}},
        {"Classroom Reeds", "Keys", "A gentle reed piano with its built-in tremolo, as in an old school room",
         {{"model", 1}, {"level", 4}, {"hardness", 40}, {"pickup", 40}, {"voicing", 55}, {"coil", 45}, {"drive", 14}, {"tone", -10},
          {"speaker", 65}, {"decay", 56}, {"life", 55}, {"wear", 45},
          {"vfx.color", 4}, {"vfx.coloramt", 35}, {"vfx.colorrate", 52}, {"vfx.reverb", 4}, {"vfx.rvmix", 16},
          {"vfx.rvdecay", 1.2f}}},
        // ---- tonewheel organ
        {"Gospel Slow Rotary", "Organ", "Full bass drawbars, third percussion, chorus scanner and a slow rotating speaker",
         {{"model", 2}, {"level", -3}, {"db16", 8}, {"db513", 8}, {"db8", 8}, {"db4", 6}, {"db223", 0}, {"perc", 1}, {"percharm", 1},
          {"percdecay", 0}, {"scanner", 6}, {"click", 60}, {"drive", 32}, {"leakage", 35}, {"tone", 0}, {"speaker", 0},
          {"vfx.color", 3}, {"vfx.coloramt", 70}, {"vfx.colorrate", 22}, {"vfx.reverb", 3}, {"vfx.rvmix", 12},
          {"vfx.rvdecay", 1.6f}}},
        {"Soft Chapel", "Organ", "Flute drawbars, a little chorus, a large hall: a soft organ for hymns and long chords",
         {{"model", 2}, {"level", -4}, {"db16", 0}, {"db513", 0}, {"db8", 8}, {"db4", 6}, {"db223", 0}, {"db2", 3}, {"scanner", 4},
          {"click", 20}, {"drive", 4}, {"tone", -25}, {"leakage", 25}, {"speaker", 30},
          {"vfx.reverb", 2}, {"vfx.rvmix", 30}, {"vfx.rvdecay", 4.5f}, {"vfx.rvsize", 75}}},
        {"Dark Drone Organ", "Drones", "Sub-octave and fifth, dark tone, slow rotary and a long hall: a drone to sit inside",
         {{"model", 2}, {"level", -5}, {"db16", 8}, {"db513", 5}, {"db8", 6}, {"db4", 2}, {"scanner", 5}, {"click", 10}, {"drive", 18},
          {"tone", -45}, {"leakage", 55}, {"speaker", 20}, {"life", 60}, {"wear", 60},
          {"vfx.color", 3}, {"vfx.coloramt", 45}, {"vfx.colorrate", 12}, {"vfx.reverb", 2}, {"vfx.rvmix", 35},
          {"vfx.rvdecay", 6.5f}, {"vfx.rvsize", 85}}},
        {"Jazz Percussion", "Organ", "Three drawbars, quick third percussion, crisp key click, a rotary turning",
         {{"model", 2}, {"level", -2}, {"db16", 8}, {"db513", 8}, {"db8", 8}, {"db4", 0}, {"perc", 1}, {"percharm", 1}, {"percdecay", 0},
          {"scanner", 6}, {"click", 70}, {"drive", 26}, {"leakage", 30}, {"speaker", 0},
          {"vfx.color", 3}, {"vfx.coloramt", 60}, {"vfx.colorrate", 30}, {"vfx.reverb", 1}, {"vfx.rvmix", 10},
          {"vfx.rvdecay", 1.2f}}},
        // ---- Ondes
        {"Ondes Palme Halo", "Soloist", "The ribbon's sine through the Palme: its strings, tuned to the harmony, glow around every note",
         {{"model", 3}, {"level", -4}, {"wave", 0}, {"bright", 45}, {"principal", 55}, {"palme", 80}, {"palmetuning", 1}, {"palmering", 68},
          {"vibdepth", 42}, {"vibrate", 5.4f}, {"vibdelay", 30}, {"glide", 48}, {"touch", 42}, {"release", 45},
          {"breath", 4}, {"life", 55},
          {"vfx.reverb", 2}, {"vfx.rvmix", 30}, {"vfx.rvdecay", 4.5f}, {"vfx.rvsize", 70}}},
        {"Ondes Métallique", "Soloist", "Pulses through the gong loudspeaker: a metallic shimmer that blooms on long notes",
         {{"model", 3}, {"level", -5}, {"wave", 1}, {"bright", 40}, {"principal", 40}, {"palme", 0}, {"metal", 85}, {"gong", 60},
          {"vibdepth", 32}, {"vibrate", 5.2f}, {"glide", 35}, {"touch", 45}, {"release", 55},
          {"vfx.reverb", 2}, {"vfx.rvmix", 24}, {"vfx.rvdecay", 5.0f}, {"vfx.rvsize", 70}}},
        {"Ondes Creux Voice", "Soloist", "The hollow timbre, close and vocal, sung with the finger's vibrato on the ribbon",
         {{"model", 3}, {"level", -3}, {"wave", 3}, {"bright", 52}, {"principal", 90}, {"palme", 25}, {"vibdepth", 48}, {"vibrate", 5.8f},
          {"vibdelay", 40}, {"glide", 38}, {"breath", 10}, {"touch", 35}, {"release", 40},
          {"vfx.reverb", 3}, {"vfx.rvmix", 20}, {"vfx.rvdecay", 2.4f}}},
    };
    return kPresets;
}

}  // namespace pnb
