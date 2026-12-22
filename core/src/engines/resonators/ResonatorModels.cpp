// Penombre — "Resonators": the objects. See ResonatorModels.h and docs/resonators/README.md (sources, measurements).
#include "ResonatorModels.h"

#include <algorithm>
#include <cmath>

#include "ResonatorTables.h"

namespace pnb {
namespace resonators {

namespace {

// ---------------------------------------------------------------------------------------------------------------
// Per-model constants. Masses are modal masses of shapes normalised to their maximum (kg) at the reference pitch;
// they scale with the object's size (geometric similarity: an octave lower = twice as large).
struct ModelSpec {
    const char* name;
    float refHz, mass, massExp;   // modal mass at refHz, mass ~ (refHz / f0)^massExp
    float hMass, hMassExp;        // beater mass (kg) at refHz (bell clappers grow with the bell)
    float tau, tauExp;            // contact time of the model's own beater at 1 m/s (s), ~ (refHz / f0)^tauExp
    float p, lambda, rough;       // contact exponent, Hunt-Crossley loss (s/m), surface roughness
    float vmax;                   // striking speed at full velocity (m/s)
    float release;                // players' damping at the end of a note (0 = let ring)
    int excite;                   // natural excitation
    int budget;                   // modes per voice at High quality
    float bandKappa, bandFeed;    // statistical high band: strike energy share, nonlinear cascade rate
};

const ModelSpec kSpec[kNumModels] = {
    // name           refHz  mass   mExp  hMass  hExp  tau      tExp  p     lam    rough vmax  rel   excite     budget kap  feed
    {"Church Bell",    250.f, 34.f,  3.f,  10.f,  3.f,  0.45e-3f,  1.f,  1.5f, 0.08f, 0.f,  2.0f, 0.f,  kExStrike, 40, 0.30f, 0.f},
    {"Handbell",       523.f, 0.10f, 2.2f, 0.025f, 2.2f, 0.35e-3f, 0.5f, 1.5f, 0.10f, 0.f,  2.5f, 0.8f, kExStrike, 24, 0.25f, 0.f},
    {"Singing Bowl",   250.f, 0.20f, 2.5f, 0.06f, 0.f,  1.4e-3f,  0.f,  2.2f, 0.35f, 0.08f, 2.0f, 0.f,  kExStrike, 20, 0.15f, 0.f},
    {"Glass Harmonica", 800.f, 0.03f, 2.5f, 0.012f, 0.f, 0.7e-3f,  0.f,  2.0f, 0.40f, 0.03f, 1.5f, 0.f,  kExRub,    14, 0.10f, 0.f},
    {"Tam-tam",         50.f, 2.5f,  1.f,  0.45f, 0.f,  6.0e-3f,  0.f,  2.6f, 0.35f, 0.15f, 3.0f, 0.f,  kExStrike, 40, 1.00f, 400.f},
    {"Opera Gong",     350.f, 0.25f, 1.5f, 0.05f, 0.f,  0.45e-3f, 0.f,  1.7f, 0.15f, 0.03f, 2.5f, 0.f,  kExStrike, 40, 0.50f, 100.f},
    {"Bell Plate",     200.f, 1.0f,  1.f,  0.12f, 0.f,  1.0e-3f,  0.f,  2.0f, 0.30f, 0.05f, 2.5f, 0.f,  kExStrike, 48, 0.70f, 250.f},
    {"Frame Drum",     120.f, 0.046f, 2.f, 0.03f, 0.f,  3.5e-3f,  0.f,  2.0f, 0.60f, 0.45f, 3.0f, 0.5f, kExStrike, 40, 1.20f, 0.f},
    {"Timpani",        130.f, 0.089f, 2.f, 0.05f, 0.f,  2.4e-3f,  0.f,  2.6f, 0.30f, 0.10f, 3.5f, 0.45f, kExStrike, 36, 0.60f, 0.f},
    {"Slit Drum",      200.f, 0.15f, 1.5f, 0.07f, 0.f, 1.1e-3f,  0.f,  2.0f, 0.35f, 0.05f, 2.5f, 0.2f, kExStrike, 14, 0.60f, 0.f},
    {"Lithophone",     300.f, 0.6f,  1.5f, 0.07f, 0.f,  0.35e-3f, 0.f,  1.6f, 0.12f, 0.02f, 2.5f, 0.2f, kExStrike, 20, 0.50f, 0.f},
};

// Generic beaters (Beater != Auto): contact time at 1 m/s, exponent, loss, roughness, mass multiplier
struct BeaterSpec { float tau, p, lambda, rough, massMul; };
const BeaterSpec kBeaters[] = {
    {0.f, 0.f, 0.f, 0.f, 1.f},          // Auto (unused)
    {2.2e-3f, 2.6f, 0.35f, 0.12f, 1.0f},  // Felt
    {1.0e-3f, 2.0f, 0.40f, 0.05f, 1.0f},  // Rubber
    {0.45e-3f, 1.7f, 0.15f, 0.03f, 0.8f}, // Wood
    {0.15e-3f, 1.5f, 0.05f, 0.0f, 1.5f},  // Metal
    {4.0e-3f, 2.0f, 0.70f, 0.45f, 1.5f},  // Hand
};

// Rubbing contact of each model
struct RubSpec { int kind; float muS, muD, v0, serialK, serialR, chatterK, grain, growthMul, speedMul; };
const RubSpec kBow{kRubFixed, 0.80f, 0.30f, 0.15f, 3e4f, 4.f, 0.f, 0.02f, 2.f, 1.f};          // rosined bow
const RubSpec kPuja{kRubRim, 0.55f, 0.25f, 0.10f, 1.5e4f, 15.f, 1.2e4f, 0.03f, 1.f, 0.7f};     // leather-wrapped stick
const RubSpec kFinger{kRubSpin, 0.60f, 0.32f, 0.15f, 1e5f, 30.f, 0.f, 0.008f, 4.f, 1.f};       // wet finger
const RubSpec kBall{kRubFixed, 0.95f, 0.55f, 0.15f, 5e3f, 3.f, 0.f, 0.05f, 2.f, 0.7f};         // rubber ball (drum moan)
const RubSpec* rubSpec(int model) {
    switch (model) {
        case kSingingBowl: return &kPuja;
        case kGlassHarmonica: return &kFinger;
        case kFrameDrum: case kTimpani: return &kBall;
        default: return &kBow;
    }
}

// Two microphones facing the struck side of a circular object. Each mode's angular pattern cos(m (angle - axis)) is
// read at the aim, with a phase offset of +-kMicSpread / 2 between the channels in that mode's own frame: the channels
// are coherent at the strike (no partial cancels in mono, the pitch-carrying low orders sit in the centre) and the
// image pans with a fixed phase lead as doublets beat or as a rubbing stick turns the pattern.
constexpr float kMicSpread = 1.0f;

// ---------------------------------------------------------------------------------------------------------------
// Partials of rings (bells, bowls, glasses): ratio to the pitch, angular order m, strike weight (sound bow / waist),
// decay factor, radiation weight, tuned by the maker
struct RingPartial { float r; int m; float lip, waist, T, rad; bool tuned; };

// Church bell, minor-third (Hemony-style) tuning, ratios to the strike note (= nominal / 2): hum, prime, tierce, quint,
// nominal, deciem, undeciem, duodecime, upper octave, then the (m,1) series. Fletcher & Rossing (1998) tab. 21.1
// (after Rossing & Perrin 1987); weights and decay factors estimated.
const RingPartial kBellMinor[] = {
    {0.500f, 2, 0.55f, 0.30f, 1.00f, 0.55f, true},   // hum (2,0)
    {1.000f, 2, 0.60f, 0.45f, 0.95f, 0.75f, true},   // prime (2,1#)
    {1.183f, 3, 0.70f, 0.85f, 1.25f, 0.85f, true},   // tierce (3,1)
    {1.506f, 3, 0.35f, 0.55f, 0.85f, 0.60f, true},   // quint (3,1#)
    {2.000f, 4, 1.00f, 0.55f, 1.00f, 1.00f, true},   // nominal (4,1)
    {2.514f, 4, 0.45f, 0.55f, 0.80f, 0.70f, false},  // deciem (4,1#)
    {2.662f, 3, 0.30f, 0.45f, 0.75f, 0.50f, false},  // undeciem (3,2)
    {3.011f, 5, 0.80f, 0.40f, 0.90f, 0.90f, false},  // duodecime (5,1)
    {4.166f, 6, 0.65f, 0.30f, 0.85f, 0.85f, false},  // upper octave (6,1)
    {5.433f, 7, 0.50f, 0.20f, 0.80f, 0.75f, false},  // (7,1)
    {6.796f, 8, 0.40f, 0.15f, 0.80f, 0.65f, false},  // (8,1)
    {8.215f, 9, 0.32f, 0.12f, 0.75f, 0.55f, false},  // (9,1)
    {9.680f, 10, 0.26f, 0.10f, 0.70f, 0.50f, false}, // (10,1)
    {11.17f, 11, 0.20f, 0.08f, 0.70f, 0.45f, false}, // (11,1)
    {12.70f, 12, 0.16f, 0.06f, 0.70f, 0.40f, false}, // (12,1)
};
// Major-third bell (Schoofs et al. 1987): tierce at 1.25; other values estimated
const RingPartial kBellMajor[] = {
    {0.500f, 2, 0.55f, 0.30f, 1.00f, 0.55f, true},
    {1.000f, 2, 0.60f, 0.45f, 0.95f, 0.75f, true},
    {1.250f, 3, 0.70f, 0.85f, 1.25f, 0.85f, true},
    {1.495f, 3, 0.40f, 0.55f, 0.85f, 0.60f, true},
    {2.000f, 4, 1.00f, 0.55f, 1.00f, 1.00f, true},
    {2.520f, 4, 0.50f, 0.55f, 0.80f, 0.70f, false},
    {2.680f, 3, 0.30f, 0.45f, 0.75f, 0.50f, false},
    {3.000f, 5, 0.80f, 0.40f, 0.90f, 0.90f, false},
    {4.050f, 6, 0.65f, 0.30f, 0.85f, 0.85f, false},
    {5.200f, 7, 0.50f, 0.20f, 0.80f, 0.75f, false},
    {6.480f, 8, 0.40f, 0.15f, 0.80f, 0.65f, false},
    {7.850f, 9, 0.32f, 0.12f, 0.75f, 0.55f, false},
    {9.300f, 10, 0.26f, 0.10f, 0.70f, 0.50f, false},
    {10.80f, 11, 0.20f, 0.08f, 0.70f, 0.45f, false},
    {12.30f, 12, 0.16f, 0.06f, 0.70f, 0.40f, false},
};
// Old, untuned bell (medieval profile): hum sharp, prime flat, as cast (estimated from published descriptions)
const RingPartial kBellOld[] = {
    {0.531f, 2, 0.55f, 0.30f, 1.00f, 0.55f, false},
    {0.957f, 2, 0.60f, 0.45f, 0.95f, 0.75f, false},
    {1.168f, 3, 0.70f, 0.85f, 1.25f, 0.85f, false},
    {1.432f, 3, 0.40f, 0.55f, 0.85f, 0.60f, false},
    {2.000f, 4, 1.00f, 0.55f, 1.00f, 1.00f, true},
    {2.455f, 4, 0.50f, 0.55f, 0.80f, 0.70f, false},
    {2.610f, 3, 0.30f, 0.45f, 0.75f, 0.50f, false},
    {2.940f, 5, 0.80f, 0.40f, 0.90f, 0.90f, false},
    {4.090f, 6, 0.65f, 0.30f, 0.85f, 0.85f, false},
    {5.330f, 7, 0.50f, 0.20f, 0.80f, 0.75f, false},
    {6.690f, 8, 0.40f, 0.15f, 0.80f, 0.65f, false},
    {8.120f, 9, 0.32f, 0.12f, 0.75f, 0.55f, false},
    {9.600f, 10, 0.26f, 0.10f, 0.70f, 0.50f, false},
    {11.10f, 11, 0.20f, 0.08f, 0.70f, 0.45f, false},
    {12.65f, 12, 0.16f, 0.06f, 0.70f, 0.40f, false},
};
// weak modes of the upper wall, between the strong (m,1) series (estimated)
const RingPartial kBellUpper[] = {
    {3.36f, 4, 0.14f, 0.25f, 0.7f, 0.4f, false}, {3.74f, 5, 0.12f, 0.22f, 0.7f, 0.4f, false},
    {4.61f, 3, 0.12f, 0.25f, 0.7f, 0.35f, false}, {5.07f, 6, 0.10f, 0.2f, 0.7f, 0.35f, false},
    {5.92f, 7, 0.09f, 0.15f, 0.7f, 0.3f, false}, {7.46f, 8, 0.08f, 0.12f, 0.7f, 0.3f, false},
};

// Handbell (Rossing & Sathoff 1980): (2,0) fundamental, (3,0) tuned to the twelfth; others estimated from the (m,0)
// progression of a thin flared shell. lip = strike weight, waist unused (T: decay factor)
const RingPartial kHandbellPartials[] = {
    {1.000f, 2, 1.00f, 0.f, 1.00f, 0.85f, true},
    {3.000f, 3, 0.85f, 0.f, 0.55f, 0.95f, true},
    {5.420f, 4, 0.55f, 0.f, 0.38f, 0.80f, false},
    {8.450f, 5, 0.40f, 0.f, 0.27f, 0.65f, false},
    {11.95f, 6, 0.28f, 0.f, 0.20f, 0.55f, false},
    {15.90f, 7, 0.20f, 0.f, 0.16f, 0.45f, false},
    {2.660f, 2, 0.14f, 0.f, 0.50f, 0.35f, false},   // (2,1)
    {4.520f, 3, 0.12f, 0.f, 0.40f, 0.30f, false},   // (3,1)
    {6.950f, 4, 0.10f, 0.f, 0.30f, 0.25f, false},   // (4,1)
};
// Singing bowl (2,0)..(8,0): within the ranges measured by Inacio, Henrique & Antunes (2006), estimated values
const RingPartial kBowlPartials[] = {
    {1.000f, 2, 1.00f, 0.f, 1.0f, 0.80f, true},
    {2.740f, 3, 0.80f, 0.f, 1.0f, 0.90f, false},
    {5.130f, 4, 0.55f, 0.f, 1.0f, 0.80f, false},
    {8.160f, 5, 0.38f, 0.f, 1.0f, 0.70f, false},
    {11.80f, 6, 0.26f, 0.f, 1.0f, 0.60f, false},
    {15.90f, 7, 0.18f, 0.f, 1.0f, 0.50f, false},
    {20.40f, 8, 0.12f, 0.f, 1.0f, 0.40f, false},
};
// Glass harmonica cup (Rossing 1994: (2,0) principal, (3,0) between 2.3 and 2.6x); others estimated
const RingPartial kGlassPartials[] = {
    {1.000f, 2, 1.00f, 0.f, 1.0f, 0.80f, true},
    {2.420f, 3, 0.65f, 0.f, 1.0f, 0.85f, false},
    {4.350f, 4, 0.42f, 0.f, 1.0f, 0.70f, false},
    {6.800f, 5, 0.28f, 0.f, 1.0f, 0.55f, false},
    {9.700f, 6, 0.18f, 0.f, 1.0f, 0.45f, false},
    {13.10f, 7, 0.12f, 0.f, 1.0f, 0.35f, false},
};

// ---------------------------------------------------------------------------------------------------------------
struct Ctx {
    VoiceSetup& S;
    const DesignParams& P;
    const Organic& org;
    const NoteVariation& v;
    const ModelSpec& M;
    int model;
    float note, vel, f0, nyq, fs;
    int budget;
    float ring, tilt, spreadMul, wear, kd, pan;
    float thetaS, thetaRub, thetaAim;
    bool rubRing;          // rubbed ring with a fixed bow (bells, plates, gongs): the bow's shapes are fixed
    bool rubAfterStrike;   // Strike + Rub
    int rubMode;           // the mode the rub drives most easily (-1: none)
    float rubSpeed;        // m/s
    float rubHeight;       // rings: how far below the rim the stick / finger rubs (0..1)
    float mass, hMass;
    float speed, speed08, tau08;
};

inline float speedAt(const Ctx& c, float vel) {
    const float dyn = c.P.dynamics;
    const float vmin = 0.02f + 0.2f * (1.f - dyn), gam = 1.f + 0.8f * dyn;
    return c.M.vmax * (vmin + (1.f - vmin) * std::pow(clampf(vel, 0.f, 1.2f), gam));
}

/// T60 of a mode: T0 at the pitch, power law in frequency (alpha), Ring and HF damping settings, the key, the note.
inline float t60law(const Ctx& c, float T0, float alpha, float f) {
    const float t = T0 * c.ring * std::pow(std::max(f, 1.f) / c.f0, -(alpha + c.tilt));
    return clampf(t * c.kd, 0.008f, 150.f);
}

/// Contact spectrum (energy) of a pulse of duration tau, normalised to 1 at low frequency.
inline float contactSpec(float f, float tau) {
    const float x = f * tau / 0.7f;
    return 1.f / (1.f + x * x * x * x);
}

bool addMode(Ctx& c, float f, float t60, float mass, float phi, float oL, float oR, float rad, int order, float axis,
             float rubPhi, float glideW, float dampW) {
    VoiceSetup& S = c.S;
    if (S.n >= c.budget || !(f > 16.f) || f >= c.nyq) return false;
    const int i = S.n++;
    S.f[i] = f;
    S.t60[i] = t60;
    S.mass[i] = std::max(mass, 1e-7f);
    S.phiS[i] = phi;
    S.oL[i] = oL * (1.f - c.pan);
    S.oR[i] = oR * (1.f + c.pan);
    S.rad[i] = rad;
    S.order[i] = order;
    S.axis[i] = axis;
    S.rubPhi[i] = rubPhi;
    S.glideW[i] = glideW;
    S.dampW[i] = dampW;
    return true;
}

/// A mode of a circular object: m > 0 gives the two components of a doublet (slightly split by the object's
/// asymmetry, axes pi / 2m apart, orientation fixed per key), each seen by the strike and the microphones through
/// cos(m (angle - axis)). m = 0: one axisymmetric mode.
void ringMode(Ctx& c, float f, float split, int m, float t60, float mass, float amp, float rad, float reach, float glideW,
              float dampW, uint32_t salt) {
    if (m <= 0) {
        addMode(c, f, t60, mass, amp, rad, rad, rad, 0, 0.f, reach, glideW, dampW);
        return;
    }
    const float fm = (float)m;
    const float axis0 = kPi * c.org.keyGauss(c.note, salt) / fm;
    const float sgn = c.org.keyGauss(c.note, salt + 1u) >= 0.f ? 1.f : -1.f;
    for (int comp = 0; comp < 2; ++comp) {
        const float axis = axis0 + (float)comp * kPi / (2.f * fm);
        const float fc = f * (1.f + sgn * ((float)comp - 0.5f) * split);
        const float phi = amp * std::cos(fm * (c.thetaS - axis));
        const float oL = rad * std::cos(fm * (c.thetaAim - axis) - 0.5f * kMicSpread);
        const float oR = rad * std::cos(fm * (c.thetaAim - axis) + 0.5f * kMicSpread);
        const float rp = c.rubRing ? reach * std::cos(fm * (c.thetaRub - axis)) : reach;
        if (!addMode(c, fc, t60 * (comp ? 1.05f : 0.95f), mass, phi, oL, oR, rad, m, axis, rp, glideW, dampW)) return;
    }
}

/// Piecewise-linear map of the Position setting: 0.5 = where players strike (nat), 0 -> lo, 1 -> hi.
inline float natural(float pos, float lo, float nat, float hi) {
    return pos <= 0.5f ? lo + (nat - lo) * pos * 2.f : nat + (hi - nat) * (pos - 0.5f) * 2.f;
}

void setBeater(Ctx& c) {
    VoiceSetup& S = c.S;
    const ModelSpec& M = c.M;
    float tau, p, lam, rough, mm = 1.f;
    if (c.P.beater <= kBtAuto || c.P.beater > kBtHand) {
        tau = M.tau * std::pow(M.refHz / c.f0, M.tauExp);
        p = M.p; lam = M.lambda; rough = M.rough;
    } else {
        const BeaterSpec& B = kBeaters[c.P.beater];
        tau = B.tau; p = B.p; lam = B.lambda; rough = B.rough; mm = B.massMul;
    }
    // Hardness: x4 softer .. x4 harder (contact time); the note's touch and the key's own (uneven) beater
    tau *= std::pow(4.f, 1.f - 2.f * c.P.hardness);
    // how much the touch varies the contact (a big soft beater on a tam-tam is already wildly variable through the
    // nonlinear plate; a slit drum's tongue hides it behind its fundamental)
    const float touch = c.model == kTamTam ? 0.25f : (c.model == kSlitDrum ? 2.0f : (c.model == kLithophone ? 1.6f : 1.f));
    tau *= std::exp(touch * (-3.5f * c.v.hardness - 1.5f * c.v.brightness) - 1.2f * c.org.keyBrightness(c.note));
    tau = clampf(tau, 2e-5f, 0.03f);
    S.hMass = c.hMass * mm;
    S.p = p;
    S.lambda = lam;
    S.roughness = std::max(0.f, rough * (1.f + 2.5f * c.v.noise));
    // stiffness giving that contact time at 1 m/s on a rigid surface: delta_max = tau v / 2.94 (Hertz)
    const float dmax = tau * 1.f / 2.94f;
    S.K = (p + 1.f) * S.hMass / (2.f * std::pow(dmax, p + 1.f));
    S.speed = c.speed;
    S.delay = (int)(c.v.delay * c.fs);
    // contact time at the speed of a velocity-0.8 note (Hertz: tau ~ v^(-(p-1)/(p+1)))
    c.tau08 = tau * std::pow(std::max(c.speed08, 0.05f), -(p - 1.f) / (p + 1.f));
}

/// Output gain: about -15 dBFS peak for a velocity-0.8 strike (or for the steady singing of a rubbed note), then the
/// measured trim across the range. Struck then rubbed: the smaller of the two, so that neither part exceeds it.
void normalise(Ctx& c, bool strike, bool rub) {
    VoiceSetup& S = c.S;
    float gRub = 0.f, gStrike = 0.f;
    if (rub && c.rubMode >= 0) {
        // stick-slip: the surface under the stick moves at about the rubbing speed, so the driven mode's velocity
        // amplitude is about v / phi (phi: its shape at the contact); the output is that times its radiation weight
        const int i = c.rubMode;
        const float phi = std::max(std::fabs(S.rubPhi[i]) / (S.order[i] > 0 && S.rubKind != kRubFixed ? (float)S.order[i] : 1.f), 0.02f);
        const float V = c.rubSpeed / phi;
        const float o = 0.5f * (std::fabs(S.oL[i]) + std::fabs(S.oR[i])) + 0.3f * std::fabs(S.rad[i]);
        gRub = 0.178f / std::max(V * o / c.fs, 1e-12f) * levelTrim(c.model, c.note, true);
    }
    if (strike || gRub <= 0.f) {
        const float J = S.hMass * c.speed08 * 1.6f;
        float sum = 0.f;
        for (int i = 0; i < S.n; ++i)
            sum += 0.5f * (std::fabs(S.oL[i]) + std::fabs(S.oR[i])) * std::fabs(S.phiS[i]) * contactSpec(S.f[i], c.tau08) /
                   S.mass[i];
        const float est = J * sum * 0.5f / c.fs;
        gStrike = 0.178f / std::max(est, 1e-12f) * levelTrim(c.model, c.note, false);
    }
    if (strike && gRub > 0.f) S.gain = std::min(gStrike, gRub);
    else S.gain = strike || gRub <= 0.f ? gStrike : gRub;
}

/// Statistical high band above the bank: nb bands up to 16 kHz with the model's decay law.
void addBands(Ctx& c, int nb, float q, float T0, float alpha, float kappa) {
    VoiceSetup& S = c.S;
    S.nBands = 0;
    if (c.P.quality <= 0) nb -= 2;
    if (nb <= 0 || S.n < 4 || kappa <= 0.f) return;
    float fTop = 0.f;
    for (int i = 0; i < S.n; ++i) fTop = std::max(fTop, S.f[i]);
    const float lo = std::max(fTop * 1.15f, 600.f), hi = std::min(16000.f, 0.42f * c.fs);
    if (hi <= lo * 1.2f) return;
    // energy the strike gives the top quarter of the bank, per hertz; mean output weight per sqrt(J) of those modes
    const float J = S.hMass * c.speed * 1.6f;
    const float tau = c.tau08 * std::pow(std::max(c.speed, 0.05f) / std::max(c.speed08, 0.05f), -(S.p - 1.f) / (S.p + 1.f));
    float eTop = 0.f, gTop = 0.f, fLo = 1e9f;
    int nTop = 0;
    for (int i = 0; i < S.n; ++i) {
        if (S.f[i] < 0.6f * fTop) continue;
        const float a = J * S.phiS[i];
        eTop += 0.5f * a * a / S.mass[i] * contactSpec(S.f[i], tau);
        gTop += std::fabs(S.rad[i]) / std::sqrt(S.mass[i]);
        fLo = std::min(fLo, S.f[i]);
        ++nTop;
    }
    if (nTop == 0) return;
    const float density = eTop / std::max(fTop - fLo, 0.1f * fTop);
    const float gain = 0.7f * gTop / (float)nTop / c.fs;
    for (int b = 0; b < std::min(nb, kMaxBands); ++b) {
        const float f = lo * std::pow(hi / lo, ((float)b + 0.5f) / (float)nb);
        S.bandF[b] = f;
        S.bandQ[b] = q;
        S.bandT60[b] = t60law(c, T0, alpha, f);
        S.bandE0[b] = kappa * density * (f / q) * contactSpec(f, tau) / std::max(contactSpec(fTop, tau), 1e-6f);
        S.bandGain[b] = gain;
        ++S.nBands;
    }
    S.bandFeed = c.M.bandFeed;
}

/// Nonlinear plate: S low-rank stress directions, random per instrument (fixed for a key), weighted towards the
/// high modes (in-plane strain grows with curvature).
void addNonlinear(Ctx& c, float thick, float strength, int stresses = 3) {
    VoiceSetup& S = c.S;
    const int ns = c.P.quality <= 0 ? std::min(2, stresses) : (c.P.quality >= 2 ? stresses + 1 : stresses);
    S.nStress = ns;
    S.thick = thick;
    for (int s = 0; s < ns; ++s) {
        float ss = 0.f;
        for (int i = 0; i < S.n; ++i) {
            const float g = c.org.keyGauss(c.note, 700u + 131u * (uint32_t)s + (uint32_t)i);
            S.u[s][i] = g * std::sqrt(S.f[i] / c.f0);
            ss += S.u[s][i] * S.u[s][i];
        }
        const float nrm = ss > 0.f ? std::sqrt((float)S.n / ss) : 0.f;
        for (int i = 0; i < S.n; ++i) S.u[s][i] *= nrm;
    }
    // psi = C (u.q / h)^2, C = sqrt(strength M1) w1 h: `strength` sets how early (in amplitude / thickness) the
    // stretching takes over; calibrated by measurement (tests: bloom): at Bloom 50 % a pianissimo tam-tam stroke stays
    // linear (0.3 % of its energy in the stretching), a fortissimo one reaches 2 % and blooms
    const float w1 = kTwoPi * c.f0;
    S.nlC = strength > 0.f ? std::sqrt(strength * c.mass) * w1 * thick : 0.f;
    if (strength <= 0.f) S.nStress = 0;
}

// ---------------------------------------------------------------------------------------------------------------
void designBell(Ctx& c) {
    const RingPartial* T = c.P.profile == kMajorThird ? kBellMajor : (c.P.profile == kOldBell ? kBellOld : kBellMinor);
    const int nT = 15;
    const float wear = c.wear;
    const float fHum = c.f0 * T[0].r;
    const float Thum = clampf(30.f * std::pow(fHum / 100.f, -0.6f), 8.f, 90.f);
    // Position: 0.5 = the sound bow (where the clapper hits), 1 = higher on the waist, 0 = the very lip
    const float x = clampf((c.P.position - 0.3f) / 0.7f + 0.5f * c.v.position, 0.f, 1.f);
    const float lipEdge = c.P.position < 0.3f ? (0.3f - c.P.position) / 0.3f : 0.f;
    auto part = [&](const RingPartial& p, int i, float ampMul) {
        float err = (p.tuned ? 0.0004f + 0.003f * wear : 0.0015f + 0.008f * wear) * c.org.keyGauss(c.note, 60u + (uint32_t)i);
        if (p.r == 2.f && p.m == 4 && p.tuned) err = 0.f;   // the nominal carries the strike note
        const float f = c.f0 * p.r * (1.f + err);
        const float t60 = clampf(Thum * c.ring * std::pow(f / fHum, -(0.85f + c.tilt)) * p.T * c.kd, 0.01f, 150.f);
        const float split = 0.0010f * c.spreadMul * std::max(0.f, 1.f + 0.35f * c.org.keyGauss(c.note, 80u + (uint32_t)i));
        float amp = (p.lip + (p.waist - p.lip) * x) * ampMul;
        amp *= 1.f + lipEdge * 0.5f * std::min(1.f, p.r / 6.f);
        const float rad = p.rad * std::pow(f / (2.f * c.f0), 0.25f * c.v.brightness * 4.f);
        ringMode(c, f, split, p.m, t60, c.mass, amp, rad, 1.f, 0.f, 1.f, 300u + 7u * (uint32_t)i);
    };
    for (int i = 0; i < nT; ++i) part(T[i], i, 1.f);
    for (int i = 0; i < 6; ++i) part(kBellUpper[i], 20 + i, 1.f);
    addBands(c, 3, 1.6f, Thum * std::pow(c.f0 / fHum, -0.85f), 0.85f, c.M.bandKappa);
}

void designRing(Ctx& c, const RingPartial* T, int nT, float T0, float alpha, float split0, float height) {
    for (int i = 0; i < nT; ++i) {
        const RingPartial& p = T[i];
        const float err = i == 0 ? 0.f : (0.002f + 0.01f * c.wear) * c.org.keyGauss(c.note, 60u + (uint32_t)i);
        const float f = c.f0 * p.r * (1.f + err);
        const float t60 = t60law(c, T0 * p.T, alpha, f);
        const float split = split0 * c.spreadMul * std::max(0.f, 1.f + 0.4f * c.org.keyGauss(c.note, 80u + (uint32_t)i));
        // struck lower on the wall: the higher orders, which live near the rim, are reached less
        const float amp = p.lip * std::pow(clampf(1.f - 0.5f * height, 0.2f, 1.f), (float)(p.m - 1));
        const float rad = p.rad * std::pow(p.r, 0.5f * c.v.brightness);
        const float reach = std::pow(clampf(1.f - 0.5f * c.rubHeight, 0.2f, 1.f), (float)(p.m - 2));
        ringMode(c, f, split, p.m, t60, c.mass, amp, rad, reach, 0.f, 1.f, 300u + 7u * (uint32_t)i);
    }
}

/// Free circular plate (tam-tam, opera gong): exact Kirchhoff modes (ResonatorTables.cpp), struck at radius rs.
void designFreePlate(Ctx& c, int pitchRow, float rs, float split0, float extraMistune, float T0, float alpha, bool glide) {
    const ModeRow& P0 = kFreePlateModes[pitchRow];
    const float massRef = P0.mass * (P0.m == 0 ? 2.f : 1.f);
    int nGlide = 0;
    for (int r = 0; r < kNumFreePlateModes && c.S.n < c.budget; ++r) {
        const ModeRow& row = kFreePlateModes[r];
        const float err = r == pitchRow ? 0.f : (0.002f + extraMistune + 0.01f * c.wear) * c.org.keyGauss(c.note, 400u + (uint32_t)r);
        const float ratio = row.value / P0.value * (1.f + err);
        const float f = c.f0 * ratio;
        const float mass = c.mass * row.mass * (row.m == 0 ? 2.f : 1.f) / massRef;
        const float amp = shapeAt(row, rs);
        const float rad = (row.m == 0 ? 1.f : 0.75f) * std::pow(ratio, 0.15f + 0.4f * c.v.brightness);
        const float t60 = t60law(c, T0, alpha, f);
        const float split = split0 * c.spreadMul * std::max(0.f, 1.f + 0.5f * c.org.keyGauss(c.note, 80u + (uint32_t)r));
        float gw = 0.f;
        if (glide && nGlide < 12) {
            gw = r == pitchRow ? 1.f : (row.m == 0 ? 0.6f : 0.35f);
            ++nGlide;
        }
        // the rubbing bow sits at the edge (r = 0.97)
        const float reach = shapeAt(row, 0.97f);
        ringMode(c, f, split, row.m, t60, mass, amp, rad, reach, gw, 1.f, 300u + 7u * (uint32_t)r);
    }
}

/// Bell plate: rectangular plate, simply supported modes (approximation of a hanging plate), aspect a.
void designRectPlate(Ctx& c) {
    const float a = 1.05f + 0.65f * c.P.aspect;
    struct MN { float r; int m, n; };
    MN list[196];
    int nl = 0;
    for (int m = 1; m <= 14; ++m)
        for (int n = 1; n <= 14; ++n) list[nl++] = {((float)(m * m) + a * a * (float)(n * n)) / (1.f + a * a), m, n};
    std::sort(list, list + nl, [](const MN& x, const MN& y) { return x.r < y.r; });
    // strike point: 0.5 = off-centre where players strike, 0 = centre, 1 = near a corner
    const float xs = clampf(natural(c.P.position, 0.5f, 0.31f, 0.1f) + 0.9f * c.v.position, 0.02f, 0.98f);
    const float ys = clampf(natural(c.P.position, 0.5f, 0.38f, 0.13f) + 0.6f * c.v.position, 0.02f, 0.98f);
    const float T0 = clampf(14.f * std::pow(c.f0 / 200.f, -0.4f), 4.f, 40.f);
    for (int k = 0; k < nl && c.S.n < c.budget; ++k) {
        const int m = list[k].m, n = list[k].n;
        const float err = k == 0 ? 0.f : (0.002f + 0.008f * c.wear) * c.org.keyGauss(c.note, 400u + (uint32_t)k);
        const float f = c.f0 * list[k].r * (1.f + err);
        const float fm = (float)m * kPi, fn = (float)n * kPi;
        const float phi = std::sin(fm * xs) * std::sin(fn * ys);
        const float oL = std::sin(fm * 0.23f) * std::sin(fn * 0.64f) + 0.5f * std::sin(fm * 0.78f) * std::sin(fn * 0.81f);
        const float oR = std::sin(fm * 0.71f) * std::sin(fn * 0.27f) + 0.5f * std::sin(fm * 0.18f) * std::sin(fn * 0.2f);
        const float rad = std::pow(list[k].r, 0.15f + 0.4f * c.v.brightness);
        const float reach = std::sin(fm * 0.12f) * std::sin(fn * 0.42f);
        addMode(c, f, t60law(c, T0, 0.75f, f), c.mass, phi, rad * oL * 0.67f, rad * oR * 0.67f, rad, 0, 0.f, reach, 0.f, 1.f);
    }
    addBands(c, 4, 1.5f, T0, 0.75f, c.M.bandKappa);
}

/// Circular membrane (frame drum, timpani): Bessel modes with air loading (added mass ~ 1 / j^2) and, for a kettle,
/// the stiffness of the enclosed air on the axisymmetric modes.
void designMembrane(Ctx& c, int pitchRow, float airC, float kettle, float rs, float split0, float radius) {
    auto lam = [&](const ModeRow& row) {
        const float j = row.value;
        float l = j / std::sqrt(1.f + airC / (j * j));
        if (row.m == 0 && kettle > 0.f) l = std::sqrt(l * l + kettle / (j * j));
        return l;
    };
    const ModeRow& P0 = kMembraneModes[pitchRow];
    const float l0 = lam(P0);
    const float massRef = P0.mass * (P0.m == 0 ? 2.f : 1.f);
    // volume velocity of the (0,n) modes, relative to (0,1): how well they radiate (monopoles)
    auto volume = [](const ModeRow& row) {
        float s = 0.f;
        for (int i = 1; i < kShapePts; ++i) {
            const float r0 = (float)(i - 1) / (float)(kShapePts - 1), r1 = (float)i / (float)(kShapePts - 1);
            s += 0.5f * (row.shape[i - 1] * r0 + row.shape[i] * r1) * (r1 - r0);
        }
        return s;
    };
    const float vol01 = std::fabs(volume(kMembraneModes[0]));
    const bool timp = c.model == kTimpani;
    const float T11 = timp ? clampf(2.4f * std::pow(c.f0 / 130.f, -0.3f), 0.8f, 5.f) : clampf(0.45f * std::pow(c.f0 / 120.f, -0.3f), 0.15f, 1.5f);
    for (int r = 0; r < kNumMembraneModes && c.S.n < c.budget; ++r) {
        const ModeRow& row = kMembraneModes[r];
        const float err = r == pitchRow ? 0.f : (0.002f + 0.01f * c.wear) * c.org.keyGauss(c.note, 400u + (uint32_t)r);
        const float ratio = lam(row) / l0 * (1.f + err);
        const float f = c.f0 * ratio;
        const float mass = c.mass * row.mass * (row.m == 0 ? 2.f : 1.f) / massRef;
        const float amp = shapeAt(row, rs);
        float rad;
        if (row.m == 0) {
            rad = std::fabs(volume(row)) / vol01 * 1.2f;
        } else {
            const float ka = kTwoPi * f * radius / 343.f;
            const float x = std::pow(ka, (float)row.m);
            rad = 0.9f * x / (1.f + x);
        }
        rad *= std::pow(ratio, 0.5f * c.v.brightness);
        float t60 = t60law(c, T11, 0.6f, f);
        if (row.m == 0) t60 = timp ? std::min(t60, 0.22f * c.ring * c.kd) : t60 * 0.6f;  // radiation damping
        else if (row.n >= 2 && timp) t60 *= 0.35f;
        const float split = split0 * c.spreadMul * std::max(0.f, 1.f + 0.5f * c.org.keyGauss(c.note, 80u + (uint32_t)r));
        const float reach = shapeAt(row, 0.45f);
        ringMode(c, f, split, row.m, t60, mass, amp, rad, reach, 0.f, 1.f, 300u + 7u * (uint32_t)r);
    }
    addBands(c, timp ? 3 : 4, 1.4f, timp ? 0.35f : 0.12f, 0.6f, c.M.bandKappa);
}

/// Cantilever mode shape (clamped at x = 0, free at x = 1), normalised to 1 at the tip.
float cantilever(int n, float x) {
    static const float kB[3] = {1.8751f, 4.6941f, 7.8548f};
    static const float kS[3] = {0.7341f, 1.0185f, 0.9992f};
    const float b = kB[n], s = kS[n];
    auto w = [&](float y) { return (std::cosh(b * y) - std::cos(b * y)) - s * (std::sinh(b * y) - std::sin(b * y)); };
    return w(x) / w(1.f);
}

void designSlitDrum(Ctx& c) {
    auto kg = [&](uint32_t salt) { return c.org.keyGauss(c.note, salt); };
    // strike along the tongue: 0.5 = near the tip (as played), 0 = the very tip, 1 = towards the root
    const float x = clampf(natural(c.P.position, 0.98f, 0.85f, 0.45f) - 10.f * c.v.position, 0.2f, 1.f);
    const float lateral = 0.22f + 20.f * c.v.position + 0.08f * kg(511u);
    const float T0 = clampf(2.2f / (0.011f * c.f0), 0.15f, 3.f);
    struct W { float r; int kind; int n; float rad; };   // kind 0 bending, 1 torsion, 2 cavity, 3 log body
    const float rt = 2.3f * (1.f + 0.06f * kg(501u));
    const W modes[] = {
        {1.f, 0, 0, 1.f}, {0.94f * (1.f + 0.05f * kg(502u)), 2, 0, 1.3f}, {rt, 1, 0, 0.7f},
        {6.27f * (1.f + 0.02f * kg(503u)), 0, 1, 0.8f}, {rt * 3.1f * (1.f + 0.04f * kg(504u)), 1, 1, 0.5f},
        {0.52f * (1.f + 0.05f * kg(505u)), 3, 0, 0.5f}, {1.37f * (1.f + 0.05f * kg(506u)), 3, 1, 0.45f},
        {2.08f * (1.f + 0.05f * kg(507u)), 3, 2, 0.4f}, {17.55f * (1.f + 0.02f * kg(508u)), 0, 2, 0.5f},
        {3.3f * (1.f + 0.05f * kg(509u)), 3, 3, 0.35f},
    };
    int idx = 0;
    for (const W& w : modes) {
        const float f = c.f0 * w.r;
        float phi, t60;
        if (w.kind == 0) { phi = cantilever(w.n, x); t60 = t60law(c, T0, 1.f, f); }
        else if (w.kind == 1) { phi = lateral * std::sin((2.f * (float)w.n + 1.f) * kPi * 0.5f * x); t60 = t60law(c, T0 * 0.8f, 1.f, f); }
        else if (w.kind == 2) { phi = 0.35f; t60 = clampf(0.2f * c.ring * c.kd, 0.03f, 1.f); }
        else { phi = 0.15f; t60 = clampf(0.15f * c.ring * c.kd, 0.03f, 1.f); }
        const float oL = w.rad * (0.75f + 0.25f * kg(520u + (uint32_t)idx)), oR = w.rad * (0.75f + 0.25f * kg(540u + (uint32_t)idx));
        const float reach = w.kind == 0 ? cantilever(w.n, 0.9f) : (w.kind == 1 ? 0.3f : 0.f);
        addMode(c, f, t60, c.mass * (w.kind >= 2 ? 1.5f : 1.f), phi, oL, oR, w.rad, 0, 0.f, reach, 0.f, 1.f);
        ++idx;
    }
    addBands(c, 2, 1.3f, T0, 1.f, c.M.bandKappa);
}

void designLithophone(Ctx& c) {
    static const float kBase[20] = {1.f, 1.48f, 2.06f, 2.62f, 3.30f, 3.95f, 4.72f, 5.55f, 6.42f, 7.35f,
                                    8.35f, 9.40f, 10.6f, 11.8f, 13.1f, 14.5f, 16.0f, 17.6f, 19.3f, 21.1f};
    float r[20];
    for (int i = 0; i < 20; ++i)
        r[i] = i == 0 ? 1.f : kBase[i] * (1.f + (0.045f + 0.01f * c.wear) * c.org.keyGauss(c.note, 500u + (uint32_t)i));
    std::sort(r + 1, r + 20);
    const float x = clampf(natural(c.P.position, 0.1f, 0.3f, 0.6f) + 3.f * c.v.position, 0.f, 1.f);
    const float T0 = clampf(2.2f / (0.0045f * c.f0), 0.4f, 4.f);
    for (int i = 0; i < 20 && c.S.n < c.budget; ++i) {
        const float ci = 0.6f + 0.37f * (float)i, di = 0.5f * c.org.keyGauss(c.note, 560u + (uint32_t)i);
        const float phi = std::cos(kPi * (ci * x + di));
        const float f = c.f0 * r[i];
        const float rad = std::pow(r[i], 0.1f + 0.4f * c.v.brightness);
        const float oL = rad * (0.7f + 0.3f * c.org.keyGauss(c.note, 600u + (uint32_t)i));
        const float oR = rad * (0.7f + 0.3f * c.org.keyGauss(c.note, 620u + (uint32_t)i));
        const float reach = std::cos(kPi * (ci * 0.05f + di));
        addMode(c, f, t60law(c, T0, 1.f, f), c.mass, phi, oL, oR, rad, 0, 0.f, reach, 0.f, 1.f);
    }
    addBands(c, 2, 1.3f, T0, 1.f, c.M.bandKappa);
}

}  // namespace

// -----------------------------------------------------------------------------------------------------------------
const char* modelName(int model) { return kSpec[std::clamp(model, 0, kNumModels - 1)].name; }
int naturalExcite(int model) { return kSpec[std::clamp(model, 0, kNumModels - 1)].excite; }
float releaseWeight(int model) { return kSpec[std::clamp(model, 0, kNumModels - 1)].release; }
float pitchPartial(int model) { return model == kChurchBell ? 2.f : 1.f; }
int modeBudget(int model, int quality) {
    const int b = kSpec[std::clamp(model, 0, kNumModels - 1)].budget;
    if (quality <= 0) return std::max(8, (b + 1) / 2);
    if (quality >= 2) return std::min(kMaxModes, (b * 3) / 2);
    return b;
}
float rubSpeedOf(float x) { return 0.06f * std::pow(20.f, clampf(x, 0.f, 1.f)); }
float rubGrowth(float pressure) { return 0.4f * std::pow(30.f, clampf(pressure, 0.f, 1.f)); }
float rubForceFor(const NoteDesign& d, float growth) {
    const float u = std::max(d.uRef, 0.f);
    const float slope = (d.muS - d.muD) * d.v0 / ((d.v0 + u) * (d.v0 + u));
    return clampf(d.rubMass * (d.rubSigma + growth) / std::max(slope, 1e-4f), 0.f, 5000.f);
}

float levelTrim(int model, float note, bool rubbed) {
    // dB at C1, C2 .. C8 (MIDI 24 .. 108), measured by `penombre_test_resonators calibrate` (velocity 0.8, defaults)
    static const float kTrim[kNumModels][8] = {
        {0.4f, 0.4f, -0.1f, 0.4f, 0.6f, 0.3f, 1.5f, 1.5f},  // Church Bell
        {-5.0f, -5.0f, -5.0f, -4.4f, -4.4f, -6.5f, -6.6f, -8.6f},  // Handbell
        {-7.0f, -7.0f, -6.8f, -6.2f, 1.0f, -3.0f, -4.7f, -4.7f},  // Singing Bowl
        {-6.1f, -6.1f, -6.1f, -6.3f, -6.8f, -6.3f, -9.2f, -10.9f},  // Glass Harmonica
        {-8.6f, -10.7f, -14.5f, -16.5f, -16.5f, -16.5f, -16.5f, -16.5f},  // Tam-tam
        {-4.5f, -4.5f, -4.5f, -3.2f, -4.6f, 0.9f, 2.2f, 2.2f},  // Opera Gong
        {-2.6f, -2.7f, -5.4f, -5.8f, -7.6f, -11.7f, -13.2f, -13.2f},  // Bell Plate
        {7.0f, 6.0f, 3.3f, 1.3f, -0.9f, -0.9f, -0.9f, -0.9f},  // Frame Drum
        {7.8f, 7.3f, 9.9f, 7.8f, 7.4f, 7.4f, 7.4f, 7.4f},  // Timpani
        {-2.8f, -2.8f, -2.7f, -1.7f, 2.8f, 0.4f, -2.5f, -2.5f},  // Slit Drum
        {-1.9f, -1.9f, -1.2f, -0.3f, 1.0f, 0.1f, -0.8f, -5.3f},  // Lithophone
    };
    // rubbed notes: the sustained level (singing) relative to the strike calibration, dB at C1 .. C8
    static const float kRub[kNumModels][8] = {
        {19.1f, 16.8f, 9.8f, 9.4f, 3.3f, -0.4f, -1.4f, -1.4f},  // Church Bell
        {-3.6f, -3.6f, -3.6f, -3.1f, -2.3f, 0.7f, -0.8f, -0.8f},  // Handbell
        {-4.3f, -4.3f, -8.2f, -4.7f, -3.6f, -0.3f, -2.2f, -2.2f},  // Singing Bowl
        {-7.5f, -7.5f, -7.5f, -8.0f, -7.7f, -4.5f, -4.0f, -4.6f},  // Glass Harmonica
        {-1.5f, -4.0f, -1.7f, -1.4f, -1.4f, -1.4f, -1.4f, -1.4f},  // Tam-tam
        {-3.1f, -3.1f, -3.1f, -0.4f, -2.3f, 0.1f, 0.4f, 0.4f},  // Opera Gong
        {0.2f, 0.3f, 4.2f, 3.9f, 0.7f, 3.5f, 2.9f, 2.9f},  // Bell Plate
        {-3.0f, -1.1f, -3.0f, -1.3f, -1.8f, -1.8f, -1.8f, -1.8f},  // Frame Drum
        {-3.8f, -3.6f, -1.3f, -1.2f, -1.1f, -1.1f, -1.1f, -1.1f},  // Timpani
        {0.3f, 0.3f, -0.0f, -0.9f, 0.2f, 0.9f, -0.7f, -0.7f},  // Slit Drum
        {17.6f, 17.6f, 17.3f, 13.1f, 6.3f, 10.0f, 4.8f, 10.6f},  // Lithophone
    };
    const int m = std::clamp(model, 0, kNumModels - 1);
    const float x = clampf((note - 24.f) / 12.f, 0.f, 6.999f);
    const int i = (int)x;
    const float t = x - (float)i;
    const float* T = rubbed ? kRub[m] : kTrim[m];
    return dbToGain(T[i] + (T[i + 1] - T[i]) * t);
}

NoteDesign designNote(VoiceSetup& S, const DesignParams& P, const Organic& org, float note, float velocity,
                      const NoteVariation& v) {
    const int model = std::clamp(P.model, 0, kNumModels - 1);
    const ModelSpec& M = kSpec[model];
    NoteDesign out;
    const float pitch = note + (org.keyCents(note) + v.pitchCents * 0.3f) * 0.01f;
    const float f0 = midiToHz(pitch);
    out.pitchHz = f0;
    int ex = P.excite == kExAuto ? M.excite : P.excite;
    out.strike = ex == kExStrike || ex == kExStrikeRub;
    out.rub = ex == kExRub || ex == kExStrikeRub;
    S.n = 0;
    S.nStress = 0;
    S.nlC = 0.f;
    S.nBands = 0;
    S.bandFeed = 0.f;
    S.glideSemis = 0.f;
    S.glideERef = 1.f;
    const float tilt = (P.damping - 0.5f) * 1.2f;
    const float beat = P.beating <= 0.5f ? 2.f * P.beating : 1.f + 6.f * (P.beating - 0.5f);
    Ctx c{S, P, org, v, M, model, note, velocity, f0, 0.47f * P.fs, P.fs, modeBudget(model, P.quality),
          std::pow(4.f, 2.f * P.decay - 1.f), tilt, beat * org.keySpread(note) * v.spread, org.wear(),
          org.keyDecay(note) * v.decay, 0.f, 0.f, 0.f, 0.f, false, false, -1, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f};
    c.rubHeight = clampf(0.08f + 8.f * v.position, 0.f, 0.5f);
    // where the object sits (a set of bells / bowls / stones laid out), and this note's own lean
    c.pan = clampf(0.18f * std::tanh((note - 64.f) / 20.f) + 0.08f * org.keyGauss(note, 7u) + v.pan, -0.5f, 0.5f);
    // strike angle on circular objects (the organic position moves it: the doublets are excited differently)
    c.thetaAim = 0.1f * org.keyGauss(note, 30u);
    c.thetaS = c.thetaAim + 2.f * v.position;
    c.thetaRub = 0.6f + 0.2f * org.keyGauss(note, 31u);
    const RubSpec* R = rubSpec(model);
    c.rubRing = R->kind == kRubFixed;
    const float size = M.refHz / f0;
    c.mass = std::max(M.mass * std::pow(size, M.massExp), 1e-5f);
    c.hMass = std::max(M.hMass * std::pow(size, M.hMassExp), 1e-4f);
    // the tam-tam's nonlinear plate amplifies every difference of the stroke: its player's swing is steadier
    const float velDev = model == kTamTam ? 0.25f : 1.f;
    c.speed = speedAt(c, velocity * (1.f + velDev * (v.velocity - 1.f)));
    c.speed08 = speedAt(c, 0.8f);
    setBeater(c);
    // ---- the object
    switch (model) {
        case kChurchBell: designBell(c); break;
        case kHandbell: {
            const float T0 = clampf(16.f * std::pow(f0 / 523.f, -0.8f), 4.f, 40.f);
            designRing(c, kHandbellPartials, 9, T0, 0.7f, 0.0012f, 0.f);
            addBands(c, 3, 1.6f, T0, 0.7f, M.bandKappa);
        } break;
        case kSingingBowl: {
            const float T0 = clampf(40.f * std::pow(f0 / 250.f, -0.5f), 12.f, 80.f);
            const float h = clampf(natural(P.position, 0.f, 0.25f, 1.f) + 2.f * v.position, 0.f, 1.f);
            designRing(c, kBowlPartials, 7, T0, 1.1f, 0.0035f, h);
            addBands(c, 2, 1.5f, T0, 1.1f, M.bandKappa);
        } break;
        case kGlassHarmonica: {
            const float T0 = clampf(7.f * std::pow(f0 / 800.f, -0.6f), 2.5f, 20.f);
            const float h = clampf(natural(P.position, 0.f, 0.2f, 1.f) + 2.f * v.position, 0.f, 1.f);
            designRing(c, kGlassPartials, 6, T0, 0.9f, 0.0006f, h);
            addBands(c, 2, 1.5f, T0, 0.9f, M.bandKappa);
        } break;
        case kTamTam: {
            const float T0 = clampf(45.f * std::pow(f0 / 50.f, -0.5f), 10.f, 90.f);
            const float rs = clampf(natural(P.position, 0.05f, 0.35f, 0.9f) + 0.3f * v.position, 0.f, 0.97f);
            designFreePlate(c, 0, rs, 0.004f, 0.006f, T0, 0.7f, false);
            addNonlinear(c, 1.5e-3f, 400.f * P.bloom * P.bloom, 2);
            addBands(c, P.quality >= 2 ? 6 : 5, 1.5f, T0, 0.7f, M.bandKappa);
        } break;
        case kOperaGong: {
            const float T0 = clampf(5.f * std::pow(f0 / 350.f, -0.4f), 2.f, 12.f);
            const float rs = clampf(natural(P.position, 0.f, 0.12f, 0.8f) + 2.f * v.position, 0.f, 0.97f);
            designFreePlate(c, 1, rs, 0.002f, 0.f, T0, 0.8f, true);
            addNonlinear(c, 1.2e-3f, 15.f * P.bloom * P.bloom, 2);
            addBands(c, 3, 1.5f, T0, 0.8f, M.bandKappa);
            // amplitude-dependent pitch (Fletcher 1985): + glide = flat when loud, rising back as it decays
            const float J = c.hMass * M.vmax * 1.6f;
            int ip = -1;
            for (int i = 0; i < S.n; ++i) if (S.glideW[i] == 1.f) { ip = i; break; }
            const float phi = ip >= 0 ? S.phiS[ip] : 1.f;
            S.glideERef = std::max(0.5f * (J * phi) * (J * phi) / S.mass[ip >= 0 ? ip : 0], 1e-12f);
            S.glideSemis = -3.f * clampf(P.glide, -1.f, 1.f);
        } break;
        case kBellPlate:
            designRectPlate(c);
            addNonlinear(c, 3e-3f, 40.f * P.bloom * P.bloom, 2);
            break;
        case kFrameDrum: {
            const float air = P.air <= 0.5f ? 2.f * P.air : 1.f + 1.2f * (P.air - 0.5f);
            const float rs = clampf(natural(P.position, 0.03f, 0.62f, 0.95f) + 2.f * v.position, 0.f, 0.97f);
            designMembrane(c, 0, 1.5f * air, 0.f, rs, 0.005f, 0.22f * 120.f / f0);
        } break;
        case kTimpani: {
            const float air = P.air <= 0.5f ? 2.f * P.air : 1.f + 1.2f * (P.air - 0.5f);
            const float rs = clampf(natural(P.position, 0.03f, 0.72f, 0.95f) + 2.f * v.position, 0.f, 0.97f);
            designMembrane(c, 1, 12.2f * air, 25.16f * air, rs, 0.002f, 0.33f * 130.f / f0);
        } break;
        case kSlitDrum: designSlitDrum(c); break;
        case kLithophone: default: designLithophone(c); break;
    }
    // ---- rubbing contact (always prepared: the hand on the pad can rub any sounding object)
    S.rubKind = R->kind;
    S.radius = model == kGlassHarmonica ? clampf(0.06f * std::pow(800.f / f0, 0.7f), 0.025f, 0.15f)
                                        : clampf(25.f / f0, 0.03f, 0.3f);
    const float g = P.grip;
    S.muD = R->muD;
    // the note's own grip (a drier or wetter finger, more or less rosin)
    S.muS = R->muD + (R->muS - R->muD) * (0.4f + 1.2f * g) * clampf(1.f + 5.f * v.brightness, 0.6f, 1.4f);
    S.v0 = R->v0;
    S.serialK = R->serialK;
    S.serialR = R->serialR;
    S.chatterK = R->chatterK;
    S.grain = R->grain * (0.3f + 1.4f * g) * (1.f + 2.f * std::fabs(v.noise));
    S.rubAttack = 0.05f * std::pow(60.f, clampf(P.rubAttack, 0.f, 1.f)) * (1.f + 2.f * v.delay * 100.f);
    S.rubDelay = out.strike && out.rub ? 0.3f + v.delay * 20.f : 0.f;
    S.rubAngle = c.thetaS + 0.4f;
    S.micL = c.thetaAim;     // spinning glass: the aim and the spread of the microphones (see micGeometry)
    S.micR = kMicSpread;
    out.rubSpeed = rubSpeedOf(P.rubSpeed) * R->speedMul * (0.85f + 0.25f * velocity);
    // the force a player gives this object: the easiest mode grows at the rate Pressure asks (the stick-slip limit
    // cycle then sets the level); rings rubbed around the rim drive their doublets tangentially (1/m)
    out.muS = S.muS; out.muD = S.muD; out.v0 = S.v0;
    out.uRef = rubSpeedOf(0.45f) * R->speedMul;
    {
        const bool rot = R->kind == kRubRim || R->kind == kRubSpin;
        const float growth = rubGrowth(P.pressure) * R->growthMul;
        out.growthMul = R->growthMul;
        float best = 1e30f;
        for (int i = 0; i < S.n; ++i) {
            const float phi2 = rot ? (S.order[i] > 0 ? S.rubPhi[i] * S.rubPhi[i] / (float)(S.order[i] * S.order[i]) : 0.f)
                                   : S.rubPhi[i] * S.rubPhi[i];
            if (phi2 < 1e-4f || S.f[i] > 4000.f) continue;
            const float sig = 6.9078f / std::max(S.t60[i], 1e-3f);
            const float a = 2.f * S.mass[i] / phi2;
            if (a * (sig + growth) < best * (out.rubSigma + growth) || best >= 1e29f) {
                best = a;
                out.rubMass = a;
                out.rubSigma = sig;
                c.rubMode = i;
            }
        }
        if (best >= 1e29f) { out.rubMass = 0.f; out.rubSigma = 0.f; }
    }
    out.rubForce = rubForceFor(out, rubGrowth(P.pressure) * R->growthMul) * (0.45f + 0.75f * velocity) * v.velocity;
    // the glass turns under the finger; a free vibration pattern precesses backwards by Bryan's factor (about 0.4 for
    // the (2,0) mode of a ring), so it turns at about 0.6 of the glass's rate past the listener
    S.spin = R->kind == kRubSpin ? 0.6f * out.rubSpeed / S.radius : 0.f;
    S.strike = out.strike;
    c.rubAfterStrike = out.strike && out.rub;
    c.rubSpeed = out.rubSpeed;
    normalise(c, out.strike, out.rub);
    S.seed = v.seed;
    S.seedKey = 0x9E3779B9u * (uint32_t)(note * 64.f + 4096.f) + 0x632BE5ABu;
    S.fresh = org.life();
    return out;
}

}  // namespace resonators
}  // namespace pnb
