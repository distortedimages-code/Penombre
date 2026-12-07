// Penombre — JSON descriptions shared by the web worklet and the plugin's web interface.
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace pnb {
class Engine;
struct Tuning;
struct TuningMap;

/// Every parameter (id, name, page, section, type, range, default, skew, unit, choices), the per-track
/// parameter offsets, global/LFO offsets and the factory scenes.
std::string layoutJson(const Engine& e);
/// Names of the chords of the current progression.
std::string chordsJson(const Engine& e);
/// [[index, plain], ...]
std::string changesJson(const std::vector<std::pair<int, float>>& changes);
void jsonEscape(std::string& out, const std::string& s);
/// The active tuning for the interfaces (docs/UI_BRIDGE.md, message `tuning`): name, family, steps, period, cents,
/// mode (key offsets), the tonic key of each register (octave parameter 0..8), pitches of the scale in register 4,
/// whether a Scala file is imported, the last import error and the MTS-ESP state.
std::string tuningJson(const TuningMap& tm, int index, bool hasImported, const Tuning* imported, const char* error,
                       int mtsState /*0 none, 1 following a master, 2 master*/, uint32_t version);
std::string tuningJson(const Engine& e, const char* error);
}  // namespace pnb
