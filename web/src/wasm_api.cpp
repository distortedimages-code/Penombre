// Penombre — C API exported to WebAssembly (used by web/worklet.js).
#include <cstdint>
#include <cstring>
#include <string>

#include "Engine.h"
#include "UiJson.h"

#define PNB_EXPORT extern "C" __attribute__((used, visibility("default")))

namespace {
pnb::Engine* g_engine = nullptr;
float* g_outL = nullptr;
float* g_outR = nullptr;
std::string g_str;
float g_frame[pnb::Engine::kUiFrameSize];
char g_tuningError[160] = {};
uint8_t g_midi[1 << 16];
}  // namespace

PNB_EXPORT int pnb_create(double sampleRate, int maxBlock) {
    if (!g_engine) g_engine = new pnb::Engine();
    g_engine->prepare(sampleRate, maxBlock);
    delete[] g_outL;
    delete[] g_outR;
    g_outL = new float[(size_t)maxBlock];
    g_outR = new float[(size_t)maxBlock];
    return g_engine->layout().size();
}

PNB_EXPORT float* pnb_out_l() { return g_outL; }
PNB_EXPORT float* pnb_out_r() { return g_outR; }
PNB_EXPORT void pnb_process(int n) { g_engine->process(g_outL, g_outR, n); }

PNB_EXPORT void pnb_set_param(int i, float norm) { g_engine->setParamNorm(i, norm); }
PNB_EXPORT float pnb_get_param(int i) { return g_engine->paramNorm(i); }
PNB_EXPORT float pnb_get_mod_norm(int i) { return g_engine->paramModulatedNorm(i); }
PNB_EXPORT float pnb_to_norm(int i, float plain) { return g_engine->layout().toNorm(i, plain); }
PNB_EXPORT float pnb_to_plain(int i, float norm) { return g_engine->layout().toPlain(i, norm); }

PNB_EXPORT void pnb_note_on(int track, float note, float vel) { g_engine->liveNoteOn(track, note, vel); }
PNB_EXPORT void pnb_note_off(int track, float note) { g_engine->liveNoteOff(track, note); }
PNB_EXPORT void pnb_all_off() { g_engine->allNotesOff(); }

PNB_EXPORT void pnb_live_expr(int track, float note, float pressure, float timbre, float bend) {
    g_engine->liveExpression(track, note, pressure, timbre, bend);
}
PNB_EXPORT void pnb_live_gesture(int track, int active, float speed, float position, float pressure) {
    pnb::Instrument::LiveGesture g;
    g.active = active != 0; g.speed = speed; g.position = position; g.pressure = pressure;
    g_engine->liveGesture(track, g);
}
PNB_EXPORT void pnb_set_drone(int track, int on) { g_engine->setDrone(track, on != 0); }

PNB_EXPORT void pnb_set_mod(int lfo, int param, float amount) { g_engine->assignMod(lfo, param, amount); }
PNB_EXPORT float pnb_get_mod(int lfo, int param) { return g_engine->modAmount(lfo, param); }
PNB_EXPORT void pnb_clear_mods() {
    for (int k = 0; k < pnb::kNumLfos; ++k)
        for (int s = 0; s < pnb::kMaxModSlots; ++s) g_engine->setModSlot(k, s, -1, 0.f);
}

/// Interface frame (layout documented in Engine::uiFrame); `track` selects the scope / note history.
PNB_EXPORT float* pnb_ui_frame(int track) {
    g_engine->uiFrame(track, g_frame);
    return g_frame;
}
/// What track `t` is about to play (Engine::preview): 0..5, 6 = the chords, -1 = none.
PNB_EXPORT void pnb_preview_track(int t) { g_engine->setPreviewTrack(t); }
PNB_EXPORT int pnb_preview_serial() { return (int)g_engine->previewSerial(); }
PNB_EXPORT const float* pnb_preview() { return g_engine->preview(); }
PNB_EXPORT int pnb_preview_floats() { return g_engine->previewFloats(); }
PNB_EXPORT int pnb_ui_frame_size() { return pnb::Engine::kUiFrameSize; }

PNB_EXPORT const char* pnb_layout_json() { g_str = pnb::layoutJson(*g_engine); return g_str.c_str(); }
PNB_EXPORT const char* pnb_chords_json() { g_str = pnb::chordsJson(*g_engine); return g_str.c_str(); }
PNB_EXPORT const char* pnb_bass_json(int src, int dst) {
    g_str = pnb::changesJson(g_engine->bassExtractionChanges(src, dst));
    return g_str.c_str();
}

// ---- tuning (docs/TUNING.md)
/// Imports Scala text (.scl, optional .kbm, UTF-8, not NUL-terminated). 1 = ok, 0 = error (see pnb_tuning_json).
PNB_EXPORT int pnb_tuning_import(const char* scl, int sclLen, const char* kbm, int kbmLen) {
    g_tuningError[0] = 0;
    return g_engine->importScala(scl, sclLen, kbm, kbmLen, g_tuningError, (int)sizeof g_tuningError) ? 1 : 0;
}
PNB_EXPORT void pnb_tuning_clear() { g_engine->clearImportedTuning(); g_tuningError[0] = 0; }
PNB_EXPORT int pnb_tuning_version() { return (int)g_engine->tuningVersion(); }
PNB_EXPORT const char* pnb_tuning_json() { g_str = pnb::tuningJson(*g_engine, g_tuningError); return g_str.c_str(); }
PNB_EXPORT float pnb_key_pitch(float key) { return g_engine->keyPitch(key); }

// ---- MIDI output of the last pnb_process() call (docs/MIDI.md): packed as [offset u16][length u16][bytes]...
PNB_EXPORT int pnb_midi_pack() {
    int count = 0, n = 0;
    const pnb::MidiOutEvent* ev = g_engine->midiOut(count);
    for (int i = 0; i < count; ++i) {
        if (n + 4 + ev[i].len > (int)sizeof g_midi) break;
        g_midi[n++] = (uint8_t)(ev[i].offset & 0xFF);
        g_midi[n++] = (uint8_t)(ev[i].offset >> 8);
        g_midi[n++] = (uint8_t)(ev[i].len & 0xFF);
        g_midi[n++] = (uint8_t)(ev[i].len >> 8);
        std::memcpy(g_midi + n, ev[i].data, (size_t)ev[i].len);
        n += ev[i].len;
    }
    return n;
}
PNB_EXPORT uint8_t* pnb_midi_buf() { return g_midi; }
PNB_EXPORT void pnb_midi_resync() { g_engine->midiResync(); }

/// Impulse response `slot` (kImpulses, layout JSON "impulses"): decoded samples at their own sample rate.
/// Called from the worklet's message handler, between two audio blocks: it copies and analyses the IR
/// (a few ms for the longest room, once per file at start-up); the kernels are then built in small slices
/// inside pnb_process().
PNB_EXPORT int pnb_set_impulse(int slot, const float* L, const float* R, int frames, double sampleRate) {
    return g_engine->setImpulse(slot, L, R, frames, sampleRate) ? 1 : 0;
}
PNB_EXPORT int pnb_num_impulses() { return pnb::kNumImpulses; }

PNB_EXPORT void* pnb_malloc(int n) { return new char[(size_t)n]; }
PNB_EXPORT void pnb_free(void* p) { delete[] static_cast<char*>(p); }
