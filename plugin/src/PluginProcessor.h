// Penombre — JUCE audio processor wrapping pnb::Engine.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include <array>
#include <atomic>
#include <string>
#include <thread>
#include <vector>

#include "Engine.h"

struct MTSClient;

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
    void clearModulation();
    struct ModAssignment { int lfo, param; float amount; };
    std::vector<ModAssignment> modAssignments() const;

    // ---- web interface (WebEditor, docs/UI_BRIDGE.md); message thread unless noted
    /// pnb::layoutJson: reads only the immutable layout, safe outside the audio thread.
    std::string layoutJson() const;
    /// [[index, plain], ...] that turn `target` into a bass following `source` ("[]" if invalid).
    std::string bassChangesJson(int source, int target) const;
    /// Live keyboard notes of the interface, queued to the audio thread (track < 0 = all notes off).
    void queueLiveNote(int track, float note, float velocity, bool on);
    void queueAllNotesOff() { queueLiveNote(-1, 0.f, 0.f, false); }
    /// Per-note expression from the interface (pressure 0..1, timbre 0..1, bend in semitones).
    void queueExpression(int track, float note, float pressure, float timbre, float bend);
    /// A hand on the track's instrument (the interface's BOW pad); all values 0..1.
    void queueGesture(int track, bool active, float speed, float position, float pressure);
    /// Holds the current chord's tones on a track.
    void queueDrone(int track, bool on);
    /// Parameters whose modulated value the audio thread refreshes in modulatedNorm() every block.
    static constexpr int kMaxUiWatch = 256;
    void setUiWatch(const std::vector<int>& params);
    /// Frames (Engine::uiFrame) are produced at ~60 Hz while at least one consumer is registered.
    void addUiFrameConsumer() { uiFrameConsumers_.fetch_add(1); }
    void removeUiFrameConsumer() { uiFrameConsumers_.fetch_sub(1); }
    /// Copies the newest frame (kUiFrameSize floats) if it is newer than `serial`; updates `serial`.
    bool copyUiFrame(float* dest, uint32_t& serial) const;
    /// The newest preview (Engine::preview), if it changed since `serial`; returns its number of floats, else 0.
    int copyPreview(float* dest, uint32_t& serial) const;
    std::atomic<int> previewTrack{-1};       // Engine::setPreviewTrack, applied by the audio thread
    std::atomic<int> scopeTrack{0};          // track whose scope / notes go into the frame (-1 = none)
    std::atomic<uint32_t> stateSerial{0};    // incremented by setStateInformation

    // ---- tuning (docs/TUNING.md); message thread
    /// Imports Scala text (.scl, optional .kbm): parsed here, handed to the audio thread, kept in the plugin state.
    /// Selects the imported entry of the Accordage parameter (and the .kbm reference as Tonique / Diapason).
    bool importScala(const juce::String& scl, const juce::String& kbm, const juce::String& fileName, bool selectIt = true);
    void clearImportedTuning();
    /// pnb::tuningJson of the current parameters and imported scale (message `tuning` of docs/UI_BRIDGE.md).
    std::string tuningJson();
    /// Changes whenever the tuning seen by the interface may have changed.
    uint32_t tuningSerial() const {
        return engineTuningVersion_.load() * 7919u + importSerial_.load() * 31u + (mtsFollow_.load() ? 1u : 0u) + (mtsMasterOn_.load() ? 2u : 0u);
    }
    /// The MIDI receiver changed: MPE configuration and tunings are sent again (next block).
    void requestMidiResync() { midiResyncRequest_.store(true); }

    // ---- interface state kept with the session (docs/UI_BRIDGE.md, message `uiState`)
    /// The factory preset each track uses, as the interface describes it (JSON array of 6 {e, p} or null).
    juce::String uiPresets() const { const juce::ScopedLock sl(uiStateLock_); return uiPresets_; }
    void setUiPresets(const juce::String& json) { const juce::ScopedLock sl(uiStateLock_); uiPresets_ = json; }

