// Penombre — "Analog": the divide-down string machine (docs/analog/README.md).
//
// Circuit, as in the string ensembles and the organs they came from:
//   * a top-octave generator: one master square per pitch class, all derived from one clock (a TOG divides a
//     ~2 MHz clock by integers). Here each master line is an exact 64-bit phase counter at twice its top-octave
//     frequency (C9..B9), so every note of every octave is that counter divided by a power of two: the octaves are
//     phase-locked, as in the instrument (no beating between octaves; the ensemble chorus brings the movement).
//     Fractional (microtonal) notes get their own master line (up to 24 pitch classes in use);
//   * the divider chain's flip-flops, summed through binary-weighted resistors (a DAC of the counter): a staircase
//     with 2^b steps per period approximating a sawtooth (b = 4, fewer at the top so that every step is
//     band-limited by the BLEP table), for three footages per key (16', 8', 4'; the 4' folds back at the top);
//   * a keyer per key: the key closes one contact per footage (each press gives slightly different contact
//     resistances: the per-note variation), and an RC "crescendo / sustain" envelope per key;
//   * the three footage busses feed fixed formant networks, one per register (Violin, Viola, Cello, Horn), whose
//     peaks are those of the bowed instruments' bodies (Helmholtz air mode, main wood modes, bridge hill), then a
//     global tone filter. Mono out: the ensemble chorus is the track's voice effect (vfx.chorus = Ensemble).
#pragma once

#include <cstdint>

#include "../../organic/Organic.h"
#include "AnalogDsp.h"

namespace pnb {
namespace analog {

class StringMachine {
public:
    static constexpr int kKeys = 32;     // keyers (held notes and release tails)
    static constexpr int kMasters = 24;  // top-octave lines in use (pitch classes)
    static constexpr int kFeet = 3;      // busses: 16', 8', 4'
    static constexpr int kRegisters = 4; // Violin, Viola, Cello, Horn

    struct Settings {
        float attack = 0.3f, release = 1.f;  // keyer RC (s)
        float reg[kRegisters] = {1.f, 0.f, 0.f, 0.f};
        float velSens = 0.3f;
        float cutHz = 8000.f, res = 0.f;     // global tone filter
        float clockSemis = 0.f;              // clock drift + vibrato (semitones), this block
        float life = 0.5f, wear = 0.3f;
        float range = 0.f;                   // octave switch (semitones)
    };

    void prepare(float fs, const BlepTable* table);
    void reset();
    void noteOn(float note, float velocity, const NoteVariation& v, const Organic& org, float life);
    void noteOff(float note);
    void allNotesOff(bool hard);
    void expression(float note, float pressure, float timbre, float bend);
    /// Adds n samples (mono, to both outputs).
    void render(int n, float* L, float* R, const Settings& s);
    bool silent() const;
    int activeKeys() const;
    /// Frequency of a note as the dividers produce it (tests).
    static float noteHz(float note);

private:
    struct Master {
        float cls = -1.f;    // pitch class (semitones above C, fractional)
        uint64_t P = 0;      // phase counter, 32 fractional bits, counts half-periods of the top-octave tone
        uint64_t inc = 0;    // per sample
        double baseInc = 0.0;
        int users = 0;
        unsigned lastUse = 0;
    };
    struct Tap {
        int k = 0;           // shift: step index = P >> (32 + k)
        int bits = 4;        // staircase resolution
        uint32_t s = 0;      // last step index
        float w = 0.f;       // footage weight (contact)
        int bus = 1;
    };
    struct Key {
        bool active = false, held = false;
        int holds = 0;
        float note = -1.f;
        int master = -1;
        Tap tap[kFeet];
        RcEnvelope env;
        float atk = 0.3f, rel = 1.f;     // this key's own times (tolerance and per-note variation applied)
        float gain = 1.f;
        float fade = 1.f, fadeStep = 0.f;  // hard stop
        uint64_t off = 0;    // phase offset from MPE bend
        int64_t offInc = 0;
        float press = 0.f, timbre = 0.5f, bend = 0.f;
        unsigned order = 0;
    };

    int findMaster(float cls);
    void setupTaps(Key& k, float pitch, const float contact[kFeet]);
    inline float stairValue(uint32_t s, int bits) const {
        const uint32_t m = (1u << bits) - 1u;
        return 2.f * (float)(s & m) / (float)(1u << bits) - (1.f - 1.f / (float)(1u << bits));
    }

    float fs_ = 48000.f;
    const BlepTable* T_ = nullptr;
    Master masters_[kMasters];
    Key keys_[kKeys];
    BlepRing ring_[kFeet];
    unsigned counter_ = 0;
    Rng rng_{0x57A1B6E5u};
    // formant networks (fixed): per register a high-pass, three peaks, a low-pass
    Biquad form_[kRegisters][5];
    float regGain_[kRegisters] = {1.f, 1.f, 1.f, 1.f};
    float regCur_[kRegisters] = {0.f, 0.f, 0.f, 0.f};
    Svf tone_;
    float toneHz_ = -1.f, toneRes_ = -1.f, toneCur_ = 8000.f;
    DcBlocker dc_;
    float tail_ = 0.f;
    float lastClock_ = 0.f;
    float range_ = 0.f, velSens_ = 0.3f, atk_ = 0.3f, rel_ = 1.f;
};

}  // namespace analog
}  // namespace pnb
