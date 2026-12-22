// Penombre — "Resonators": the objects (docs/resonators/README.md).
//
// designNote() turns a note (pitch, velocity, the organic variation of that note, the instrument's own key-by-key
// character) and the engine's settings into a VoiceSetup: modal frequencies, decay times, modal masses, shapes at the
// strike / rub point, radiation towards two microphones, the beater, the rubbing contact, the nonlinear plate.
//
// Which partial carries the pitch (the played note, exact for fractional notes):
//   Church Bell      the strike note = nominal / 2 (the nominal is the (4,1) partial; prime tuned to it)
//   Handbell         the (2,0) fundamental                      Singing Bowl, Glass Harmonica  the (2,0) mode
//   Tam-tam          the lowest mode (2,0) of the free plate     Opera Gong   the axisymmetric (0,1) mode (small amplitude)
//   Bell Plate       the (1,1) mode                             Frame Drum   the (0,1) mode   Timpani   the (1,1) mode
//   Slit Drum        the tongue's first bending mode            Lithophone   the lowest mode of the slab
#pragma once

#include "../../organic/Organic.h"
#include "ResonatorVoice.h"

namespace pnb {
namespace resonators {

enum Model {
    kChurchBell = 0, kHandbell, kSingingBowl, kGlassHarmonica, kTamTam, kOperaGong, kBellPlate, kFrameDrum, kTimpani,
    kSlitDrum, kLithophone, kNumModels
};
enum Excite { kExAuto = 0, kExStrike, kExRub, kExStrikeRub };
enum Beater { kBtAuto = 0, kBtFelt, kBtRubber, kBtWood, kBtMetal, kBtHand };
enum Profile { kMinorThird = 0, kMajorThird, kOldBell };

/// The engine's settings that shape a note (percentages as 0..1; glide -1..1).
struct DesignParams {
    int model = kChurchBell, excite = kExAuto, beater = kBtAuto, profile = kMinorThird, quality = 1;
    float hardness = 0.5f, position = 0.5f, dynamics = 0.6f;
    float rubSpeed = 0.45f, pressure = 0.45f, grip = 0.5f, rubAttack = 0.4f;
    float decay = 0.5f, damping = 0.5f, beating = 0.5f, air = 0.5f, aspect = 0.5f, bloom = 0.5f, glide = 0.5f;
    float fs = 48000.f;
};

/// What the engine needs to know about the designed note.
struct NoteDesign {
    bool strike = true, rub = false;
    float rubSpeed = 0.f, rubForce = 0.f;   // targets (m/s, N)
    float pitchHz = 440.f;                  // the pitch it was designed for (before bend)
    // rubbing force law of this object: F = rubMass (rubSigma + growth) / slope(uRef), where slope is the friction
    // curve's (negative) slope at the usual rubbing speed uRef: the force with which a player makes the easiest mode
    // grow at `growth` (1/s) when rubbing at the usual speed. Faster or slower rubbing keeps that force (physics).
    float rubMass = 0.f, rubSigma = 0.f, muS = 0.5f, muD = 0.3f, v0 = 0.1f, growthMul = 1.f, uRef = 0.2f;
};

/// Linear growth rate (1/s) the Pressure setting asks of the easiest mode.
float rubGrowth(float pressure);
/// Normal force (N) a player gives this object for a growth rate (1/s).
float rubForceFor(const NoteDesign& d, float growth);

const char* modelName(int model);
/// Strike or Rub: how the instrument is played when Excite is Auto.
int naturalExcite(int model);
/// How much players damp the object when the note ends (0 = let it ring .. 1 = always damped).
float releaseWeight(int model);
/// Frequency of the partial that carries the pitch, as a multiple of the played note's frequency (bells: nominal = 2).
float pitchPartial(int model);
/// Modes per voice for a quality (0 Eco, 1 High, 2 Ultra).
int modeBudget(int model, int quality);
/// Rubbing speed (m/s) for the 0..1 setting, before the model's own scaling.
float rubSpeedOf(float x);
/// Output level trim across the range (linear gain), measured by tests/engines/resonators (calibrate).
float levelTrim(int model, float note, bool rubbed);
/// Builds the voice of a note.
NoteDesign designNote(VoiceSetup& S, const DesignParams& P, const Organic& org, float note, float velocity,
                      const NoteVariation& v);

}  // namespace resonators
}  // namespace pnb
