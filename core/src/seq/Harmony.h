// Penombre — tonality, scales, chords and stylistic chord progressions.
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

namespace pnb {

enum class ScaleId : int {
    Major = 0, Minor, Dorian, Phrygian, Lydian, Mixolydian, HarmonicMinor, MelodicMinor, PentaMajor, PentaMinor, Count
};
const char* scaleName(int s);
const char* noteName(int pc);  // "C", "C#", ...

enum class ProgStyle : int { Glass = 0, Part, Frahm, ReznorRoss, Libre, Count };

struct Chord {
    int root = 0;      // semitones above tonic (0..11)
    int bass = 0;      // semitones above tonic of the lowest note
    int n = 3;         // number of chord tones
    int iv[6] = {0, 4, 7, 0, 0, 0};  // intervals above root (ascending, iv[0] = 0)
    bool slash = false;
    /// pitch classes relative to the tonic (0..11) of chord tone k
    int pc(int k) const { return (root + iv[k % n]) % 12; }
    bool contains(int pcRelTonic) const {
        for (int k = 0; k < n; ++k) if (((root + iv[k]) % 12) == ((pcRelTonic % 12) + 12) % 12) return true;
        return false;
    }
};

/// Parses a roman-numeral chord symbol. Returns false on syntax error (chord set to tonic triad).
bool parseChord(const char* symbol, Chord& out);

/// Builds the "chord-scale" (7 or 5 pitch classes, ascending from the chord-scale's first degree, relative
/// to tonic) for a chord inside a key: the key's scale with each chord tone forced in (the nearest scale
/// degree is replaced), so chromatic chords (bVI in major, bII...) get a coherent local mode.
int chordScale(int scaleId, const Chord& c, int* outPcs /*[8]*/);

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
    int chordScale[8] = {0, 2, 3, 5, 7, 8, 10, 0};
    int chordScaleSize = 7;
    bool fromKeyboard = false;  // chord overridden by held keys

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
