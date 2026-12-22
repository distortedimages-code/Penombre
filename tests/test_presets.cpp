// Penombre — applying factory presets (presets/PresetApply.h): engine selection, defaults of the engine (macros
// included) and of the voice effects, relative ids, unknown ids, scenes that name presets, and the factory
// presets of every engine (their ids must all exist).
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "Engine.h"
#include "Scenes.h"
#include "UiJson.h"
#include "presets/PresetApply.h"

using namespace pnb;
static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; std::printf("FAIL: " __VA_ARGS__); std::printf("\n"); } } while (0)

int main() {
    Engine e;
    e.prepare(48000, 256);
    const ParamLayout& L = e.layout();
    auto idx = [&](const std::string& id) { const int i = L.indexOf(id); if (i < 0) std::printf("missing %s\n", id.c_str()); return i; };
    auto plain = [&](const std::string& id) { return e.paramPlain(idx(id)); };
    auto set = [&](const std::string& id, float v) { const int i = idx(id); e.setParamNorm(i, L.toNorm(i, v)); };
    const int lames = engineIndexOf("lames");
    CHECK(lames == (int)EngineType::Lames, "engine id lookup %d", lames);
    CHECK(engineIndexOf("nope") == -1, "unknown engine id");
    CHECK(presetParamId(1, "lames", "hardness") == "t2.lames.hardness", "relative engine id");
    CHECK(presetParamId(1, "lames", "vfx.rvmix") == "t2.vfx.rvmix", "relative vfx id");
    CHECK(presetParamId(1, "lames", "mix.body") == "t2.mix.body", "relative mix id");

    // a track whose sound was edited: another engine, odd values everywhere
    set("t2.mix.engine", 0);
    set("t2.lames.hardness", 0.9f);
    set("t2.lames.decay", 0.05f);
    set("t2.lames.m_strike", 80.f);  // a macro
    set("t2.vfx.reverb", 5);
    set("t2.vfx.rvdecay", 20.f);
    set("t2.vfx.chorus", 3);
    set("t2.mix.level", -20.f);
    set("t2.mix.body", 1);
    set("t3.lames.hardness", 0.1f);  // another track: untouched by the preset
    const Preset p{"Test Bells", "Test", "A preset for the test",
                   {{"hardness", 0.7f}, {"m_strike", 25.f}, {"vfx.reverb", 2.f}, {"vfx.rvmix", 35.f}, {"mix.body", 2.f},
                    {"bogus", 1.f}, {"vfx.bogus", 1.f}, {"position", 7.f}}};
    std::vector<std::string> unknown;
    const auto ch = presetChanges(e, 1, lames, p, true, &unknown);
    e.applyPlainChanges(ch);
    std::vector<float> l(256), r(256);
    e.process(l.data(), r.data(), 256);  // macros are evaluated in process()
    CHECK(plain("t2.mix.engine") == (float)lames, "engine selected: %g", plain("t2.mix.engine"));
    CHECK(std::fabs(e.paramNorm(idx("t2.lames.hardness")) - 0.7f) < 1e-6f, "preset value: %g", e.paramNorm(idx("t2.lames.hardness")));
    CHECK(std::fabs(plain("t2.lames.decay") - L.def(idx("t2.lames.decay")).def) < 1e-6f, "engine param reset: %g", plain("t2.lames.decay"));
    CHECK(plain("t2.lames.m_strike") == 25.f, "macro value %g", plain("t2.lames.m_strike"));
    CHECK(plain("t2.vfx.reverb") == 2.f && plain("t2.vfx.rvmix") == 35.f, "voice effects of the preset");
    CHECK(std::fabs(plain("t2.vfx.rvdecay") - 2.5f) < 1e-5f && plain("t2.vfx.chorus") == 0.f, "voice effects reset");
    CHECK(plain("t2.mix.body") == 2.f, "mix.body from the preset");
    CHECK(std::fabs(plain("t2.mix.level") + 20.f) < 1e-4f, "the level is not part of a preset: %g", plain("t2.mix.level"));
    CHECK(std::fabs(e.paramNorm(idx("t3.lames.hardness")) - 0.1f) < 1e-6f, "other track untouched");
    CHECK(plain("t2.lames.position") == 1.f, "out-of-range value clamped: %g", plain("t2.lames.position"));
    CHECK(unknown.size() == 2 && unknown[0] == "bogus" && unknown[1] == "vfx.bogus", "unknown ids reported (%zu)", unknown.size());
    // the macro offset reaches its target: hardness 0.7 + 25 % of the m_strike depth (0.4) = 0.8
    CHECK(std::fabs(L.toNorm(idx("t2.lames.hardness"), plain("t2.lames.hardness")) - 0.8f) < 2e-3f, "macro applied: %g",
          L.toNorm(idx("t2.lames.hardness"), plain("t2.lames.hardness")));
    // the reset covers exactly the engine's range and the voice effects
    {
        int n = 0;
        for (const auto& c : ch) if (c.first >= e.engineParamFirst(1, lames) && c.first < e.engineParamEnd(1, lames)) ++n;
        CHECK(n >= e.engineParamEnd(1, lames) - e.engineParamFirst(1, lames), "engine range reset (%d)", n);
        for (const auto& c : ch)
            CHECK(c.first == e.mixParam(1, MixP::Engine) || c.first == e.mixParam(1, MixP::Body) ||
                      (c.first >= e.engineParamFirst(1, lames) && c.first < e.engineParamEnd(1, lames)) ||
                      (c.first >= e.vfxParam(1, 0) && c.first < e.vfxParam(1, VfxP::Count)),
                  "change outside the track's sound: %s", L.def(c.first).id.c_str());
    }
    // without reset (scenes): only the engine and the preset values
    {
        const auto c2 = presetChanges(e, 0, lames, p, false);
        CHECK(c2.size() == 1 + 6, "no-reset changes: %zu", c2.size());
    }
    // factory presets of every engine: every id exists, the values are in range, names are unique
    int total = 0;
    for (int en = 0; en < kNumEngineTypes; ++en) {
        for (int k = 0; k < numPresets(en); ++k) {
            const Preset& q = *presetOf(en, k);
            std::vector<std::string> bad;
            presetChanges(e, 0, en, k, true, &bad);
            CHECK(bad.empty(), "%s / %s: %zu unknown ids (first: %s)", engineDesc(en).id, q.name, bad.size(), bad.empty() ? "" : bad[0].c_str());
            CHECK(presetIndexOf(en, q.name) == k, "%s: duplicate preset name %s", engineDesc(en).id, q.name);
            for (const auto& v : q.values) {
                const int i = L.indexOf(presetParamId(0, engineDesc(en).id, v.id));
                if (i >= 0) CHECK(v.value >= L.def(i).min - 1e-4f && v.value <= L.def(i).max + 1e-4f, "%s / %s: %s = %g out of range",
                                  engineDesc(en).id, q.name, v.id, v.value);
            }
            ++total;
        }
        std::printf("engine %-10s %2d presets\n", engineDesc(en).id, numPresets(en));
    }
    // Engine::applyPreset on a real preset when there is one
    for (int en = 0; en < kNumEngineTypes; ++en)
        if (numPresets(en) > 0) { CHECK(e.applyPreset(3, en, 0), "applyPreset %d", en); break; }
    CHECK(!e.applyPreset(3, lames, 999), "no such preset");
    // scenes: a scene that names a preset gets its values before its own
    {
        Scene sc{"Test", "", {{"t2.lames.hardness", 0.2f}}, {}};
        sc.presets.push_back({1, "lames", "Nope"});  // unknown names are skipped
        const auto c3 = sceneChanges(e, sc);
        CHECK(c3.size() == 1 && c3[0].first == idx("t2.lames.hardness"), "scene values (%zu)", c3.size());
        for (int en = 0; en < kNumEngineTypes; ++en)
            if (numPresets(en) > 0) {
                Scene s2{"Test2", "", {{"t1.vfx.rvmix", 12.f}}, {}};
                s2.presets.push_back({0, engineDesc(en).id, presetOf(en, 0)->name});
                const auto c4 = sceneChanges(e, s2);
                CHECK(c4.size() >= 2 && c4.back().first == idx("t1.vfx.rvmix") && c4.front().first == e.mixParam(0, MixP::Engine),
                      "scene preset first, then the scene's values");
                CHECK(scenePresets(s2).size() == 1, "scene preset resolved");
                break;
            }
    }
    // factory scenes: every preset, parameter and range exists, and each scene gives every track a sound
    for (int k = 0; k < numScenes(); ++k) {
        const Scene& sc = scene(k);
        CHECK(scenePresets(sc).size() == sc.presets.size(), "scene %s: %zu of %zu presets found", sc.name.c_str(),
              scenePresets(sc).size(), sc.presets.size());
        for (const auto& v : sc.values) {
            const int i = L.indexOf(v.first);
            CHECK(i >= 0, "scene %s: unknown parameter %s", sc.name.c_str(), v.first.c_str());
            if (i >= 0) CHECK(v.second >= L.def(i).min - 1e-4f && v.second <= L.def(i).max + 1e-4f, "scene %s: %s = %g out of range",
                              sc.name.c_str(), v.first.c_str(), v.second);
        }
        for (const auto& m : sc.mods) CHECK(L.indexOf(m.paramId) >= 0, "scene %s: unknown LFO target %s", sc.name.c_str(), m.paramId.c_str());
        for (int t = 0; t < kNumTracks; ++t) {
            bool named = false;
            for (const auto& q : sc.presets) if (q.track == t) named = true;
            CHECK(named, "scene %s: track %d has no preset", sc.name.c_str(), t + 1);
        }
    }
    std::printf("%d scenes checked\n", numScenes());
    // the layout JSON lists engines, presets and the voice-effect offsets
    {
        const std::string j = layoutJson(e);
        CHECK(j.find("\"engines\":[{\"id\":\"piano\"") != std::string::npos, "engines in the layout");
        CHECK(j.find("\"vfx\":" + std::to_string(e.vfxParam(0, 0))) != std::string::npos, "vfx offset in the layout");
        CHECK(j.find("\"presets\":[") != std::string::npos, "presets in the layout");
    }
    std::printf("%d factory presets checked\n", total);
    std::printf("%s (%d)\n", fails ? "FAILED" : "ALL PASSED", fails);
    return fails ? 1 : 0;
}
