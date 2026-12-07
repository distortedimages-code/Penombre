// Penombre — tonality, scales, chords and stylistic chord progressions.
//
// Everything here works in KEYS (see tuning/Tuning.h): with a chromatic tuning a key is a MIDI note and a
// period has 12 keys (the original 12-TET harmony, bit for bit); with a degree tuning a key is a step of
// the tuning and a period has P keys. Chords keep their intervals in keys (Chord::P); in degree tunings
// they are stacks of degrees of the mode, translated from the same roman-numeral templates.
//
// Progressions are written as roman numerals relative to the tonic, always measured on the MAJOR
// scale (so a minor-mode "bVI" is 8 semitones above the tonic). Upper case = major triad,
// lower case = minor triad. Suffixes: 7, maj7, (maj7), 6, add9, 9, sus2, sus4, o (dim), + (aug).
// Slash bass "/d" uses a scale degree 1..7 with optional accidental (e.g. "i/b7", "IV/1").
//
// The templates encode general stylistic devices (no transcription of any composition):
//   Glass       : slow harmonic rhythm, oscillation between two chords, chromatic mediants (bVI, bII),
//                 deceptive / phrygian cadences.
//   Part        : tintinnabuli — the tonic triad stays, a stepwise bass (M-voice) walks under it.
//   Frahm       : warm add9 / maj7 colours, plagal motion, pedal bass under moving chords.
//   Reznor/Ross : dark modal minor, line cliche (i, i(maj7), i7, i6), phrygian bII, modal mixture.
//   Libre       : functional Markov walk (seeded), different every variation.
#pragma once

#include <cstdint>

#include "../tuning/Tuning.h"

namespace pnb {

enum class ScaleId : int {
    Major = 0, Minor, Dorian, Phrygian, Lydian, Mixolydian, HarmonicMinor, MelodicMinor, PentaMajor, PentaMinor, Count
};
const char* scaleName(int s);
const char* noteName(int pc);  // "C", "C#", ...

enum class ProgStyle : int { Glass = 0, Part, Frahm, ReznorRoss, Libre, Count };

struct Chord {
    int root = 0;      // keys above tonic (0..P-1)
    int bass = 0;      // keys above tonic of the lowest note
    int n = 3;         // number of chord tones
    int iv[6] = {0, 4, 7, 0, 0, 0};  // intervals above root in keys (ascending, iv[0] = 0)
    bool slash = false;
    int P = 12;        // keys per period
    int deg = -1;      // roman-numeral degree of the root (template) / mode degree (degree tunings)
    int bassDeg = -1;  // roman-numeral degree of a slash bass (template) / mode degree (degree tunings)
    /// key offset from the tonic (0..P-1) of chord tone k
    int pc(int k) const { return (root + iv[k % n]) % P; }
    bool contains(int offRelTonic) const {
        for (int k = 0; k < n; ++k) if (((root + iv[k]) % P) == ((offRelTonic % P) + P) % P) return true;
        return false;
    }
};

/// Parses a roman-numeral chord symbol. Returns false on syntax error (chord set to tonic triad).
bool parseChord(const char* symbol, Chord& out);

/// Builds the "chord-scale" (7 or 5 pitch classes, ascending from the chord-scale's first degree, relative
/// to tonic) for a chord inside a key: the key's scale with each chord tone forced in (the nearest scale
/// degree is replaced), so chromatic chords (bVI in major, bII...) get a coherent local mode.
int chordScale(int scaleId, const Chord& c, int* outPcs /*[8]*/);
/// Same for any scale given as key offsets (mode[0..n), P keys per period); out has room for kMaxModeSize.
int chordScaleKeys(const int* mode, int n, int P, const Chord& c, int* out);

/// Scale pitch classes (relative to tonic), returns count.
int scalePcs(int scaleId, int* outPcs /*[8]*/);
bool scaleIsMinor(int scaleId);

/// Maximum number of chords in a progression.
constexpr int kMaxChanges = 8;

struct Progression {
    Chord chords[kMaxChanges];
    int count = 1;
};

/// Builds the progression for (style, number of changes 1..8, variation index, mode family).
/// mutation (0..1) + cycle: deterministic per-cycle chord substitutions ("évolutions").
void buildProgression(int style, int changes, int variation, int scaleId, float mutation, uint32_t cycle,
                      uint32_t seed, Progression& out);
/// Same inside a tuning: chromatic tunings use the 12-key templates (minor family from the tuning's mode),
/// degree tunings read the templates as degrees of the mode (chords = stacks of mode degrees).
void buildProgression(int style, int changes, int variation, const TuningMap& tm, float mutation, uint32_t cycle,
                      uint32_t seed, Progression& out);
/// Chord of a degree tuning built on mode degree `r` with the template's intervals (12-TET semitones).
void degreeChord(const Chord& tpl, const TuningMap& tm, Chord& out);
/// Name of a chord of a degree tuning: roman numeral of its mode degree, quality, slash bass ("iv", "V7", "I/iii").
void degreeChordName(const Chord& c, const TuningMap& tm, char* out, int cap);

/// Harmony state shared by all tracks for the current block.
struct HarmonyContext {
    int tonic = 0;           // 0..11 (C = 0)
    int scaleId = 1;
    Chord chord;             // current chord
    Chord nextChord;         // next chord (for leading tones / walking bass)
    int chordIndex = 0;
    int changes = 1;
    double chordStartBeat = 0.0;
    double chordLengthBeats = 4.0;
    int chordScale[kMaxModeSize] = {0, 2, 3, 5, 7, 8, 10, 0};
    int chordScaleSize = 7;
    bool fromKeyboard = false;  // chord overridden by held keys
    const TuningMap* tm = nullptr;  // the tuning (nullptr = 12-TET: keys are MIDI notes)

