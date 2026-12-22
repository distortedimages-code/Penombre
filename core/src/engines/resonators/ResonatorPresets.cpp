// Penombre — "Resonators" engine: factory presets (docs/resonators/README.md).
// Values are plain parameter values (choices: index). Voice effects (docs/VOICE_FX.md):
//   vfx.reverb: 0 Off, 1 Plate, 2 Hall, 3 Chamber, 4 Wood Room, 5 Cloud, 6 Shimmer, 7 Spring
//   vfx.chorus: 0 Off, 1 Chorus I, 2 Chorus II, 3 Ensemble, 4 Dimension, 5 Vibrato
//   vfx.color:  0 Off, 1 Tape, 2 Dust, 3 Rotary, 4 Tremolo, 5 Halo, 6 Swell
// model: 0 Church Bell, 1 Handbell, 2 Singing Bowl, 3 Glass Harmonica, 4 Tam-tam, 5 Opera Gong, 6 Bell Plate,
//        7 Frame Drum, 8 Timpani, 9 Slit Drum, 10 Lithophone.   excite: 0 Auto, 1 Strike, 2 Rub, 3 Strike + Rub.
//   beater: 0 Auto, 1 Felt, 2 Rubber, 3 Wood, 4 Metal, 5 Hand.   profile: 0 Minor Third, 1 Major Third, 2 Old Bell.
// Levels: measured with penombre_audition on its phrase (peak about -3 to -8 dBFS, RMS about -20 to -26 dBFS).
#include "Resonators.h"

