// Penombre — "Strings" engine: the instruments (strings, ranges, bowing, bodies). Sources in docs/strings/README.md.
#pragma once

#include "Body.h"

namespace pnb {
namespace strings {

enum Model { kViolin = 0, kViola, kCello, kBass, kViol, kHarp, kNylon, kSteel, kNumModels };
enum Articulation { kArco = 0, kSpiccato, kPizzicato, kColLegno, kHarmonics, kTremolo, kNumArticulations };

constexpr int kMaxOpen = 7;

struct OpenString {
    float midi;  // open-string pitch (MIDI)
    float Z;     // characteristic impedance sqrt(T mu) (kg/s)
    float t60;   // decay time of the open string's fundamental, on the instrument (s)
};

struct ModelData {
    const char* name;
    int nStr;
    OpenString str[kMaxOpen];
    float scale;      // vibrating length of the open strings (m)
    float lo, hi;     // usual range (MIDI); outside, the extreme string is re-tuned (slack / overstretched)
    bool plucked;     // a plucked instrument (harp, guitars): every articulation is a pluck variant
    bool fretted;     // frets: stopped notes almost as clear as open strings
    float stopT60;    // decay of a stopped note relative to the open string (finger flesh / fret)
    float t60Hi;      // decay (s) of a partial at fHi
    float fHi;
    float torsRatio;  // torsional / transverse wave speed
    float bowDist;    // bow distance from the bridge at Bow position 50 % (m)
    float bowLen;     // usable bow length (m)
    float vRef;       // bow speed at mezzo-forte (m/s)
    float vibRate;    // Hz
    float vibDepth;   // cents (peak)
    float pluckDist;  // plucking distance from the bridge (m) (pizzicato: end of the fingerboard)
    float release;    // finger release time of a pluck (s)
    float maxGlide;   // tension-modulation pitch rise of a loud pluck (relative frequency)
    float gain;       // output calibration (velocity 0.8 -> about -15 dBFS)
};

const ModelData& modelData(int m);
const BodySpec& bodySpec(int m);

/// Index of the open string a player of model m uses for pitch `midi`: the highest open string at or below it
/// (the lowest string for lower notes). With preferStopped, a note that is exactly an open string (but the lowest)
/// is played stopped on the string below (to keep the vibrato).
int chooseString(const ModelData& md, float midi, bool preferStopped);

/// Harp: one string per note. Impedance, decay of the fundamental and of high partials for that string.
void harpString(float midi, float& Z, float& t60, float& t60Hi);

/// Pitch-dependent output calibration of model m (dB), bowed or plucked (pizzicato on the bowed instruments), measured
/// by tests/engines/strings (mode "calibrate"): a single note at velocity 0.8 peaks near -15 dBFS.
constexpr int kCalPoints = 14;  // MIDI notes lo, lo + 6, ...
float registerGainDb(int m, float midi, bool plucked);

}  // namespace strings
}  // namespace pnb
