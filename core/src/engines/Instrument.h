// Penombre — base interface for every sound engine ("voix").
#pragma once

#include <cmath>
#include <cstdint>

#include "../Params.h"
#include "../dsp/Dsp.h"

namespace pnb {

/// Every engine:
///  * has a static `void addParams(ParamBuilder& b)` that registers its parameters in a fixed order
///    (the builder prefixes ids with the track, e.g. "t1.archet.");
///  * receives those parameters back as a contiguous slice of PLAIN values in setParams()
///    (p[0] = first registered parameter; Int/Choice/Bool are already rounded floats);
///  * renders stereo audio at the INTERNAL sample rate given to prepare()
///    (host rate x oversampling factor chosen through oversampling()).
///
/// Real-time rules: no allocation, no locks, no I/O in setParams/noteOn/noteOff/process.
class Instrument {
public:
    virtual ~Instrument() = default;

    /// sampleRate = internal (possibly oversampled) rate. maxBlock = max samples per process() call.
    virtual void prepare(double sampleRate, int maxBlock) = 0;
    virtual void reset() = 0;

    /// Called once per control block (<= 32 host samples) before process(). Must be cheap.
    virtual void setParams(const float* p) = 0;

    /// note: MIDI note number (float => microtonal), velocity: 0..1
    virtual void noteOn(float note, float velocity) = 0;
    virtual void noteOff(float note) = 0;
    virtual void allNotesOff(bool hard) = 0;

    /// ADD stereo output into outL/outR (caller clears the buffers).
    virtual void process(float* outL, float* outR, int numSamples) = 0;

    /// Oversampling factor wanted for a quality setting (0 = eco, 1 = high, 2 = ultra).
    /// Return 1, 2 or 4. Linear/modal engines usually return 1; analog-nonlinear ones 2 or 4.
    virtual int oversampling(int quality) const { (void)quality; return 1; }

    /// True when no voice is sounding (allows the host to skip processing).
    virtual bool isSilent() const = 0;

    /// Called once after creation: a seed unique to this instance (track and engine slot), for the instrument's
    /// individuality (organic/Organic.h: Organic::setInstrument). Two tracks with the same engine are two
    /// different instruments.
    virtual void setInstanceSeed(uint32_t seed) { (void)seed; }

    // ---- optional expressive hooks (all called on the audio thread; default: ignored) ----

    /// Current harmony, for engines that resonate with the music (e.g. sympathetic strings).
    /// chordPcs: absolute pitch classes (0 = C) of the chord tones, root first; scalePcs: the chord-scale.
    /// Called when the chord changes, and when the engine becomes the active one of its track.
    virtual void setHarmony(const int* chordPcs, int numChordPcs, const int* scalePcs, int numScalePcs) {
        (void)chordPcs; (void)numChordPcs; (void)scalePcs; (void)numScalePcs;
    }

    /// Microtonal harmony (what the engine calls): chord tones (root first) and chord-scale as tuned pitches
    /// (fractional MIDI notes, around the 4th register) and the period of the tuning in semitones (12 = octave,
    /// 19.02 = Bohlen-Pierce tritave). Same calls as setHarmony. The default rounds to pitch classes.
    virtual void setHarmonyPitches(const float* chord, int numChord, const float* scale, int numScale, float period) {
        (void)period;
        int c[12], s[16];
        const int nc = numChord < 12 ? numChord : 12, ns = numScale < 16 ? numScale : 16;
        for (int i = 0; i < nc; ++i) c[i] = (((int)std::lround(chord[i])) % 12 + 12) % 12;
        for (int i = 0; i < ns; ++i) s[i] = (((int)std::lround(scale[i])) % 12 + 12) % 12;
        setHarmony(c, nc, s, ns);
    }

    /// Per-note expression (MPE controllers, polyphonic aftertouch). `note` is the note-on number.
    /// pressure 0..1, timbre 0..1 (MPE "slide", CC74; 0.5 = neutral), bend in semitones (signed).
    /// An engine applies expression to a voice only after the first call for that note.
    virtual void noteExpression(float note, float pressure, float timbre, float bend) {
        (void)note; (void)pressure; (void)timbre; (void)bend;
    }

    /// A hand on the instrument (touch pad / "BOW" page): while active it overrides the engine's own
    /// excitation controls for every sounding voice. All values 0..1:
    /// speed = gesture speed (bow speed), position = contact point (0 = bridge side), pressure = force.
    struct LiveGesture { bool active = false; float speed = 0.f, position = 0.5f, pressure = 0.5f; };
    virtual void setLiveGesture(const LiveGesture& g) { (void)g; }

    /// Audio input (side-chain) for engines that use it as an excitation: mono samples at the HOST rate for the
    /// coming host block. Called before the process() calls that render those numSamples host samples
    /// (numSamples x the oversampling factor internal samples); `in` must stay valid until they return.
    /// nullptr / 0: no input (the engine hears silence).
    virtual void setExternalInput(const float* in, int numSamples) { (void)in; (void)numSamples; }
};

/// Small helper for polyphonic engines: picks a free voice or steals the quietest/oldest.
template <int MaxVoices>
struct VoiceAllocator {
    float notes[MaxVoices];
    bool held[MaxVoices];
    unsigned age[MaxVoices];
    unsigned counter = 0;
    VoiceAllocator() { for (int i = 0; i < MaxVoices; ++i) { notes[i] = -1.f; held[i] = false; age[i] = 0; } }
    /// isActive(i) should report whether voice i is still sounding; level(i) its current loudness.
    template <typename ActiveFn, typename LevelFn>
    int allocate(float note, int numVoices, ActiveFn isActive, LevelFn level) {
        if (numVoices > MaxVoices) numVoices = MaxVoices;
        // 1) same note retrigger
        for (int i = 0; i < numVoices; ++i) if (notes[i] == note && isActive(i)) return mark(i, note);
        // 2) idle voice
        for (int i = 0; i < numVoices; ++i) if (!isActive(i)) return mark(i, note);
        // 3) quietest released voice, else oldest
        int best = -1; float bestLevel = 1e9f;
        for (int i = 0; i < numVoices; ++i) if (!held[i]) { float l = level(i); if (l < bestLevel) { bestLevel = l; best = i; } }
        if (best < 0) { unsigned oldest = ~0u; for (int i = 0; i < numVoices; ++i) if (age[i] < oldest) { oldest = age[i]; best = i; } }
        return mark(best, note);
    }
    int release(float note) {  // returns voice index or -1
        for (int i = 0; i < MaxVoices; ++i) if (held[i] && notes[i] == note) { held[i] = false; return i; }
        return -1;
    }
    void releaseAll() { for (int i = 0; i < MaxVoices; ++i) held[i] = false; }

private:
    int mark(int i, float note) { notes[i] = note; held[i] = true; age[i] = ++counter; return i; }
};

}  // namespace pnb
