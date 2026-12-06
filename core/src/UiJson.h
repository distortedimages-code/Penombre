// Penombre — JSON descriptions shared by the web worklet and the plugin's web interface.
#pragma once

#include <string>
#include <utility>
#include <vector>

namespace pnb {
class Engine;

/// Every parameter (id, name, page, section, type, range, default, skew, unit, choices), the per-track
/// parameter offsets, global/LFO offsets and the factory scenes.
std::string layoutJson(const Engine& e);
/// Names of the chords of the current progression.
std::string chordsJson(const Engine& e);
/// [[index, plain], ...]
std::string changesJson(const std::vector<std::pair<int, float>>& changes);
void jsonEscape(std::string& out, const std::string& s);
}  // namespace pnb
