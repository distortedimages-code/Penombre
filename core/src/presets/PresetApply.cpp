// Penombre — applying factory presets and scenes (see PresetApply.h).
#include "PresetApply.h"

#include <cstdio>
#include <cstring>

#include "../Engine.h"
#include "../Scenes.h"

namespace pnb {

std::string presetParamId(int track, const char* engineId, const char* rel) {
    const std::string t = "t" + std::to_string(track + 1) + ".";
    if (!std::strncmp(rel, "vfx.", 4) || !std::strncmp(rel, "mix.", 4)) return t + rel;
    return t + engineId + "." + rel;
}

int engineIndexOf(const std::string& id) {
    for (int e = 0; e < kNumEngineTypes; ++e)
        if (id == engineDesc(e).id) return e;
    return -1;
}

int numPresets(int engine) {
    if (engine < 0 || engine >= kNumEngineTypes) return 0;
    const EngineDesc& d = engineDesc(engine);
    return d.presets ? (int)d.presets().size() : 0;
}

const Preset* presetOf(int engine, int k) {
    if (k < 0 || k >= numPresets(engine)) return nullptr;
    return &engineDesc(engine).presets()[(size_t)k];
}

int presetIndexOf(int engine, const std::string& name) {
    for (int k = 0; k < numPresets(engine); ++k)
        if (name == presetOf(engine, k)->name) return k;
    return -1;
}

std::vector<std::pair<int, float>> presetChanges(const Engine& e, int track, int engine, const Preset& p, bool resetFirst,
                                                 std::vector<std::string>* unknown) {
    std::vector<std::pair<int, float>> ch;
    if (track < 0 || track >= kNumTracks || engine < 0 || engine >= kNumEngineTypes) return ch;
    const ParamLayout& L = e.layout();
    const EngineDesc& d = engineDesc(engine);
    ch.push_back({e.mixParam(track, MixP::Engine), (float)engine});
    if (resetFirst) {
        for (int i = e.engineParamFirst(track, engine); i < e.engineParamEnd(track, engine); ++i) ch.push_back({i, L.def(i).def});
        for (int k = 0; k < VfxP::Count; ++k) {
            const int i = e.vfxParam(track, k);
            ch.push_back({i, L.def(i).def});
        }
    }
    for (const PresetValue& v : p.values) {
        const int i = L.indexOf(presetParamId(track, d.id, v.id));
        if (i < 0) {
            if (unknown) unknown->push_back(v.id);
#ifndef NDEBUG
            std::fprintf(stderr, "preset '%s' of %s: unknown parameter '%s' (ignored)\n", p.name, d.id, v.id);
#endif
            continue;
        }
        const ParamDef& pd = L.def(i);
        const float x = v.value < pd.min ? pd.min : (v.value > pd.max ? pd.max : v.value);
        ch.push_back({i, x});
    }
    return ch;
}

std::vector<std::pair<int, float>> presetChanges(const Engine& e, int track, int engine, int preset, bool resetFirst,
                                                 std::vector<std::string>* unknown) {
    const Preset* p = presetOf(engine, preset);
    if (!p) return {};
    return presetChanges(e, track, engine, *p, resetFirst, unknown);
}

std::vector<std::pair<int, std::pair<int, int>>> scenePresets(const Scene& s) {
    std::vector<std::pair<int, std::pair<int, int>>> out;
    for (const ScenePreset& sp : s.presets) {
        const int e = engineIndexOf(sp.engine);
        const int k = e >= 0 ? presetIndexOf(e, sp.preset) : -1;
        if (k < 0 || sp.track < 0 || sp.track >= kNumTracks) {
#ifndef NDEBUG
            std::fprintf(stderr, "scene '%s': no preset '%s' in engine '%s' (ignored)\n", s.name.c_str(), sp.preset.c_str(),
                         sp.engine.c_str());
#endif
            continue;
        }
        out.push_back({sp.track, {e, k}});
    }
    return out;
}

std::vector<std::pair<int, float>> sceneChanges(const Engine& e, const Scene& s) {
    std::vector<std::pair<int, float>> ch;
    for (const auto& sp : scenePresets(s)) {
        const auto pc = presetChanges(e, sp.first, sp.second.first, sp.second.second, false);
        ch.insert(ch.end(), pc.begin(), pc.end());
    }
    const ParamLayout& L = e.layout();
    for (const auto& kv : s.values) {
        const int i = L.indexOf(kv.first);
        if (i >= 0) ch.push_back({i, kv.second});
    }
    return ch;
}

}  // namespace pnb
