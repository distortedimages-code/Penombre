// Penombre — "Electric": tonewheel organ.
//
//  * Generator: 91 tonewheels driven by a synchronous motor (20 rev/s) through 12 pairs of gears; wheel w (1 = C at
//    32.7 Hz) turns at the ratio of its pitch class and carries 2, 4 .. 128 teeth (wheels 1-84), the top seven
//    (85-91, C8 .. F#8) 192 teeth on the gears of F .. B. Frequencies are therefore the published gear values
//    (A = 88/64 exactly 440 Hz; the others within 0.7 cent of equal temperament, the 192-tooth wheels about
//    +1.3 .. +2 cents: pure fifths of the 128-tooth ones). Every wheel turns all the time: a wheel shared by two keys
//    (C4's 4' and C5's 8') is the same signal, in phase. Each wheel has its own level and a little of its tooth
//    profile's 2nd and 3rd harmonics (more in the bass), fixed for one instrument.
//  * Keys: nine contacts per key, one per drawbar busbar (16', 5 1/3', 8', 4', 2 2/3', 2', 1 3/5', 1 1/3', 1'),
//    with the foldback of the generator's ends. Each contact closes at its own instant during the key's travel and
//    may bounce: the wheel signal is switched on at whatever phase it has, which IS the key click (as on the real
//    instrument), louder with "Click". The contacts open at release (release click). Their resistance differs a
//    little from note to note (old, oxidised contacts).
//  * Leakage: each key's busbars also pick up a little of the wheel on the same shaft (4 octaves away) and of the
//    neighbouring filter, and a drawbar at 0 still lets a trace through.
//  * Percussion: single trigger (only when every key was up), on the 2nd (4' wheel) or 3rd (2 2/3' wheel) harmonic
//    of every held key, through one shared decaying envelope (T60 1 s fast, 4 s slow); it takes the 1' busbar (the
//    1' drawbar goes silent) and, at Normal volume, the drawbars lose 3 dB, as on the console.
//  * Scanner vibrato / chorus: a lumped LC delay line (9 taps) read by a rotating capacitive scanner at 6.9 Hz that
//    sweeps up and back down the taps (V1 / V2 / V3: a third, two thirds or all of the line); C1-C3 mix the
//    scanned signal with the direct one.
//  * Tuning: "Gears" keeps the gear ratios; "Exact" retunes the generator to equal temperament. Fractional (microtonal)
//    notes shift that note's wheels by the fraction: the organ follows any tuning, the wheels of 12-TET notes stay shared.
#pragma once

#include <cstdint>

#include "../../dsp/Dsp.h"
#include "../../organic/Organic.h"

namespace pnb {
namespace electric {

constexpr int kWheels = 91;
constexpr int kBars = 9;
constexpr int kOrganNotes = 16;
constexpr int kOrganOsc = kBars + 2;  // + two leakage wheels
constexpr int kOBlock = 64;

struct OrganSettings {
    float bars[kBars] = {8, 8, 8, 0, 0, 0, 0, 0, 0};  // 0..8
    float click = 0.5f;     // 0..1
    float leakage = 0.3f;   // 0..1
    bool exact = false;
    bool perc = false, percThird = true, percFast = true, percSoft = false;
    float life = 0.5f, wear = 0.3f;
};

class Scanner {
public:
    void prepare(float fs);
    void reset();
    void setMode(int m) { mode_ = m; }   // 0 off, 1..3 V1..V3, 4..6 C1..C3
    void process(float* x, int n);
    float rate() const { return rateHz_; }

private:
    float fs_ = 96000.f;
    int mode_ = 0;
    float line_[1024] = {};
    int w_ = 0;
    float lp_ = 0.f, lpA_ = 0.5f;
    double ph_ = 0.0;
    float rateHz_ = 6.86f, step_ = 1.f;   // tap spacing (samples)
    float wet_ = 0.f, depth_ = 0.f, chorus_ = 0.f;  // smoothed mode changes
};

class TonewheelOrgan {
public:
    void prepare(float fs);
    void reset();
    /// The instrument's own generator: wheel phases, levels, harmonics, leakage (fixed for one instance).
    void setInstance(uint32_t seed);
    void set(const OrganSettings& s);
    void noteOn(float note, const NoteVariation& v, float life, uint32_t seed);
    void noteOff(float note);
    void allNotesOff(bool hard);
    void setBend(float note, float semitones);
    /// Motor speed deviation (relative, from the drift), applied to the whole generator.
    void setMotor(float rel) { motor_ = 1.0 + (double)rel; }
    /// Adds n (<= kOBlock) samples of the busbars (drawbars + percussion), mono.
    void render(int n, float* mono);
    bool silent() const;
    int heldKeys() const;

    // analysis (tests)
    static double gearHz(int wheel);   // published gear-ratio frequency of wheel 1..91 (motor at 20 rev/s)
    static double etHz(int wheel);     // equal-tempered frequency of the same wheel
    static int wheelFor(int key, int bar);
    static float barOffset(int bar);   // semitones from the 8' of each drawbar
    float percEnvelope() const { return percEnv_; }

private:
    struct Contact {
        int t[4] = {0, 0, 0, 0};
        uint8_t st[4] = {0, 0, 0, 0};
        int nEv = 0, ev = 0;
        float g = 0.f, step = 0.f, target = 0.f;
        int rampOn = 1, rampOff = 1;
    };
    struct Osc {
        int wheel = 1;
        float c = 1.f, s = 0.f, cr = 1.f, sr = 0.f;
        float gain = 0.f, gTarget = 0.f;
        float h2 = 0.f, h3 = 0.f;
        double cpr = 1.0;       // cycles per motor revolution
        float phase0 = 0.f;
    };
    struct Note {
        bool active = false, held = false;
        float key = -1.f, pitch = 60.f, bend = 0.f;
        int keyInt = 60;
        float frac = 0.f;
        int counter = 0;
        Osc osc[kOrganOsc];
        Contact con[kBars + 1];   // 9 busbar contacts + percussion
        float cr[kBars] = {};     // contact resistance (gain) per busbar
        unsigned age = 0;
    };
    void tuneNote(Note& nt);
    void scheduleClose(Note& nt, const NoteVariation& v, float life, uint32_t seed);
    void scheduleOpen(Note& nt, int rampSamples, uint32_t seed);

    float fs_ = 96000.f;
    OrganSettings set_;
    Note notes_[kOrganNotes];
    unsigned ageCounter_ = 0;
    double motorRev_ = 0.0, motor_ = 1.0;
    // instance
    float wheelPhase_[kWheels + 1] = {}, wheelLevel_[kWheels + 1] = {}, wheelH2_[kWheels + 1] = {},
          wheelH3_[kWheels + 1] = {}, leakA_[kWheels + 1] = {}, leakB_[kWheels + 1] = {};
    uint32_t instSeed_ = 1u;
    // percussion
    float percEnv_ = 0.f, percDecay_ = 0.9999f;
    int heldCount_ = 0;
};

}  // namespace electric
}  // namespace pnb
