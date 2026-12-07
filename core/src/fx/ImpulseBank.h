// Penombre — the impulse responses known to the engine (kImpulses, ImpulseLibrary.h), as loaded at run time.
//
// The interfaces decode the files (browser: decodeAudioData on the main thread; plugin: JUCE on a loader
// thread; tools: dr_flac) and hand the samples to Engine::setImpulse() -> ImpulseBank::set(), which copies
// them, applies the library's loudness gain, measures the decay per band, and publishes the result with an
// atomic pointer. The audio thread only reads published data. A replaced IR is not freed while the engine
// lives (a build in progress may still read it): IRs are loaded once, so this costs nothing in practice.
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

#include "ImpulseLibrary.h"

namespace pnb {

struct ImpulseData {
    std::vector<float> L, R;   // loudness gain applied (pink noise in = same RMS out)
    double sampleRate = 48000.0;
    int frames = 0;
    /// Reverberation time (T30, s) of the low (< 300 Hz), mid and high (> 3 kHz) bands; 0 when unknown.
    float t60[3] = {0.f, 0.f, 0.f};
};

class ImpulseBank {
public:
    ImpulseBank();
    ~ImpulseBank();
    ImpulseBank(const ImpulseBank&) = delete;
    ImpulseBank& operator=(const ImpulseBank&) = delete;

    /// Any thread but the audio thread (allocates). R may be null (mono). Returns false for a bad slot.
    /// t60: the band decay times when already known (kImpulses[slot].t60), else they are measured.
    bool set(int slot, const float* L, const float* R, int frames, double sampleRate, const float* t60 = nullptr);
    /// Audio thread: published data (nullptr while not loaded) and a counter bumped by every set().
    const ImpulseData* get(int slot) const {
        return slot >= 0 && slot < kNumImpulses ? cur_[slot].load(std::memory_order_acquire) : nullptr;
    }
    uint32_t version(int slot) const {
        return slot >= 0 && slot < kNumImpulses ? ver_[slot].load(std::memory_order_acquire) : 0u;
    }
    int loaded() const;

    /// Decay analysis used by set() (exposed for tests): T30 of the low / mid / high bands.
    static void analyse(const float* L, const float* R, int frames, double sampleRate, float t60[3]);

private:
    std::atomic<ImpulseData*> cur_[kNumImpulses];
    std::atomic<uint32_t> ver_[kNumImpulses];
    std::mutex writers_;
    std::vector<std::unique_ptr<ImpulseData>> owned_;
};

}  // namespace pnb
