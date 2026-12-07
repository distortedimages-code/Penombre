// Penombre — microtonal tunings: built-in library, Scala (.scl / .kbm) import, key -> pitch mapping.
//
// Model (docs/TUNING.md):
//  * The sequencers and the harmony engine produce integer KEYS; the engine turns a key into a pitch
//    (fractional MIDI note) with the active TuningMap just before the voices and the MIDI output.
//  * "Chromatic" tunings (12 steps per 1200-cent octave: temperaments, 12-note just intonation, and the
//    maqam / makam / dastgah / raga scales placed on 12 slots) keep the 12-key harmony engine unchanged:
//    key = MIDI note, only the output pitch is retuned (relative to the tonic, or to C for the historical
//    temperaments, whose keys keep their own colour).
//  * "Degree" tunings (any number of steps, any period: EDOs, gamelan, 22 shrutis, Bohlen-Pierce, Carlos
//    Alpha / Beta, imported scales) use one key per step (linear Scala mapping: key 60 + tonic = the tonic in
//    the 4th register). The harmony engine then works on a MODE (subset of the steps): chords are stacks of
//    mode degrees, progressions are the same roman-numeral templates read as mode degrees.
//
// Real-time rules: TuningMap::build / pitch never allocate. The parsers never throw nor allocate.
#pragma once

#include <cstdint>

namespace pnb {

constexpr int kMaxTuningSteps = 128;  // steps per period (larger Scala files are rejected)
constexpr int kMaxModeSize = 16;      // degrees of a mode (scale) inside a tuning

enum class TuningFamily : int { Equal = 0, Temperament, Just, Maqam, Makam, Dastgah, Raga, Gamelan, Edo, NonOctave, Imported };

/// How the mode (the scale the music uses) is chosen inside a tuning.
enum class ModeRule : int {
    FromScale = 0,  // the global "Gamme" (10 modes), mapped onto the nearest steps of its just-intonation targets
    AllSteps,       // every step of the tuning (slendro, harmonic series, small imported scales)
    Fixed           // a mode given by the tuning itself (maqam, raga, pelog pathet, Bohlen-Pierce Lambda)
};

/// Scala keyboard mapping (.kbm), see https://www.huygens-fokker.org/scala/help.htm#mappings
struct KeyboardMap {
    int size = 0;            // size of the repeating pattern; 0 = linear mapping (one key per step)
    int firstKey = 0, lastKey = 127;
    int middleKey = 60;      // key where degree 0 of the scale is mapped
    int refKey = 69;         // key whose frequency is given
    double refHz = 440.0;
    int octaveDegree = 0;    // scale degree that is the formal octave of the pattern (0 = scale size)
    int map[128] = {};       // degree of each key of the pattern, -1 = unmapped ('x')
};

struct Tuning {
    char name[48] = {};
    char desc[200] = {};
    int family = (int)TuningFamily::Equal;
    int steps = 12;                        // steps per period
    double period = 1200.0;                // cents
    double cents[kMaxTuningSteps] = {};    // ascending, cents[0] = 0, all < period
    bool anchorC = false;                  // defined on C (historical temperaments) rather than on the tonic
    int modeRule = (int)ModeRule::FromScale;
    int modeSize = 0;                      // Fixed rule: steps of the mode (ascending, mode[0] = 0)
    int mode[kMaxModeSize] = {};
    int stack = 0;                         // chord stacking interval in mode degrees (0 = automatic)
    bool hasKbm = false;
    KeyboardMap kbm;

    /// 12 steps per 1200-cent octave: harmony on 12 keys (= MIDI notes), output pitch retuned.
    bool chromatic() const;
};

// ---- library
int numBuiltinTunings();
const Tuning& builtinTuning(int i);
/// French family label ("Tempérament", "Maqam"...).
const char* tuningFamilyName(int family);

// ---- Scala import (robust: any text in, false + a short French message on error)
bool parseScl(const char* text, int len, Tuning& out, char* err, int errLen);
bool parseKbm(const char* text, int len, KeyboardMap& out, char* err, int errLen);

/// Reference suggested by a tuning's .kbm, for the tonic-centred model of Pénombre: tonic = the middle key's pitch
/// class, diapason = the A4 frequency that puts the .kbm reference key on its frequency. False without a .kbm.
bool kbmReference(const Tuning& t, int& tonic, double& diapasonHz);

/// Just-intonation target (cents) of each of the 12 chromatic degrees (1/1, 16/15, 9/8, 6/5, 5/4, 4/3, 45/32,
/// 3/2, 8/5, 5/3, 9/5, 15/8): used to place the 12-TET modes inside other tunings.
double justTargetCents(int semitone);

/// The active tuning, resolved for a tonic, a scale and the global tuning parameters.
/// Built on the audio thread when one of them changes (no allocation).
struct TuningMap {
    const Tuning* tuning = nullptr;
    bool degree = false;          // degree-based harmony (keys = tuning steps)
    int P = 12;                   // keys per period
    double period = 1200.0;       // cents
    int tonic = 0;                // 0..11
    int K0 = 60;                  // key of the tonic in the 4th register (degree tunings)
    int tonicOff = 0;             // keys from the register's virtual "C" up to the tonic
    int anchorPc = 0;             // chromatic tunings: pitch class the table is built on
    double cents[kMaxTuningSteps] = {};     // pitch of each step / slot (cents above the anchor)
    double keyCents[kMaxTuningSteps] = {};  // harmony view: cents of key offset k above the tonic (chromatic: 100 k)
    int mode[kMaxModeSize] = {};  // the scale, as key offsets from the tonic (ascending, mode[0] = 0)
    int modeSize = 7;
    bool fixedMode = false;       // the mode comes from the tuning (the global scale is not used)
    bool minor = true;            // selects the minor family of progression templates
    int stack = 2;                // chord stacking interval in mode degrees (degree tunings)
    int fifth = 7;                // keys of the "fifth" (3/2, or 5/3 for tritave tunings)
    int keyLo = 0, keyHi = 127;   // keys whose pitch lies inside MIDI 0..127
    float amount = 1.f;           // 0 = nearest 12-TET semitone, 1 = the tuning
    double offset = 0.0;          // reference pitch (diapason) in semitones from A4 = 440 Hz
    const float* ext = nullptr;   // external table (MTS-ESP master): pitch of keys 0..127 (chromatic only)
    char modeName[48] = {};

    /// anchor: 0 auto (tuning default), 1 tonic, 2 C. refHz: frequency of A4.
    void build(const Tuning& t, int tonic, int scaleId, int anchor, float amount, float refHz);
    /// Pitch (fractional MIDI note) of a key; fractional keys interpolate.
    float pitch(float key) const;
    /// Same without the reference-pitch offset (MIDI output "rounded" mode).
    float pitchNoRef(float key) const { return pitch(key) - (float)offset; }
    /// The tuning's own pitch of an integer key (before amount / reference offset).
    double tuned(int key) const;
    /// Periods to add to register 4 for a register (octave parameter 1..7).
    int registerPeriods(int oct) const;
    /// Cents of a key relative to the tonic of register 4, harmony view.
    double keyHarmonyCents(int key) const;
    /// MIDI-input note -> key (Scala .kbm of an imported tuning; linear otherwise). False if unmapped.
    bool inputKey(int note, int& key) const;
};

/// floor division / modulo for negative numbers
inline int floorDiv(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }
inline int floorMod(int a, int b) { const int m = a % b; return m < 0 ? m + b : m; }

}  // namespace pnb
