// Penombre — applying the factory presets of the sound engines (presets/Preset.h, docs/MOTEURS_V2.md).
//
// Applying preset k of engine e on track t:
//   1. the track's engine becomes e ("tN.mix.engine"),
//   2. every parameter of that engine (its macros included) and every voice effect of the track ("tN.vfx.*")
//      goes back to its default,
//   3. the preset's values are set. Ids are relative to the track: "x" -> "tN.<engineId>.x",
//      "vfx.x" -> "tN.vfx.x", "mix.x" -> "tN.mix.x". Ids the layout does not know are skipped (and reported).
// The result is a list of (parameter index, PLAIN value) that callers apply in order: the core (Engine::
// applyPreset), the plugin (as host-notified parameter changes) and the web interface (which computes the same
// list from the layout JSON, docs/UI_BRIDGE.md).
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "Preset.h"

namespace pnb {
class Engine;
struct Scene;

/// Absolute parameter id of a preset value on `track` (0-based) for engine `engineId`.
std::string presetParamId(int track, const char* engineId, const char* relativeId);
/// Index of the engine whose id is `id` ("piano", "strings", ...), -1 if none.
int engineIndexOf(const std::string& id);
/// Number of factory presets of an engine (0 when it has none).
int numPresets(int engine);
/// Preset k of engine e, or nullptr.
const Preset* presetOf(int engine, int k);
/// Index of the preset named `name` in engine e, -1 if none.
int presetIndexOf(int engine, const std::string& name);

/// Changes (index, plain) that apply `p` as a preset of engine `engine` on `track`. With resetFirst, the engine
/// selection and the defaults of the engine and of the voice effects come first. Unknown ids are skipped; they
/// are appended to `unknown` when given (and noted on stderr in debug builds).
std::vector<std::pair<int, float>> presetChanges(const Engine& e, int track, int engine, const Preset& p,
                                                 bool resetFirst = true, std::vector<std::string>* unknown = nullptr);
/// The same for factory preset `preset` of `engine` (empty when there is no such preset).
std::vector<std::pair<int, float>> presetChanges(const Engine& e, int track, int engine, int preset,
                                                 bool resetFirst = true, std::vector<std::string>* unknown = nullptr);

/// Everything a factory scene sets, in order: the presets it names (their values only: a scene starts from the
/// defaults), then its own values. Callers reset every parameter to its default first (except g.play).
std::vector<std::pair<int, float>> sceneChanges(const Engine& e, const Scene& s);
/// The presets a scene resolves to: (track, engine index, preset index), unknown names skipped.
std::vector<std::pair<int, std::pair<int, int>>> scenePresets(const Scene& s);

}  // namespace pnb
