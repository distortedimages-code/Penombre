// Penombre — base interface for every sound engine ("voix").
#pragma once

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
