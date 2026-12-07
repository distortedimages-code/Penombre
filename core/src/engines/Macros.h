// Penombre — first layer of every sound engine: up to 8 "primary" controls.
//
// Each item is either a detail parameter shown as is (e.g. the instrument model) or a MACRO: a new parameter
// (-100..+100 %, neutral at 0) that moves several detail parameters at once, as an offset on their normalised
// value (like an LFO that the player holds). The detail parameters keep their meaning: the macros sweep around them.
#pragma once

#include "../Params.h"

namespace pnb {

/// Registers the first layer of engine `engineId` (macros appended after its parameters, primary slots marked).
/// Called right after the engine's own addParams() with the same builder.
void addEngineLayer(ParamBuilder& b, const char* engineId);

}  // namespace pnb
