// Penombre — 4 assignable LFOs (workflow inspired by the Torso S-4: arm a modulator, then turn any
// knob to set how much that modulator moves it; every destination has its own bipolar depth).
#pragma once

#include <cmath>
#include <cstdint>

#include "../Params.h"
#include "../dsp/Dsp.h"

namespace pnb {

constexpr int kNumLfos = 4;
constexpr int kMaxModSlots = 12;  // destinations per LFO

struct LfoP {
    enum : int { Shape, Sync, Rate, Division, Depth, Phase, Smooth, Count };
};

inline void addLfoParams(ParamBuilder& b) {
    b.choice("shape", "Forme", {"Sinus", "Triangle", "Rampe +", "Rampe −", "Carré", "Aléatoire", "Lisse", "Dérive"}, 0);
    b.toggle("sync", "Sync", true);
    b.f("rate", "Vitesse", 0.01f, 20.f, 0.25f, 0.3f, "Hz");
    b.choice("div", "Division", {"16 mes.", "8 mes.", "4 mes.", "2 mes.", "1 mes.", "1/2", "1/4", "1/8", "1/16", "1/4T", "1/8T"}, 4);
    b.f("depth", "Profondeur", 0.f, 1.f, 1.f);
    b.f("phase", "Phase", 0.f, 1.f, 0.f);
    b.f("smooth", "Lissage", 0.f, 1.f, 0.1f);
}

inline double lfoDivisionBeats(int d, int beatsPerBar) {
    static const double kBars[5] = {16, 8, 4, 2, 1};
    static const double kBeats[6] = {2.0, 1.0, 0.5, 0.25, 2.0 / 3.0, 1.0 / 3.0};
    if (d < 5) return kBars[d] * beatsPerBar;
    return kBeats[std::min(d - 5, 5)];
}

struct ModSlot {
    int param = -1;      // global parameter index, -1 = empty
    float amount = 0.f;  // bipolar, in normalised units (-1..1)
};

class Lfo {
public:
    void reset(uint32_t seed) {
        rng_.seed(seed);
        phase_ = 0.0; out_ = 0.f; held_ = rng_.bi(); prevHeld_ = held_; drift_ = 0.f; lastCycle_ = -1;
    }
    /// Advances to the next control tick. dt = seconds elapsed; beat = transport position (if synced).
    /// Returns the bipolar output -1..1 (already scaled by depth).
    float tick(const float* p, double dt, double beat, bool transportRunning, int beatsPerBar) {
        const int shape = (int)p[LfoP::Shape];
        double ph;
        long long cycle;
        if (p[LfoP::Sync] > 0.5f && transportRunning) {
            const double per = lfoDivisionBeats((int)p[LfoP::Division], beatsPerBar);
            const double x = beat / per + (double)p[LfoP::Phase];
            cycle = (long long)std::floor(x);
            ph = x - (double)cycle;
            phase_ = ph;
        } else {
            phase_ += (double)p[LfoP::Rate] * dt;
            cycle = (long long)std::floor(phase_);
            if (phase_ >= 1.0e6) phase_ -= 1.0e6;
            ph = phase_ + (double)p[LfoP::Phase];
            ph -= std::floor(ph);
        }
        if (cycle != lastCycle_) {  // new cycle: new random values
            lastCycle_ = cycle;
            prevHeld_ = held_;
            held_ = rng_.bi();
        }
        const float x = (float)ph;
        float v;
        switch (shape) {
            case 0: v = std::sin(kTwoPi * x); break;
            case 1: v = x < 0.25f ? 4.f * x : (x < 0.75f ? 2.f - 4.f * x : 4.f * x - 4.f); break;
            case 2: v = 2.f * x - 1.f; break;
            case 3: v = 1.f - 2.f * x; break;
            case 4: v = x < 0.5f ? 1.f : -1.f; break;
            case 5: v = held_; break;
            case 6: { const float s = x * x * (3.f - 2.f * x); v = prevHeld_ + (held_ - prevHeld_) * s; } break;
            case 7: default: {
                // brownian drift, rate sets the wander speed
                const float step = (float)std::sqrt(std::max(1e-6, dt * (double)p[LfoP::Rate])) * rng_.gauss() * 0.6f;
                drift_ = clampf(drift_ + step - drift_ * 0.002f, -1.f, 1.f);
                v = drift_;
            } break;
        }
        // smoothing (slew)
        const float sm = p[LfoP::Smooth];
        const float a = sm <= 0.f ? 1.f : (float)(1.0 - std::exp(-dt / (0.0005 + 0.25 * sm * sm)));
        out_ += a * (v - out_);
        return out_ * p[LfoP::Depth];
    }
    float value() const { return out_; }
    double phase() const { return phase_ - std::floor(phase_); }

private:
    Rng rng_;
    double phase_ = 0.0;
    float out_ = 0.f, held_ = 0.f, prevHeld_ = 0.f, drift_ = 0.f;
    long long lastCycle_ = -1;
};

}  // namespace pnb
