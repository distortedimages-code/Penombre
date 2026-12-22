// Penombre — "Lames" (Mallets): factory presets (docs/MOTEURS_V2.md, docs/lames/README.md).
#include "../Lames.h"

namespace pnb {

const std::vector<Preset>& Lames::presets() {
    static const std::vector<Preset> kPresets = {};
    return kPresets;
}

}  // namespace pnb
