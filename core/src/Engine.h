// Penombre — top-level engine: 6 algorithmic tracks, each with a sound engine, an optional instrument body
// ("Corps", convolution insert) and its voice effects (colour, chorus, reverberation: fx/voice/VoiceFx.h), sends
// to a tape echo, a Clouds-derived reverb and a convolution room ("Espace"), master bus, 4 assignable LFOs.
// Shared by the JUCE plugin and the web version.
//
// Threading: every public method must be called from the audio thread (or, before processing starts,
// from the thread that owns the engine), except setImpulse(), which any other thread may call at any time.
// Wrappers keep their own atomics and push values every block.
#pragma once

#include <array>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "Params.h"
#include "dsp/Oversampler.h"
#include "engines/Instrument.h"
#include "fx/Effect.h"
#include "midi/MidiOut.h"
#include "fx/Espace.h"
#include "fx/voice/VoiceFx.h"
#include "fx/ImpulseBank.h"
#include "mod/Modulation.h"
#include "seq/Harmony.h"
#include "seq/Sequencer.h"
#include "tuning/Tuning.h"

namespace pnb {

// The eight engine slots (docs/MOTEURS_V2.md). The order is the "Engine" choice of every track.
enum class EngineType : int { Piano = 0, Strings, Winds, Voices, Lames, Resonators, Electric, Analog, Count };
constexpr int kNumEngineTypes = (int)EngineType::Count;

struct Preset;
struct EngineDesc {
    const char* id;
    const char* name;
    void (*addParams)(ParamBuilder&);
    Instrument* (*create)();
    const std::vector<Preset>& (*presets)() = nullptr;  ///< factory presets (presets/Preset.h); nullptr: none
};
const EngineDesc& engineDesc(int type);  // EngineRegistry.cpp

/// Local indices of the per-track mixer parameters (then the track's MIDI output, docs/MIDI.md).
struct MixP {
    enum : int { Engine, Level, Pan, SendEcho, SendReverb, SendSpace, Body, BodyMix, BodySize,
                 Dest, Channel, Transpose, NoteLo, NoteHi, Count };
};
/// MixP::Dest choices.
enum class TrackDest : int { Internal = 0, Midi, Both };
/// Local indices of the global parameters.
struct GlobP {
    enum : int {
        Tempo, Play, Tonic, Scale, BeatsPerBar, ProgStyle, Changes, BarsPerChord, Variation, Mutation, KeyChord,
        Quality, EchoReturn, ReverbReturn, EchoToReverb, SpaceReturn, EchoToSpace,
        Tuning, TuningAmount, Anchor, Diapason, Mts,   // docs/TUNING.md
        MidiPitch, BendRange, MidiClock,               // docs/MIDI.md
        Count
    };
};
/// GlobP::Mts choices (plugin only: MTS-ESP client / master).
enum class MtsMode : int { Off = 0, Client, Master };

class Engine : public HarmonyProvider {
public:
    static constexpr int kControl = 32;  // control-rate block (host samples)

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
    /// MIDI produced by the last process() call (notes of the tracks sent to MIDI, clock), sorted by offset.
    const MidiOutEvent* midiOut(int& count) const { count = midiGen_.count(); return midiGen_.events(); }
    /// The MIDI receiver changed (new output device): MPE configuration and tunings are sent again.
    void midiResync() { midiResync_ = true; }

    // ---- tuning (docs/TUNING.md)
    /// Index of the "Importé (Scala)" entry of the Accordage parameter.
    static int importedTuningIndex() { return numBuiltinTunings(); }
    /// Parses Scala text (.scl, optional .kbm) and installs it as the imported tuning. False + message on error.
    bool importScala(const char* scl, int sclLen, const char* kbm, int kbmLen, char* err, int errLen);
    /// Installs an already parsed tuning (plugin: parsed on the message thread).
    void setImportedTuning(const Tuning& t);
    void clearImportedTuning();
    bool hasImportedTuning() const { return hasImported_; }
    const Tuning& importedTuning() const { return imported_; }
    /// The tuning in use (built-in, imported, or 12-TET).
    const Tuning& activeTuning() const;
    const TuningMap& tuningMap() const { return tmap_; }
    /// Incremented whenever the key -> pitch mapping or the mode changes.
    uint32_t tuningVersion() const { return tunVersion_; }
    /// Pitch (fractional MIDI note) of a key with the active tuning.
    float keyPitch(float key) const { return tmap_.pitch(key); }
    /// MTS-ESP client: pitch of MIDI notes 0..127 given by a master (nullptr = none). Used only while the
    /// Accordage parameter is 12-TET (a local tuning overrides MTS-ESP). The array must stay valid.
    void setExternalTuning(const float* pitches128) { extTable_ = pitches128; }
    bool externalTuningActive() const { return tmap_.ext != nullptr; }

