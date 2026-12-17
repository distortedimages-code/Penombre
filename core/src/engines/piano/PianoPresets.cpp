// Penombre — "Piano": factory presets (docs/MOTEURS_V2.md, presets/Preset.h).
#include "Piano.h"

namespace pnb {

const std::vector<Preset>& Piano::presets() {
    static const std::vector<Preset> kPresets = {};
    return kPresets;
}

}  // namespace pnb
