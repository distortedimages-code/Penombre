// Penombre — JUCE audio processor wrapping pnb::Engine.
#include "PluginProcessor.h"

#include <cstring>

#include "PenombreIr.h"
#include "PluginEditor.h"
#include "Scenes.h"
#include "presets/PresetApply.h"
#include "UiJson.h"
#include "WebEditor.h"
#include "libMTSClient.h"  // third_party/mts-esp (0BSD)
#include "libMTSMaster.h"

namespace {
juce::String utf8(const std::string& s) { return juce::String::fromUTF8(s.c_str()); }
}

PenombreProcessor::PenombreProcessor()
    : juce::AudioProcessor(BusesProperties()
                               .withInput("Input", juce::AudioChannelSet::stereo(), false)  // side-chain (Friction "Input" exciter)
                               .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts_(*this, nullptr, "PENOMBRE", createLayout()) {
    const auto& L = engine_.layout();
    params_.resize((size_t)L.size());
    raw_.resize((size_t)L.size());
    lastPlain_.assign((size_t)L.size(), std::numeric_limits<float>::quiet_NaN());
    for (int i = 0; i < L.size(); ++i) {
        params_[(size_t)i] = apvts_.getParameter(utf8(L.def(i).id));
        raw_[(size_t)i] = apvts_.getRawParameterValue(utf8(L.def(i).id));
    }
    modNorm_.reset(new std::atomic<float>[(size_t)L.size()]);
    for (int i = 0; i < L.size(); ++i) modNorm_[(size_t)i].store(0.f);
    modFlag_.assign((size_t)L.size(), 0);
    for (int c = 0; c <= 16; ++c) { chNote_[c] = -1; chPressure_[c] = 0.f; chTimbre_[c] = 0.5f; chBend_[c] = 0.f; }
    for (int k = 0; k < pnb::kNumLfos; ++k) {
        lfoValues[k].store(0.f);
        for (int s = 0; s < pnb::kMaxModSlots; ++s) {
            modParam_[(size_t)k][(size_t)s].store(-1);
            modAmt_[(size_t)k][(size_t)s].store(0.f);
            pushedParam_[(size_t)k][(size_t)s] = -1;
            pushedAmt_[(size_t)k][(size_t)s] = 0.f;
        }
    }
    for (auto& w : uiWatch_) w.store(-1);
    for (int k = 0; k < 128; ++k) keyPitch_[(size_t)k].store((float)k);
    mtsClient_ = MTS_RegisterClient();  // follows an MTS-ESP master when one is present (Accordage 12-TET)
    if (juce::MessageManager::getInstanceWithoutCreating() != nullptr) {
        mtsTimer_.reset(new MtsTimer(*this));
        mtsTimer_->startTimerHz(10);
    }
    applyScene(0);  // a new instance opens on the first scene, with its presets (a session then restores its own state)
    // the default room first (read here, before the audio thread can run), then the other IRs
    const int firstRoom = (int)engine_.paramPlain(engine_.paramIndex("fx.space.ir"));
    irLoader_ = std::thread([this, firstRoom] { loadImpulses(firstRoom); });
}

PenombreProcessor::~PenombreProcessor() {
    irAbort_.store(true);
    if (irLoader_.joinable()) irLoader_.join();
    if (mtsTimer_) mtsTimer_->stopTimer();
    if (mtsMaster_) MTS_DeregisterMaster();
    if (mtsClient_) MTS_DeregisterClient(mtsClient_);
}

void PenombreProcessor::loadImpulses(int first) {
    juce::FlacAudioFormat flac;
    for (int k = -1; k < pnb::kNumImpulses && !irAbort_.load(); ++k) {
        const int slot = k < 0 ? first : k;
        if (k >= 0 && slot == first) continue;
        const char* file = pnb::kImpulses[slot].file;
        for (int r = 0; r < PenombreIr::namedResourceListSize; ++r) {
            if (std::strcmp(PenombreIr::originalFilenames[r], file) != 0) continue;
            int size = 0;
            const char* data = PenombreIr::getNamedResource(PenombreIr::namedResourceList[r], size);
            if (!data || size <= 0) break;
            std::unique_ptr<juce::AudioFormatReader> reader(
                flac.createReaderFor(new juce::MemoryInputStream(data, (size_t)size, false), true));
            if (!reader || reader->lengthInSamples <= 0) break;
            const int n = (int)reader->lengthInSamples;
            juce::AudioBuffer<float> buf((int)juce::jmax(1u, reader->numChannels), n);
            reader->read(&buf, 0, n, 0, true, true);
            engine_.setImpulse(slot, buf.getReadPointer(0), buf.getNumChannels() > 1 ? buf.getReadPointer(1) : nullptr, n,
                               reader->sampleRate);
            break;
        }
    }
}

juce::AudioProcessorValueTreeState::ParameterLayout PenombreProcessor::createLayout() {
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    const auto& L = engine_.layout();
    for (int i = 0; i < L.size(); ++i) {
        const pnb::ParamDef& d = L.def(i);
        const juce::ParameterID id(utf8(d.id), 1);
        juce::String name = utf8(d.page) + " " + utf8(d.section) + " " + utf8(d.name);
        if (d.page == "GLOBAL" || d.page == "FX" || d.page == "MOD") name = utf8(d.section) + " " + utf8(d.name);
        switch (d.type) {
            case pnb::ParamType::Float: {
                juce::NormalisableRange<float> r(d.min, d.max, 0.f, d.skew);
                auto attrs = juce::AudioParameterFloatAttributes().withLabel(utf8(d.unit));
                layout.add(std::make_unique<juce::AudioParameterFloat>(id, name, r, d.def, attrs));
            } break;
            case pnb::ParamType::Int:
                layout.add(std::make_unique<juce::AudioParameterInt>(id, name, (int)d.min, (int)d.max, (int)d.def,
                                                                     juce::AudioParameterIntAttributes().withLabel(utf8(d.unit))));
                break;
            case pnb::ParamType::Choice: {
                juce::StringArray choices;
                for (const auto& c : d.choices) choices.add(utf8(c));
                layout.add(std::make_unique<juce::AudioParameterChoice>(id, name, choices, (int)d.def));
            } break;
            case pnb::ParamType::Bool:
                layout.add(std::make_unique<juce::AudioParameterBool>(id, name, d.def > 0.5f));
                break;
        }
    }
    return layout;
}

bool PenombreProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo()) return false;
    const auto in = layouts.getMainInputChannelSet();  // optional audio input: off, mono or stereo
    return in.isDisabled() || in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
}

void PenombreProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    pushParams();
    engine_.prepare(sampleRate, std::max(64, samplesPerBlock));
    scratch_.setSize(2, std::max(64, samplesPerBlock));
    sideIn_.setSize(1, std::max(64, samplesPerBlock));
    uiFrameInterval_ = std::max(1, (int)(sampleRate / 60.0));
    uiFrameCountdown_ = 0;
}

float PenombreProcessor::plainValue(int index) const { return raw_[(size_t)index]->load(); }

void PenombreProcessor::setPlainValue(int index, float plain) {
    if (auto* p = params_[(size_t)index]) p->setValueNotifyingHost(p->convertTo0to1(plain));
}

void PenombreProcessor::pushParams() {
    const auto& L = engine_.layout();
    for (int i = 0; i < L.size(); ++i) {
        const float v = raw_[(size_t)i]->load(std::memory_order_relaxed);
        if (v != lastPlain_[(size_t)i]) {
            lastPlain_[(size_t)i] = v;
            engine_.setParamNorm(i, L.toNorm(i, v));
        }
    }
}

void PenombreProcessor::pushModSlots() {
    for (int k = 0; k < pnb::kNumLfos; ++k)
        for (int s = 0; s < pnb::kMaxModSlots; ++s) {
            const int p = modParam_[(size_t)k][(size_t)s].load(std::memory_order_relaxed);
            const float a = modAmt_[(size_t)k][(size_t)s].load(std::memory_order_relaxed);
            if (p != pushedParam_[(size_t)k][(size_t)s] || a != pushedAmt_[(size_t)k][(size_t)s]) {
                pushedParam_[(size_t)k][(size_t)s] = p;
                pushedAmt_[(size_t)k][(size_t)s] = a;
                engine_.setModSlot(k, s, p, a);
            }
        }
}

