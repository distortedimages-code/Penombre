// Penombre — top-level engine: 6 algorithmic tracks, each with a sound engine and an optional instrument
// body ("Corps", convolution insert), sends to a tape echo, a Clouds-derived reverb and a convolution room
// ("Espace"), master bus, 4 assignable LFOs. Shared by the JUCE plugin and the web version.
//
// Threading: every public method must be called from the audio thread (or, before processing starts,
// from the thread that owns the engine), except setImpulse(), which any other thread may call at any time.
// Wrappers keep their own atomics and push values every block.
#pragma once

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "Params.h"
#include "dsp/Oversampler.h"
#include "engines/Instrument.h"
#include "fx/Effect.h"
#include "fx/Espace.h"
#include "fx/ImpulseBank.h"
#include "mod/Modulation.h"
#include "seq/Harmony.h"
#include "seq/Sequencer.h"

namespace pnb {

enum class EngineType : int { Feutre = 0, Archet, Matiere, Poly60, Minotaure, Ondes, Choeur, Friction, Count };
constexpr int kNumEngineTypes = (int)EngineType::Count;

struct EngineDesc {
    const char* id;
    const char* name;
    void (*addParams)(ParamBuilder&);
    Instrument* (*create)();
};
const EngineDesc& engineDesc(int type);  // EngineRegistry.cpp

struct MidiOutEvent {
    int offset;
    uint8_t status, data1, data2;
};

/// Local indices of the per-track mixer parameters.
struct MixP {
    enum : int { Engine, Level, Pan, SendEcho, SendReverb, SendSpace, Body, BodyMix, BodySize, Count };
};
/// Local indices of the global parameters.
struct GlobP {
    enum : int {
        Tempo, Play, Tonic, Scale, BeatsPerBar, ProgStyle, Changes, BarsPerChord, Variation, Mutation, KeyChord,
        Quality, EchoReturn, ReverbReturn, EchoToReverb, SpaceReturn, EchoToSpace, Count
    };
};

class Engine : public HarmonyProvider {
public:
    static constexpr int kControl = 32;  // control-rate block (host samples)
    static constexpr int kMaxMidiOut = 1024;

    Engine();
    ~Engine() override;

    const ParamLayout& layout() const { return layout_; }
    void prepare(double sampleRate, int maxBlock);

    // ---- parameters (normalised 0..1)
    void setParamNorm(int index, float norm);
    float paramNorm(int index) const { return norm_[(size_t)index]; }
    /// current (modulated) plain value
    float paramPlain(int index) const { return plain_[(size_t)index]; }
    float paramModulatedNorm(int index) const;
    int paramIndex(const std::string& id) const { return layout_.indexOf(id); }

    // ---- transport
    /// Plugin hosts: call before process(). If hostPlaying, the sequencer follows ppq.
    void setHostTransport(bool hostPlaying, double bpm, double ppqPosition, int numerator);
    void clearHostTransport() { hostValid_ = false; }

    // ---- live input (keyboard / MIDI in): plays the track's sound engine and feeds "Accord clavier"
    void liveNoteOn(int track, float note, float velocity);
    void liveNoteOff(int track, float note);
    void allNotesOff();

    // ---- expression (audio thread, like the live notes)
    /// Per-note expression (MPE / poly aftertouch) for a note played on `track`.
    void liveExpression(int track, float note, float pressure, float timbre, float bend);
    /// A hand on the track's instrument (touch "BOW" pad): forwarded to Instrument::setLiveGesture.
    void liveGesture(int track, const Instrument::LiveGesture& g);
    /// Holds the current chord's tones on a track (re-voiced at every chord change), e.g. to bow them by hand.
    void setDrone(int track, bool on);
    bool drone(int track) const;
    /// Audio input (plugin side-chain) for the coming process() call: mono, host rate, numSamples samples.
    /// Engines that use it (Friction "Input" exciter) read it as an excitation. Valid for one process() call.
    void setExternalInput(const float* in, int numSamples) { extIn_ = numSamples > 0 ? in : nullptr; extN_ = numSamples; }