namespace pnb {

const std::vector<Preset>& Resonators::presets() {
    static const std::vector<Preset> kPresets = {
        // ---- bells
        {"Vesper Bell", "Bells",
         "A tuned tower bell heard across the valley at dusk: long hum, slow beating, the strike note an octave under the nominal.",
         {{"model", 0}, {"profile", 0}, {"level", 1}, {"decay", 62}, {"beating", 55}, {"distance", 55}, {"width", 75},
          {"sympathy", 15}, {"life", 50}, {"wear", 30},
          {"vfx.reverb", 2}, {"vfx.rvsize", 82}, {"vfx.rvdecay", 6.5f}, {"vfx.rvpredelay", 45}, {"vfx.rvdamp", 55},
          {"vfx.rvlow", 60}, {"vfx.rvmix", 34}}},
        {"Tintinnabuli", "Bells",
         "Handbells rung and damped by the ringers in a stone chapel; the chord glows faintly around them.",
         {{"model", 1}, {"level", 2}, {"hardness", 45}, {"damper", 40}, {"decay", 55}, {"distance", 30}, {"width", 70},
          {"life", 55},
          {"vfx.color", 5}, {"vfx.coloramt", 22}, {"vfx.colorrate", 55},
          {"vfx.reverb", 3}, {"vfx.rvsize", 60}, {"vfx.rvdecay", 2.6f}, {"vfx.rvpredelay", 18}, {"vfx.rvmix", 24}}},
        {"Old Tower", "Bells",
         "An untuned medieval bell, worn and sour, through an old tape: a dark, haunted toll.",
         {{"model", 0}, {"profile", 2}, {"level", 1.5f}, {"wear", 75}, {"beating", 80}, {"decay", 70}, {"hardness", 40},
          {"distance", 45}, {"life", 60},
          {"vfx.color", 1}, {"vfx.coloramt", 32}, {"vfx.colorrate", 35},
          {"vfx.reverb", 2}, {"vfx.rvsize", 90}, {"vfx.rvdecay", 9.f}, {"vfx.rvpredelay", 30}, {"vfx.rvdamp", 70},
          {"vfx.rvlow", 65}, {"vfx.rvmix", 36}}},
        {"Drowned Bells", "Textures",
         "Small bells sinking: a slow pitch wobble, tape warmth and a cloud of reverb that never quite settles.",
         {{"model", 1}, {"level", 0}, {"hardness", 35}, {"damper", 10}, {"decay", 65}, {"beating", 70}, {"life", 60},
          {"vfx.chorus", 5}, {"vfx.chrate", 0.35f}, {"vfx.chdepth", 40},
          {"vfx.color", 1}, {"vfx.coloramt", 25}, {"vfx.colorrate", 30},
          {"vfx.reverb", 5}, {"vfx.rvsize", 75}, {"vfx.rvdecay", 7.f}, {"vfx.rvdamp", 60}, {"vfx.rvmix", 40}}},
        // ---- bowls and glass
        {"Singing Bowl", "Bowls",
         "A bronze bowl tapped, then sung by the leather stick going round the rim: its beat turns with the hand.",
         {{"model", 2}, {"excite", 3}, {"level", -2.5f}, {"rubspeed", 40}, {"pressure", 50}, {"rubattack", 45}, {"beating", 55},
          {"sympathy", 25}, {"life", 55},
          {"vfx.reverb", 4}, {"vfx.rvsize", 55}, {"vfx.rvdecay", 2.0f}, {"vfx.rvmix", 20}}},
        {"Bowl Garden", "Bowls",
         "Bowls of every size struck softly; their neighbours answer the chord and a shimmer rises above them.",
         {{"model", 2}, {"excite", 1}, {"level", -4}, {"hardness", 35}, {"position", 40}, {"beating", 65}, {"sympathy", 50},
          {"decay", 55}, {"width", 85}, {"life", 50},
          {"vfx.reverb", 6}, {"vfx.rvsize", 70}, {"vfx.rvdecay", 7.f}, {"vfx.rvpredelay", 25}, {"vfx.rvdamp", 45},
          {"vfx.rvmix", 26}}},
        {"Armonica", "Glass",
         "Spinning glasses under wet fingers: pure, slow-blooming tones, a faint turning shimmer, a salon around them.",
         {{"model", 3}, {"excite", 2}, {"level", -11}, {"rubspeed", 45}, {"pressure", 55}, {"rubattack", 45}, {"grip", 45},
          {"distance", 25}, {"life", 50},
          {"vfx.chorus", 4}, {"vfx.chrate", 0.3f}, {"vfx.chdepth", 30}, {"vfx.chmix", 30},
          {"vfx.reverb", 5}, {"vfx.rvsize", 60}, {"vfx.rvdecay", 4.5f}, {"vfx.rvpredelay", 20}, {"vfx.rvmix", 28}}},
        {"Crystal Halo", "Glass",
         "Glasses tapped with a small mallet, haloed by resonators tuned to the harmony and a bright plate.",
         {{"model", 3}, {"excite", 1}, {"level", 2}, {"beater", 2}, {"hardness", 62}, {"decay", 60}, {"life", 50},
          {"vfx.color", 5}, {"vfx.coloramt", 40}, {"vfx.colorrate", 70},
          {"vfx.reverb", 1}, {"vfx.rvsize", 55}, {"vfx.rvdecay", 3.2f}, {"vfx.rvdamp", 30}, {"vfx.rvmix", 24}}},
        // ---- gongs and metal
        {"Night Tam-tam", "Bass",
         "A great tam-tam: the stroke blooms into a metallic roar while the hall swells behind it.",
         {{"model", 4}, {"level", 1.5f}, {"bloom", 65}, {"decay", 55}, {"hardness", 40}, {"width", 85}, {"distance", 40},
          {"life", 50},
          {"vfx.color", 6}, {"vfx.coloramt", 40}, {"vfx.colorrate", 40},
          {"vfx.reverb", 2}, {"vfx.rvsize", 85}, {"vfx.rvdecay", 8.f}, {"vfx.rvpredelay", 30}, {"vfx.rvlow", 60}, {"vfx.rvmix", 30}}},
        {"Bowed Tam-tam", "Drones",
         "A tam-tam bowed at its edge: a slow, breathing metallic drone that gathers overtones as the bow digs in.",
         {{"model", 4}, {"excite", 2}, {"level", -12}, {"rubspeed", 40}, {"pressure", 55}, {"rubattack", 75}, {"grip", 60},
          {"bloom", 55}, {"width", 85}, {"life", 55},
          {"vfx.reverb", 5}, {"vfx.rvsize", 80}, {"vfx.rvdecay", 10.f}, {"vfx.rvdamp", 55}, {"vfx.rvmix", 38}}},
        {"Opera Gong Rise", "Gongs",
         "Small tuned gongs whose pitch rises as they ring out, struck with a wooden stick in a bright room.",
         {{"model", 5}, {"level", 6}, {"glide", 65}, {"hardness", 55}, {"bloom", 40}, {"decay", 50}, {"life", 50},
          {"vfx.reverb", 1}, {"vfx.rvsize", 50}, {"vfx.rvdecay", 2.4f}, {"vfx.rvmix", 18}}},
        {"Iron Plate", "Metal",
         "A hanging steel plate hit with a rubber mallet, through tape and a spring: industrial and cold.",
         {{"model", 6}, {"level", 2}, {"hardness", 45}, {"aspect", 60}, {"bloom", 45}, {"decay", 45}, {"position", 60},
          {"life", 50}, {"wear", 50},
          {"vfx.color", 1}, {"vfx.coloramt", 30}, {"vfx.colorrate", 45},
          {"vfx.reverb", 7}, {"vfx.rvsize", 55}, {"vfx.rvdecay", 2.8f}, {"vfx.rvmix", 26}}},
        // ---- drums, wood and stone
        {"Kettle Thunder", "Bass",
         "Timpani with soft felt mallets, tuned to the line: the head's air-loaded overtones in a large hall.",
         {{"model", 8}, {"level", 7}, {"hardness", 40}, {"damper", 30}, {"decay", 55}, {"distance", 45}, {"life", 55},
          {"vfx.reverb", 2}, {"vfx.rvsize", 75}, {"vfx.rvdecay", 3.8f}, {"vfx.rvpredelay", 20}, {"vfx.rvmix", 24}}},
        {"Frame Drum Hands", "Drums",
         "A goatskin frame drum under the fingers: deep centre strokes and dry edge taps in a wooden room.",
         {{"model", 7}, {"level", -3.5f}, {"beater", 5}, {"position", 55}, {"damper", 50}, {"life", 60},
          {"vfx.reverb", 4}, {"vfx.rvsize", 45}, {"vfx.rvdecay", 1.2f}, {"vfx.rvmix", 18}}},
        {"Slit Drum Garden", "Wood & Stone",
         "A carved log drum with rubber mallets, every tongue a little different; warm wood and a dusty record.",
         {{"model", 9}, {"level", 5}, {"hardness", 45}, {"decay", 60}, {"width", 80}, {"life", 60}, {"wear", 40},
          {"vfx.color", 2}, {"vfx.coloramt", 22}, {"vfx.colorrate", 50},
          {"vfx.reverb", 4}, {"vfx.rvsize", 55}, {"vfx.rvdecay", 1.6f}, {"vfx.rvmix", 22}}},
        {"River Stones", "Wood & Stone",
         "Tuned slabs of stone, each cut from a different rock: dry, clear, ringing briefly in a stone room.",
         {{"model", 10}, {"level", 6}, {"hardness", 55}, {"decay", 60}, {"width", 75}, {"life", 55},
          {"vfx.chorus", 4}, {"vfx.chrate", 0.25f}, {"vfx.chdepth", 25}, {"vfx.chmix", 25},
          {"vfx.reverb", 3}, {"vfx.rvsize", 55}, {"vfx.rvdecay", 2.2f}, {"vfx.rvpredelay", 12}, {"vfx.rvmix", 22}}},
    };
    return kPresets;
}

}  // namespace pnb
