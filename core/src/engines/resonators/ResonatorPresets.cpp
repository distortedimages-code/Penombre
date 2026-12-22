// Penombre — "Resonators" engine: factory presets (docs/resonators/README.md).
// Values are plain parameter values (choices: index). Voice effects (docs/VOICE_FX.md):
//   vfx.reverb: 0 Off, 1 Plate, 2 Hall, 3 Chamber, 4 Wood Room, 5 Cloud, 6 Shimmer, 7 Spring
//   vfx.chorus: 0 Off, 1 Chorus I, 2 Chorus II, 3 Ensemble, 4 Dimension, 5 Vibrato
//   vfx.color:  0 Off, 1 Tape, 2 Dust, 3 Rotary, 4 Tremolo, 5 Halo, 6 Swell
// model: 0 Church Bell, 1 Handbell, 2 Singing Bowl, 3 Glass Harmonica, 4 Tam-tam, 5 Opera Gong, 6 Bell Plate,
//        7 Frame Drum, 8 Timpani, 9 Slit Drum, 10 Lithophone.   excite: 0 Auto, 1 Strike, 2 Rub, 3 Strike + Rub.
#include "Resonators.h"

namespace pnb {

const std::vector<Preset>& Resonators::presets() {
    static const std::vector<Preset> kPresets = {
        {"Vesper Bell", "Bells", "A tower bell heard across the valley at dusk: long hum, slow beating, a large hall.",
         {{"model", 0}, {"decay", 60}, {"beating", 55}, {"distance", 55}, {"width", 70},
          {"vfx.reverb", 2}, {"vfx.rvsize", 80}, {"vfx.rvdecay", 6.5f}, {"vfx.rvpredelay", 40}, {"vfx.rvmix", 32}}},
        {"Singing Bowl", "Bowls", "A bronze bowl struck softly, then left to sing and beat in a wooden room.",
         {{"model", 2}, {"vfx.reverb", 4}, {"vfx.rvdecay", 2.2f}, {"vfx.rvmix", 22}}},
    };
    return kPresets;
}

}  // namespace pnb
