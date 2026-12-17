// Penombre — first layer of every sound engine: up to 8 "primary" controls.
//
// Each item is either a detail parameter shown as is (e.g. the instrument model) or a MACRO: a new parameter
// (-100..+100 %, neutral at 0) that moves several detail parameters at once, as an offset on their normalised
// value (like an LFO that the player holds). The detail parameters keep their meaning: the macros sweep around them.
#pragma once

#include "../Params.h"

namespace pnb {

/// Registers the first layer of engine `engineId` (macros appended after its parameters, primary slots marked).
/// Called right after the engine's own addParams() with the same builder. Engines that declare their own layer
/// with addLayer() (the new generation, docs/MOTEURS_V2.md) have no entry in this table: nothing happens.
void addEngineLayer(ParamBuilder& b, const char* engineId);

/// A macro target: a detail parameter id (local to the engine) and the normalised offset at +100 %.
struct MacroTarget { const char* id; float depth; };
/// One of the 8 slots of the first layer: either a detail parameter shown as is (targets[0].id == nullptr)
/// or a new macro parameter `id` named `name` (-100..+100 %, neutral 0) that moves up to 5 detail parameters.
struct LayerItem {
    const char* id;
    const char* name;
    MacroTarget targets[5];
};
/// Declares an engine's first layer from its own addParams(), at its end (after every detail parameter).
void addLayer(ParamBuilder& b, const LayerItem (&items)[8]);

}  // namespace pnb