    // ---- UI feedback
    struct TrackUi { int step, cycleLen; uint64_t pattern; float activity, lastNote, meter; };
    TrackUi trackUi(int t) const;
    int chordIndex() const { return uiChordIndex_; }
    int chordCount() const { return prog_.prog.count; }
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

    /// What a track is about to play: its real generator, run silently over the bars being played now. Computed a few
    /// steps per audio block, again whenever a setting or the bars change (docs/UI_BRIDGE.md, message `preview`).
    ///  [0] track (kNumTracks = the chords of the progression) [1] first beat [2] length in beats [3] number of notes
    ///  [4 + k*4 ..] start and length in beats (start relative to the first beat), pitch (tuned MIDI note), velocity.
    ///  Chords: one note per chord tone folded into one period; velocity 1 = root, 0.6 = the others, +2 = a mutated chord.
    static constexpr int kPreviewNotes = 320, kPreviewSize = 4 + 4 * kPreviewNotes;
    /// Track to preview (0..kNumTracks-1), kNumTracks for the chords, -1 for none.
    void setPreviewTrack(int t) { pvTrack_ = t >= 0 && t <= kNumTracks ? t : -1; pvHash_ = 0; }
    /// Incremented each time a new preview is complete.
    uint32_t previewSerial() const { return pvSerial_; }
    const float* preview() const { return pvOut_.data(); }
    int previewFloats() const { return 4 + 4 * (int)pvOut_[3]; }

    // ---- global param indices helpers
    int globalParam(int g) const { return globFirst_ + g; }
    int seqParam(int track, int local) const { return tracks_[(size_t)track].seqFirst + local; }
    int mixParam(int track, int local) const { return tracks_[(size_t)track].mixFirst + local; }
    int engineParamFirst(int track, int type) const { return tracks_[(size_t)track].engFirst[type]; }
    /// One past the last parameter of engine `type` on `track` (its macros included).
    int engineParamEnd(int track, int type) const {
        const Track& tr = tracks_[(size_t)track];
        return type + 1 < kNumEngineTypes ? tr.engFirst[type + 1] : tr.vfxFirst;
    }
    /// Voice effects of a track (VfxP local indices).
    int vfxParam(int track, int local) const { return tracks_[(size_t)track].vfxFirst + local; }

    // ---- factory presets (presets/Preset.h, presets/PresetApply.h)
    /// Applies preset `preset` of engine `engine` on `track` (engine selection, defaults of the engine and of the
    /// voice effects, then the preset's values). False if there is no such preset.
    bool applyPreset(int track, int engine, int preset);
    /// Sets plain values (index, plain) as setParamNorm would.
    void applyPlainChanges(const std::vector<std::pair<int, float>>& changes);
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
        struct NoteRec { double start, end; float note, vel, key; };
        static constexpr int kNoteRecs = 64;
        NoteRec notes[kNoteRecs];
        int noteHead = 0, noteCount = 0;
        // expression
        std::unique_ptr<Corps> corps;  // instrument body insert
        std::unique_ptr<VoiceFx> vfx;  // colour -> chorus -> reverberation
        int vfxFirst = 0;
        uint32_t vfxHarmony = 0;       // harmony version last given to the voice effects (Halo)
        Instrument::LiveGesture gesture;
        bool gestureDirty = false;
        bool droneOn = false;
        float droneNotes[4] = {0.f, 0.f, 0.f, 0.f};
        int numDrone = 0;
        uint32_t harmonySent = 0;  // harmony version last given to the active instrument
        // keys sounding on the instrument and the pitch they started with (note-offs and expression match it)
        struct Sounding { float key, pitch; };
        static constexpr int kSounding = 64;
        Sounding sounding[kSounding];
        int numSounding = 0;
        // MIDI output settings the sounding MIDI notes were started with
        int midiDest = 0, midiChan = 0, midiTransp = 0, midiLo = 0, midiHi = 127;
    };
    float startPitch(Track& tr, float key);
    float endPitch(Track& tr, float key);
    float soundingPitch(const Track& tr, float key) const;
    void updateTuning();
    void midiTracks(int n, bool play, bool started, bool stopped, double b0, double samplesPerBeat);
    void updateHarmony(const HarmonyContext& H);
    void updateDrones(const HarmonyContext& H);
    void recordNotes(Track& tr, double b0, double beatsPerSample);

