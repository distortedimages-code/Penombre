// Penombre — JSON descriptions shared by the web worklet and the plugin's web interface.
#include "UiJson.h"

#include <cmath>
#include <cstdio>

#include "Engine.h"
#include "Scenes.h"
#include "presets/PresetApply.h"
#include "Version.h"

namespace pnb {

void jsonEscape(std::string& out, const std::string& s) {
    out += '"';
    for (char c : s) {
        if (c == '"' || c == '\\') { out += '\\'; out += c; }
        else if ((unsigned char)c < 0x20) out += ' ';
        else out += c;
    }
    out += '"';
}

std::string layoutJson(const Engine& eng) {
    const auto& L = eng.layout();
    std::string g_str;
    g_str.reserve(400000);
    g_str += "{\"version\":"; jsonEscape(g_str, kVersion);
    g_str += ",\"params\":[";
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
        if (d.primary >= 0) { std::snprintf(buf, sizeof buf, ",\"primary\":%d", d.primary); g_str += buf; }
        if (!d.choices.empty()) {
            g_str += ",\"choices\":[";
            for (size_t c = 0; c < d.choices.size(); ++c) { if (c) g_str += ','; jsonEscape(g_str, d.choices[c]); }
            g_str += ']';
        }
        g_str += '}';
    }
    g_str += "],\"macros\":[";  // [macro, target, depth]
    for (size_t r = 0; r < L.macroRoutes.size(); ++r) {
        const MacroRoute& R = L.macroRoutes[r];
        std::snprintf(buf, sizeof buf, "%s[%d,%d,%g]", r ? "," : "", R.macro, R.target, R.depth);
        g_str += buf;
    }
    g_str += "],\"tracks\":[";
    for (int t = 0; t < kNumTracks; ++t) {
        if (t) g_str += ',';
        std::snprintf(buf, sizeof buf, "{\"seq\":%d,\"mix\":%d,\"eng\":[", eng.seqParam(t, 0), eng.mixParam(t, 0));
        g_str += buf;
        for (int e = 0; e < kNumEngineTypes; ++e) {
            std::snprintf(buf, sizeof buf, "%s%d", e ? "," : "", eng.engineParamFirst(t, e));
            g_str += buf;
        }
        std::snprintf(buf, sizeof buf, "],\"vfx\":%d}", eng.vfxParam(t, 0));
        g_str += buf;
    }
    std::snprintf(buf, sizeof buf, "],\"global\":%d,\"lfo\":[%d,%d,%d,%d]", eng.globalParam(0), eng.lfoParamFirst(0),
                  eng.lfoParamFirst(1), eng.lfoParamFirst(2), eng.lfoParamFirst(3));
    g_str += buf;
    // engines and their factory presets (values with ids relative to the track: "x", "vfx.x", "mix.x")
    g_str += ",\"engines\":[";
    for (int e = 0; e < kNumEngineTypes; ++e) {
        const EngineDesc& d = engineDesc(e);
        if (e) g_str += ',';
        g_str += "{\"id\":"; jsonEscape(g_str, d.id);
        g_str += ",\"name\":"; jsonEscape(g_str, d.name);
        g_str += ",\"presets\":[";
        for (int k = 0; k < numPresets(e); ++k) {
            const Preset& p = *presetOf(e, k);
            if (k) g_str += ',';
            g_str += "{\"name\":"; jsonEscape(g_str, p.name ? p.name : "");
            g_str += ",\"category\":"; jsonEscape(g_str, p.category ? p.category : "");
            g_str += ",\"description\":"; jsonEscape(g_str, p.description ? p.description : "");
            g_str += ",\"values\":[";
            for (size_t v = 0; v < p.values.size(); ++v) {
                g_str += v ? ",[" : "[";
                jsonEscape(g_str, p.values[v].id);
                std::snprintf(buf, sizeof buf, ",%g]", p.values[v].value);
                g_str += buf;
            }
            g_str += "]}";
        }
        g_str += "]}";
    }
    g_str += "]";
    g_str += ",\"scenes\":[";
    for (int s = 0; s < numScenes(); ++s) {
        const auto& sc = scene(s);
        if (s) g_str += ',';
        g_str += "{\"name\":"; jsonEscape(g_str, sc.name);
        g_str += ",\"desc\":"; jsonEscape(g_str, sc.description);
        // values: the presets the scene names (their values), then its own (presets/PresetApply.h: sceneChanges)
        g_str += ",\"values\":[";
        bool first = true;
        for (const auto& kv : sceneChanges(eng, sc)) {
            std::snprintf(buf, sizeof buf, "%s[%d,%g]", first ? "" : ",", kv.first, kv.second);
            g_str += buf;
            first = false;
        }
        g_str += "],\"presets\":[";  // [track, engine index, preset index]
        first = true;
        for (const auto& sp : scenePresets(sc)) {
            std::snprintf(buf, sizeof buf, "%s[%d,%d,%d]", first ? "" : ",", sp.first, sp.second.first, sp.second.second);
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
    // impulse responses to load (assets/ir, served as ir/<file> by the web build): slot = array index
    g_str += "],\"impulses\":[";
    for (int i = 0; i < kNumImpulses; ++i) {
        if (i) g_str += ',';
        g_str += "{\"file\":"; jsonEscape(g_str, kImpulses[i].file);
        g_str += ",\"name\":"; jsonEscape(g_str, kImpulses[i].name);
        std::snprintf(buf, sizeof buf, ",\"kind\":%d}", kImpulses[i].kind);
        g_str += buf;
    }
    g_str += "]}";
    return g_str;
}


std::string tuningJson(const TuningMap& tm, int index, bool hasImported, const Tuning* imported, const char* error,
                       int mtsState, uint32_t version) {
    std::string s;
    s.reserve(4096);
    char buf[96];
    const Tuning& t = tm.tuning ? *tm.tuning : builtinTuning(0);
    std::snprintf(buf, sizeof buf, "{\"version\":%u,\"index\":%d,\"name\":", version, index);
    s += buf;
    jsonEscape(s, t.name);
    s += ",\"desc\":";
    jsonEscape(s, t.desc);
    s += ",\"family\":";
    jsonEscape(s, tuningFamilyName(t.family));
    std::snprintf(buf, sizeof buf, ",\"degree\":%s,\"steps\":%d,\"period\":%.4f,\"tonic\":%d,\"tonicHz\":%.3f",
                  tm.degree ? "true" : "false", tm.P, tm.period, tm.tonic,
                  440.0 * std::pow(2.0, ((double)tm.pitch((float)(60 + tm.tonic)) - 69.0) / 12.0));
    s += buf;
    s += ",\"cents\":[";
    for (int k = 0; k < tm.P; ++k) { std::snprintf(buf, sizeof buf, "%s%.3f", k ? "," : "", tm.cents[k]); s += buf; }
    s += "],\"mode\":[";
    for (int k = 0; k < tm.modeSize; ++k) { std::snprintf(buf, sizeof buf, "%s%d", k ? "," : "", tm.mode[k]); s += buf; }
    s += "],\"modeName\":";
    jsonEscape(s, tm.modeName);
    std::snprintf(buf, sizeof buf, ",\"fixedMode\":%s,\"minor\":%s,\"anchorC\":%s", tm.fixedMode ? "true" : "false",
                  tm.minor ? "true" : "false", tm.anchorPc == 0 && tm.tonic != 0 && !tm.degree ? "true" : "false");
    s += buf;
    // tonic key of each register (octave parameter 0..8), so that key = registers[oct] + mode[i] + P * k
    s += ",\"registers\":[";
    for (int oct = 0; oct <= 8; ++oct) {
        const int key = tm.degree ? tm.K0 + tm.P * tm.registerPeriods(oct) : 12 * (oct + 1) + tm.tonic;
        std::snprintf(buf, sizeof buf, "%s%d", oct ? "," : "", key);
        s += buf;
    }
    s += "],\"pitches\":[";  // the scale of register 4, tuned (fractional MIDI notes)
    const int k4 = tm.degree ? tm.K0 : 60 + tm.tonic;
    for (int k = 0; k <= tm.modeSize; ++k) {
        const int key = k < tm.modeSize ? k4 + tm.mode[k] : k4 + tm.P;
        std::snprintf(buf, sizeof buf, "%s%.4f", k ? "," : "", (double)tm.pitch((float)key));
        s += buf;
    }
    s += "],\"imported\":";
    if (hasImported && imported) {
        s += "{\"name\":";
        jsonEscape(s, imported->name);
        std::snprintf(buf, sizeof buf, ",\"steps\":%d,\"period\":%.4f,\"kbm\":%s", imported->steps, imported->period,
                      imported->hasKbm ? "true" : "false");
        s += buf;
        int kt = 0;
        double hz = 440.0;
        if (kbmReference(*imported, kt, hz)) {  // the .kbm reference, as Tonique + Diapason
            std::snprintf(buf, sizeof buf, ",\"suggest\":{\"tonic\":%d,\"diapason\":%.4f}", kt, hz);
            s += buf;
        }
        s += '}';
    } else {
        s += "null";
    }
    s += ",\"error\":";
    jsonEscape(s, error ? error : "");
    std::snprintf(buf, sizeof buf, ",\"mts\":%d}", mtsState);
    s += buf;
    return s;
}

std::string tuningJson(const Engine& e, const char* error) {
    const int idx = (int)e.paramPlain(e.globalParam(GlobP::Tuning));
    return tuningJson(e.tuningMap(), idx, e.hasImportedTuning(), &e.importedTuning(), error, e.externalTuningActive() ? 1 : 0,
                      e.tuningVersion());
}

std::string chordsJson(const Engine& e) {
    std::string s = "[";
    for (int i = 0; i < e.chordCount(); ++i) {
        if (i) s += ',';
        jsonEscape(s, e.chordName(i));
    }
    s += "]";
    return s;
}

std::string changesJson(const std::vector<std::pair<int, float>>& changes) {
    std::string s = "[";
    char buf[64];
    bool first = true;
    for (const auto& c : changes) {
        std::snprintf(buf, sizeof buf, "%s[%d,%g]", first ? "" : ",", c.first, c.second);
        s += buf;
        first = false;
    }
    s += "]";
    return s;
}

}  // namespace pnb
