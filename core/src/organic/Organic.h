// Penombre — the "life" of an acoustic instrument, shared by every sound engine (docs/MOTEURS_V2.md).
//
// No two notes of a real instrument are the same, and no two instruments are the same:
//  * per note (NoteVariation): the small deviations a player and a mechanism produce on every note:
//    velocity, contact point, hardness of the contact, micro-timing, pitch, decay, stereo position.
//    Drawn from a seeded generator (Gaussian, clipped at 2.5 sigma) and correlated where physics correlates
//    them: a note played harder than meant is also struck with a slightly harder, brighter contact.
//    Scaled by the "Life" parameter: 0 = machine (identical notes), 50 % = a careful player, 100 % = loose.
//  * per key (individuality): fixed for one instrument (seed = its track): tuning error, unison spread,
//    brightness and decay of each key, as on a real piano whose hammers and strings have aged unevenly.
//    Scaled by the "Wear" parameter: 0 = a new instrument just tuned, 100 % = an old one.
//  * slow drift (Drift): a smooth 1/f-like random walk per voice (temperature, a player's hand).
//  * memory (key memory): how hard and how recently each key was played, so a repeated note can sound
//    different from the first (felt compression, a string still vibrating when struck again).
//
// Engines own one Organic per instrument instance, call setParams() from their setParams(), note() at each
// note-on, and map the returned deviations onto their own physical parameters (an engine decides what a
// "position" or "hardness" deviation means for its model). Everything is deterministic for a given seed and
// note order, so offline renders are reproducible. Real-time safe: no allocation, no locks.
#pragma once

#include <cmath>
#include <cstdint>

#include "../Params.h"

namespace pnb {

struct NoteVariation {
    float pitchCents = 0.f;  ///< added to the note's pitch (per-note part only; add keyCents() for the key's own error)
    float velocity = 1.f;    ///< multiplies the velocity
    float position = 0.f;    ///< offset of the excitation point, as a fraction of the vibrating length (about ±0.02)
    float hardness = 0.f;    ///< offset of the contact hardness / stiffness, normalised (about ±0.06)
    float brightness = 0.f;  ///< offset of the brightness, normalised (about ±0.05)
    float decay = 1.f;       ///< multiplies decay times
    float delay = 0.f;       ///< seconds to wait before exciting (0 .. about 4 ms)
    float pan = 0.f;         ///< stereo offset, -1..1 scale (about ±0.04)
    float spread = 1.f;      ///< multiplies the detune between coupled strings / unison voices
    float noise = 0.f;       ///< offset of the excitation noise level, normalised (about ±0.08)
    uint32_t seed = 1u;      ///< a different seed on every note, for the voice's own noise sources
};

/// Small fast generator (PCG-like LCG + xorshift output), with Gaussian draws.
struct OrganicRng {
    uint64_t s = 0x853c49e6748fea9bull;
    void seed(uint64_t v) { s = v * 6364136223846793005ull + 1442695040888963407ull; next(); next(); }
    uint32_t next() {
        s = s * 6364136223846793005ull + 1442695040888963407ull;
        uint32_t x = (uint32_t)(s >> 33) ^ (uint32_t)s;
        x ^= x >> 15; x *= 0x2c1b3c6du; x ^= x >> 12; x *= 0x297a2d39u; x ^= x >> 15;
        return x;
    }
    float uniform() { return (float)(next() >> 8) * (1.f / 16777216.f); }  ///< [0, 1)
    /// Gaussian, mean 0, sigma 1, clipped at +-2.5 (Box-Muller).
    float gauss() {
        const float u1 = 1.f - uniform(), u2 = uniform();
        float g = std::sqrt(-2.f * std::log(u1)) * std::cos(6.2831853f * u2);
        return g > 2.5f ? 2.5f : (g < -2.5f ? -2.5f : g);
    }
};

class Organic {
public:
    /// Registers "life" (Life, 0..100 %, default 50) and "wear" (Wear, 0..100 %, default 30) in section
    /// "Organic". Returns the LOCAL index of "life" ("wear" is the next one).
    static int addParams(ParamBuilder& b, float defLife = 50.f, float defWear = 30.f) {
        b.setSection("Organic");
        const int i = b.f("life", "Life", 0.f, 100.f, defLife, 1.f, "%");
        b.f("wear", "Wear", 0.f, 100.f, defWear, 1.f, "%");
        return i;
    }

    /// The instrument's individuality (fixed key errors) comes from this seed: use the track and engine.
    void setInstrument(uint32_t seed) { instrument_ = seed * 2654435761u + 0x9e3779b9u; rng_.seed(seed ^ 0xA5A5F00Du); }

    /// life and wear in percent (plain parameter values). Cheap: call from setParams().
    void setParams(float lifePct, float wearPct) {
        life_ = clamp01(lifePct * 0.01f);
        wear_ = clamp01(wearPct * 0.01f);
    }
    float life() const { return life_; }
    float wear() const { return wear_; }

    /// Seconds -> memory decay: call once per process() with the number of samples and the sample rate.
    void advance(int numSamples, double sampleRate) {
        const float k = std::exp(-(float)numSamples / (float)(sampleRate * kMemorySeconds));
        for (float& m : memory_) m *= k;
    }