    void buildLayout();
    void prepareInstruments();
    void updateModulation(double dtSeconds);
    struct ProgCache { Progression prog; uint32_t cycle = 0xFFFFFFFFu; uint64_t hash = 0; };
    void ensureProgression(const float* G, uint32_t cycle, ProgCache& pc) const;
    void harmonyFor(const float* G, int bpb, double beat, ProgCache& pc, HarmonyContext& out) const;
    void updatePreview(int n, double bpm);
    void previewChords();
    void renderTrack(Track& tr, int t, int start, int len);

    ImpulseBank bank_;  // before everything that reads it (destroyed last)
    ParamLayout layout_;
    std::vector<float> norm_, plain_;
    std::vector<int> modCount_;           // number of slots targeting each param
    // macros (engines/Macros.cpp): normalised offsets they add to their target parameters
    void updateMacros();
    std::vector<float> macroOff_;
    std::vector<uint8_t> macroFlag_, macroMark_;  // flag: 1 macro, 2 target
    std::vector<int> macroTouched_, macroPrev_;
    std::array<std::array<std::vector<int>, kNumEngineTypes>, kNumTracks> macroRoutesOf_;
    int macroEngine_[kNumTracks];
    bool macroDirty_ = true, macroModulated_ = false;
    // scope of the previous UI frame (uiFrame aligns the next window on it)
    mutable std::array<float, kUiScope> scopePrev_{};
    mutable int scopePrevTrack_ = -1;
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
    ProgCache prog_;
    int uiChordIndex_ = 0;

    // preview: silent copies of the pattern generators
    struct PreviewRun : HarmonyProvider {
        const Engine* eng = nullptr;
        SeqTrack seq[kNumTracks];
        float P[kNumTracks][SeqP::Count];
        float G[GlobP::Count];
        ProgCache prog;
        SeqTrack::Tap tap[kPreviewNotes];
        uint32_t mask = 0;           // tracks to run (the previewed one and those its bass follows)
        int track = -1, bpb = 4;
        double pos = 0.0, from = 0.0, span = 0.0, stepBeats = 0.5;
        bool running = false, first = false;
        void harmonyAt(double beat, HarmonyContext& out) override { eng->harmonyFor(G, bpb, beat, prog, out); }
        int beatsPerBar() const override { return bpb; }
    };
    std::unique_ptr<PreviewRun> pv_;
    int pvTrack_ = -1;
    uint64_t pvHash_ = 0;
    uint32_t pvSerial_ = 0;
    std::array<float, kPreviewSize> pvOut_{};

    // current harmony, as pitches, for Instrument::setHarmonyPitches
    float harmPitch_[6] = {0}, harmScalePitch_[kMaxModeSize] = {0}, harmPeriod_ = 12.f;
    int numHarmPcs_ = 0, numHarmScale_ = 0;
    uint64_t harmHash_ = 0;
    uint32_t harmVersion_ = 1;
    uint32_t spaceHarmony_ = 0;  // harmony version last given to the Espace (sympathetic strings)
    // per-note expression queue
    struct ExprEv { int track; float note, pressure, timbre, bend; };
    ExprEv expr_[128];
    int numExpr_ = 0;

    // live keys
    struct LiveEv { int track; float note, vel; bool on; };
    LiveEv live_[64];
    int numLive_ = 0;
    float held_[16];
    int numHeld_ = 0;
    struct LiveMap { int track; float note, key; };  // input note -> key (Scala .kbm), for the note-off
    LiveMap liveMap_[64];
    int numLiveMap_ = 0;

    // tuning
    Tuning imported_;
    bool hasImported_ = false;
    uint32_t importSerial_ = 0;
    TuningMap tmap_;
    uint64_t tunHash_ = 0;
    uint32_t tunVersion_ = 1;
    const float* extTable_ = nullptr;

    // MIDI output
    MidiOutGen midiGen_;
    bool midiResync_ = false, midiPanic_ = false, midiSplit_ = false;
    bool clockOn_ = false, clockRunning_ = false;
    long long nextTick_ = 0;
    float masterMeter_ = 0.f;
};

}  // namespace pnb