float PenombreProcessor::getModAmount(int lfo, int param) const {
    for (int s = 0; s < pnb::kMaxModSlots; ++s)
        if (modParam_[(size_t)lfo][(size_t)s].load() == param) return modAmt_[(size_t)lfo][(size_t)s].load();
    return 0.f;
}

void PenombreProcessor::setModAmount(int lfo, int param, float amount) {
    if (lfo < 0 || lfo >= pnb::kNumLfos || param < 0 || param >= layout().size()) return;
    if (!layout().def(param).modulatable) return;
    amount = juce::jlimit(-1.f, 1.f, amount);
    int freeSlot = -1;
    for (int s = 0; s < pnb::kMaxModSlots; ++s) {
        const int p = modParam_[(size_t)lfo][(size_t)s].load();
        if (p == param) {
            if (std::abs(amount) < 1e-3f) { modParam_[(size_t)lfo][(size_t)s].store(-1); modAmt_[(size_t)lfo][(size_t)s].store(0.f); }
            else modAmt_[(size_t)lfo][(size_t)s].store(amount);
            return;
        }
        if (p < 0 && freeSlot < 0) freeSlot = s;
    }
    if (freeSlot >= 0 && std::abs(amount) >= 1e-3f) {
        modAmt_[(size_t)lfo][(size_t)freeSlot].store(amount);
        modParam_[(size_t)lfo][(size_t)freeSlot].store(param);
    }
}

bool PenombreProcessor::isModulated(int param) const {
    for (int k = 0; k < pnb::kNumLfos; ++k)
        for (int s = 0; s < pnb::kMaxModSlots; ++s)
            if (modParam_[(size_t)k][(size_t)s].load(std::memory_order_relaxed) == param) return true;
    return false;
}

juce::StringArray PenombreProcessor::getChordNames() const {
    char names[pnb::kMaxChanges][32];
    int count = 0;
    {
        const juce::SpinLock::ScopedLockType lock(chordLock_);
        count = numChordNames_;
        std::memcpy(names, chordNames_, sizeof names);
    }
    juce::StringArray out;
    for (int i = 0; i < count; ++i) out.add(juce::String::fromUTF8(names[i]));
    return out;
}

void PenombreProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    pushParams();
    pushModSlots();
    applyPendingTuning();
    if (midiResyncRequest_.exchange(false)) engine_.midiResync();
    {   // MTS-ESP client: a master's tuning replaces 12-TET (a local Accordage wins)
        const int mode = (int)engine_.paramPlain(engine_.globalParam(pnb::GlobP::Mts));
        const int idx = (int)engine_.paramPlain(engine_.globalParam(pnb::GlobP::Tuning));
        bool follow = false;
        if (mtsClient_ != nullptr && mode == (int)pnb::MtsMode::Client && idx == 0 && MTS_HasMaster(mtsClient_)) {
            for (int k = 0; k < 128; ++k) {
                const double f = MTS_NoteToFrequency(mtsClient_, (char)k, -1);
                mtsTable_[k] = f > 0.0 ? (float)(69.0 + 12.0 * std::log2(f / 440.0)) : (float)k;
            }
            follow = true;
        }
        engine_.setExternalTuning(follow ? mtsTable_ : nullptr);
        mtsFollow_.store(follow, std::memory_order_relaxed);
    }

    // transport
    if (auto* ph = getPlayHead()) {
        if (auto pos = ph->getPosition()) {
            const bool playing = pos->getIsPlaying();
            const double bpm = pos->getBpm().orFallback(120.0);
            const double ppq = pos->getPpqPosition().orFallback(0.0);
            const int num = pos->getTimeSignature() ? pos->getTimeSignature()->numerator : 4;
            engine_.setHostTransport(playing, bpm, ppq, num);
        } else {
            engine_.clearHostTransport();
        }
    } else {
        engine_.clearHostTransport();
    }

    // web interface keyboard (track given by the interface)
    liveFifo_.read(liveFifo_.getNumReady()).forEach([this](int i) {
        const LiveNote& e = liveNotes_[(size_t)i];
        switch (e.kind) {
            case 1: engine_.liveExpression(e.track, e.note, e.a, e.b, e.c); break;
            case 2: {
                pnb::Instrument::LiveGesture g;
                g.active = e.on; g.speed = e.a; g.position = e.b; g.pressure = e.c;
                engine_.liveGesture(e.track, g);
                break;
            }
            case 3: engine_.setDrone(e.track, e.on); break;
            default:
                if (e.track < 0) engine_.allNotesOff();
                else if (e.on) engine_.liveNoteOn(e.track, e.note, e.velocity);
                else engine_.liveNoteOff(e.track, e.note);
                break;
        }
    });

    // MIDI in (host + on-screen keyboard) -> live notes on the selected track
    keyboardState.processNextMidiBuffer(midi, 0, n, true);
    const int sel = selectedTrack.load();
    // MPE (lower zone: channel 1 = master, 2..16 = one note each) and plain MIDI with poly aftertouch.
    // Member channels bend +-48 semitones (MPE default), the master channel +-2 on every note of channel 1.
    for (const auto meta : midi) {
        const auto m = meta.getMessage();
        const int ch = juce::jlimit(1, 16, m.getChannel());
        auto express = [&](int c) {
            if (chNote_[c] >= 0) engine_.liveExpression(sel, (float)chNote_[c], chPressure_[c], chTimbre_[c], chBend_[c]);
        };
        if (m.isNoteOn()) {
            engine_.liveNoteOn(sel, (float)m.getNoteNumber(), m.getFloatVelocity());
            chNote_[ch] = m.getNoteNumber();
        } else if (m.isNoteOff()) {
            engine_.liveNoteOff(sel, (float)m.getNoteNumber());
            if (chNote_[ch] == m.getNoteNumber()) { chNote_[ch] = -1; chPressure_[ch] = 0.f; }
        } else if (m.isChannelPressure()) {
            chPressure_[ch] = (float)m.getChannelPressureValue() / 127.f;
            express(ch);
        } else if (m.isAftertouch()) {
            engine_.liveExpression(sel, (float)m.getNoteNumber(), (float)m.getAfterTouchValue() / 127.f, chTimbre_[ch], chBend_[ch]);
        } else if (m.isPitchWheel()) {
            const float v = (float)(m.getPitchWheelValue() - 8192) / 8192.f;
            chBend_[ch] = v * (ch == 1 ? 2.f : 48.f);
            express(ch);
        } else if (m.isController() && m.getControllerNumber() == 74) {
            chTimbre_[ch] = (float)m.getControllerValue() / 127.f;
            express(ch);
        } else if (m.isAllNotesOff() || m.isAllSoundOff()) {
            engine_.allNotesOff();
            for (int c = 0; c <= 16; ++c) chNote_[c] = -1;
        }
    }
    midi.clear();

    // audio input (side-chain): mono mix, read before the output overwrites the shared channels
    const int numIn = getTotalNumInputChannels();
    if (numIn > 0 && n <= sideIn_.getNumSamples()) {
        float* side = sideIn_.getWritePointer(0);
        std::memcpy(side, buffer.getReadPointer(0), sizeof(float) * (size_t)n);
        for (int c = 1; c < numIn; ++c) {
            const float* src = buffer.getReadPointer(c);
            for (int i = 0; i < n; ++i) side[i] += src[i];
        }
        if (numIn > 1) juce::FloatVectorOperations::multiply(side, 1.f / (float)numIn, n);
        engine_.setExternalInput(side, n);
    }

    float* L = buffer.getWritePointer(0);
    float* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : scratch_.getWritePointer(1);
    engine_.process(L, R, n);
    for (int c = 2; c < buffer.getNumChannels(); ++c) buffer.clear(c, 0, n);

    // MIDI out: the tracks sent to MIDI (channel, MPE / MTS tuning), clock (docs/MIDI.md)
    int count = 0;
    const pnb::MidiOutEvent* ev = engine_.midiOut(count);
    for (int i = 0; i < count; ++i) midi.addEvent(ev[i].data, ev[i].len, juce::jlimit(0, std::max(0, n - 1), ev[i].offset));
    // tuned pitch of keys 0..127 for the MTS-ESP master (message thread)
    if (engine_.tuningVersion() != publishedTuning_) {
        publishedTuning_ = engine_.tuningVersion();
        for (int k = 0; k < 128; ++k) keyPitch_[(size_t)k].store(engine_.keyPitch((float)k), std::memory_order_relaxed);
        keyPitchSerial_.fetch_add(1);
        engineTuningVersion_.store(publishedTuning_);
    }

    // UI snapshot
    for (int t = 0; t < pnb::kNumTracks; ++t) {
        const auto ui = engine_.trackUi(t);
        trackSnap[t].step.store(ui.step);
        trackSnap[t].cycleLen.store(ui.cycleLen);
        trackSnap[t].pattern.store(ui.pattern);
        trackSnap[t].activity.store(ui.activity);
        trackSnap[t].meter.store(ui.meter);
        trackSnap[t].lastNote.store(ui.lastNote);
    }
    for (int k = 0; k < pnb::kNumLfos; ++k) lfoValues[k].store(engine_.lfoValue(k));
    for (int p : engine_.modulatedParams()) modNorm_[(size_t)p].store(engine_.paramModulatedNorm(p), std::memory_order_relaxed);
    const int numParams = engine_.layout().size();
    for (int k = 0, nw = numUiWatch_.load(std::memory_order_acquire); k < nw; ++k) {
        const int p = uiWatch_[(size_t)k].load(std::memory_order_relaxed);
        if (p >= 0 && p < numParams) modNorm_[(size_t)p].store(engine_.paramModulatedNorm(p), std::memory_order_relaxed);
    }
    masterMeter.store(engine_.masterMeter());
    beatPos.store(engine_.beatPosition());
    chordIndex.store(engine_.chordIndex());
    chordCount.store(engine_.chordCount());
    uint64_t h = (uint64_t)engine_.chordCount();
    for (int g : {pnb::GlobP::ProgStyle, pnb::GlobP::Changes, pnb::GlobP::Variation, pnb::GlobP::Tonic, pnb::GlobP::Scale})
        h = h * 1315423911ull + (uint64_t)engine_.paramPlain(engine_.globalParam(g));
    h = h * 31 + (uint64_t)(engine_.beatPosition() / 64.0);  // refresh periodically (mutations)
    if (h != chordNamesHash_) {
        const juce::SpinLock::ScopedTryLockType lock(chordLock_);
        if (lock.isLocked()) {
            chordNamesHash_ = h;
            numChordNames_ = std::min(engine_.chordCount(), pnb::kMaxChanges);
            for (int i = 0; i < numChordNames_; ++i) {
                const std::string name = engine_.chordName(i);  // short: fits the small-string buffer
                const size_t len = std::min(name.size(), sizeof chordNames_[i] - 1);
                std::memcpy(chordNames_[i], name.data(), len);
                chordNames_[i][len] = 0;
            }
        }
    }

    // web interface frame (~60 Hz while an interface is open)
    if (uiFrameConsumers_.load(std::memory_order_relaxed) > 0) {
        uiFrameCountdown_ -= n;
        if (uiFrameCountdown_ <= 0) {
            engine_.uiFrame(scopeTrack.load(std::memory_order_relaxed), uiFrameWork_.data());
            const juce::SpinLock::ScopedTryLockType lock(uiFrameLock_);
            if (lock.isLocked()) {
                uiFrame_ = uiFrameWork_;
                ++uiFrameSerial_;
                uiFrameCountdown_ = uiFrameInterval_;
            }
        }
    }
}

