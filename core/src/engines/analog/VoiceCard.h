// Penombre — "Analog": one voice card of the polyphonic / monophonic synthesizers (docs/analog/README.md).
//
// A card is a complete circuit board, as in the vintage polys: two VCO cores (sawtooth core: a capacitor charged
// by the exponential converter's current, reset by a comparator; pulse = comparator on the ramp; triangle = the
// ramp through a full-wave rectifier; sub = a flip-flop toggled by the reset; hard sync = VCO 1's reset pulse also
// resets VCO 2's capacitor), a noise source, the mixer, the filter (OTA cascade, transistor ladder or 2-pole
// state-variable), two contour generators and an OTA VCA. Every card has its own component tolerances, drawn
// once per instrument instance (Organic::keyGauss with the card index) and scaled by "Wear":
// oscillator offset and V/oct scale, the reset time's residual high-frequency tracking error, pulse-width offset,
// filter cutoff and resonance, envelope timing, VCA gain and bleed. Each card also drifts with its own temperature.
#pragma once

#include <cstdint>

#include "../../organic/Organic.h"
#include "AnalogDsp.h"

namespace pnb {
namespace analog {

enum FilterType { kCascade = 0, kLadder, kTwoPole, kNumFilters };

/// One VCO core: phase of the sawtooth ramp (0..1 = capacitor voltage between reset and threshold) and the
/// pulse comparator's state.
struct Vco {
    float ph = 0.f;
    bool hi = false;
};

/// Waveform gains of one VCO for the current sample.
struct VcoGains {
    float saw = 0.f, pulse = 0.f, tri = 0.f;
};

/// Advances a VCO over a fraction `f` (0..1] of a sample whose end is `tail` samples after the segment's end, adds
/// the band-limited corrections of every event (reset, comparator edges, triangle corners, sub flip-flop) to the
/// ring, and returns the time elapsed between the reset and the end of the sample (or -1: no reset).
/// th: comparator threshold (pulse high when phase >= th), dt: phase increment per sample.
inline float advanceVco(Vco& o, float dt, float f, float tail, float th, const VcoGains& g, float* sub, float gsub,
                        BlepRing& r, const BlepTable& T) {
    const float ph0 = o.ph;
    float ph1 = ph0 + dt * f;
    float wrapD = -1.f;
    const float tri8 = 8.f * dt * g.tri;
    if (ph1 < 1.f) {
        if (g.tri != 0.f && ph0 < 0.5f && ph1 >= 0.5f) r.add(T, T.ramp(), tri8, tail + (ph1 - 0.5f) / dt);
        const bool want = ph1 >= th;
        if (want != o.hi) {
            // the ramp crossed the threshold, or the threshold (PWM) swept past the ramp
            const float d = (want && ph0 < th) ? (ph1 - th) / dt : 0.5f * f;
            if (g.pulse != 0.f) r.add(T, T.step(), (want ? 2.f : -2.f) * g.pulse, tail + d);
            o.hi = want;
        }
    } else {
        ph1 -= 1.f;
        if (ph1 >= 1.f) ph1 = 0.f;  // (dt is limited below 0.5: never happens)
        wrapD = tail + ph1 / dt;
        if (g.tri != 0.f && ph0 < 0.5f) r.add(T, T.ramp(), tri8, tail + (ph1 + 0.5f) / dt);
        if (!o.hi && g.pulse != 0.f) {
            const float d = tail + (ph1 + 1.f - (th > ph0 ? th : ph0)) / dt;
            r.add(T, T.step(), 2.f * g.pulse, d);
        }
        // the reset: ramp falls, comparator drops, the triangle turns, the sub flip-flop toggles
        float amp = -2.f * g.saw - 2.f * g.pulse;
        o.hi = false;
        if (sub) {
            amp -= 2.f * (*sub) * gsub;
            *sub = -*sub;
        }
        r.add(T, T.step(), amp, wrapD);
        if (g.tri != 0.f) r.add(T, T.ramp(), -tri8, wrapD);
        if (ph1 >= th) {
            if (g.pulse != 0.f) r.add(T, T.step(), 2.f * g.pulse, tail + (ph1 - th) / dt);
            o.hi = true;
        }
        if (g.tri != 0.f && ph1 >= 0.5f) r.add(T, T.ramp(), tri8, tail + (ph1 - 0.5f) / dt);
    }
    o.ph = ph1;
    return wrapD;
}

/// Hard sync of a VCO at `elapsed` samples before the end of the sample: its capacitor is discharged at once.
inline void syncVco(Vco& o, float dt, float elapsed, const VcoGains& g, BlepRing& r, const BlepTable& T) {
    const float ph = o.ph;
    float jump = -2.f * ph * g.saw;
    if (o.hi) jump -= 2.f * g.pulse;
    o.hi = false;
    if (g.tri != 0.f) {
        const float triV = 4.f * std::fabs(ph - 0.5f) - 1.f;
        jump += g.tri * (1.f - triV);
        if (ph > 0.5f) r.add(T, T.ramp(), -8.f * dt * g.tri, elapsed);
    }
    r.add(T, T.step(), jump, elapsed);
    o.ph = 0.f;
}

/// Value of the naive waveforms at the current phase.
inline float vcoNaive(const Vco& o, float th, const VcoGains& g) {
    float y = g.saw * (2.f * o.ph - 1.f);
    if (g.pulse != 0.f) y += g.pulse * ((o.hi ? 1.f : -1.f) - (1.f - 2.f * th));  // AC-coupled pulse
    if (g.tri != 0.f) y += g.tri * (4.f * std::fabs(o.ph - 0.5f) - 1.f);
    return y;
}

/// Component tolerances of a card: unit Gaussians fixed for an instrument instance (scaled by Wear at use).
struct CardTol {
    float offset1 = 0.f, scale1 = 0.f, offset2 = 0.f, scale2 = 0.f, reset1 = 0.f, reset2 = 0.f;
    float cut = 0.f, res = 0.f, envA = 0.f, envD = 0.f, envR = 0.f, vca = 0.f, bleed = 0.f, pw = 0.f;
    float drift = 0.f, lfo = 0.f, keyCut = 0.f;
};

/// State of one voice card.
struct Card {
    int index = 0;
    int model = 0;         // the model (instrument) the card is playing for
    CardTol tol;
    // ---- note
    bool active = false;   // rendering (sounding, releasing, fading or waiting to start)
    bool held = false;
    int holds = 0;         // note-ons of the same pitch not yet released
    float note = 60.f;     // the note played (MIDI, fractional), as given to noteOn
    float vel = 0.8f, velGain = 1.f;
    unsigned order = 0;    // allocation order (oldest held voice is stolen first)
    float lastPitch = 60.f;  // pitch the card last played (portamento starts from it)
    // per-note variation (Organic)
    float noteCents = 0.f, noteCut = 0.f, spread = 1.f, noiseMul = 1.f, pan = 0.f;
    float atkMul = 1.f, decMul = 1.f;
    float accent = 0.f;
    // pitch CV (semitones, glide state) and its target
    float cv = 60.f, cvTarget = 60.f;
    // MPE (targets and smoothed values)
    bool mpe = false;
    float bendT = 0.f, pressT = 0.f, timbreT = 0.5f, bend = 0.f, press = 0.f, timbre = 0.5f;
    // ---- oscillators
    Vco o1, o2;
    float sub = 1.f;
    BlepRing ring;
    float dt1 = 0.f, dt2 = 0.f;
    bool dtValid = false;
    // ---- filter (the card's own; a change of type crossfades from the previous core)
    OtaCascade cas;
    Ladder lad;
    TwoPole svf;
    int ftype = kCascade, fprev = kCascade;
    float fx = 1.f;          // weight of the current core (crossfade 0 -> 1)
    float cutOct = 10.f;     // card cutoff offset at the end of the previous block (octaves, for ramps)
    float gPrev = 0.f;       // filter coefficient at the previous control point (interpolated in between)
    bool cutValid = false;
    // ---- contours, VCA
    RcEnvelope fenv, aenv;
    float duck = 1.f;        // fade multiplier (steal / model change / start)
    float duckStep = 0.f;
    int countdown = 0;       // samples before a pending note starts
    bool pending = false;
    float pNote = 60.f, pVel = 0.8f;   // the pending note
    bool dying = false;      // fading out for good (model change)
    bool stolen = false;     // the pending note waits for the card's previous note to fade out
    bool wantGlide = false;  // the pending note glides from the card's previous pitch
    bool envDirty = false;   // contour settings changed: recompute (with this card's tolerances)
    float bleedLevel = 0.f;  // VCA bleed (fraction of full gain), fades with the voice
    float tail = 0.f;        // bleed tail after the envelope ends (seconds left)
    float level = 0.f;       // envelope level seen by the allocator
    float vcaTol = 1.f, vcaWear = -1.f;  // VCA gain tolerance (cached for the current Wear)
    // ---- organic
    Drift drift1, drift2;    // temperature of the two VCO cores
    float drift1v = 0.f, drift2v = 0.f;
    Rng rng{0x1234567u};
};

}  // namespace analog
}  // namespace pnb