    // ---- keys (see tuning/Tuning.h); with 12-TET or a chromatic tuning these are the 12-key formulas
    bool degreeTuning() const { return tm && tm->degree; }
    int keysPerPeriod() const { return degreeTuning() ? tm->P : 12; }
    /// Key of the tonic in register `oct` (octave parameter: 4 => around C4).
    int registerTonicKey(int oct) const;
    /// Key of the register's "C" (12-TET: 12 * (oct + 1)); used to fold voices into a register.
    int registerBaseKey(int oct) const;
    /// Key of the offset `off` (keys above the tonic) placed in the period that starts at `base`.
    int pcKey(int off, int base) const;
    /// A tonic key (any period).
    int tonicRef() const { return degreeTuning() ? tm->K0 : tonic; }
    /// Keys spanning about `semitones` 12-TET semitones (never 0 for a non-zero request).
    int semis(int semitones) const;
    /// Keys of the "fifth" (3/2; 5/3 in tritave tunings).
    int fifthKeys() const { return degreeTuning() ? tm->fifth : 7; }
    /// Interval between two keys in cents (harmony view: 12-key tunings count 100 cents per key).
    double intervalCents(int a, int b) const;
    /// Keys whose pitch lies inside MIDI 0..127.
    int keyLo() const { return degreeTuning() ? tm->keyLo : 0; }
    int keyHi() const { return degreeTuning() ? tm->keyHi : 127; }
    /// Chord := tonic chord of the key, chord-scale := the key's scale ("Gamme" follow mode).
    void useKeyScale();

    /// MIDI note of chord-scale degree `deg` (can be negative / > size) around `baseOctave` (MIDI octave, 4 => C4=60).
    int degreeToMidi(int deg, int baseOctave) const;
    /// MIDI note of chord tone k (k may exceed n: next octaves) above the chord root in octave baseOctave.
    int chordToneMidi(int k, int baseOctave) const;
    /// Index in the chord-scale of the chord root (so degree 0 of a track = chord root when following).
    int rootDegree() const;
    /// Snap an arbitrary MIDI note to the nearest chord-scale note.
    int snapToScale(int midi) const;
    /// Nearest chord tone to a MIDI note.
    int nearestChordTone(int midi) const;
};

}  // namespace pnb
