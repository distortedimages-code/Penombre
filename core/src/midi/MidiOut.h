// Penombre — MIDI output of the six tracks (docs/MIDI.md).
//
// Turns the sequencer's note events (key + tuned pitch) into MIDI bytes for one host block:
//  * channel / transposition / note range per track, with a record of every sounding note (the note-off always
//    goes out with the note number and channel of its note-on: no stuck notes when a parameter changes);
//  * microtonal pitch: "Rounded" (nearest 12-TET note), "Keys" (the raw key, for a receiver tuned to the same
//    scale, e.g. through MTS-ESP), "MPE" (one member channel per note + pitch bend, lower zone 2..16) or
//    "MTS" (MIDI Tuning Standard real-time single-note tuning change before each note-on, keys retuned on demand);
//  * MIDI clock, start / continue / stop and song position (written by the engine with push()).
// Real-time safe: fixed-size storage, no allocation.
#pragma once

#include <cstdint>

namespace pnb {

struct MidiOutEvent {
    int offset;           // sample offset in the block
    int len;              // bytes (1..3 for channel / system real-time messages, more for SysEx)
    const uint8_t* data;  // valid until the next block
};

enum class MidiPitchMode : int { Rounded = 0, Keys, Mpe, Mts, Count };

class MidiOutGen {
public:
    static constexpr int kMaxEvents = 4096, kPool = 1 << 16, kMaxSound = 512;

    MidiOutGen();
    void beginBlock();
    /// Added to every offset (an oversized host block rendered in several engine blocks).
    void setOffsetBase(int base) { base_ = base; }
    /// Sorts the events of the block by offset (stable: same-offset events keep their order).
    void finish();
    int count() const { return numEvents_; }
    const MidiOutEvent* events() const { return events_; }

    /// Pitch mode (MidiPitchMode) and MPE pitch-bend range in semitones. A change releases every note
    /// (with the note numbers / channels they started with) and re-sends the MPE zone configuration.
    void configure(int mode, int bendRange, int offset);
    int mode() const { return mode_; }
    /// Re-sends the MPE configuration and forgets the receiver's retuned keys (new MIDI output device).
    void resync(int offset);

    struct Note {
        int track = 0;
        float key = 60.f;          // sequencer key (matching the note-off)
        float pitch = 60.f;        // tuned pitch, fractional MIDI note (with the reference pitch)
        float pitchNoRef = 60.f;   // same without the reference-pitch offset (Rounded mode)
        float vel = 0.8f;          // 0..1
        int channel = 0;           // 0..15 (ignored in MPE mode)
        int transpose = 0;         // semitones (keys in Keys mode)
        int lo = 0, hi = 127;      // note range: notes are folded into it by octaves (periods in Keys mode)
        int keysPerPeriod = 12;
    };
    void noteOn(int offset, const Note& n);
    void noteOff(int offset, int track, float key);
    /// Releases the sounding notes of one track / every track.
    void trackOff(int offset, int track);
    void allOff(int offset);
    int sounding(int track = -1) const;

    // raw messages (clock, transport)
    void push(int offset, const uint8_t* bytes, int len);
    void push1(int offset, uint8_t a) { push(offset, &a, 1); }
    void push3(int offset, uint8_t a, uint8_t b, uint8_t c) { const uint8_t m[3] = {a, b, c}; push(offset, m, 3); }

    // ---- helpers (tested)
    /// 14-bit pitch-bend value for `semis` with a bend range of `range` semitones (8192 = centre).
    static int bendValue(double semis, int range);
    /// MTS frequency data (3 bytes: semitone, 14-bit fraction in 1/16384 semitone) for a fractional MIDI pitch.
    static void mtsFrequency(double pitch, uint8_t* xyz);
    /// Real-time single-note tuning change (MIDI Tuning Standard, device 7F, program 0) for `count` keys:
    /// F0 7F 7F 08 02 00 count [key xx yy zz]... F7. Returns the length (out needs 8 + 4 * count bytes).
    static int mtsSingleNoteMessage(const uint8_t* keys, const double* pitches, int count, uint8_t* out);

private:
    struct Sound { int track; float key; uint8_t note, ch; bool used; };
    void emitOff(int offset, Sound& s);
    void configMpe(int offset, bool enable);
    int allocMpeChannel(int offset);
    int allocMtsKey(double target);
    void restoreMtsKeys(int offset);

    MidiOutEvent events_[kMaxEvents];
    int numEvents_ = 0, base_ = 0;
    uint8_t pool_[kPool];
    int poolUsed_ = 0;
    MidiOutEvent sortTmp_[kMaxEvents];

    Sound snd_[kMaxSound];
    int mode_ = (int)MidiPitchMode::Rounded, bendRange_ = 48;
    // MPE member channels (1..15)
    int chNotes_[16] = {};
    uint32_t chStamp_[16] = {};
    uint32_t stamp_ = 0;
    // MTS: what the receiver's tuning table holds for each key (NaN = unknown), notes sounding on each key
    double keyTune_[128];
    int keyUse_[128] = {};
};

}  // namespace pnb
