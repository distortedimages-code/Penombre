// Penombre — factory scenes: complete starting points (parameter values + LFO assignments).
// Scene names are original; they describe a mood/technique, not a specific piece of music.
#pragma once

#include <string>
#include <utility>
#include <vector>

namespace pnb {

struct SceneMod {
    int lfo;
    std::string paramId;
    float amount;
};

/// A factory preset for one track, by engine id and preset name (presets/Preset.h): applied before the scene's
/// own values, so a scene can start from a beautiful sound and adjust it.
struct ScenePreset {
    int track;            ///< 0-based
    std::string engine;   ///< engine id: "piano", "strings", ... (docs/MOTEURS_V2.md)
    std::string preset;   ///< preset name, e.g. "Felt Lullaby"
};

struct Scene {
    std::string name;
    std::string description;
    std::vector<std::pair<std::string, float>> values;  // param id -> PLAIN value (others = defaults)
    std::vector<SceneMod> mods;
    std::vector<ScenePreset> presets = {};  // applied first (presets/PresetApply.h: sceneChanges)
};

int numScenes();
const Scene& scene(int i);

}  // namespace pnb