    // ---- modulation (S-4 style)
    void setModSlot(int lfo, int slot, int param, float amount);
    const ModSlot& modSlot(int lfo, int slot) const { return slots_[lfo][slot]; }
    /// Finds the slot of (lfo, param) or creates one; amount == 0 removes it. Returns slot or -1.
    int assignMod(int lfo, int param, float amount);
    float modAmount(int lfo, int param) const;
    float lfoValue(int lfo) const { return lfoOut_[lfo]; }
    const std::vector<int>& modulatedParams() const { return modulated_; }

    // ---- impulse responses (Espace rooms, Corps bodies): kImpulses in fx/ImpulseLibrary.h
    /// ANY thread except the audio thread (allocates, analyses). Decoded samples of kImpulses[slot]
    /// (R may be null for mono), at their own sample rate. Safe while the audio thread runs.
    bool setImpulse(int slot, const float* L, const float* R, int frames, double sampleRate) {
        return bank_.set(slot, L, R, frames, sampleRate,
                         slot >= 0 && slot < kNumImpulses ? kImpulses[slot].t60 : nullptr);
    }
    int impulsesLoaded() const { return bank_.loaded(); }
    /// Offline use (render tool, tests): completes the pending kernel builds at once.
    void finishImpulseBuilds();
    /// Latency of the Espace convolution, absorbed by its pre-delay when that is longer.
    int spaceLatency() const { return space_->latencySamples(); }

    // ---- actions
    /// Parameter changes (index, plain value) that turn `target` into a bass that follows `source`.
    std::vector<std::pair<int, float>> bassExtractionChanges(int source, int target) const;

    // ---- audio
    void process(float* outL, float* outR, int numSamples);
    const MidiOutEvent* midiOut(int& count) const { count = midiCount_; return midi_; }

    // ---- UI feedback
    struct TrackUi { int step, cycleLen; uint64_t pattern; float activity, lastNote, meter; };
    TrackUi trackUi(int t) const;
    int chordIndex() const { return uiChordIndex_; }
    int chordCount() const { return prog_.count; }
    std::string chordName(int i) const;
    double beatPosition() const { return beat_; }
    bool playing() const { return playing_; }
    float masterMeter() const { return masterMeter_; }

    /// One float frame for the interfaces (web worklet and plugin editor share this layout):
    ///  [0] chord index [1] chord count [2] beat [3] master meter [4..7] LFO values
    ///  [8 + t*8 .. ] per track: step, cycleLen, activity, meter, lastNote, pattern bits 0-23, 24-47, 48-63
    ///  [56] tape speed ratio [57] tape loop active [58] playing [59] tempo [60] drone tracks (bit mask)
    ///  [61] impulse responses loaded [62] Espace: 0 = no room yet, 1 = ready, 2 = (re)building
    ///  [64 .. 64+kUiScope) scope of `scopeTrack` (rising-edge triggered, post-fader mono)
    ///  [kUiNotesAt ..] last kUiNotes notes of `scopeTrack`: start, end (beats relative to now; end = 1e6 while held),
    ///  MIDI note, velocity
    static constexpr int kUiScope = 256, kUiNotes = 48, kUiNotesAt = 64 + kUiScope, kUiFrameSize = kUiNotesAt + kUiNotes * 4;
    void uiFrame(int scopeTrack, float* out) const;

    // ---- global param indices helpers
    int globalParam(int g) const { return globFirst_ + g; }
    int seqParam(int track, int local) const { return tracks_[(size_t)track].seqFirst + local; }
    int mixParam(int track, int local) const { return tracks_[(size_t)track].mixFirst + local; }
    int engineParamFirst(int track, int type) const { return tracks_[(size_t)track].engFirst[type]; }
    int lfoParamFirst(int lfo) const { return lfoFirst_[lfo]; }

