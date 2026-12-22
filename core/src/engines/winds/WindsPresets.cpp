// Penombre — "Winds" factory presets (docs/winds/README.md).
// Values are plain (choices: index). Models: 0 Flute, 1 Alto Flute, 2 Bass Flute, 3 Clarinet, 4 Bass Clarinet, 5 Oboe,
// 6 English Horn, 7 Bassoon, 8 Recorder, 9 Pan Flute, 10 Shakuhachi, 11 Bansuri, 12 Ocarina, 13 Harmonium,
// 14 Accordion, 15 Pipe Organ.
// Voice effects (vfx.*): reverb 1 Plate, 2 Hall, 3 Chamber, 4 Wood Room, 5 Cloud, 6 Shimmer, 7 Spring;
// chorus 1 Chorus I, 2 Chorus II, 3 Ensemble, 4 Dimension, 5 Vibrato; colour 1 Tape, 2 Dust, 3 Rotary, 4 Tremolo,
// 5 Halo, 6 Swell.
#include "Winds.h"

namespace pnb {

const std::vector<Preset>& Winds::presets() {
    static const std::vector<Preset> kPresets = {
        {"Night Flute", "Soloist", "A concert flute close and breathy, its vibrato arriving late, in a dark hall",
         {{"model", 0}, {"vfx.reverb", 2}, {"vfx.rvdecay", 3.5f}, {"vfx.rvmix", 28}}},
    };
    return kPresets;
}

}  // namespace pnb
