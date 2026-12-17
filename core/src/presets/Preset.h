// Penombre — factory presets of the sound engines (docs/MOTEURS_V2.md).
//
// A preset is a complete sound for one track: the engine's parameters, and the track's voice effects (chorus,
// colour, reverb: "vfx.*") and instrument body ("mix.body", "mix.bodymix", "mix.bodysize"). Applying it first
// resets that engine's parameters and the track's voice effects to their defaults, then sets the listed values.
// Ids are relative to the track:
//   "hammer"        -> "tN.<engineId>.hammer"  (a parameter of the engine, macros included: "m_touch")
//   "vfx.rvmix"     -> "tN.vfx.rvmix"          (voice effects, see docs/MOTEURS_V2.md)
//   "mix.body"      -> "tN.mix.body"
// Values are PLAIN values (choices: the index).
#pragma once

#include <vector>

namespace pnb {

struct PresetValue {
    const char* id;
    float value;
};

struct Preset {
    const char* name;         ///< short, evocative, English (the interface is in English), unique within the engine
    const char* category;     ///< e.g. "Grand", "Felt", "Pads", "Bass", "Keys", "Plucked", "Bowed", "Soloist"
    const char* description;  ///< one line: what it is and what it is good for
    std::vector<PresetValue> values;
};

}  // namespace pnb
