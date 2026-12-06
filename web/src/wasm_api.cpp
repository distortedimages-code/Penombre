// Penombre — C API exported to WebAssembly (used by web/worklet.js).
#include <cstdio>
#include <cstring>
#include <string>

#include "Engine.h"
#include "Scenes.h"

#define PNB_EXPORT extern "C" __attribute__((used, visibility("default")))

namespace {
pnb::Engine* g_engine = nullptr;
float* g_outL = nullptr;
float* g_outR = nullptr;
std::string g_str;
float g_ui[256];

void jsonEscape(std::string& out, const std::string& s) {
    out += '"';
    for (char c : s) {
        if (c == '"' || c == '\\') { out += '\\'; out += c; }
        else if ((unsigned char)c < 0x20) out += ' ';
        else out += c;
    }
    out += '"';
}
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

PNB_EXPORT void pnb_set_mod(int lfo, int param, float amount) { g_engine->assignMod(lfo, param, amount); }
PNB_EXPORT float pnb_get_mod(int lfo, int param) { return g_engine->modAmount(lfo, param); }
PNB_EXPORT void pnb_clear_mods() {
    for (int k = 0; k < pnb::kNumLfos; ++k)
        for (int s = 0; s < pnb::kMaxModSlots; ++s) g_engine->setModSlot(k, s, -1, 0.f);
}

/// UI snapshot: [0] chordIndex [1] chordCount [2] beat [3] masterMeter [4..7] lfo values
/// then per track (6 x 6): step, cycleLen, activity, meter, lastNote, patternLo(as float bits ignored)
PNB_EXPORT float* pnb_ui() {
    g_ui[0] = (float)g_engine->chordIndex();
    g_ui[1] = (float)g_engine->chordCount();
    g_ui[2] = (float)g_engine->beatPosition();
    g_ui[3] = g_engine->masterMeter();
    for (int k = 0; k < pnb::kNumLfos; ++k) g_ui[4 + k] = g_engine->lfoValue(k);
    for (int t = 0; t < pnb::kNumTracks; ++t) {
        const auto u = g_engine->trackUi(t);
        float* o = g_ui + 8 + t * 8;
        o[0] = (float)u.step; o[1] = (float)u.cycleLen; o[2] = u.activity; o[3] = u.meter; o[4] = u.lastNote;
        o[5] = (float)(uint32_t)(u.pattern & 0xFFFFFFu);
        o[6] = (float)(uint32_t)((u.pattern >> 24) & 0xFFFFFFu);
        o[7] = (float)(uint32_t)((u.pattern >> 48) & 0xFFFFu);
    }
    return g_ui;
}

PNB_EXPORT const char* pnb_layout_json() {
    const auto& L = g_engine->layout();
    g_str.clear();
    g_str.reserve(400000);
    g_str += "{\"params\":[";
    char buf[128];
    for (int i = 0; i < L.size(); ++i) {
        const auto& d = L.def(i);
        if (i) g_str += ',';
        g_str += "{\"id\":"; jsonEscape(g_str, d.id);
        g_str += ",\"name\":"; jsonEscape(g_str, d.name);
        g_str += ",\"page\":"; jsonEscape(g_str, d.page);
        g_str += ",\"section\":"; jsonEscape(g_str, d.section);
        std::snprintf(buf, sizeof buf, ",\"type\":%d,\"min\":%g,\"max\":%g,\"def\":%g,\"skew\":%g,\"mod\":%d", (int)d.type,
                      d.min, d.max, d.def, d.skew, d.modulatable ? 1 : 0);
        g_str += buf;
        g_str += ",\"unit\":"; jsonEscape(g_str, d.unit);
        if (!d.choices.empty()) {
            g_str += ",\"choices\":[";
            for (size_t c = 0; c < d.choices.size(); ++c) { if (c) g_str += ','; jsonEscape(g_str, d.choices[c]); }
            g_str += ']';
        }
        g_str += '}';
    }
    g_str += "],\"tracks\":[";
    for (int t = 0; t < pnb::kNumTracks; ++t) {
        if (t) g_str += ',';
        std::snprintf(buf, sizeof buf, "{\"seq\":%d,\"mix\":%d,\"eng\":[", g_engine->seqParam(t, 0), g_engine->mixParam(t, 0));
        g_str += buf;
        for (int e = 0; e < pnb::kNumEngineTypes; ++e) {
            std::snprintf(buf, sizeof buf, "%s%d", e ? "," : "", g_engine->engineParamFirst(t, e));
            g_str += buf;
        }
        g_str += "]}";
    }
    std::snprintf(buf, sizeof buf, "],\"global\":%d,\"lfo\":[%d,%d,%d,%d]", g_engine->globalParam(0), g_engine->lfoParamFirst(0),
                  g_engine->lfoParamFirst(1), g_engine->lfoParamFirst(2), g_engine->lfoParamFirst(3));
    g_str += buf;
    g_str += ",\"scenes\":[";
    for (int s = 0; s < pnb::numScenes(); ++s) {
        const auto& sc = pnb::scene(s);
        if (s) g_str += ',';
        g_str += "{\"name\":"; jsonEscape(g_str, sc.name);
        g_str += ",\"desc\":"; jsonEscape(g_str, sc.description);
        g_str += ",\"values\":[";
        bool first = true;
        for (const auto& kv : sc.values) {
            const int idx = L.indexOf(kv.first);
            if (idx < 0) continue;
            std::snprintf(buf, sizeof buf, "%s[%d,%g]", first ? "" : ",", idx, kv.second);
            g_str += buf;
            first = false;
        }
        g_str += "],\"mods\":[";
        first = true;
        for (const auto& m : sc.mods) {
            const int idx = L.indexOf(m.paramId);
            if (idx < 0) continue;
            std::snprintf(buf, sizeof buf, "%s[%d,%d,%g]", first ? "" : ",", m.lfo, idx, m.amount);
            g_str += buf;
            first = false;
        }
        g_str += "]}";
    }
    g_str += "]}";
    return g_str.c_str();
}

PNB_EXPORT const char* pnb_chords_json() {
    g_str = "[";
    for (int i = 0; i < g_engine->chordCount(); ++i) {
        if (i) g_str += ',';
        jsonEscape(g_str, g_engine->chordName(i));
    }
    g_str += "]";
    return g_str.c_str();
}

PNB_EXPORT const char* pnb_bass_json(int src, int dst) {
    g_str = "[";
    bool first = true;
    char buf[64];
    for (const auto& c : g_engine->bassExtractionChanges(src, dst)) {
        std::snprintf(buf, sizeof buf, "%s[%d,%g]", first ? "" : ",", c.first, c.second);
        g_str += buf;
        first = false;
    }
    g_str += "]";
    return g_str.c_str();
}

PNB_EXPORT void* pnb_malloc(int n) { return new char[(size_t)n]; }
PNB_EXPORT void pnb_free(void* p) { delete[] static_cast<char*>(p); }
