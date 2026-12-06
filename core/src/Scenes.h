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

struct Scene {
    std::string name;
    std::string description;
    std::vector<std::pair<std::string, float>> values;  // param id -> PLAIN value (others = defaults)
    std::vector<SceneMod> mods;
};

int numScenes();
const Scene& scene(int i);

}  // namespace pnb