bool PenombreProcessor::copyUiFrame(float* dest, uint32_t& serial) const {
    const juce::SpinLock::ScopedLockType lock(uiFrameLock_);
    if (uiFrameSerial_ == serial) return false;
    std::copy(uiFrame_.begin(), uiFrame_.end(), dest);
    serial = uiFrameSerial_;
    return true;
}

void PenombreProcessor::queueLive(const LiveNote& e) {
    const juce::SpinLock::ScopedLockType lock(liveWriteLock_);
    liveFifo_.write(1).forEach([&](int i) { liveNotes_[(size_t)i] = e; });
}
void PenombreProcessor::queueLiveNote(int track, float note, float velocity, bool on) {
    LiveNote e; e.track = track; e.note = note; e.velocity = velocity; e.on = on; e.kind = 0;
    queueLive(e);
}
void PenombreProcessor::queueExpression(int track, float note, float pressure, float timbre, float bend) {
    LiveNote e; e.track = track; e.note = note; e.velocity = 0.f; e.on = true; e.kind = 1; e.a = pressure; e.b = timbre; e.c = bend;
    queueLive(e);
}
void PenombreProcessor::queueGesture(int track, bool active, float speed, float position, float pressure) {
    LiveNote e; e.track = track; e.note = 0.f; e.velocity = 0.f; e.on = active; e.kind = 2; e.a = speed; e.b = position; e.c = pressure;
    queueLive(e);
}
void PenombreProcessor::queueDrone(int track, bool on) {
    LiveNote e; e.track = track; e.note = 0.f; e.velocity = 0.f; e.on = on; e.kind = 3;
    queueLive(e);
}

