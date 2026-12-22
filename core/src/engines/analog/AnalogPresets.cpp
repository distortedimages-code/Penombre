// Penombre — "Analog": factory presets (docs/analog/README.md).
#include "Analog.h"

namespace pnb {

const std::vector<Preset>& Analog::presets() {
    static const std::vector<Preset> kPresets = {
        {"Night Pad", "Pads", "Two detuned saws per card through the OTA cascade, slow swell: warm chords",
         {{"model", 0}}},
    };
    return kPresets;
}

}  // namespace pnb