    /// A new note: draws its deviations and remembers it. velocity 0..1.
    NoteVariation note(float note, float velocity) {
        NoteVariation v;
        const float a = life_;
        v.seed = rng_.next() | 1u;
        // the player's touch: velocity error, then what it drags along (harder = harder contact, brighter)
        const float gv = rng_.gauss();
        v.velocity = 1.f + a * 0.06f * gv;
        v.hardness = a * (0.04f * rng_.gauss() + 0.02f * gv);
        v.brightness = a * (0.035f * rng_.gauss() + 0.015f * gv);
        v.position = a * 0.015f * rng_.gauss();
        v.pitchCents = a * 1.0f * rng_.gauss();
        v.decay = 1.f + a * 0.045f * rng_.gauss();
        v.delay = a * 0.0025f * std::fabs(rng_.gauss());
        v.pan = a * 0.03f * rng_.gauss();
        v.spread = 1.f + a * 0.12f * rng_.gauss();
        v.noise = a * 0.08f * rng_.gauss();
        const int k = key(note);
        memory_[k] = memory_[k] * 0.6f + 0.4f + 0.4f * clamp01(velocity);  // 0 = rested, about 1 = just played
        if (memory_[k] > 1.5f) memory_[k] = 1.5f;
        return v;
    }

    /// How recently and how hard this key was played: 0 = rested, up to 1.5 right after repeated loud notes.
    /// Read it in noteOn() BEFORE calling note() to know the state the note finds the key in.
    float memory(float note) const { return memory_[key(note)]; }

    // ---- the instrument's own key-by-key character (fixed for a given seed), scaled by wear
    /// Tuning error of this key, cents (sigma 0.6 cent when new, 4 cents at full wear).
    float keyCents(float note) const { return (0.6f + 3.4f * wear_) * keyGauss(note, 1u); }
    /// Brightness offset of this key (uneven hammers / tines / reeds), normalised.
    float keyBrightness(float note) const { return 0.07f * wear_ * keyGauss(note, 2u); }
    /// Decay multiplier of this key.
    float keyDecay(float note) const { return 1.f + 0.12f * wear_ * keyGauss(note, 3u); }
    /// Multiplier of the unison / coupled-string detune of this key.
    float keySpread(float note) const { return 1.f + (0.15f + 0.6f * wear_) * keyGauss(note, 4u); }
    /// A free per-key Gaussian (sigma 1) for an engine's own use; `salt` selects an independent value.
    float keyGauss(float note, uint32_t salt) const {
        uint32_t h = instrument_ ^ ((uint32_t)key(note) * 0x85ebca6bu) ^ (salt * 0xc2b2ae35u);
        h ^= h >> 16; h *= 0x7feb352du; h ^= h >> 15; h *= 0x846ca68bu; h ^= h >> 16;
        uint32_t h2 = h * 0x9e3779b1u + 0x7f4a7c15u;
        h2 ^= h2 >> 15; h2 *= 0x2c1b3c6du; h2 ^= h2 >> 12;
        const float u1 = 1.f - (float)(h >> 8) * (1.f / 16777216.f), u2 = (float)(h2 >> 8) * (1.f / 16777216.f);
        float g = std::sqrt(-2.f * std::log(u1)) * std::cos(6.2831853f * u2);
        return g > 2.5f ? 2.5f : (g < -2.5f ? -2.5f : g);
    }

    OrganicRng& rng() { return rng_; }

private:
    static constexpr float kMemorySeconds = 1.5f;
    static float clamp01(float x) { return x < 0.f ? 0.f : (x > 1.f ? 1.f : x); }
    static int key(float note) {
        int k = (int)std::lround(note);
        return k < 0 ? 0 : (k > 127 ? 127 : k);
    }
    float life_ = 0.5f, wear_ = 0.3f;
    uint32_t instrument_ = 0x12345u;
    OrganicRng rng_;
    float memory_[128] = {};
};

/// Slow smooth random walk in -1..1 (sum of three filtered noises an octave apart: close to 1/f over the band).
/// Call tick(numSamples) once per block; value() in between.
class Drift {
public:
    void prepare(double sampleRate, float rateHz, uint32_t seed) {
        sr_ = (float)sampleRate;
        rate_ = rateHz;
        rng_.seed(seed);
        for (float& s : st_) s = 0.f;
        for (float& t : target_) t = rng_.gauss() * 0.5f;
        phase_ = 0.f;
    }
    float tick(int numSamples) {
        const float dt = (float)numSamples / sr_;
        float out = 0.f;
        for (int o = 0; o < 3; ++o) {
            const float r = rate_ * (float)(1 << o);
            const float a = 1.f - std::exp(-6.2831853f * r * dt);
            if (rng_.uniform() < r * dt * 2.f) target_[o] = rng_.gauss() * 0.5f;  // new target about twice a period
            st_[o] += a * (target_[o] - st_[o]);
            out += st_[o] * (o == 0 ? 0.6f : (o == 1 ? 0.3f : 0.15f));
        }
        // soft knee above 0.8 instead of a hard clamp: the walk stays in -1..1 without flat plateaus
        const float m = std::fabs(out);
        value_ = m <= 0.8f ? out : std::copysign(0.8f + 0.2f * std::tanh((m - 0.8f) * 5.f), out);
        return value_;
    }
    float value() const { return value_; }

private:
    float sr_ = 48000.f, rate_ = 0.2f, phase_ = 0.f, value_ = 0.f;
    float st_[3] = {}, target_[3] = {};
    OrganicRng rng_;
};

}  // namespace pnb
