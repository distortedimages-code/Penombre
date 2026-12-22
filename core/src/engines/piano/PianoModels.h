// Penombre — Piano: the six instruments as physical data, key by key (docs/piano/README.md §2).
//
// Every quantity the string, hammer and body models need comes from here, as a smooth function of the (possibly
// fractional) MIDI note, so that microtonal notes get physically interpolated strings:
//   * inharmonicity B(n): two asymptotes in log scale (treble bridge / bass bridge), the parametric form of
//     Rigaud, David & Daudet (JASA 133, 2013), with values set from published measurements (Young 1952; Conklin
//     1996; Fletcher 1964 formula B = pi^3 E d^4 / (64 T L^2) with documented string scales);
//   * strings per key (1 / 2 / 3), speaking length, tension, impedance Z = T / (2 L f0);
//   * decay: T60 of the prompt sound and of the aftersound of partial 1, and of the upper partials (Martin 1947;
//     Weinreich 1977; Bank 2006);
//   * hammer: mass, felt exponent and stiffness (Hunt-Crossley power law; Chaigne & Askenfelt 1994; Stulov 1995),
//     striking ratio;
//   * soundboard, case and action resonances, damper range, tuning stretch.
#pragma once

#include <cstdint>

namespace pnb {
namespace piano {

enum Model { kConcertGrand = 0, kParlourGrand, kUpright, kFeltUpright, kOldUpright, kPrepared, kNumModels };
enum Prep { kPrepBolts = 0, kPrepScrews, kPrepRubber, kPrepPaper, kPrepMixed, kNumPreps };

/// Constants of one instrument (anchors are interpolated along the keyboard).
struct ModelSpec {
    const char* name;
    bool grand;
    // inharmonicity: B(n) = exp(lnBt + st (n - 60)) + exp(lnBb + sb (n - 21))
    float lnBt, st, lnBb, sb;
    int bichord, trichord;           ///< first key with 2 strings, with 3 strings
    float len[5];                    ///< speaking length (m) at keys 21, 40, 60, 84, 108
    float tension[5];                ///< tension per string (N) at the same keys
    float t60After[8];               ///< aftersound T60 of partial 1 (s) at keys 21, 33, ..., 105
    float t60Prompt[8];              ///< prompt-sound T60 of partial 1 (s)
    float hfCorner[3];               ///< corner of the upper-partial losses (Hz) at keys 21, 60, 108
    float hamMass[3];                ///< hammer mass (g) at 21, 60, 108
    float hamP[3];                   ///< felt exponent
    float hamF1[3];                  ///< felt force at 1 mm compression (N)
    float hamLambda;                 ///< Hunt-Crossley hysteresis (s/m)
    float strikeMid, strikeTop;      ///< striking ratio (fraction of the length from the agraffe)
    float unisonCents;               ///< nominal spread of the unison strings (cents, highest - lowest)
    float polCents;                  ///< nominal detune of the horizontal polarisation (cents)
    float wear;                      ///< intrinsic wear added to the "Wear" parameter (old instruments)
    float moderator;                 ///< intrinsic felt strip (Felt Upright)
    int damperTop;                   ///< highest key with a damper
    float stretch;                   ///< scale of the stretch curve
    // body
    float sbF1, sbStep, sbQ;         ///< soundboard: first mode (Hz), mode spacing (Hz), Q of the low modes
    float hpHz;                      ///< radiation high-pass (Hz)
    float caseF[3], caseQ[3], caseDb[3];  ///< case / cavity resonances (peaking filters)
    float boardDecay;                ///< T60 of the high-frequency board response at 1 kHz (s)
    float mechF[6];                  ///< action / key-frame resonances (Hz)
    float mech;                      ///< level of the mechanical noises (relative)
    float pan;                       ///< stereo spread of the keyboard (0..1)
    float gain;                      ///< output calibration (linear, from tests/engines/piano: calibration)
};

const ModelSpec& modelSpec(int m);
const char* prepName(int p);

/// Physics of one key of one model (n = MIDI note, may be fractional; clamped to the piano range for the physics).
struct KeyPhysics {
    float B;            ///< inharmonicity coefficient
    int strings;        ///< unison strings (1..3)
    float length;       ///< speaking length (m)
    float tension;      ///< N per string
    float Z;            ///< string wave impedance (kg/s)
    float t60After;     ///< s, partial 1
    float t60Prompt;    ///< s, partial 1 (symmetric mode of the unison)
    float hfCorner;     ///< Hz
    float hamMass;      ///< kg
    float hamP;         ///< exponent
    float hamK;         ///< N / m^p (whole hammer, all strings)
    float strike;       ///< striking ratio
    float longRatio;    ///< first longitudinal mode / f0
    float trim;         ///< level trim of the register (linear)
};
KeyPhysics keyPhysics(int model, float note);
/// Test hook (tuning of the hammers): when set, 9 values replace every model's hammer anchors
/// (mass g at 21/60/108, exponent at 21/60/108, force at 1 mm at 21/60/108).
extern const float* hammerOverride;

/// Inharmonicity of a model at a note.
float inharmonicity(int model, float note);
/// Stretch of the tuning (cents, Railsback-like curve, deviation from equal temperament of partial 1).
float stretchCents(int model, float note);
/// Level trim (dB) per register, from the calibration (tests/engines/piano: "calib").
float levelTrimDb(int model, float note);
/// Weights of the four soundboard input zones (bass .. treble along the bridge) for a key.
void zoneWeights(float note, float* w4);

}  // namespace piano
}  // namespace pnb
