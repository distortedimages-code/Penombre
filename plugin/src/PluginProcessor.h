// Penombre — JUCE audio processor wrapping pnb::Engine.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include <array>
#include <atomic>

#include "Engine.h"

class PenombreProcessor : public juce::AudioProcessor {
public:
    PenombreProcessor();
    ~PenombreProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Penombre"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 8.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // ---- shared with the editor
    const pnb::ParamLayout& layout() const { return engine_.layout(); }
    juce::AudioProcessorValueTreeState& state() { return apvts_; }
    juce::RangedAudioParameter* param(int index) const { return params_[(size_t)index]; }
    int globalParam(int g) const { return engine_.globalParam(g); }
    int seqParam(int t, int local) const { return engine_.seqParam(t, local); }
    int mixParam(int t, int local) const { return engine_.mixParam(t, local); }
    int engineParamFirst(int t, int type) const { return engine_.engineParamFirst(t, type); }
    int lfoParamFirst(int k) const { return engine_.lfoParamFirst(k); }
    float plainValue(int index) const;
    void setPlainValue(int index, float plain);

    juce::MidiKeyboardState keyboardState;
    std::atomic<int> selectedTrack{0};
    std::atomic<int> armedLfo{-1};  // S-4 style: arm an LFO, then move a knob to set its depth

    // modulation slots (UI writes, audio reads)
    float getModAmount(int lfo, int param) const;
    void setModAmount(int lfo, int param, float amount);
    float modulatedNorm(int param) const { return modNorm_[(size_t)param].load(std::memory_order_relaxed); }
    bool isModulated(int param) const;

    // UI snapshot (audio -> UI)
    struct TrackSnap {
        std::atomic<int> step{0}, cycleLen{16};
        std::atomic<uint64_t> pattern{0};
        std::atomic<float> activity{0.f}, meter{0.f}, lastNote{60.f};
    };
    TrackSnap trackSnap[pnb::kNumTracks];
    std::atomic<int> chordIndex{0}, chordCount{1};
    std::atomic<float> lfoValues[pnb::kNumLfos];
    std::atomic<float> masterMeter{0.f};
    std::atomic<double> beatPos{0.0};
    juce::StringArray getChordNames() const;

    void extractBass(int source, int target);
    void applyScene(int sceneIndex);

private:
    juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void pushParams();
    void pushModSlots();

    pnb::Engine engine_;
    juce::AudioProcessorValueTreeState apvts_;
    std::vector<juce::RangedAudioParameter*> params_;
    std::vector<std::atomic<float>*> raw_;
    std::vector<float> lastPlain_;

    std::array<std::array<std::atomic<int>, pnb::kMaxModSlots>, pnb::kNumLfos> modParam_;
    std::array<std::array<std::atomic<float>, pnb::kMaxModSlots>, pnb::kNumLfos> modAmt_;
    std::array<std::array<int, pnb::kMaxModSlots>, pnb::kNumLfos> pushedParam_;
    std::array<std::array<float, pnb::kMaxModSlots>, pnb::kNumLfos> pushedAmt_;
    std::unique_ptr<std::atomic<float>[]> modNorm_;
    std::vector<uint8_t> modFlag_;

    mutable juce::SpinLock chordLock_;
    juce::StringArray chordNames_;
    uint64_t chordNamesHash_ = 0;

    juce::AudioBuffer<float> scratch_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PenombreProcessor)
};
