// Penombre — "Lames" (Mallets): the instruments as physical objects (geometry, materials, losses, strikers, bodies).
//
// designSet() turns a model, a pitch and the player's settings into a ModalSet: the modes of ONE sounding object
// (frequency, decay rate, modal mass, mode shape at the striking / damping points, radiation, support force and
// volume-velocity weights), in SI units so that the contact model (LamesVoice) sees real masses and stiffnesses and
// gives real contact times. Sources of the modal data, per model:
//   * bars, rods, tines, tongues: Timoshenko beam finite elements of the real geometry (LamesTables.h; slenderness from
//     the length that plays the note with the model's thickness), plus the torsional modes of the bars and tongues
//     (thin-strip torsion, f_t,n = n c_t / 2L free-free, (2n-1) c_t / 4L clamped-free, c_t = c_s sqrt(J / I_p));
//   * marimba and vibraphone: rosewood (E / G = 14) and aluminium bars with the deep central undercut, its two terms
//     solved by finite elements so that the bar plays 1 : 4 : 10 (marimba) or 1 : 4 (vibraphone) at every slenderness
//     (Moore 1970; Bork, Applied Acoustics 46, 1995; Petrolito & Legge, JASA 102, 1997; Chaigne & Doutaut, JASA 101,
//     1997), torsion on the undercut profile, a quarter-wave tube under each bar (LamesVoice);
//   * handpan: three tuned partials 1 : 2 : 3 per note field (Rossing, Morrison, Hansen, Rohner & Schärer, "Acoustics
//     of the Hang", ISMA 2007; Morrison & Rossing, Physics Today 62(3), 2009), field modes of a clamped elliptical
//     dome above them, the cavity ("Gu") Helmholtz resonance near 85 Hz (Wessel et al., ASA 155th meeting 2008);
//   * crotales: (3,0)/(2,0) ~ 2.0 and (4,0)/(2,0) ~ 3.5 (Deutsch, Ramirez & Moore, JASA 116, 2427, 2004), higher
//     (n,0) modes from a modified Chladni law fitted on them; split degenerate pairs;
//   * wine glasses: inextensional shell modes n(n^2-1)/sqrt(n^2+1) (Rayleigh) flattened by the bowl's taper, lowered by
//     the water with an n-dependent added mass (French, Am. J. Phys. 51, 1983); split degenerate pairs;
//   * kalimba: f2/f1 between 5.3 and 6.8 measured by Chapman (JASA 131, 2012 and Can. Acoust. 2012) reproduced by the
//     KAL table (thinned tip / back length behind the bridge);
//   * gender (gamelan): bronze keys of a crowned profile (BYU measurements: free-bar mode shapes, lower and more
//     variable ratios; gangsa 1 : 2.7 : 4.6), paired keys tuned a few hertz apart (ombak), bamboo tube resonators.
// Losses per mode: sigma(f) = sigma_support(f1) + pi eta f + hf (f / 5 kHz)^2 (support / radiation, structural
// (viscoelastic + thermoelastic) loss factor eta, air and radiation at high frequency), anchored on a T60 of the
// fundamental per model.
#pragma once

#include <cstdint>

#include "../../dsp/Dsp.h"

