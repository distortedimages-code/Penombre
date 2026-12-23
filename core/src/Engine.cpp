// Penombre — top-level engine (see Engine.h).
#include "Engine.h"
#include "engines/Macros.h"
#include "presets/PresetApply.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "fx/CloudsReverb.h"
#include "fx/MasterBus.h"
#include "fx/TapeEcho.h"

namespace pnb {

namespace {
const char* kTonics[12] = {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};
const double kBarsPerChord[5] = {0.5, 1.0, 2.0, 4.0, 8.0};
// default engine and mix per track: piano, violin, poly, bass, choir, ondes
const int kDefEngine[kNumTracks] = {(int)EngineType::Piano, (int)EngineType::Strings, (int)EngineType::Analog,
                                    (int)EngineType::Analog, (int)EngineType::Voices, (int)EngineType::Electric};
const float kDefLevel[kNumTracks] = {-4.f, -2.f, -12.f, -13.f, -11.5f, -13.f};
const float kDefPan[kNumTracks] = {-0.15f, 0.25f, -0.35f, 0.f, 0.1f, 0.3f};
// Sends: the reverb of a sound is in its preset (tN.vfx.*); the global reverb and the room only glue the tracks.
const float kDefEcho[kNumTracks] = {0.06f, 0.06f, 0.18f, 0.f, 0.04f, 0.18f};
const float kDefRev[kNumTracks] = {0.10f, 0.12f, 0.14f, 0.f, 0.16f, 0.14f};
const float kDefSpace[kNumTracks] = {0.15f, 0.15f, 0.12f, 0.03f, 0.15f, 0.15f};
/// Kernel builds (Espace / Corps) spread over the audio blocks: flops allowed per processed sample.
constexpr double kBuildFlopsPerSample = 4000.0;

inline uint64_t fnv(uint64_t h, float v) {
    uint32_t b;
    std::memcpy(&b, &v, 4);
    h ^= b;
    return h * 1099511628211ull;
}
}  // namespace

Engine::Engine() {
    buildLayout();
    const int N = layout_.size();
    norm_.resize((size_t)N);
    plain_.resize((size_t)N);
    modCount_.assign((size_t)N, 0);
    wasModulated_.assign((size_t)N, 0);
    for (int i = 0; i < N; ++i) {
        norm_[(size_t)i] = layout_.toNorm(i, layout_.def(i).def);
        plain_[(size_t)i] = layout_.toPlain(i, norm_[(size_t)i]);
    }
    for (int t = 0; t < kNumTracks; ++t) {
        Track& tr = tracks_[(size_t)t];
        tr.seq.setIndex(t);
        for (int e = 0; e < kNumEngineTypes; ++e) {
            tr.inst[e].reset(engineDesc(e).create());
            tr.inst[e]->setInstanceSeed(0x50454E4Fu + 977u * (uint32_t)t + 131u * (uint32_t)e);
        }
        tr.corps.reset(new Corps(bank_));
        tr.vfx.reset(new VoiceFx());
    }
    echo_.reset(new TapeEcho());
    reverb_.reset(new CloudsReverb());
    space_.reset(new Espace(bank_));
    master_.reset(new MasterBus());
    for (int k = 0; k < kNumLfos; ++k) lfos_[k].reset(0xA5A5u + 977u * (uint32_t)k);
    modulated_.reserve(64);

    // macros: routes grouped by (track, engine) so only the active engines' macros are evaluated
    macroOff_.assign((size_t)N, 0.f);
    macroMark_.assign((size_t)N, 0);
    macroFlag_.assign((size_t)N, 0);
    const auto& routes = layout_.macroRoutes;
    for (int r = 0; r < (int)routes.size(); ++r) {
        macroFlag_[(size_t)routes[(size_t)r].macro] |= 1;
        macroFlag_[(size_t)routes[(size_t)r].target] |= 2;
        for (int t = 0; t < kNumTracks; ++t)
            for (int e = 0; e < kNumEngineTypes; ++e) {
                const int lo = tracks_[(size_t)t].engFirst[e];
                const int hi = e + 1 < kNumEngineTypes ? tracks_[(size_t)t].engFirst[e + 1] : tracks_[(size_t)t].engFirst[e] + 100000;
                if (routes[(size_t)r].macro >= lo && routes[(size_t)r].macro < hi && (t + 1 == kNumTracks || routes[(size_t)r].macro < tracks_[(size_t)t + 1].seqFirst))
                    macroRoutesOf_[(size_t)t][(size_t)e].push_back(r);
            }
    }
    macroTouched_.reserve(routes.size());
    macroPrev_.reserve(routes.size());
    for (int t = 0; t < kNumTracks; ++t) macroEngine_[t] = -1;
    updateTuning();
}

Engine::~Engine() = default;

void Engine::buildLayout() {
    {
        ParamBuilder b(layout_, "g.", "GLOBAL", "Transport");
        globFirst_ = b.first();
        b.f("tempo", "Tempo", 40.f, 220.f, 92.f, 1.f, "BPM");
        b.toggle("play", "Lecture", false);
        b.setSection("Tonalité");
        b.choice("tonic", "Tonique", std::vector<std::string>(kTonics, kTonics + 12), 9);
        std::vector<std::string> scales;
        for (int s = 0; s < (int)ScaleId::Count; ++s) scales.push_back(scaleName(s));
        b.choice("scale", "Gamme", scales, 1);
        b.choice("bpb", "Mesure", {"2/4", "3/4", "4/4", "5/4", "6/4", "7/4"}, 2);
        b.setSection("Progression");
        b.choice("style", "Progression", {"Glass", "Pärt", "Frahm", "Reznor / Ross", "Libre"}, 2);
        b.i("changes", "Évolutions", 1, kMaxChanges, 4);
        b.choice("bars", "Mesures/acc.", {"1/2", "1", "2", "4", "8"}, 2);
        b.i("variation", "Variation", 0, 7, 0);
        b.f("mutation", "Mutation", 0.f, 1.f, 0.12f);
        b.toggle("keychord", "Accord clavier", true);
        b.setSection("Moteur");
        b.choice("quality", "Qualité", {"Éco", "Haute", "Ultra"}, 1);
        b.setSection("Retours");
        b.f("echoret", "Retour écho", 0.f, 1.5f, 0.8f);
        b.f("revret", "Retour réverbe", 0.f, 1.5f, 0.65f);  // the Espace room now carries part of the space
        b.f("echo2rev", "Écho→Réverbe", 0.f, 1.f, 0.3f);
        b.f("spaceret", "Retour espace", 0.f, 1.5f, 0.9f);
        b.f("echo2space", "Écho→Espace", 0.f, 1.f, 0.2f);
        b.setSection("Accordage");  // docs/TUNING.md
        std::vector<std::string> tunings;
        for (int k = 0; k < numBuiltinTunings(); ++k) tunings.push_back(builtinTuning(k).name);
        tunings.push_back("Importé (Scala)");
        b.choice("tuning", "Accordage", tunings, 0);
        b.f("tunamt", "Dosage", 0.f, 1.f, 1.f);
        b.choice("anchor", "Ancrage", {"Auto", "Sur la tonique", "Sur Do"}, 0);
        b.f("diapason", "Diapason", 400.f, 480.f, 440.f, 1.f, "Hz");
        b.choice("mts", "MTS-ESP", {"Désactivé", "Client", "Maître"}, (int)MtsMode::Client);
        b.setSection("MIDI");  // docs/MIDI.md
        b.choice("midipitch", "Hauteurs MIDI", {"12-TET (arrondi)", "Touches", "MPE", "MTS SysEx"}, 0);
        b.i("bendrange", "Plage bend", 1, 96, 48, "st");
        b.toggle("midiclock", "Horloge MIDI", false);
        for (int g : {GlobP::Tuning, GlobP::Anchor, GlobP::Diapason, GlobP::Mts, GlobP::MidiPitch, GlobP::BendRange})
            layout_.defMutable(globFirst_ + g).modulatable = false;
        layout_.defMutable(globFirst_ + GlobP::Quality).modulatable = false;
        layout_.defMutable(globFirst_ + GlobP::Tonic).modulatable = false;
        layout_.defMutable(globFirst_ + GlobP::BeatsPerBar).modulatable = false;
    }
    tracks_.resize(kNumTracks);
    std::vector<std::string> engNames;
    for (int e = 0; e < kNumEngineTypes; ++e) engNames.push_back(engineDesc(e).name);
    for (int t = 0; t < kNumTracks; ++t) {
        Track& tr = tracks_[(size_t)t];
        const std::string page = "T" + std::to_string(t + 1);
        const std::string pre = "t" + std::to_string(t + 1) + ".";
        {
            ParamBuilder b(layout_, pre, page, "Séquence");
            tr.seqFirst = b.first();
            addSequencerParams(b, t);
            layout_.defMutable(tr.seqFirst + SeqP::Algo).modulatable = false;
            layout_.defMutable(tr.seqFirst + SeqP::BSource).modulatable = false;
        }
        {
            ParamBuilder b(layout_, pre + "mix.", page, "Mixage");
            tr.mixFirst = b.first();
            b.choice("engine", "Moteur", engNames, kDefEngine[t]);
            b.f("level", "Niveau", -60.f, 6.f, kDefLevel[t], 2.0f, "dB");
            b.f("pan", "Pan", -1.f, 1.f, kDefPan[t]);
            b.f("echo", "Envoi écho", 0.f, 1.f, kDefEcho[t]);
            b.f("reverb", "Envoi réverbe", 0.f, 1.f, kDefRev[t]);
            b.f("space", "Envoi espace", 0.f, 1.f, kDefSpace[t]);
            b.setSection("Corps");
            std::vector<std::string> bodies{"Aucun"};
            for (int i = 0; i < kNumBodyImpulses; ++i) bodies.push_back(kImpulses[kNumSpaceImpulses + i].name);
            b.choice("body", "Corps", bodies, 0);
            b.f("bodymix", "Mix corps", 0.f, 100.f, 60.f, 1.f, "%");
            b.f("bodysize", "Taille corps", 50.f, 160.f, 100.f, 1.f, "%");
            b.setSection("MIDI");  // the track as a MIDI sequencer track (docs/MIDI.md)
            b.choice("dest", "Destination", {"Interne", "MIDI", "Les deux"}, (int)TrackDest::Internal);
            b.i("chan", "Canal MIDI", 1, 16, t + 1);
            b.i("transp", "Transpo MIDI", -48, 48, 0, "st");
            b.i("lo", "Note min", 0, 127, 0);
            b.i("hi", "Note max", 0, 127, 127);
            for (int k = MixP::Dest; k < MixP::Count; ++k) layout_.defMutable(tr.mixFirst + k).modulatable = false;
            layout_.defMutable(tr.mixFirst + MixP::Engine).modulatable = false;
            layout_.defMutable(tr.mixFirst + MixP::Body).modulatable = false;
            layout_.defMutable(tr.mixFirst + MixP::BodySize).modulatable = false;  // rebuilds the kernel
        }
        for (int e = 0; e < kNumEngineTypes; ++e) {
            const EngineDesc& d = engineDesc(e);
            ParamBuilder b(layout_, pre + d.id + ".", page, d.name);
            tr.engFirst[e] = b.first();
            d.addParams(b);
        }
        {
            ParamBuilder b(layout_, pre + "vfx.", page, "Voice FX");  // docs/MOTEURS_V2.md, docs/VOICE_FX.md
            tr.vfxFirst = b.first();
            VoiceFx::addParams(b);
        }
    }
    {
        ParamBuilder b(layout_, "fx.echo.", "FX", TapeEcho::kName);
        echoFirst_ = b.first();
        TapeEcho::addParams(b);
    }
    {
        ParamBuilder b(layout_, "fx.rev.", "FX", CloudsReverb::kName);
        reverbFirst_ = b.first();
        CloudsReverb::addParams(b);
    }
    {
        ParamBuilder b(layout_, "fx.space.", "FX", Espace::kName);
        spaceFirst_ = b.first();
        Espace::addParams(b);
        // choosing a room, its size, decay or damping rebuilds the kernel: not for LFOs
        for (int k : {Espace::kIr, Espace::kSize, Espace::kDecay, Espace::kDamping})
            layout_.defMutable(spaceFirst_ + k).modulatable = false;
    }
    {
        ParamBuilder b(layout_, "fx.master.", "FX", MasterBus::kName);
        masterFirst_ = b.first();
        MasterBus::addParams(b);
    }
    // Effect sections read "Bande · Temps", "Réverbe · Espace"… so pages stay legible.
    for (int i = echoFirst_; i < layout_.size(); ++i) {
        ParamDef& d = layout_.defMutable(i);
        const char* fx = i < reverbFirst_ ? TapeEcho::kName
                         : i < spaceFirst_ ? CloudsReverb::kName
                         : i < masterFirst_ ? Espace::kName
                                            : MasterBus::kName;
        if (d.section != fx) d.section = std::string(fx) + " · " + d.section;
        if (d.id == "fx.master.volume") d.def = 6.f;  // the mix sits around -20 dBFS rms with headroom under the limiter
    }
    for (int k = 0; k < kNumLfos; ++k) {
        ParamBuilder b(layout_, "lfo" + std::to_string(k + 1) + ".", "MOD", "LFO " + std::to_string(k + 1));
        lfoFirst_[k] = b.first();
        addLfoParams(b);
    }
}

void Engine::prepare(double sampleRate, int maxBlock) {
    sr_ = sampleRate;
    maxBlock_ = std::max(32, maxBlock);
    quality_ = (int)plain_[(size_t)(globFirst_ + GlobP::Quality)];
    prepareInstruments();
    for (auto& tr : tracks_) {
        tr.outL.assign((size_t)maxBlock_, 0.f);
        tr.outR.assign((size_t)maxBlock_, 0.f);
        tr.gainL.setTime(0.02f, (float)sr_);
        tr.gainR.setTime(0.02f, (float)sr_);
    }
    echoL_.assign((size_t)maxBlock_, 0.f); echoR_.assign((size_t)maxBlock_, 0.f);
    revL_.assign((size_t)maxBlock_, 0.f); revR_.assign((size_t)maxBlock_, 0.f);
    spaceL_.assign((size_t)maxBlock_, 0.f); spaceR_.assign((size_t)maxBlock_, 0.f);
    mixL_.assign((size_t)maxBlock_, 0.f); mixR_.assign((size_t)maxBlock_, 0.f);
    echo_->prepare(sr_, maxBlock_);
    reverb_->prepare(sr_, maxBlock_);
    space_->prepare(sr_, maxBlock_);
    master_->prepare(sr_, maxBlock_);
    for (auto& tr : tracks_) {
        tr.corps->prepare(sr_, maxBlock_);
        tr.vfx->prepare(sr_, maxBlock_);
        tr.vfxHarmony = 0;
    }
    spaceHarmony_ = 0;  // retune the sympathetic strings at the next block
    // the IRs already loaded are ready from the first block (not real-time: we are in prepare)
    finishImpulseBuilds();
    if (!pv_) pv_ = std::make_unique<PreviewRun>();
    pv_->eng = this;
    pv_->running = false;
    pvHash_ = 0;
    prepared_ = true;
}

void Engine::finishImpulseBuilds() {
    space_->setParams(&plain_[(size_t)spaceFirst_]);
    space_->finishBuilds();
    for (auto& tr : tracks_) {
        const float* M = &plain_[(size_t)tr.mixFirst];
        tr.corps->setParams((int)M[MixP::Body], M[MixP::BodyMix] * 0.01f, M[MixP::BodySize] * 0.01f);
        tr.corps->finishBuilds();
    }
}

void Engine::prepareInstruments() {
    for (auto& tr : tracks_) {
        for (int e = 0; e < kNumEngineTypes; ++e) {
            int os = tr.inst[e]->oversampling(quality_);
            os = os >= 4 ? 4 : (os >= 2 ? 2 : 1);
            tr.os[e] = os;
            tr.inst[e]->prepare(sr_ * os, kControl * os);
            tr.inst[e]->setParams(&plain_[(size_t)tr.engFirst[e]]);
        }
        tr.hiL.assign((size_t)(maxBlock_ * 4 + 8), 0.f);
        tr.scope.assign((size_t)Track::kScope, 0.f);
        tr.scopePos = 0;
        tr.hiR.assign((size_t)(maxBlock_ * 4 + 8), 0.f);
        static const int kF[3] = {1, 2, 4};
        for (int k = 0; k < 3; ++k) { tr.down[k][0].prepare(kF[k], maxBlock_); tr.down[k][1].prepare(kF[k], maxBlock_); }
        tr.active = -1;
        tr.lastFactor = 1;
    }
}

// ------------------------------------------------------------------------------------------------
void Engine::setParamNorm(int i, float v) {
    if (i < 0 || i >= layout_.size()) return;
    v = clampf(v, 0.f, 1.f);
    norm_[(size_t)i] = v;
    if (modCount_[(size_t)i] == 0) plain_[(size_t)i] = layout_.toPlain(i, clampf(v + macroOff_[(size_t)i], 0.f, 1.f));
    if (macroFlag_[(size_t)i]) macroDirty_ = true;
}

float Engine::paramModulatedNorm(int i) const {
    if (modCount_[(size_t)i] == 0 && macroOff_[(size_t)i] == 0.f) return norm_[(size_t)i];
    return layout_.toNorm(i, plain_[(size_t)i]);
}

void Engine::updateMacros() {
    bool need = macroDirty_ || macroModulated_;
    int act[kNumTracks];
    for (int t = 0; t < kNumTracks; ++t) {
        act[t] = std::clamp((int)plain_[(size_t)(tracks_[(size_t)t].mixFirst + MixP::Engine)], 0, kNumEngineTypes - 1);
        if (act[t] != macroEngine_[t]) need = true;
    }
    if (!need) return;
    macroDirty_ = false;
    // offsets of the previous evaluation are cleared; every parameter touched before or now is recomputed
    macroPrev_.swap(macroTouched_);
    macroTouched_.clear();
    for (int i : macroPrev_) macroOff_[(size_t)i] = 0.f;
    const auto& routes = layout_.macroRoutes;
    for (int t = 0; t < kNumTracks; ++t) {
        macroEngine_[t] = act[t];
        for (int r : macroRoutesOf_[(size_t)t][(size_t)act[t]]) {
            const MacroRoute& R = routes[(size_t)r];
            const float m = plain_[(size_t)R.macro] * 0.01f;
            if (m == 0.f) continue;
            if (!macroMark_[(size_t)R.target]) { macroMark_[(size_t)R.target] = 1; macroTouched_.push_back(R.target); }
            macroOff_[(size_t)R.target] += m * R.depth;
        }
    }
    for (int i : macroTouched_) macroMark_[(size_t)i] = 0;
    auto apply = [&](int i) {
        if (modCount_[(size_t)i] == 0)
            plain_[(size_t)i] = layout_.toPlain(i, clampf(norm_[(size_t)i] + macroOff_[(size_t)i], 0.f, 1.f));
    };
    for (int i : macroPrev_) apply(i);
    for (int i : macroTouched_) apply(i);
}

void Engine::setHostTransport(bool hostPlaying, double bpm, double ppq, int numerator) {
    hostValid_ = true;
    hostPlaying_ = hostPlaying;
    hostBpm_ = bpm > 1.0 ? bpm : 120.0;
    hostPpq_ = ppq;
    hostNum_ = numerator > 0 ? numerator : 4;
}

int Engine::beatsPerBar() const {
    if (hostValid_ && hostPlaying_) return std::clamp(hostNum_, 1, 16);
    return 2 + (int)plain_[(size_t)(globFirst_ + GlobP::BeatsPerBar)];
}

void Engine::liveNoteOn(int track, float note, float vel) {
    float key = note;
    if (note == std::floor(note)) {  // MIDI / keyboard input: the imported tuning's keyboard map
        int k = 0;
        if (!tmap_.inputKey((int)note, k)) return;  // unmapped key
        key = (float)k;
    }
    if (numLiveMap_ < 64) liveMap_[numLiveMap_++] = LiveMap{track, note, key};
    if (numLive_ < 64) live_[numLive_++] = LiveEv{track, key, vel, true};
    if (numHeld_ < 16) held_[numHeld_++] = key;
}
void Engine::liveNoteOff(int track, float note) {
    float key = note;
    bool found = false;
    for (int i = 0; i < numLiveMap_; ++i)
        if (liveMap_[i].track == track && liveMap_[i].note == note) {
            key = liveMap_[i].key;
            liveMap_[i] = liveMap_[--numLiveMap_];
            found = true;
            break;
        }
    if (!found && note == std::floor(note)) {
        int k = 0;
        if (!tmap_.inputKey((int)note, k)) return;
        key = (float)k;
    }
    if (numLive_ < 64) live_[numLive_++] = LiveEv{track, key, 0.f, false};
    for (int i = 0; i < numHeld_; ++i)
        if (held_[i] == key) { held_[i] = held_[--numHeld_]; break; }
}
void Engine::allNotesOff() {
    for (auto& tr : tracks_) {
        for (int e = 0; e < kNumEngineTypes; ++e) tr.inst[e]->allNotesOff(false);
        tr.droneOn = false;
        tr.numDrone = 0;
        tr.numSounding = 0;
    }
    numHeld_ = 0;
    numLiveMap_ = 0;
    midiPanic_ = true;  // MIDI note-offs go out with the next block
}

void Engine::liveExpression(int track, float note, float pressure, float timbre, float bend) {
    if (track < 0 || track >= kNumTracks) return;
    for (int i = 0; i < numLiveMap_; ++i)
        if (liveMap_[i].track == track && liveMap_[i].note == note) { note = liveMap_[i].key; break; }
    // keep only the latest value per (track, note) within a block
    for (int i = 0; i < numExpr_; ++i)
        if (expr_[i].track == track && expr_[i].note == note) { expr_[i] = ExprEv{track, note, pressure, timbre, bend}; return; }
    if (numExpr_ < 128) expr_[numExpr_++] = ExprEv{track, note, pressure, timbre, bend};
}

void Engine::liveGesture(int track, const Instrument::LiveGesture& g) {
    if (track < 0 || track >= kNumTracks) return;
    Track& tr = tracks_[(size_t)track];
    tr.gesture = g;
    tr.gestureDirty = true;
}

void Engine::setDrone(int track, bool on) {
    if (track >= 0 && track < kNumTracks) tracks_[(size_t)track].droneOn = on;
}
bool Engine::drone(int track) const { return track >= 0 && track < kNumTracks && tracks_[(size_t)track].droneOn; }

void Engine::updateHarmony(const HarmonyContext& H) {
    // chord tones and chord-scale as tuned pitches, around the tonic of the 4th register
    const int ref = H.registerTonicKey(4);
    float chord[6], scale[kMaxModeSize];
    const int nc = std::min(H.chord.n, 6), ns = std::min(H.chordScaleSize, kMaxModeSize);
    uint64_t h = 1469598103934665603ull ^ (uint64_t)tunVersion_;
    for (int k = 0; k < nc; ++k) h = fnv(h, chord[k] = tmap_.pitch((float)(ref + H.chord.root + H.chord.iv[k])));
    for (int k = 0; k < ns; ++k) h = fnv(h, scale[k] = tmap_.pitch((float)(ref + H.chordScale[k])));
    if (h == harmHash_) return;
    harmHash_ = h;
    numHarmPcs_ = nc;
    numHarmScale_ = ns;
    for (int k = 0; k < nc; ++k) harmPitch_[k] = chord[k];
    for (int k = 0; k < ns; ++k) harmScalePitch_[k] = scale[k];
    harmPeriod_ = (float)(tmap_.period / 100.0);
    ++harmVersion_;
}

void Engine::updateDrones(const HarmonyContext& H) {
    for (int t = 0; t < kNumTracks; ++t) {
        Track& tr = tracks_[(size_t)t];
        float want[4];
        int nWant = 0;
        if (tr.droneOn) {
            const int oct = std::clamp((int)plain_[(size_t)(tr.seqFirst + SeqP::Octave)], 1, 7);
            nWant = std::min(H.chord.n, 4);
            for (int k = 0; k < nWant; ++k) {
                int key = H.chordToneMidi(k, oct);
                if (!tmap_.degree) key = std::clamp(key, 12, 115);
                else {
                    for (int g = 0; g < 16 && tmap_.pitch((float)key) < 12.f; ++g) key += tmap_.P;
                    for (int g = 0; g < 16 && tmap_.pitch((float)key) > 115.f; ++g) key -= tmap_.P;
                }
                want[k] = (float)key;
            }
        }
        // release the notes that are no longer wanted, start the new ones (as live events at offset 0)
        for (int i = 0; i < tr.numDrone; ++i) {
            bool keep = false;
            for (int k = 0; k < nWant; ++k) keep |= want[k] == tr.droneNotes[i];
            if (!keep && numLive_ < 64) live_[numLive_++] = LiveEv{t, tr.droneNotes[i], 0.f, false};
        }
        for (int k = 0; k < nWant; ++k) {
            bool had = false;
            for (int i = 0; i < tr.numDrone; ++i) had |= want[k] == tr.droneNotes[i];
            if (!had && numLive_ < 64) live_[numLive_++] = LiveEv{t, want[k], 0.7f, true};
        }
        tr.numDrone = nWant;
        for (int k = 0; k < nWant; ++k) tr.droneNotes[k] = want[k];
    }
}

// ------------------------------------------------------------------------------------------------
void Engine::setModSlot(int lfo, int slot, int param, float amount) {
    if (lfo < 0 || lfo >= kNumLfos || slot < 0 || slot >= kMaxModSlots) return;
    if (param >= layout_.size()) param = -1;
    if (param >= 0 && !layout_.def(param).modulatable) param = -1;
    slots_[lfo][slot].param = param;
    slots_[lfo][slot].amount = clampf(amount, -1.f, 1.f);
    modDirty_ = true;
}

int Engine::assignMod(int lfo, int param, float amount) {
    if (lfo < 0 || lfo >= kNumLfos || param < 0 || param >= layout_.size()) return -1;
    if (!layout_.def(param).modulatable) return -1;
    int freeSlot = -1;
    for (int s = 0; s < kMaxModSlots; ++s) {
        if (slots_[lfo][s].param == param) {
            if (std::fabs(amount) < 1e-4f) { setModSlot(lfo, s, -1, 0.f); return -1; }
            setModSlot(lfo, s, param, amount);
            return s;
        }
        if (slots_[lfo][s].param < 0 && freeSlot < 0) freeSlot = s;
    }
    if (freeSlot < 0 || std::fabs(amount) < 1e-4f) return -1;
    setModSlot(lfo, freeSlot, param, amount);
    return freeSlot;
}

float Engine::modAmount(int lfo, int param) const {
    for (int s = 0; s < kMaxModSlots; ++s)
        if (slots_[lfo][s].param == param) return slots_[lfo][s].amount;
    return 0.f;
}

void Engine::updateModulation(double dt) {
    if (modDirty_) {
        modDirty_ = false;
        std::fill(modCount_.begin(), modCount_.end(), 0);
        for (int k = 0; k < kNumLfos; ++k)
            for (int s = 0; s < kMaxModSlots; ++s)
                if (slots_[k][s].param >= 0) ++modCount_[(size_t)slots_[k][s].param];
        // restore params that are no longer modulated
        for (int i : modulated_)
            if (modCount_[(size_t)i] == 0) plain_[(size_t)i] = layout_.toPlain(i, clampf(norm_[(size_t)i] + macroOff_[(size_t)i], 0.f, 1.f));
        modulated_.clear();
        macroModulated_ = false;
        for (int i = 0; i < layout_.size(); ++i)
            if (modCount_[(size_t)i] > 0) {
                modulated_.push_back(i);
                if (macroFlag_[(size_t)i] & 1) macroModulated_ = true;  // an LFO moves a macro: re-evaluate every block
            }
        macroDirty_ = true;
    }
    const int bpb = beatsPerBar();
    for (int k = 0; k < kNumLfos; ++k)
        lfoOut_[k] = lfos_[k].tick(&plain_[(size_t)lfoFirst_[k]], dt, beat_, playing_, bpb);
    // LFO-modulated macros first (their plain value feeds the macro offsets), then the macros, then the rest
    if (macroModulated_)
        for (int i : modulated_) {
            if (!(macroFlag_[(size_t)i] & 1)) continue;
            float sum = 0.f;
            for (int k = 0; k < kNumLfos; ++k)
                for (int s = 0; s < kMaxModSlots; ++s)
                    if (slots_[k][s].param == i) sum += lfoOut_[k] * slots_[k][s].amount;
            plain_[(size_t)i] = layout_.toPlain(i, clampf(norm_[(size_t)i] + sum, 0.f, 1.f));
        }
    updateMacros();
    if (modulated_.empty()) return;
    for (int i : modulated_) {
        float sum = 0.f;
        for (int k = 0; k < kNumLfos; ++k)
            for (int s = 0; s < kMaxModSlots; ++s)
                if (slots_[k][s].param == i) sum += lfoOut_[k] * slots_[k][s].amount;
        plain_[(size_t)i] = layout_.toPlain(i, clampf(norm_[(size_t)i] + sum + macroOff_[(size_t)i], 0.f, 1.f));
    }
}

// ------------------------------------------------------------------------------------------------
void Engine::ensureProgression(const float* G, uint32_t cycle, ProgCache& pc) const {
    uint64_t h = 1469598103934665603ull;
    for (int g : {GlobP::ProgStyle, GlobP::Changes, GlobP::Variation, GlobP::Mutation, GlobP::Scale}) h = fnv(h, G[g]);
    h = fnv(h, (float)tunVersion_);
    if (h == pc.hash && cycle == pc.cycle) return;
    pc.hash = h;
    pc.cycle = cycle;
    const int variation = (int)G[GlobP::Variation];
    buildProgression((int)G[GlobP::ProgStyle], (int)G[GlobP::Changes], variation, tmap_, G[GlobP::Mutation], cycle,
                     977u * (uint32_t)variation + 1u, pc.prog);
}

void Engine::harmonyAt(double beat, HarmonyContext& out) { harmonyFor(&plain_[(size_t)globFirst_], beatsPerBar(), beat, prog_, out); }

void Engine::harmonyFor(const float* G, int bpb, double beat, ProgCache& pc, HarmonyContext& out) const {
    const double chordLen = kBarsPerChord[std::clamp((int)G[GlobP::BarsPerChord], 0, 4)] * bpb;
    const int changes = std::clamp((int)G[GlobP::Changes], 1, kMaxChanges);
    if (beat < 0.0) beat = 0.0;
    const double cycLen = chordLen * changes;
    const uint32_t cycle = (uint32_t)std::floor(beat / cycLen);
    ensureProgression(G, cycle, pc);
    const Progression& prog = pc.prog;
    const long long chordAbs = (long long)std::floor(beat / chordLen);
    const int idx = (int)(chordAbs % prog.count);
    out.tonic = (int)G[GlobP::Tonic];
    out.scaleId = (int)G[GlobP::Scale];
    out.chord = prog.chords[idx];
    out.nextChord = prog.chords[(idx + 1) % prog.count];
    out.chordIndex = idx;
    out.changes = prog.count;
    out.chordStartBeat = (double)chordAbs * chordLen;
    out.chordLengthBeats = chordLen;
    out.fromKeyboard = false;
    out.tm = &tmap_;
    const int P = tmap_.degree ? tmap_.P : 12;
    if (G[GlobP::KeyChord] > 0.5f && numHeld_ > 0) {
        int low = 1 << 30;
        for (int i = 0; i < numHeld_; ++i) low = std::min(low, (int)std::floor(held_[i]));
        Chord c;
        c.P = P;
        c.root = floorMod(low - (tmap_.degree ? tmap_.K0 : out.tonic), P);
        c.bass = c.root;
        c.n = 0;
        for (int i = 0; i < numHeld_ && c.n < 6; ++i) {
            const int iv = floorMod((int)std::floor(held_[i]) - low, P);
            bool dup = false;
            for (int k = 0; k < c.n; ++k) if (c.iv[k] == iv) dup = true;
            if (!dup) c.iv[c.n++] = iv;
        }
        std::sort(c.iv, c.iv + c.n);
        if (c.n == 1) { c.iv[1] = tmap_.degree ? tmap_.fifth : 7; c.n = 2; }  // a single key: root + fifth
        out.chord = c;
        out.nextChord = c;
        out.fromKeyboard = true;
    }
    out.chordScaleSize = chordScaleKeys(tmap_.mode, tmap_.modeSize, P, out.chord, out.chordScale);
}

std::string Engine::chordName(int i) const {
    if (i < 0 || i >= prog_.prog.count) return "";
    const Chord& c = prog_.prog.chords[i];
    if (tmap_.degree) {
        char buf[48];
        degreeChordName(c, tmap_, buf, sizeof buf);
        return buf;
    }
    const int tonic = (int)plain_[(size_t)(globFirst_ + GlobP::Tonic)];
    std::string s = noteName(tonic + c.root);
    bool minor = false, maj7 = false, sev = false, sus2 = false, sus4 = false, add9 = false, dim = false, six = false;
    for (int k = 0; k < c.n; ++k) {
        switch (c.iv[k]) {
            case 3: minor = true; break;
            case 2: sus2 = true; break;
            case 5: sus4 = true; break;
            case 6: dim = true; break;
            case 9: six = true; break;
            case 10: sev = true; break;
            case 11: maj7 = true; break;
            case 14: add9 = true; break;
            default: break;
        }
    }
    bool hasThird = false;
    for (int k = 0; k < c.n; ++k) if (c.iv[k] == 3 || c.iv[k] == 4) hasThird = true;
    if (dim && minor) s += "dim";
    else if (minor) s += "m";
    if (maj7) s += "maj7";
    else if (sev) s += "7";
    if (six) s += "6";
    if (!hasThird && sus2) s += "sus2";
    if (!hasThird && sus4) s += "sus4";
    if (add9) s += "add9";
    if (c.slash) s += std::string("/") + noteName(tonic + c.bass);
    return s;
}

std::vector<std::pair<int, float>> Engine::bassExtractionChanges(int source, int target) const {
    std::vector<std::pair<int, float>> ch;
    const Track& tr = tracks_[(size_t)target];
    ch.push_back({tr.seqFirst + SeqP::Algo, (float)SeqAlgo::Bass});
    ch.push_back({tr.seqFirst + SeqP::Mute, 0.f});
    ch.push_back({tr.seqFirst + SeqP::Follow, 1.f});
    ch.push_back({tr.seqFirst + SeqP::BSource, (float)source});
    ch.push_back({tr.seqFirst + SeqP::BStyle, 0.f});
    ch.push_back({tr.seqFirst + SeqP::BRhythm, 1.f});
    ch.push_back({tr.seqFirst + SeqP::BDensity, 0.6f});
    ch.push_back({tr.seqFirst + SeqP::BGlide, 1.f});
    ch.push_back({tr.seqFirst + SeqP::Division, 3.f});
    ch.push_back({tr.seqFirst + SeqP::Octave, 2.f});
    ch.push_back({tr.seqFirst + SeqP::Velocity, 0.75f});
    ch.push_back({tr.seqFirst + SeqP::Gate, 0.9f});
    ch.push_back({tr.mixFirst + MixP::Engine, (float)EngineType::Analog});
    ch.push_back({tr.mixFirst + MixP::Level, -6.f});
    ch.push_back({tr.mixFirst + MixP::Pan, 0.f});
    ch.push_back({tr.mixFirst + MixP::SendReverb, 0.05f});
    return ch;
}

bool Engine::applyPreset(int track, int engine, int preset) {
    if (track < 0 || track >= kNumTracks) return false;
    const auto ch = presetChanges(*this, track, engine, preset);
    if (ch.empty()) return false;
    applyPlainChanges(ch);
    return true;
}

void Engine::applyPlainChanges(const std::vector<std::pair<int, float>>& changes) {
    for (const auto& c : changes)
        if (c.first >= 0 && c.first < layout_.size()) setParamNorm(c.first, layout_.toNorm(c.first, c.second));
}

Engine::TrackUi Engine::trackUi(int t) const {
    const Track& tr = tracks_[(size_t)t];
    return TrackUi{tr.seq.uiStep(), tr.seq.uiCycleLen(), tr.seq.uiPatternBits(), tr.seq.uiActivity(),
                   tr.seq.uiLastNote(), tr.meter};
}

// ------------------------------------------------------------------------------------------------
void Engine::renderTrack(Track& tr, int t, int start, int len) {
    (void)t;
    const int type = std::clamp((int)plain_[(size_t)(tr.mixFirst + MixP::Engine)], 0, kNumEngineTypes - 1);
    if (type != tr.active) {
        if (tr.active >= 0) {
            tr.inst[tr.active]->allNotesOff(true);
            tr.inst[tr.active]->setLiveGesture(Instrument::LiveGesture{});
        }
        tr.numSounding = 0;
        tr.active = type;
        tr.harmonySent = 0;
        tr.gestureDirty = true;
        tr.numDrone = 0;  // the new engine starts silent: the drone notes are re-sent next block
    }
    Instrument* in = tr.inst[type].get();
    if (tr.harmonySent != harmVersion_) {
        in->setHarmonyPitches(harmPitch_, numHarmPcs_, harmScalePitch_, numHarmScale_, harmPeriod_);
        tr.harmonySent = harmVersion_;
    }
    if (tr.gestureDirty) {
        in->setLiveGesture(tr.gesture);
        tr.gestureDirty = false;
    }
    const int f = tr.os[type];
    in->setParams(&plain_[(size_t)tr.engFirst[type]]);
    int pos = start;
    const int end = start + len;
    const bool internal = tr.midiDest != (int)TrackDest::Midi;  // MIDI-only tracks do not play their voice
    while (pos < end) {
        while (tr.evCursor < tr.numEvents && tr.events[tr.evCursor].offset <= pos) {
            const SeqNoteEvent& e = tr.events[tr.evCursor++];
            if (!internal) continue;
            if (e.on) in->noteOn(startPitch(tr, e.note), e.vel);
            else in->noteOff(endPitch(tr, e.note));
        }
        int next = end;
        if (tr.evCursor < tr.numEvents && tr.events[tr.evCursor].offset < next) next = tr.events[tr.evCursor].offset;
        const int seg = next - pos;
        if (seg > 0) {
            float* hl = &tr.hiL[(size_t)(pos * f)];
            float* hr = &tr.hiR[(size_t)(pos * f)];
            std::memset(hl, 0, sizeof(float) * (size_t)(seg * f));
            std::memset(hr, 0, sizeof(float) * (size_t)(seg * f));
            if (!in->isSilent()) in->process(hl, hr, seg * f);
        }
        pos = next;
    }
}

void Engine::process(float* outL, float* outR, int n) {
    ScopedNoDenormals noDenormals;
    if (!prepared_ || n <= 0) {
        if (n > 0) { std::memset(outL, 0, sizeof(float) * (size_t)n); std::memset(outR, 0, sizeof(float) * (size_t)n); }
        return;
    }
    if (n > maxBlock_) {  // split oversized blocks
        int done = 0;
        midiGen_.beginBlock();
        midiSplit_ = true;
        while (done < n) {
            const int k = std::min(maxBlock_, n - done);
            midiGen_.setOffsetBase(done);
            process(outL + done, outR + done, k);
            done += k;
        }
        midiGen_.setOffsetBase(0);
        midiSplit_ = false;
        midiGen_.finish();
        return;
    }

    // ---- quality change => re-prepare (allocates; rare user action)
    const int q = (int)plain_[(size_t)(globFirst_ + GlobP::Quality)];
    if (q != quality_) {
        quality_ = q;
        prepareInstruments();
    }
    updateTuning();
    if (!midiSplit_) midiGen_.beginBlock();

    // ---- transport
    const bool internalPlay = plain_[(size_t)(globFirst_ + GlobP::Play)] > 0.5f;
    const bool play = (hostValid_ && hostPlaying_) || internalPlay;
    const double bpm = (hostValid_ && hostPlaying_) ? hostBpm_ : (double)plain_[(size_t)(globFirst_ + GlobP::Tempo)];
    if (hostValid_ && hostPlaying_) beat_ = hostPpq_;
    const bool started = play && !wasPlaying_, stopped = !play && wasPlaying_;
    if (started) {
        if (!(hostValid_ && hostPlaying_)) beat_ = 0.0;
        for (auto& tr : tracks_) tr.seq.resync();
    }
    const double beatsPerSample = bpm / 60.0 / sr_;
    const double samplesPerBeat = 1.0 / beatsPerSample;
    const double b0 = beat_, b1 = beat_ + n * beatsPerSample;

    for (auto& tr : tracks_) { tr.numEvents = 0; tr.evCursor = 0; }
    if (!play && wasPlaying_) {
        for (auto& tr : tracks_) tr.seq.flush(tr.events, tr.numEvents, 512, 0);
    }
    if (play) {
        // non-bass tracks first so that bass followers see their onsets
        SeqTrack* all[kNumTracks];
        for (int t = 0; t < kNumTracks; ++t) all[t] = &tracks_[(size_t)t].seq;
        for (int pass = 0; pass < 2; ++pass)
            for (int t = 0; t < kNumTracks; ++t) {
                Track& tr = tracks_[(size_t)t];
                const float* P = &plain_[(size_t)tr.seqFirst];
                const bool isBass = (int)P[SeqP::Algo] == (int)SeqAlgo::Bass;
                if ((pass == 0) == isBass) continue;
                tr.seq.process(b0, b1, samplesPerBeat, bpm, P, *this, all, tr.events, tr.numEvents, 500);
            }
    }
    {
        HarmonyContext H;
        harmonyAt(b0, H);
        if (play) uiChordIndex_ = H.chordIndex;
        updateHarmony(H);
        updateDrones(H);
        if (spaceHarmony_ != harmVersion_) {
            space_->setHarmonyPitches(harmPitch_, numHarmPcs_, harmPeriod_);
            spaceHarmony_ = harmVersion_;
        }
    }
    wasPlaying_ = play;
    playing_ = play;
    // live notes at the start of the block
    for (int i = 0; i < numLive_; ++i) {
        const LiveEv& e = live_[i];
        if (e.track < 0 || e.track >= kNumTracks) continue;
        Track& tr = tracks_[(size_t)e.track];
        if (tr.numEvents < 512) {
            // insert at front keeping order: shift
            for (int k = tr.numEvents; k > 0; --k) tr.events[k] = tr.events[k - 1];
            tr.events[0] = SeqNoteEvent{0, e.note, e.vel, e.on};
            ++tr.numEvents;
        }
    }
    numLive_ = 0;
    for (auto& tr : tracks_) recordNotes(tr, b0, beatsPerSample);
    for (int i = 0; i < numExpr_; ++i) {
        Track& tr = tracks_[(size_t)expr_[i].track];
        if (tr.active >= 0)
            tr.inst[tr.active]->noteExpression(soundingPitch(tr, expr_[i].note), expr_[i].pressure, expr_[i].timbre, expr_[i].bend);
    }
    numExpr_ = 0;

    // ---- MIDI out (docs/MIDI.md)
    midiTracks(n, play, started, stopped, b0, samplesPerBeat);

    // ---- control-rate loop: modulation + track rendering
    for (int start = 0; start < n; start += kControl) {
        const int len = std::min(kControl, n - start);
        updateModulation((double)len / sr_);
        for (int t = 0; t < kNumTracks; ++t) renderTrack(tracks_[(size_t)t], t, start, len);
        if (play) beat_ += len * beatsPerSample;
    }
    lastBlockEndBeat_ = b1;
    if (play) beat_ = b1;

    // ---- decimate & mix
    std::memset(mixL_.data(), 0, sizeof(float) * (size_t)n);
    std::memset(mixR_.data(), 0, sizeof(float) * (size_t)n);
    std::memset(echoL_.data(), 0, sizeof(float) * (size_t)n);
    std::memset(echoR_.data(), 0, sizeof(float) * (size_t)n);
    std::memset(revL_.data(), 0, sizeof(float) * (size_t)n);
    std::memset(revR_.data(), 0, sizeof(float) * (size_t)n);
    std::memset(spaceL_.data(), 0, sizeof(float) * (size_t)n);
    std::memset(spaceR_.data(), 0, sizeof(float) * (size_t)n);
    for (int t = 0; t < kNumTracks; ++t) {
        Track& tr = tracks_[(size_t)t];
        const int f = tr.active >= 0 ? tr.os[tr.active] : 1;
        const int fk = f == 4 ? 2 : (f == 2 ? 1 : 0);
        if (f != tr.lastFactor) { tr.down[fk][0].reset(); tr.down[fk][1].reset(); tr.lastFactor = f; }
        tr.down[fk][0].downsample(tr.hiL.data(), tr.outL.data(), n);
        tr.down[fk][1].downsample(tr.hiR.data(), tr.outR.data(), n);
        const float* M = &plain_[(size_t)tr.mixFirst];
        // instrument body (insert, zero latency)
        tr.corps->setParams((int)M[MixP::Body], M[MixP::BodyMix] * 0.01f, M[MixP::BodySize] * 0.01f);
        tr.corps->process(tr.outL.data(), tr.outR.data(), n);
        // voice effects (colour -> chorus -> reverberation), part of the sound: before level, pan and sends
        if (tr.vfxHarmony != harmVersion_) {
            tr.vfx->setHarmony(harmPitch_, numHarmPcs_, harmPeriod_);
            tr.vfxHarmony = harmVersion_;
        }
        tr.vfx->setParams(&plain_[(size_t)tr.vfxFirst]);
        tr.vfx->process(tr.outL.data(), tr.outR.data(), n);
        const float lvl = M[MixP::Level] <= -59.5f ? 0.f : dbToGain(M[MixP::Level]);
        const float pan = M[MixP::Pan];
        const float gl = lvl * (pan <= 0.f ? 1.f : 1.f - pan);
        const float gr = lvl * (pan >= 0.f ? 1.f : 1.f + pan);
        const float se = M[MixP::SendEcho], sv = M[MixP::SendReverb], ss = M[MixP::SendSpace];
        float peak = 0.f;
        for (int i = 0; i < n; ++i) {
            const float l = tr.outL[(size_t)i] * tr.gainL.tick(gl);
            const float r = tr.outR[(size_t)i] * tr.gainR.tick(gr);
            mixL_[(size_t)i] += l; mixR_[(size_t)i] += r;
            echoL_[(size_t)i] += l * se; echoR_[(size_t)i] += r * se;
            revL_[(size_t)i] += l * sv; revR_[(size_t)i] += r * sv;
            spaceL_[(size_t)i] += l * ss; spaceR_[(size_t)i] += r * ss;
            peak = std::max(peak, std::max(std::fabs(l), std::fabs(r)));
            tr.scope[(size_t)tr.scopePos] = 0.5f * (l + r);
            tr.scopePos = (tr.scopePos + 1) & (Track::kScope - 1);
        }
        tr.meter = std::max(peak, tr.meter * 0.9f);
        tr.seq.decayActivity(0.85f);
    }

    // ---- effects
    echo_->setTempo(bpm);
    reverb_->setTempo(bpm);
    const float echoRet = plain_[(size_t)(globFirst_ + GlobP::EchoReturn)];
    const float revRet = plain_[(size_t)(globFirst_ + GlobP::ReverbReturn)];
    const float e2r = plain_[(size_t)(globFirst_ + GlobP::EchoToReverb)];
    const float spaceRet = plain_[(size_t)(globFirst_ + GlobP::SpaceReturn)];
    const float e2s = plain_[(size_t)(globFirst_ + GlobP::EchoToSpace)];
    for (int start = 0; start < n; start += kControl) {
        const int len = std::min(kControl, n - start);
        echo_->setParams(&plain_[(size_t)echoFirst_]);
        echo_->process(echoL_.data() + start, echoR_.data() + start, len);
        for (int i = start; i < start + len; ++i) {
            revL_[(size_t)i] += echoL_[(size_t)i] * e2r;
            revR_[(size_t)i] += echoR_[(size_t)i] * e2r;
        }
        reverb_->setParams(&plain_[(size_t)reverbFirst_]);
        reverb_->process(revL_.data() + start, revR_.data() + start, len);
        for (int i = start; i < start + len; ++i) {
            spaceL_[(size_t)i] += echoL_[(size_t)i] * e2s;
            spaceR_[(size_t)i] += echoR_[(size_t)i] * e2s;
        }
        space_->setParams(&plain_[(size_t)spaceFirst_]);
        space_->process(spaceL_.data() + start, spaceR_.data() + start, len);
    }
    for (int i = 0; i < n; ++i) {
        outL[i] = mixL_[(size_t)i] + echoL_[(size_t)i] * echoRet + revL_[(size_t)i] * revRet + spaceL_[(size_t)i] * spaceRet;
        outR[i] = mixR_[(size_t)i] + echoR_[(size_t)i] * echoRet + revR_[(size_t)i] * revRet + spaceR_[(size_t)i] * spaceRet;
    }
    for (int start = 0; start < n; start += kControl) {
        const int len = std::min(kControl, n - start);
        master_->setParams(&plain_[(size_t)masterFirst_]);
        master_->process(outL + start, outR + start, len);
    }
    float pk = 0.f;
    for (int i = 0; i < n; ++i) pk = std::max(pk, std::max(std::fabs(outL[i]), std::fabs(outR[i])));
    masterMeter_ = std::max(pk, masterMeter_ * 0.9f);

    // ---- impulse response kernels: a slice of the pending builds (no allocation, bounded cost)
    const double budget = kBuildFlopsPerSample * n;
    space_->service(budget);
    for (auto& tr : tracks_) tr.corps->service(0.5 * budget);
    updatePreview(n, bpm);
}

// ------------------------------------------------------------------------------------------------
// Preview: the pattern of a track over the bars being played, from the same generators as the sound. The settings are
// the ones on the panel (without the LFOs, which would make it flicker). A few steps are computed per block, so that a
// long pattern never costs a block much; a run in progress is finished before a new one starts.
void Engine::updatePreview(int n, double bpm) {
    if (pvTrack_ < 0 || !pv_) return;
    PreviewRun& R = *pv_;
    if (!R.running) {
        // the tracks involved: a bass needs the track it follows (and that one, if it is a bass too)
        uint32_t mask = 0;
        for (int t = pvTrack_, k = 0; t < kNumTracks && k < kNumTracks && !(mask & (1u << t)); ++k) {
            mask |= 1u << t;
            const int q = tracks_[(size_t)t].seqFirst;
            if ((int)layout_.toPlain(q + SeqP::Algo, norm_[(size_t)(q + SeqP::Algo)]) != (int)SeqAlgo::Bass) break;
            t = std::clamp((int)layout_.toPlain(q + SeqP::BSource, norm_[(size_t)(q + SeqP::BSource)]), 0, kNumTracks - 1);
        }
        const int bpb = beatsPerBar();
        const auto glob = [&](int g) { return layout_.toPlain(globFirst_ + g, norm_[(size_t)(globFirst_ + g)]); };
        double from, span, step = 1.0;
        if (pvTrack_ == kNumTracks) {  // the whole progression
            span = kBarsPerChord[std::clamp((int)glob(GlobP::BarsPerChord), 0, 4)] * bpb * std::clamp((int)glob(GlobP::Changes), 1, kMaxChanges);
        } else {
            const int d = tracks_[(size_t)pvTrack_].seqFirst + SeqP::Division;
            step = divisionBeats((int)layout_.toPlain(d, norm_[(size_t)d]));
            span = (double)bpb * (step >= 3.0 ? 8 : step >= 1.0 ? 4 : 2);
        }
        from = std::floor(beat_ / span + 1e-9) * span;
        uint64_t h = fnv(fnv(fnv(1469598103934665603ull, (float)from), (float)span), (float)tunVersion_);
        h = fnv(h, (float)(pvTrack_ + 1));
        for (int g = GlobP::Tonic; g <= GlobP::KeyChord; ++g) h = fnv(h, norm_[(size_t)(globFirst_ + g)]);
        for (int i = 0; i < numHeld_; ++i) h = fnv(h, held_[i]);
        for (int t = 0; t < kNumTracks; ++t)
            if (mask & (1u << t))
                for (int k = 0; k < SeqP::Count; ++k)
                    if (k != SeqP::Mute) h = fnv(h, norm_[(size_t)(tracks_[(size_t)t].seqFirst + k)]);
        if (h == pvHash_) return;
        pvHash_ = h;
        R.track = pvTrack_; R.mask = mask; R.bpb = bpb; R.from = from; R.span = span; R.stepBeats = step;
        for (int g = 0; g < GlobP::Count; ++g) R.G[g] = glob(g);
        if (R.track == kNumTracks) { previewChords(); return; }
        double lead = 2.0 * bpb;  // run-up: voice leading and the notes held from the bars before
        for (int t = 0; t < kNumTracks; ++t) {
            if (!(mask & (1u << t))) continue;
            const int q = tracks_[(size_t)t].seqFirst;
            for (int k = 0; k < SeqP::Count; ++k) R.P[t][k] = layout_.toPlain(q + k, norm_[(size_t)(q + k)]);
            R.P[t][SeqP::Mute] = 0.f;
            if ((int)R.P[t][SeqP::Algo] == (int)SeqAlgo::Euclid && R.P[t][SeqP::Melody] > 0.f) {
                // the melodic walk starts again with each phrase: run from there
                const double ph = divisionBeats((int)R.P[t][SeqP::Division]) * std::max(1, (int)R.P[t][SeqP::Steps]) * std::max(1, (int)R.P[t][SeqP::PhraseLen]);
                lead = std::max(lead, R.P[t][SeqP::Lock] > 0.5f ? std::fmod(from, ph) + ph : 32.0);
            }
        }
        R.pos = std::max(0.0, from - std::min(lead, 96.0));
        for (int t = 0; t < kNumTracks; ++t) {
            if (!(mask & (1u << t))) continue;
            R.seq[t].~SeqTrack();  // (in place: no large temporary on the audio thread's stack)
            new (&R.seq[t]) SeqTrack();
            R.seq[t].setIndex(t);
            if (R.pos > 0.0) R.seq[t].seedVoicing(tracks_[(size_t)t].seq, R.pos);
            const bool shown = t == R.track;
            R.seq[t].setTap(shown ? R.tap : R.tap + kPreviewNotes, shown ? kPreviewNotes : 0, from, from + span);
        }
        R.running = R.first = true;
        return;
    }
    const double end = R.from + R.span;
    // about 8 steps per 128 samples; a hair first, because a bass only follows the notes that come after its own start
    const double chunk = R.first ? 1e-3 : std::max(0.125, 8.0 * std::max(n, 32) / 128.0 * R.stepBeats);
    R.first = false;
    const double b1 = std::min(end, R.pos + chunk);
    SeqTrack* all[kNumTracks];
    for (int t = 0; t < kNumTracks; ++t) all[t] = &R.seq[t];
    for (int pass = 0; pass < 2; ++pass)
        for (int t = 0; t < kNumTracks; ++t) {
            if (!(R.mask & (1u << t)) || (pass == 1) != ((int)R.P[t][SeqP::Algo] == (int)SeqAlgo::Bass)) continue;
            int none = 0;
            R.seq[t].process(R.pos, b1, 1.0, bpm, R.P[t], R, all, nullptr, none, 0);
        }
    R.pos = b1;
    if (b1 < end - 1e-9) return;
    R.running = false;
    const int count = R.seq[R.track].tapCount();
    pvOut_[0] = (float)R.track; pvOut_[1] = (float)R.from; pvOut_[2] = (float)R.span; pvOut_[3] = (float)count;
    for (int k = 0; k < count; ++k) {
        float* o = &pvOut_[(size_t)(4 + k * 4)];
        o[0] = (float)(R.tap[k].on - R.from); o[1] = (float)R.tap[k].len; o[2] = tmap_.pitch(R.tap[k].note); o[3] = R.tap[k].vel;
    }
    ++pvSerial_;
}

void Engine::previewChords() {
    PreviewRun& R = *pv_;
    const int changes = std::clamp((int)R.G[GlobP::Changes], 1, kMaxChanges);
    const double len = R.span / changes;
    float plainG[GlobP::Count];  // the same progression without its mutations
    std::copy(R.G, R.G + GlobP::Count, plainG);
    plainG[GlobP::Mutation] = 0.f;
    ProgCache base;
    int count = 0;
    for (int c = 0; c < changes; ++c) {
        HarmonyContext H, H0;
        R.harmonyAt(R.from + c * len + 1e-6, H);
        harmonyFor(plainG, R.bpb, R.from + c * len + 1e-6, base, H0);
        bool mutated = H.chord.root != H0.chord.root || H.chord.n != H0.chord.n;
        for (int k = 0; !mutated && k < H.chord.n; ++k) mutated = H.chord.iv[k] != H0.chord.iv[k];
        const int tonic = H.registerTonicKey(4), root = floorMod(H.chord.bass, H.keysPerPeriod());
        for (int k = 0; k < H.chord.n && count < kPreviewNotes; ++k) {
            const int pc = H.chord.pc(k);
            float* o = &pvOut_[(size_t)(4 + 4 * count++)];
            o[0] = (float)(c * len); o[1] = (float)len; o[2] = tmap_.pitch((float)(tonic + pc));
            o[3] = (pc == root ? 1.f : 0.6f) + (mutated ? 2.f : 0.f);
        }
    }
    pvOut_[0] = (float)kNumTracks; pvOut_[1] = (float)R.from; pvOut_[2] = (float)R.span; pvOut_[3] = (float)count;
    ++pvSerial_;
}


void Engine::recordNotes(Track& tr, double b0, double beatsPerSample) {
    for (int k = 0; k < tr.numEvents; ++k) {
        const SeqNoteEvent& e = tr.events[k];
        const double at = b0 + e.offset * beatsPerSample;
        if (e.on) {
            Track::NoteRec& r = tr.notes[tr.noteHead];
            r = Track::NoteRec{at, -1.0, tmap_.pitch(e.note), e.vel, e.note};
            tr.noteHead = (tr.noteHead + 1) % Track::kNoteRecs;
            tr.noteCount = std::min(tr.noteCount + 1, Track::kNoteRecs);
        } else {
            for (int j = 1; j <= tr.noteCount; ++j) {
                Track::NoteRec& r = tr.notes[(tr.noteHead - j + Track::kNoteRecs) % Track::kNoteRecs];
                if (r.end < 0.0 && std::fabs(r.key - e.note) < 0.01f) { r.end = at; break; }
            }
        }
    }
}

void Engine::uiFrame(int scopeTrack, float* out) const {
    std::fill(out, out + kUiFrameSize, 0.f);
    out[0] = (float)uiChordIndex_;
    out[1] = (float)prog_.prog.count;
    out[2] = (float)beat_;
    out[3] = masterMeter_;
    for (int k = 0; k < kNumLfos; ++k) out[4 + k] = lfoOut_[k];
    for (int t = 0; t < kNumTracks; ++t) {
        const TrackUi u = trackUi(t);
        float* o = out + 8 + t * 8;
        o[0] = (float)u.step; o[1] = (float)u.cycleLen; o[2] = u.activity; o[3] = u.meter; o[4] = tmap_.pitch(u.lastNote);
        o[5] = (float)(uint32_t)(u.pattern & 0xFFFFFFu);
        o[6] = (float)(uint32_t)((u.pattern >> 24) & 0xFFFFFFu);
        o[7] = (float)(uint32_t)((u.pattern >> 48) & 0xFFFFu);
    }
    if (const auto* te = static_cast<const TapeEcho*>(echo_.get())) {
        const double nom = te->nominalSpeed();
        out[56] = nom > 0.0 ? (float)(te->motorSpeed() / nom) : 0.f;
        out[57] = te->loopActive() ? 1.f : 0.f;
    }
    out[58] = playing_ ? 1.f : 0.f;
    out[59] = plain_.empty() ? 0.f : plain_[(size_t)(globFirst_ + GlobP::Tempo)];
    int mask = 0;
    for (int t = 0; t < kNumTracks; ++t) if (tracks_[(size_t)t].droneOn) mask |= 1 << t;
    out[60] = (float)mask;
    out[61] = (float)bank_.loaded();
    out[62] = space_->building() ? 2.f : (space_->ready() ? 1.f : 0.f);
    if (scopeTrack < 0 || scopeTrack >= kNumTracks || !prepared_) return;
    const Track& tr = tracks_[(size_t)scopeTrack];
    if (tr.scope.empty()) return;
    // Stable trigger: a rich waveform crosses zero several times per period, so the window is aligned on the
    // FUNDAMENTAL: the signal is low-passed (2 one-pole stages near the last note's frequency; constant phase lag
    // for a steady pitch) and the newest upward zero crossing that follows a dip below -h (hysteresis) is taken.
    const int N = Track::kScope, W = kUiScope, kSearch = 1024, kWarm = 256;
    const int s0 = N - W - kSearch - kWarm;  // first offset of the filtered region
    const float f0 = 440.f * std::exp2((std::clamp(tr.seq.uiLastNote(), 0.f, 127.f) - 69.f) / 12.f);
    const float fc = std::clamp(1.5f * f0, 40.f, 2000.f);
    const float a = std::exp(-6.2831853f * fc / (float)sr_);
    float lp[kSearch + kWarm];
    float y1 = 0.f, y2 = 0.f, pk = 0.f;
    for (int j = 0; j < kSearch + kWarm; ++j) {
        const float x = tr.scope[(size_t)((tr.scopePos + s0 + j) & (N - 1))];
        y1 = x + a * (y1 - x);
        y2 = y1 + a * (y2 - y1);
        lp[j] = y2;
        if (j >= kWarm) pk = std::max(pk, std::fabs(y2));
    }
    const float h = 0.2f * pk;
    // Among those crossings, the window that best continues the previous frame wins (chords, bowed noise and
    // vibrato are not strictly periodic: the newest crossing alone still jumps between shapes).
    int startOff = N - W;  // offset from the oldest sample (no trigger found: the newest window)
    const bool havePrev = scopePrevTrack_ == scopeTrack;
    float bestScore = -2.f;
    bool armed = false;
    for (int j = kWarm; j < kSearch + kWarm; ++j) {
        if (lp[j] < -h) armed = true;
        if (!(armed && lp[j - 1] <= 0.f && lp[j] > 0.f)) continue;
        armed = false;
        const int off = s0 + j;
        if (!havePrev) { startOff = off; continue; }  // no history: the newest crossing
        float xy = 0.f, xx = 1e-20f;
        for (int i = 0; i < W; i += 2) {
            const float x = tr.scope[(size_t)((tr.scopePos + off + i) & (N - 1))];
            xy += x * scopePrev_[(size_t)i];
            xx += x * x;
        }
        const float score = xy / std::sqrt(xx) + 1e-4f * (float)j;  // ties: the newest
        if (score > bestScore) { bestScore = score; startOff = off; }
    }
    for (int i = 0; i < W; ++i) out[64 + i] = scopePrev_[(size_t)i] = tr.scope[(size_t)((tr.scopePos + startOff + i) & (N - 1))];
    scopePrevTrack_ = scopeTrack;
    float* nb = out + kUiNotesAt;
    for (int j = 0; j < std::min(tr.noteCount, kUiNotes); ++j) {
        const Track::NoteRec& r = tr.notes[(tr.noteHead - 1 - j + Track::kNoteRecs) % Track::kNoteRecs];
        nb[j * 4 + 0] = (float)(r.start - beat_);
        nb[j * 4 + 1] = r.end < 0.0 ? 1e6f : (float)(r.end - beat_);
        nb[j * 4 + 2] = r.note;
        nb[j * 4 + 3] = r.vel;
    }
}

// ------------------------------------------------------------------------------------------------ tuning
const Tuning& Engine::activeTuning() const {
    const int idx = (int)plain_[(size_t)(globFirst_ + GlobP::Tuning)];
    if (idx == importedTuningIndex()) return hasImported_ ? imported_ : builtinTuning(0);
    return builtinTuning(idx);
}

bool Engine::importScala(const char* scl, int sclLen, const char* kbm, int kbmLen, char* err, int errLen) {
    Tuning t;
    if (!parseScl(scl, sclLen, t, err, errLen)) return false;
    if (kbm && kbmLen > 0) {
        if (!parseKbm(kbm, kbmLen, t.kbm, err, errLen)) return false;
        t.hasKbm = true;
    }
    setImportedTuning(t);
    return true;
}

void Engine::setImportedTuning(const Tuning& t) {
    imported_ = t;
    hasImported_ = true;
    ++importSerial_;
}

void Engine::clearImportedTuning() {
    hasImported_ = false;
    ++importSerial_;
}

void Engine::updateTuning() {
    const float* G = &plain_[(size_t)globFirst_];
    const int idx = (int)G[GlobP::Tuning];
    const float* ext = (extTable_ && idx == 0 && (int)G[GlobP::Mts] == (int)MtsMode::Client) ? extTable_ : nullptr;
    uint64_t h = 1469598103934665603ull;
    for (int g : {GlobP::Tuning, GlobP::Tonic, GlobP::Scale, GlobP::Anchor, GlobP::TuningAmount, GlobP::Diapason}) h = fnv(h, G[g]);
    h = fnv(h, (float)importSerial_);
    h = fnv(h, ext ? 1.f : 0.f);
    if (h == tunHash_) return;
    tunHash_ = h;
    tmap_.build(activeTuning(), (int)G[GlobP::Tonic], (int)G[GlobP::Scale], (int)G[GlobP::Anchor], G[GlobP::TuningAmount],
                G[GlobP::Diapason]);
    tmap_.ext = ext;
    ++tunVersion_;
}

float Engine::startPitch(Track& tr, float key) {
    const float p = tmap_.pitch(key);
    if (tr.numSounding == Track::kSounding) {  // full: forget the oldest (its note-off falls back to the mapping)
        for (int i = 1; i < Track::kSounding; ++i) tr.sounding[i - 1] = tr.sounding[i];
        --tr.numSounding;
    }
    tr.sounding[tr.numSounding++] = Track::Sounding{key, p};
    return p;
}

float Engine::endPitch(Track& tr, float key) {
    for (int i = 0; i < tr.numSounding; ++i)
        if (tr.sounding[i].key == key) {
            const float p = tr.sounding[i].pitch;
            for (int j = i + 1; j < tr.numSounding; ++j) tr.sounding[j - 1] = tr.sounding[j];
            --tr.numSounding;
            return p;
        }
    return tmap_.pitch(key);
}

float Engine::soundingPitch(const Track& tr, float key) const {
    for (int i = tr.numSounding - 1; i >= 0; --i)
        if (tr.sounding[i].key == key) return tr.sounding[i].pitch;
    return tmap_.pitch(key);
}

// ------------------------------------------------------------------------------------------------ MIDI out
void Engine::midiTracks(int n, bool play, bool started, bool stopped, double b0, double samplesPerBeat) {
    const float* G = &plain_[(size_t)globFirst_];
    if (midiPanic_) { midiGen_.allOff(0); midiPanic_ = false; }
    if (midiResync_) { midiGen_.resync(0); midiResync_ = false; if (clockRunning_) clockRunning_ = false; }
    midiGen_.configure((int)G[GlobP::MidiPitch], (int)G[GlobP::BendRange], 0);

    // ---- notes of the tracks sent to MIDI
    for (int t = 0; t < kNumTracks; ++t) {
        Track& tr = tracks_[(size_t)t];
        const float* M = &plain_[(size_t)tr.mixFirst];
        const int dest = std::clamp((int)M[MixP::Dest], 0, 2);
        const int chan = std::clamp((int)M[MixP::Channel], 1, 16) - 1;
        const int transp = (int)M[MixP::Transpose], lo = (int)M[MixP::NoteLo], hi = (int)M[MixP::NoteHi];
        if (dest != tr.midiDest || chan != tr.midiChan || transp != tr.midiTransp || lo != tr.midiLo || hi != tr.midiHi) {
            midiGen_.trackOff(0, t);  // the sounding notes end where they started
            const bool wasInternal = tr.midiDest != (int)TrackDest::Midi, isInternal = dest != (int)TrackDest::Midi;
            if (wasInternal && !isInternal && tr.active >= 0) {  // the voice rings out, then is skipped
                tr.inst[tr.active]->allNotesOff(false);
                tr.numSounding = 0;
            }
            tr.midiDest = dest; tr.midiChan = chan; tr.midiTransp = transp; tr.midiLo = lo; tr.midiHi = hi;
        }
        if (dest == (int)TrackDest::Internal) continue;
        for (int k = 0; k < tr.numEvents; ++k) {
            const SeqNoteEvent& e = tr.events[k];
            if (!e.on) { midiGen_.noteOff(e.offset, t, e.note); continue; }
            MidiOutGen::Note nt;
            nt.track = t; nt.key = e.note; nt.pitch = tmap_.pitch(e.note); nt.pitchNoRef = nt.pitch - (float)tmap_.offset;
            nt.vel = e.vel; nt.channel = chan; nt.transpose = transp; nt.lo = lo; nt.hi = hi;
            nt.keysPerPeriod = tmap_.degree ? tmap_.P : 12;
            if (tmap_.ext && !tmap_.degree) nt.pitchNoRef = nt.pitch;
            midiGen_.noteOn(e.offset, nt);
        }
    }

    // ---- clock (24 per quarter note), start / continue / stop, song position (in sixteenths)
    const bool clockOn = G[GlobP::MidiClock] > 0.5f;
    auto spp = [&](int offset, long long sixteenths) {
        const int v = (int)std::clamp(sixteenths, 0LL, 16383LL);
        midiGen_.push3(offset, 0xF2, (uint8_t)(v & 0x7F), (uint8_t)(v >> 7));
    };
    auto resume = [&](double beat) {  // song position at the next sixteenth, then Continue
        const long long six = (long long)std::ceil(beat * 4.0 - 1e-9);
        spp(0, six);
        midiGen_.push1(0, 0xFB);
        nextTick_ = six * 6;
    };
    if (!clockOn) {
        if (clockRunning_) { midiGen_.push1(0, 0xFC); clockRunning_ = false; }
        clockOn_ = false;
    } else {
        if (play && (!clockRunning_ || started)) {
            if (b0 < 1e-9) { spp(0, 0); midiGen_.push1(0, 0xFA); nextTick_ = 0; }
            else resume(b0);
            clockRunning_ = true;
        } else if (play && clockRunning_ && std::fabs(b0 - lastBlockEndBeat_) > 1e-6) {  // host jump (loop, locate)
            midiGen_.push1(0, 0xFC);
            resume(b0);
        }
        if (stopped && clockRunning_) { midiGen_.push1(0, 0xFC); clockRunning_ = false; }
        if (play && clockRunning_) {
            // each tick on the sample where its beat falls; a tick within 1/20 sample of the next block (rounding of the
            // accumulated beat position) waits for that block's first sample
            for (;;) {
                const double at = ((double)nextTick_ / 24.0 - b0) * samplesPerBeat;
                if (at >= n - 0.05) break;
                if (at >= -0.05) midiGen_.push1(std::clamp((int)std::floor(at + 0.05), 0, n - 1), 0xF8);
                ++nextTick_;
            }
        }
        clockOn_ = true;
    }
    if (!midiSplit_) midiGen_.finish();
}

}  // namespace pnb