void PenombreProcessor::setUiWatch(const std::vector<int>& params) {
    const int count = std::min((int)params.size(), kMaxUiWatch);
    numUiWatch_.store(0, std::memory_order_release);
    for (int k = 0; k < count; ++k) {
        const int p = params[(size_t)k];
        uiWatch_[(size_t)k].store(p, std::memory_order_relaxed);
        // seed until the next block: a parameter without modulation reads its own value
        if (p >= 0 && p < layout().size() && !isModulated(p))
            modNorm_[(size_t)p].store(params_[(size_t)p]->getValue(), std::memory_order_relaxed);
    }
    numUiWatch_.store(count, std::memory_order_release);
}

std::string PenombreProcessor::layoutJson() const { return pnb::layoutJson(engine_); }

std::string PenombreProcessor::bassChangesJson(int source, int target) const {
    // only reads the per-track parameter offsets, which are fixed at construction
    if (source == target || source < 0 || target < 0 || source >= pnb::kNumTracks || target >= pnb::kNumTracks) return "[]";
    return pnb::changesJson(engine_.bassExtractionChanges(source, target));
}

void PenombreProcessor::extractBass(int source, int target) {
    if (source == target) return;
    for (const auto& c : engine_.bassExtractionChanges(source, target)) setPlainValue(c.first, c.second);
}

void PenombreProcessor::clearModulation() {
    for (int k = 0; k < pnb::kNumLfos; ++k)
        for (int s = 0; s < pnb::kMaxModSlots; ++s) { modParam_[(size_t)k][(size_t)s].store(-1); modAmt_[(size_t)k][(size_t)s].store(0.f); }
}

std::vector<PenombreProcessor::ModAssignment> PenombreProcessor::modAssignments() const {
    std::vector<ModAssignment> out;
    for (int k = 0; k < pnb::kNumLfos; ++k)
        for (int s = 0; s < pnb::kMaxModSlots; ++s) {
            const int p = modParam_[(size_t)k][(size_t)s].load();
            if (p >= 0) out.push_back({k, p, modAmt_[(size_t)k][(size_t)s].load()});
        }
    return out;
}

void PenombreProcessor::applyScene(int sceneIndex) {
    const auto& L = engine_.layout();
    if (sceneIndex < 0 || sceneIndex >= pnb::numScenes()) return;
    // every scene starts from the defaults
    for (int i = 0; i < L.size(); ++i)
        if (L.def(i).id != "g.play") setPlainValue(i, L.def(i).def);
    clearModulation();
    const pnb::Scene& sc = pnb::scene(sceneIndex);
    // the engine presets the scene names, then its own values (presets/PresetApply.h)
    for (const auto& kv : pnb::sceneChanges(engine_, sc)) setPlainValue(kv.first, kv.second);
    juce::Array<juce::var> names;
    for (int t = 0; t < pnb::kNumTracks; ++t) names.add(juce::var());
    for (const auto& sp : pnb::scenePresets(sc)) {
        auto* o = new juce::DynamicObject();
        o->setProperty("e", juce::String::fromUTF8(pnb::engineDesc(sp.second.first).id));
        o->setProperty("p", juce::String::fromUTF8(pnb::presetOf(sp.second.first, sp.second.second)->name));
        names.set(sp.first, juce::var(o));
    }
    setUiPresets(juce::JSON::toString(juce::var(names), true));
    stateSerial.fetch_add(1);  // the interface reloads the state (values and presets)
    for (const auto& m : sc.mods) {
        const int i = L.indexOf(m.paramId);
        if (i >= 0) setModAmount(m.lfo, i, m.amount);
    }
}