namespace pnb {
namespace lames {

constexpr int kNumModels = 12;
// (indices are stored in projects and scenes: new models are appended)
enum Model { kToyPiano = 0, kGlock, kCelesta, kMusicBox, kKalimba, kHandpan, kTongue, kGender, kCrotales, kGlasses, kMarimba,
             kVibraphone };
enum Exciter { kAuto = 0, kBrass, kPlastic, kRubber, kYarn, kFelt, kWood, kFinger, kThumb, kPin, kNumExciters };
enum Geometry { kGeomBar = 0, kGeomRod, kGeomTipTine, kGeomKalimba, kGeomTongue, kGeomField, kGeomDisc, kGeomGlass };
enum ContactKind { kStrike = 0, kPluck, kStop };

constexpr int kMaxSet = 48;    // modes of one object
constexpr int kMaxBody = 10;   // body / case / shell modes
constexpr int kMaxCaps = 3;    // rattling parts (buzzers)
constexpr int kCapModes = 3;

struct Material {
    float E, rho, nu;
};

/// A striker (mass + power-law contact with Hunt-Crossley damping) or a plucker (prescribed motion, releases).
struct ExciterSpec {
    int kind;        // ContactKind
    float mass;      // kg (strikers)
    float K;         // contact stiffness, N / m^p
    float p;         // exponent (Hertz sphere 1.5; felt 2.5 .. 3.5)
    float lambda;    // Hunt-Crossley damping, s / m
    float v;         // striking speed at velocity 0.8 (m/s); pluckers: pushing speed
    float lift;      // pluckers: tine deflection at which the plucker slips off (m) at velocity 0.8
    float slip;      // pluckers: time the contact takes to vanish once slipping (s)
    float noise;     // contact noise (pin scraping, nail, finger slap) relative level
    float noiseHz;   // its colour (low-pass corner)
};
const ExciterSpec& exciterSpec(int e);
/// The model's own striker / plucker (Excitateur = Auto).
const ExciterSpec& autoExciterOf(int m);

struct BodyMode { float f, q, mass, gain, pan, rattle; };
struct BodySpec {
    int n;
    BodyMode m[kMaxBody];
    float helmholtzHz, helmholtzQ, helmholtzGain;  // cavity (0 Hz = none)
    int caps;                                      // buzzers
    float capMass, capGap, capModes[kCapModes], capQ;
    float whir;                                    // mechanism running noise (music-box governor)
    float thump;                                   // key / hammer action thump level
    float thumpHz;
    float forceLp = 2000.f;                        // the mount and the wood pass little force above this (Hz)
    float boardPump = 0.f;                         // the soundboard is a wall of the cavity: its area (m^2)
};

struct ModelSpec {
    const char* name;
    int geom;
    Material mat;
    float h;          // thickness (bars, tines, tongues, shells) or diameter (rods), m
    float width;      // m (bars, tines, tongues)
    float shapeNominal;  // nominal geometry (Forme 0): bar profile, rod clamp, tine tip mass scale, kalimba shape, taper, fill
    // losses
    float t60, fRef, t60Exp;  // T60 of the fundamental at fRef, and its pitch exponent (T60 ~ (f1/fRef)^-t60Exp)
    float eta;                // structural loss factor
    float hf;                 // high-frequency loss coefficient (1/s at 5 kHz)
    // excitation
    int autoExciter;
    float pos[3];             // excitation point for Position 0, 0.3 (default), 1 (model coordinate)
    float damperPos;          // damper / hand position
    float damperSigma;        // decay rate the damper / hand adds to the fundamental at Étouffoir 1 (1/s); the
                              // dashpot resistance follows (R = 2 sigma M1 / phi_d1^2), the other modes from their shapes
    float lateral;            // lateral offset of the strike (bars, tongues: torsional modes), fraction of half-width
    float beatHz;             // nominal pair beating (ombak, twin tines), Hz
    // air resonator under each object (tubes / boxes): 0 = none, 1 = closed tube (f, 3f), 2 = box (f)
    int tube;
    float tubeQ, tubeGain;
    // sound
    float radTilt;            // radiation weight ~ (f / f1)^radTilt
    float pan;                // spread of the keys across the stereo image
    float gain;               // output calibration (single note, velocity 0.8: about -12 dBFS peak)
    float gainTilt;           // dB per octave above C5 (level calibration across the range)
    float bodyGain;           // calibration of the shared body
    float sympathy;           // calibration of the sympathetic objects
    float nonlin;             // quadratic coupling of fundamental and octave (field shells), at Non-linéarité 0.5
    BodySpec body;
    // ---- (optional, appended)
    int tuned = -1;           // undercut-bar table (LamesTables.h kTuned: 0 marimba, 1 vibraphone), -1 none
    float widthExp = 0.f;     // bar width ~ (f1 / fRef)^-widthExp (wider bars in the bass)
    float tubeLoad = 0.f;     // the air column's radiation load on the fundamental, as a fraction of its own decay rate
                              // (at Resonator 0.5, discs open); 0: the historical fixed 0.4 / s
    float tubeOut = 0.f;      // tube output relative to the object's (0: tubeGain alone)
    float t60Cap = 20.f;      // longest T60 of the law (s)
};
const ModelSpec& modelSpec(int m);
/// Default partner of each model in a blend (Modèle B = Auto).
int blendPartner(int m);
/// Level calibration across the range (dB): gainTilt oct + gainCurve oct^2, oct = octaves above C5 (measured, see
/// tests/engines/test_lames.cpp "calib").
float levelTrimDb(int m, float f1);
float gainCurve(int m);

/// The player's settings that shape the modal set (normalised parameters).
struct DesignParams {
    float shape = 0.f;     // Forme, -1..1 (added to the model's nominal geometry)
    float position = 0.3f; // 0..1
    float lateral = 0.f;   // extra lateral offset (variation), -1..1
    float decay = 0.5f;    // Résonance 0..1 (0.5 nominal)
    float hfDamp = 0.5f;   // Amorti aigu 0..1 (0.5 nominal)
    float detune = 0.f;    // Désaccord 0..1 (key mistuning, partial spread)
    float width = 0.6f;    // stereo width 0..1
    float proximity = 0.5f;
    float nonlin = 0.5f;   // Non-linéarité 0..1 (0.5 nominal: the model's own shell nonlinearity)
    int maxModes = 24;
    uint32_t seed = 1;     // per-key randomness (mistuning, pair splits)
    // the instrument's individuality and the player (organic layer): fixed tuning errors of the first overtones of this
    // key (cents), position jitter in the model's own coordinate
    float partialCents[2] = {0.f, 0.f};
    float posJitter = 0.f;
};

struct ModalSet {
    int n = 0;
    float f[kMaxSet];      // Hz
    // decay rate (1/s) = sigmaOf(sSup, sEta, sHf, Résonance, Amorti aigu): support / radiation, structural, high-frequency
    float sSup[kMaxSet], sEta[kMaxSet], sHf[kMaxSet];
    float mass[kMaxSet];   // modal mass (kg), shape normalised to max |phi| = 1
    float phiS[kMaxSet];   // shape at the excitation point
    float phiD[kMaxSet];   // shape at the damper / hand point
    float rad[kMaxSet];    // radiation weight (output per unit modal velocity, before the model gain)
    float side[kMaxSet];   // stereo difference (-1..1)
    float body[kMaxSet];   // support force per unit modal displacement (N/m)
    float vol[kMaxSet];    // volume velocity per unit modal velocity (m^2): drives the air resonators
    int nlLow = -1, nlHigh = -1;  // quadratic coupling pair (fundamental, octave)
    float nlAlpha = 0.f;          // V = alpha q_low^2 q_high (N/m^2)
    float pan = 0.f;              // position of the key across the instrument (-1..1)
    float length = 0.1f;          // physical size (m)
    float massRef = 0.01f;        // modal mass of the fundamental (kg)
    float damperR = 0.f;          // damper / hand dashpot (N s/m) at Étouffoir 1
    float width = 0.f;            // bar width (m), 0 for the other geometries
};

/// Modes of model `m` playing f1 (Hz). The fundamental is at exactly f1 (when Désaccord = 0).
void designSet(int m, float f1, const DesignParams& dp, ModalSet& out);
/// Interpolates two modal sets mode by mode (frequencies geometrically): the morph of the blend.
void morphSets(const ModalSet& a, const ModalSet& b, float t, ModalSet& out);

/// Decay rate (1/s) of a mode at f (Hz) for a model playing f1 with the Résonance / Amorti aigu settings.
float modeSigma(const ModelSpec& s, float f1, float f, float decay, float hfDamp);
/// The three loss terms at the nominal settings (see sigmaOf).
void lossComponents(const ModelSpec& s, float f1, float f, float& sup, float& eta, float& hf);
/// Résonance (0..1, 0.5 nominal) scales every loss by 4^(1 - 2 decay) (T60 x4 .. /4); Amorti aigu (0.5 nominal) scales the
/// structural loss by 2^u and the high-frequency loss by 8^u, u = 2 hfDamp - 1.
inline float sigmaOf(float sup, float eta, float hf, float decay, float hfDamp) {
    const float m = std::exp2((1.f - 2.f * clampf(decay, 0.f, 1.f)) * 2.f);
    const float u = 2.f * clampf(hfDamp, 0.f, 1.f) - 1.f;
    return m * (sup + std::exp2(u) * eta) + std::sqrt(m) * std::exp2(3.f * u) * hf;
}
/// Physical length (m) of the bar / rod / tine / tongue playing f1 with the model's thickness and geometry `g`.
float objectLength(int m, float f1, float g);
/// Mode ratios of a model (for the tests: what the engine synthesises at f1 with Forme = shape).
int modeRatios(int m, float f1, float shape, float* ratios, int maxCount);

/// Resolved geometry parameter of the tables for model m (nominal + Forme), clamped to the table range.
float geometryOf(int m, float shape, float f1);

inline float hashUni(uint32_t x) {
    x ^= x >> 16; x *= 0x7feb352du;
    x ^= x >> 15; x *= 0x846ca68bu;
    x ^= x >> 16;
    return (float)(x >> 8) * (1.f / 16777216.f);
}

}  // namespace lames
}  // namespace pnb
