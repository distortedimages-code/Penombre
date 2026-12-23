// Penombre — algorithmic sequencer tracks.
//
// Four generators per track:
//   * Euclide (T1)  — euclidean steps/pulses/rotate, repeats with "bouncing ball" pace, voicing + style
//                     (arpeggio orders), harmony stacks (incl. tintinnabuli), phrase contours, random melody,
//                     euclidean accents, swing, humanisation, probability.
//   * Glass         — repeated figures on the chord, additive / subtractive process, long repetitions,
//                     cross-rhythm second voice (3:2, 4:3...), smooth voice-leading of the figure.
//   * Frahm         — felt-piano ostinati (repeated note, rocking thirds, slow arpeggio...), a singing upper
//                     motif with suspensions that comes back with variations, left-hand pedal bass, slow
//                     dynamic swells, rubato and breathing rests.
//   * Basse         — follows another track: root/pedal/follow/pulse/walking/octaves/Glass/counterpoint.
#pragma once

#include <cstdint>

#include "../Params.h"
#include "Harmony.h"

namespace pnb {

constexpr int kNumTracks = 6;

enum class SeqAlgo : int { Euclid = 0, Glass, Frahm, Bass, Count };

/// Local indices of the per-track sequencer parameters (registration order).
struct SeqP {
    enum : int {
        // common
        Algo, Mute, Follow, Division, Octave, Velocity, Gate, Swing, Human, Prob, Seed, Lock,
        // Euclide / T1
        Steps, Pulses, Rotate, Repeats, RTime, Pace, Voicing, Style, Range, Pitch, Harm, Phrase, PhraseAmt, PhraseLen,
        Melody, Accent,
        // Glass
        GFigure, GProcess, GRepeats, GCross, GInversion, GAccent,
        // Frahm
        FOstinato, FMelody, FBass, FSwell, FSwellDepth, FRubato, FBreath, FDensity, FPedal,
        // Bass
        BSource, BStyle, BRhythm, BDensity, BGlide,
        Count
    };
};

/// Registers the sequencer parameters of track `trackIndex` (0-based) — defaults differ per track.
void addSequencerParams(ParamBuilder& b, int trackIndex);

/// Division choice -> length of a step in beats (quarter notes).
double divisionBeats(int divisionChoice);
int numDivisions();
const char* divisionName(int i);

class HarmonyProvider {
public:
    virtual ~HarmonyProvider() = default;
    /// Harmony at a given beat (chord, chord-scale...).
    virtual void harmonyAt(double beat, HarmonyContext& out) = 0;
    virtual int beatsPerBar() const = 0;
};

struct SeqNoteEvent {
    int offset;   // sample offset in the current block
    float note;   // key (a MIDI note in 12-key tunings; see tuning/Tuning.h)
    float vel;    // 0..1 (0 for note-off)
    bool on;
};

struct Onset {
    double beat;
    int note;
    float vel;
};

class SeqTrack {
public:
    SeqTrack();
    void setIndex(int i) { index_ = i; }
    int index() const { return index_; }

    /// Forget timing (call on transport start / jump).
    void resync() { synced_ = false; }

    /// Schedules the steps that fall in [b0, b1) and emits the note events of the block.
    /// P = plain values of this track's sequencer parameters (SeqP order).
    void process(double b0, double b1, double samplesPerBeat, double bpm, const float* P, HarmonyProvider& hp,
                 SeqTrack* const* allTracks, SeqNoteEvent* out, int& nOut, int maxOut);

    /// Releases every sounding note (transport stop / mute).
    void flush(SeqNoteEvent* out, int& nOut, int maxOut, int offset);

    // ---- onset log (read by bass followers)
    static constexpr int kLog = 256;
    Onset log[kLog];
    uint64_t logCount = 0;

    // ---- preview (Engine::updatePreview): the generated notes are recorded instead of being played
    struct Tap { double on, len; float note, vel; };
    /// Notes sounding in [from, to) are written to `buf`; none is scheduled. nullptr: back to playing.
    void setTap(Tap* buf, int cap, double from, double to) { tap_ = buf; tapCap_ = cap; tapN_ = 0; tapFrom_ = from; tapTo_ = to; }
    int tapCount() const { return tapN_; }
    /// The chord voicing depends on the one before: start from the voicing `live` had at `beat`.
    void seedVoicing(const SeqTrack& live, double beat);

    // ---- UI feedback
    int uiStep() const { return uiStep_; }      // position in the cycle (euclid) or figure
    int uiCycleLen() const { return uiCycleLen_; }
    uint64_t uiPatternBits() const { return uiPattern_; }  // euclidean pattern bits (<= 64 steps)
    float uiLastNote() const { return uiLastNote_; }
    float uiActivity() const { return uiActivity_; }
    void decayActivity(float k) { uiActivity_ *= k; }

private:
    struct Pending { double on, off; float note, vel; uint8_t state; };  // state 0 free, 1 waiting, 2 sounding
    static constexpr int kMaxPending = 512;
    Pending pend_[kMaxPending];

    void schedule(double onBeat, double lenBeats, float note, float vel);
    void onStep(long long n, double t, double stepDur, double bpm, const float* P, HarmonyProvider& hp,
                SeqTrack* const* all);
    void genEuclid(long long n, double t, double stepDur, double bpm, const float* P, const HarmonyContext& H);
    void genGlass(long long n, double t, double stepDur, double bpm, const float* P, const HarmonyContext& H,
                  HarmonyProvider& hp);
    void genFrahm(long long n, double t, double stepDur, double bpm, const float* P, const HarmonyContext& H,
                  HarmonyProvider& hp);
    void genBassStep(long long n, double t, double stepDur, double bpm, const float* P, const HarmonyContext& H,
                     SeqTrack* const* all);
    void genBassFromOnsets(double b0, double b1, double bpm, const float* P, HarmonyProvider& hp, SeqTrack* const* all);
    int bassPitch(int style, double t, double stepDur, const float* P, const HarmonyContext& H, SeqTrack* src,
                  int srcLowNote, bool onBeat);
    void voiceLeadChord(const HarmonyContext& H, int octave, int inversionMode, int* T, int m);
    float rnd(uint32_t salt, uint64_t key) const;
    double humanDelay(const float* P, double bpm, uint64_t key) const;

    Tap* tap_ = nullptr;
    int tapCap_ = 0, tapN_ = 0;
    double tapFrom_ = 0.0, tapTo_ = 0.0;

    int index_ = 0;
    bool synced_ = false;
    int keyLo_ = 0, keyHi_ = 127;  // keys whose pitch lies in MIDI 0..127 (from the harmony context)
    long long nextStep_ = 0;
    double lastStepDur_ = 0.0;
    double lastB1_ = -1.0;
    uint32_t seedBase_ = 0;

    // generator state
    int melodyWalk_ = 0;
    int prevT_[8] = {0};
    bool havePrevT_ = false, seeded_ = false;
    // the last voicings and when they began (seedVoicing)
    struct Voicing { double beat; int T[8]; };
    static constexpr int kVoicings = 16;
    Voicing voicings_[kVoicings];
    int numVoicings_ = 0;  // total since the start
    double stepBeat_ = 0.0;
    int lastChordIdx_ = -1;
    int lastBassNote_ = -1;
    uint64_t followRead_[kNumTracks] = {0};
    double lastBassOnset_ = -1e9;

    // UI
    int uiStep_ = 0, uiCycleLen_ = 16;
    uint64_t uiPattern_ = 0;
    float uiLastNote_ = 60.f, uiActivity_ = 0.f;
};

}  // namespace pnb