private:
    juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void pushParams();
    void pushModSlots();

    pnb::Engine engine_;
    juce::CriticalSection uiStateLock_;
    juce::String uiPresets_;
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
    char chordNames_[pnb::kMaxChanges][32] = {};
    int numChordNames_ = 0;
    uint64_t chordNamesHash_ = 0;

    // web interface feed
    // kind 0: note (track < 0 = all notes off), 1: expression (a pressure, b timbre, c bend),
    // 2: gesture (on = active, a speed, b position, c pressure), 3: drone (on)
    struct LiveNote { int track; float note, velocity; bool on; int kind = 0; float a = 0.f, b = 0.f, c = 0.f; };
    void queueLive(const LiveNote& e);
    // MPE / per-channel expression state of the host MIDI input (channels 1..16)
    int chNote_[17];
    float chPressure_[17], chTimbre_[17], chBend_[17];
    static constexpr int kLiveFifo = 256;
    juce::AbstractFifo liveFifo_{kLiveFifo};
    std::array<LiveNote, kLiveFifo> liveNotes_{};
    juce::SpinLock liveWriteLock_;  // serialises writers only; the audio thread reads lock-free
    std::array<std::atomic<int>, kMaxUiWatch> uiWatch_;
    std::atomic<int> numUiWatch_{0};
    std::atomic<int> uiFrameConsumers_{0};
    mutable juce::SpinLock uiFrameLock_;  // audio thread: try-lock only
    std::array<float, pnb::Engine::kUiFrameSize> uiFrame_{}, uiFrameWork_{};
    uint32_t uiFrameSerial_ = 0;
    std::array<float, pnb::Engine::kPreviewSize> preview_{};  // guarded by uiFrameLock_
    int previewFloats_ = 0, previewTrackNow_ = -1;
    uint32_t previewSerial_ = 0;
    int uiFrameInterval_ = 800, uiFrameCountdown_ = 0;

    juce::AudioBuffer<float> scratch_;

    // ---- tuning: imported Scala scale (message thread copy, persisted) and its hand-over to the audio thread
    pnb::Tuning imported_;
    bool hasImported_ = false;
    juce::String importedScl_, importedKbm_, importedName_;
    char importError_[160] = {};
    std::atomic<uint32_t> importSerial_{0};
    juce::SpinLock pendingLock_;       // audio thread: try-lock only
    pnb::Tuning pending_;
    int pendingState_ = 0;             // 0 nothing, 1 install pending_, 2 clear (guarded by pendingLock_)
    std::atomic<uint32_t> engineTuningVersion_{0};
    std::atomic<bool> midiResyncRequest_{false};
    void applyPendingTuning();         // audio thread

    // ---- MTS-ESP (third_party/mts-esp): client on the audio thread, master on the message thread
    MTSClient* mtsClient_ = nullptr;
    float mtsTable_[128] = {};
    std::atomic<bool> mtsFollow_{false}, mtsMasterOn_{false};
    std::array<std::atomic<float>, 128> keyPitch_;  // tuned pitch of MIDI keys 0..127 (published by the audio thread)
    std::atomic<uint32_t> keyPitchSerial_{0};
    uint32_t publishedTuning_ = 0;
    bool mtsMaster_ = false, mtsPushed_ = false;
    uint32_t mtsMasterSerial_ = 0;
    void mtsTick();                    // message thread, 10 Hz
    struct MtsTimer : juce::Timer {
        PenombreProcessor& p;
        explicit MtsTimer(PenombreProcessor& o) : p(o) {}
        void timerCallback() override { p.mtsTick(); }
    };
    std::unique_ptr<MtsTimer> mtsTimer_;

    // impulse responses (Espace / Corps): decoded from the embedded FLAC files on this thread, handed to
    // the engine with Engine::setImpulse (safe while the audio thread runs)
    void loadImpulses(int firstSlot);
    std::thread irLoader_;
    std::atomic<bool> irAbort_{false};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PenombreProcessor)
};
