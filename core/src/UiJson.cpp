// Penombre — JSON descriptions shared by the web worklet and the plugin's web interface.
#include "UiJson.h"

#include <cstdio>

#include "Engine.h"
#include "Scenes.h"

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
    for (int t = 0; t < kNumTracks; ++t) {
        if (t) g_str += ',';
        std::snprintf(buf, sizeof buf, "{\"seq\":%d,\"mix\":%d,\"eng\":[", eng.seqParam(t, 0), eng.mixParam(t, 0));
        g_str += buf;
        for (int e = 0; e < kNumEngineTypes; ++e) {
            std::snprintf(buf, sizeof buf, "%s%d", e ? "," : "", eng.engineParamFirst(t, e));
            g_str += buf;
        }
        g_str += "]}";
    }
    std::snprintf(buf, sizeof buf, "],\"global\":%d,\"lfo\":[%d,%d,%d,%d]", eng.globalParam(0), eng.lfoParamFirst(0),
                  eng.lfoParamFirst(1), eng.lfoParamFirst(2), eng.lfoParamFirst(3));
    g_str += buf;
    g_str += ",\"scenes\":[";
    for (int s = 0; s < numScenes(); ++s) {
        const auto& sc = scene(s);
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