    // HarmonyProvider
    void harmonyAt(double beat, HarmonyContext& out) override;
    int beatsPerBar() const override;

private:
    struct Track {
        SeqTrack seq;
        int seqFirst = 0, mixFirst = 0;
        int engFirst[kNumEngineTypes] = {0};
        std::unique_ptr<Instrument> inst[kNumEngineTypes];
        int os[kNumEngineTypes] = {1};
        int active = -1;
        Oversampler down[3][2];  // decimators for factors 1, 2, 4 (L, R)
        int lastFactor = 1;
        std::vector<float> hiL, hiR, outL, outR;
        SeqNoteEvent events[512];
        int numEvents = 0;
        int evCursor = 0;
        Smoother gainL, gainR;
        float meter = 0.f;
        // interface feedback
        static constexpr int kScope = 2048;
        std::vector<float> scope;  // ring of post-fader mono samples
        int scopePos = 0;
        struct NoteRec { double start, end; float note, vel; };
        static constexpr int kNoteRecs = 64;
        NoteRec notes[kNoteRecs];
        int noteHead = 0, noteCount = 0;
        // expression
        std::unique_ptr<Corps> corps;  // instrument body insert
        Instrument::LiveGesture gesture;
        bool gestureDirty = false;
        bool droneOn = false;
        float droneNotes[4] = {0.f, 0.f, 0.f, 0.f};
        int numDrone = 0;
        uint32_t harmonySent = 0;  // harmony version last given to the active instrument
    };
    void updateHarmony(const HarmonyContext& H);
    void updateDrones(const HarmonyContext& H);
    void recordNotes(Track& tr, double b0, double beatsPerSample);

    void buildLayout();
    void prepareInstruments();
    void updateModulation(double dtSeconds);
    void ensureProgression(uint32_t cycle);
    void renderTrack(Track& tr, int t, int start, int len);

    ImpulseBank bank_;  // before everything that reads it (destroyed last)
    ParamLayout layout_;
    std::vector<float> norm_, plain_;
    std::vector<int> modCount_;           // number of slots targeting each param
    std::vector<int> modulated_;          // params currently modulated
    std::vector<uint8_t> wasModulated_;
    bool modDirty_ = true;

    int globFirst_ = 0;
    int echoFirst_ = 0, reverbFirst_ = 0, spaceFirst_ = 0, masterFirst_ = 0;
    int lfoFirst_[kNumLfos] = {0};
    std::vector<Track> tracks_;

    std::unique_ptr<StereoEffect> echo_, reverb_, master_;
    std::unique_ptr<Espace> space_;
    std::vector<float> echoL_, echoR_, revL_, revR_, spaceL_, spaceR_, mixL_, mixR_;

    Lfo lfos_[kNumLfos];
    float lfoOut_[kNumLfos] = {0};
    ModSlot slots_[kNumLfos][kMaxModSlots];

    double sr_ = 48000.0;
    int maxBlock_ = 512;
    int quality_ = -1;
    bool prepared_ = false;

    // transport
    bool hostValid_ = false, hostPlaying_ = false;
    double hostBpm_ = 120.0, hostPpq_ = 0.0;
    int hostNum_ = 4;
    double beat_ = 0.0;
    bool playing_ = false;
    bool wasPlaying_ = false;
    double lastBlockEndBeat_ = 0.0;

    // harmony cache
    Progression prog_;
    uint32_t progCycle_ = 0xFFFFFFFFu;
    uint64_t progHash_ = 0;
    int uiChordIndex_ = 0;

    // current harmony, as absolute pitch classes, for Instrument::setHarmony
    int harmPcs_[6] = {0}, numHarmPcs_ = 0, harmScale_[8] = {0}, numHarmScale_ = 0;
    uint64_t harmHash_ = 0;
    uint32_t harmVersion_ = 1;
    uint32_t spaceHarmony_ = 0;  // harmony version last given to the Espace (sympathetic strings)
    // per-note expression queue
    struct ExprEv { int track; float note, pressure, timbre, bend; };
    ExprEv expr_[128];
    int numExpr_ = 0;
    const float* extIn_ = nullptr;  // audio input of the current process() call (setExternalInput)
    int extN_ = 0;

    // live keys
    struct LiveEv { int track; float note, vel; bool on; };
    LiveEv live_[64];
    int numLive_ = 0;
    float held_[16];
    int numHeld_ = 0;

    MidiOutEvent midi_[kMaxMidiOut];
    int midiCount_ = 0;
    float masterMeter_ = 0.f;
};

}  // namespace pnb
