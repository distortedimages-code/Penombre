// Penombre — stand-in for an engine slot whose new-generation model is being built (docs/MOTEURS_V2.md):
// a soft decaying sine so the slot still plays. Each slot's header (engines/<slot>/<Name>.h) is replaced by
// the real engine.
#pragma once

#include <cmath>
#include <vector>

#include "../presets/Preset.h"
#include "Instrument.h"

namespace pnb {

class PlaceholderEngine : public Instrument {
public:
    static void addParams(ParamBuilder& b) { b.f("level", "Level", -40.f, 6.f, 0.f, 1.f, "dB"); }
    static const std::vector<Preset>& presets() { static const std::vector<Preset> none; return none; }

    void prepare(double sampleRate, int) override { sr_ = (float)sampleRate; reset(); }
    void reset() override { for (auto& v : v_) v = Voice{}; }
    void setParams(const float* p) override { gain_ = std::pow(10.f, p[0] / 20.f); }
    void noteOn(float note, float velocity) override {
        Voice& v = v_[next_];
        next_ = (next_ + 1) % kVoices;
        v.note = note; v.on = true; v.amp = 0.12f * velocity; v.ph = 0.f;
        v.inc = 6.2831853f * 440.f * std::pow(2.f, (note - 69.f) / 12.f) / sr_;
        v.decay = std::exp(-1.f / (sr_ * 1.5f));
    }
    void noteOff(float note) override {
        for (auto& v : v_) if (v.on && v.note == note) v.decay = std::exp(-1.f / (sr_ * 0.15f));
    }
    void allNotesOff(bool) override { for (auto& v : v_) v.decay = std::exp(-1.f / (sr_ * 0.05f)); }
    void process(float* L, float* R, int n) override {
        for (auto& v : v_) {
            if (!v.on) continue;
            for (int i = 0; i < n; ++i) {
                const float s = std::sin(v.ph) * v.amp * gain_;
                v.ph += v.inc; if (v.ph > 6.2831853f) v.ph -= 6.2831853f;
                v.amp *= v.decay;
                L[i] += s; R[i] += s;
            }
            if (v.amp < 1e-5f) v.on = false;
        }
    }
    bool isSilent() const override { for (const auto& v : v_) if (v.on) return false; return true; }

private:
    static constexpr int kVoices = 8;
    struct Voice { float note = -1.f, amp = 0.f, ph = 0.f, inc = 0.f, decay = 0.f; bool on = false; };
    Voice v_[kVoices];
    int next_ = 0;
    float sr_ = 48000.f, gain_ = 1.f;
};

}  // namespace pnb

#define PNB_PLACEHOLDER_ENGINE(Class, ID, NAME)                       \
    namespace pnb {                                                   \
    class Class : public PlaceholderEngine {                          \
    public:                                                           \
        static constexpr const char* kId = ID;                        \
        static constexpr const char* kName = NAME;                    \
    };                                                                \
    }