void PenombreProcessor::getStateInformation(juce::MemoryBlock& destData) {
    auto st = apvts_.copyState();
    std::unique_ptr<juce::XmlElement> xml(st.createXml());
    auto* mods = xml->createNewChildElement("MODULATION");
    for (int k = 0; k < pnb::kNumLfos; ++k)
        for (int s = 0; s < pnb::kMaxModSlots; ++s) {
            const int p = modParam_[(size_t)k][(size_t)s].load();
            if (p < 0) continue;
            auto* e = mods->createNewChildElement("SLOT");
            e->setAttribute("lfo", k);
            e->setAttribute("param", juce::String::fromUTF8(layout().def(p).id.c_str()));
            e->setAttribute("amount", (double)modAmt_[(size_t)k][(size_t)s].load());
        }
    xml->setAttribute("selectedTrack", selectedTrack.load());
    if (uiPresets().isNotEmpty()) xml->setAttribute("uiPresets", uiPresets());  // the preset of each track
    if (hasImported_) {  // the imported Scala scale travels with the session
        auto* t = xml->createNewChildElement("TUNING");
        t->setAttribute("name", importedName_);
        t->setAttribute("scl", importedScl_);
        if (importedKbm_.isNotEmpty()) t->setAttribute("kbm", importedKbm_);
    }
    copyXmlToBinary(*xml, destData);
}

void PenombreProcessor::setStateInformation(const void* data, int sizeInBytes) {
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
    if (!xml) return;
    clearModulation();
    if (auto* mods = xml->getChildByName("MODULATION")) {
        for (auto* e : mods->getChildIterator()) {
            const int idx = layout().indexOf(e->getStringAttribute("param").toStdString());
            setModAmount(e->getIntAttribute("lfo"), idx, (float)e->getDoubleAttribute("amount"));
        }
        xml->removeChildElement(mods, true);
    }
    selectedTrack.store(juce::jlimit(0, pnb::kNumTracks - 1, xml->getIntAttribute("selectedTrack", 0)));
    setUiPresets(xml->getStringAttribute("uiPresets"));
    xml->removeAttribute("uiPresets");
    if (auto* t = xml->getChildByName("TUNING")) {
        importScala(t->getStringAttribute("scl"), t->getStringAttribute("kbm"), t->getStringAttribute("name"), false);
        xml->removeChildElement(t, true);
    } else if (hasImported_) {
        clearImportedTuning();
    }
    if (xml->hasTagName(apvts_.state.getType())) apvts_.replaceState(juce::ValueTree::fromXml(*xml));
    stateSerial.fetch_add(1);
}

// ------------------------------------------------------------------------------------------------ tuning
void PenombreProcessor::applyPendingTuning() {
    const juce::SpinLock::ScopedTryLockType lock(pendingLock_);
    if (!lock.isLocked() || pendingState_ == 0) return;
    if (pendingState_ == 1) engine_.setImportedTuning(pending_);
    else engine_.clearImportedTuning();
    pendingState_ = 0;
}

bool PenombreProcessor::importScala(const juce::String& scl, const juce::String& kbm, const juce::String& fileName, bool selectIt) {
    const std::string a = scl.toStdString(), b = kbm.toStdString();
    pnb::Tuning t;
    importError_[0] = 0;
    bool ok = pnb::parseScl(a.data(), (int)a.size(), t, importError_, (int)sizeof importError_);
    if (ok && !b.empty()) {
        ok = pnb::parseKbm(b.data(), (int)b.size(), t.kbm, importError_, (int)sizeof importError_);
        t.hasKbm = ok;
    }
    if (ok) {
        imported_ = t;
        hasImported_ = true;
        importedScl_ = scl;
        importedKbm_ = kbm;
        importedName_ = fileName;
        {
            const juce::SpinLock::ScopedLockType lock(pendingLock_);
            pending_ = t;
            pendingState_ = 1;
        }
        if (selectIt) {
            setPlainValue(globalParam(pnb::GlobP::Tuning), (float)pnb::Engine::importedTuningIndex());
            int tonic = 0;
            double hz = 440.0;
            if (pnb::kbmReference(t, tonic, hz)) {
                setPlainValue(globalParam(pnb::GlobP::Tonic), (float)tonic);
                setPlainValue(globalParam(pnb::GlobP::Diapason), (float)juce::jlimit(400.0, 480.0, hz));
            }
        }
    }
    importSerial_.fetch_add(1);
    return ok;
}

void PenombreProcessor::clearImportedTuning() {
    hasImported_ = false;
    importedScl_.clear();
    importedKbm_.clear();
    importedName_.clear();
    importError_[0] = 0;
    {
        const juce::SpinLock::ScopedLockType lock(pendingLock_);
        pendingState_ = 2;
    }
    if ((int)plainValue(globalParam(pnb::GlobP::Tuning)) == pnb::Engine::importedTuningIndex())
        setPlainValue(globalParam(pnb::GlobP::Tuning), 0.f);
    importSerial_.fetch_add(1);
}

std::string PenombreProcessor::tuningJson() {
    auto pv = [this](int g) { return plainValue(globalParam(g)); };
    const int idx = (int)pv(pnb::GlobP::Tuning);
    const pnb::Tuning& t = idx == pnb::Engine::importedTuningIndex() ? (hasImported_ ? imported_ : pnb::builtinTuning(0))
                                                                     : pnb::builtinTuning(idx);
    pnb::TuningMap tm;
    tm.build(t, (int)pv(pnb::GlobP::Tonic), (int)pv(pnb::GlobP::Scale), (int)pv(pnb::GlobP::Anchor), pv(pnb::GlobP::TuningAmount),
             pv(pnb::GlobP::Diapason));
    const int state = mtsFollow_.load() ? 1 : (mtsMasterOn_.load() ? 2 : 0);
    return pnb::tuningJson(tm, idx, hasImported_, &imported_, importError_, state, tuningSerial());
}

void PenombreProcessor::mtsTick() {
    const int mode = (int)plainValue(globalParam(pnb::GlobP::Mts));
    if (mode == (int)pnb::MtsMode::Master) {
        if (!mtsMaster_ && MTS_CanRegisterMaster()) {
            MTS_RegisterMaster();
            mtsMaster_ = true;
            mtsPushed_ = false;
        }
        const uint32_t serial = keyPitchSerial_.load();
        if (mtsMaster_ && (!mtsPushed_ || serial != mtsMasterSerial_)) {
            double freqs[128];
            for (int k = 0; k < 128; ++k) freqs[k] = 440.0 * std::pow(2.0, ((double)keyPitch_[(size_t)k].load() - 69.0) / 12.0);
            MTS_SetNoteTunings(freqs);
            const int idx = (int)plainValue(globalParam(pnb::GlobP::Tuning));
            const char* name = idx == pnb::Engine::importedTuningIndex() ? (hasImported_ ? imported_.name : "12-TET")
                                                                         : pnb::builtinTuning(idx).name;
            MTS_SetScaleName(name);
            mtsMasterSerial_ = serial;
            mtsPushed_ = true;
        }
    } else if (mtsMaster_) {
        MTS_DeregisterMaster();
        mtsMaster_ = false;
    }
    mtsMasterOn_.store(mtsMaster_);
}

juce::AudioProcessorEditor* PenombreProcessor::createEditor() {
#if JUCE_WEB_BROWSER
    if (WebEditor::isSupported()) return new WebEditor(*this);
#endif
    return new PenombreEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PenombreProcessor(); }
