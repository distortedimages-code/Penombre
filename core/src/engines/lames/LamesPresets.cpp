// Penombre — "Lames" (Mallets): factory presets (docs/MOTEURS_V2.md, docs/lames/README.md).
//
// Values are plain parameter values (choices: the index). Models: 0 Toy Piano, 1 Glockenspiel, 2 Celesta, 3 Music Box,
// 4 Kalimba, 5 Handpan, 6 Tongue Drum, 7 Gendèr, 8 Crotales, 9 Glasses, 10 Marimba, 11 Vibraphone; Model B: the same + 1
// (0 = Auto). Mallet: 0 Auto, 1 Brass, 2 Plastic, 3 Rubber, 4 Yarn, 5 Felt, 6 Wood, 7 Finger, 8 Thumb, 9 Pin.
// Voice effects: chorus 0 Off 1 Chorus I 2 Chorus II 3 Ensemble 4 Dimension 5 Vibrato; colour 0 Off 1 Tape 2 Dust
// 3 Rotary 4 Tremolo 5 Halo 6 Swell; reverb 0 Off 1 Plate 2 Hall 3 Chamber 4 Wood Room 5 Cloud 6 Shimmer 7 Spring.
// "octave" puts the audition phrase (and a keyboard part) in the instrument's own register, as orchestral parts are
// written: glockenspiel and crotales two octaves under the sound, celesta, music box and toy piano one.
// Levels: measured with build/tools/penombre_audition (phrase peak about -3 .. -8 dBFS, RMS about -20 .. -26 dBFS).
#include "../Lames.h"

namespace pnb {

const std::vector<Preset>& Lames::presets() {
    static const std::vector<Preset> kPresets = {
        // ---- marimba
        {"Rosewood Lullaby", "Marimba",
         "Soft yarn mallets on rosewood bars, each note blooming in its tube; lullabies and slow arpeggios",
         {{"model", 10}, {"hardness", 0.3f}, {"position", 0.3f}, {"dynamics", 0.45f}, {"decay", 0.55f}, {"resonator", 0.55f},
          {"damper", 0.f}, {"width", 0.6f}, {"proximity", 0.45f}, {"life", 55}, {"wear", 25}, {"level", -1.f},
          {"vfx.color", 5}, {"vfx.coloramt", 22}, {"vfx.colorrate", 45},
          {"vfx.reverb", 4}, {"vfx.rvmix", 22}, {"vfx.rvdecay", 1.6f}, {"vfx.rvsize", 45}, {"vfx.rvpredelay", 8}}},
        {"Glass Pulse", "Marimba",
         "Medium mallets, clear and even: the marimba for interlocking minimalist ostinatos",
         {{"model", 10}, {"hardness", 0.55f}, {"position", 0.28f}, {"dynamics", 0.55f}, {"decay", 0.45f}, {"damper", 0.f},
          {"width", 0.7f}, {"proximity", 0.55f}, {"life", 40}, {"wear", 20}, {"level", 0.5f},
          {"vfx.reverb", 3}, {"vfx.rvmix", 16}, {"vfx.rvdecay", 1.3f}, {"vfx.rvsize", 40}}},
        {"Rolled Dusk", "Pads",
         "Soft mallets rolling on held notes, a swell of reverberation behind them: a marimba choir for slow chords",
         {{"model", 10}, {"hardness", 0.2f}, {"position", 0.25f}, {"dynamics", 0.4f}, {"roll", 0.45f}, {"decay", 0.6f},
          {"resonator", 0.6f}, {"damper", 0.15f}, {"width", 0.75f}, {"proximity", 0.4f}, {"life", 60}, {"level", -2.f},
          {"vfx.color", 6}, {"vfx.coloramt", 40}, {"vfx.colorrate", 35},
          {"vfx.reverb", 2}, {"vfx.rvmix", 24}, {"vfx.rvdecay", 3.5f}, {"vfx.rvsize", 60}}},
        {"Woody Bass", "Bass",
         "The low octave of a concert marimba with very soft mallets: round, woody notes that bloom in long tubes",
         {{"model", 10}, {"octave", 1}, {"hardness", 0.15f}, {"position", 0.3f}, {"dynamics", 0.5f}, {"decay", 0.55f},
          {"resonator", 0.6f}, {"damper", 0.2f}, {"width", 0.45f}, {"proximity", 0.5f}, {"life", 45}, {"wear", 30},
          {"level", 8.f},
          {"vfx.reverb", 4}, {"vfx.rvmix", 12}, {"vfx.rvdecay", 1.2f}, {"vfx.rvsize", 40}}},
        // ---- vibraphone
        {"Midnight Vibes", "Vibraphone",
         "Pedal down, the motor turning slowly, soft cord mallets: the vibraphone at night",
         {{"model", 11}, {"octave", 1}, {"hardness", 0.4f}, {"position", 0.3f}, {"motor", 1}, {"motorspeed", 3.2f},
          {"pedal", 1.f}, {"damper", 0.85f}, {"decay", 0.45f}, {"width", 0.65f}, {"life", 50}, {"level", 1.f},
          {"vfx.reverb", 2}, {"vfx.rvmix", 20}, {"vfx.rvdecay", 2.8f}, {"vfx.rvsize", 55}, {"vfx.rvdamp", 50}}},
        {"Still Vibes", "Vibraphone",
         "Motor off and half pedal: the pure, glassy vibraphone tone for chords and quiet lines",
         {{"model", 11}, {"octave", 1}, {"hardness", 0.35f}, {"position", 0.32f}, {"pedal", 0.55f}, {"damper", 0.9f},
          {"decay", 0.45f}, {"width", 0.6f}, {"life", 45}, {"level", -0.5f},
          {"vfx.reverb", 1}, {"vfx.rvmix", 18}, {"vfx.rvdecay", 2.2f}, {"vfx.rvsize", 50}}},
        {"Halo Bars", "Ambient",
         "Felt-soft strokes at the centre of the bars, the chord ringing on in sympathetic halos: weightless stillness",
         {{"model", 11}, {"octave", 1}, {"hardness", 0.12f}, {"position", 0.08f}, {"dynamics", 0.4f}, {"pedal", 1.f},
          {"damper", 0.6f}, {"decay", 0.5f}, {"width", 0.8f}, {"proximity", 0.35f}, {"life", 55}, {"level", 0.f},
          {"vfx.color", 5}, {"vfx.coloramt", 50}, {"vfx.colorrate", 70},
          {"vfx.reverb", 5}, {"vfx.rvmix", 30}, {"vfx.rvdecay", 7.f}, {"vfx.rvsize", 70}, {"vfx.rvmod", 40}}},
        {"Moonlit Blend", "Ambient",
         "Rosewood and aluminium under one mallet, the discs pulsing slowly in every tube: a dark, breathing keyboard",
         {{"model", 10}, {"modelb", 12}, {"blend", 0.4f}, {"hardness", 0.3f}, {"position", 0.3f}, {"motor", 1},
          {"motorspeed", 2.2f}, {"pedal", 0.7f}, {"damper", 0.6f}, {"decay", 0.55f}, {"width", 0.7f}, {"life", 55},
          {"level", 1.f},
          {"vfx.chorus", 4}, {"vfx.chmix", 35}, {"vfx.chdepth", 40},
          {"vfx.reverb", 2}, {"vfx.rvmix", 24}, {"vfx.rvdecay", 4.f}, {"vfx.rvsize", 65}}},
        // ---- music boxes, toys, bells
        {"Music Box Memory", "Toys",
         "A small comb music box, its governor whirring, heard through a slightly warped tape: a remembered lullaby",
         {{"model", 3}, {"octave", 1}, {"mech", 0.4f}, {"body", 0.55f}, {"decay", 0.55f}, {"life", 50}, {"wear", 45},
          {"level", 1.5f},
          {"vfx.color", 1}, {"vfx.coloramt", 35}, {"vfx.colorrate", 40},
          {"vfx.reverb", 4}, {"vfx.rvmix", 18}, {"vfx.rvdecay", 1.4f}, {"vfx.rvsize", 35}}},
        {"Nursery Toy Piano", "Toys",
         "A worn toy piano, its case rattling and its keys knocking, in a small wooden room",
         {{"model", 0}, {"octave", 1}, {"buzz", 0.3f}, {"mech", 0.35f}, {"damper", 0.4f}, {"life", 55}, {"wear", 60},
          {"level", 3.f},
          {"vfx.reverb", 4}, {"vfx.rvmix", 18}, {"vfx.rvdecay", 1.2f}, {"vfx.rvsize", 35}}},
        {"Celesta Snow", "Bells",
         "Felt hammers on steel plates over their wooden boxes, a hall blooming behind: the celesta of winter evenings",
         {{"model", 2}, {"octave", 1}, {"damper", 0.55f}, {"decay", 0.55f}, {"mech", 0.2f}, {"width", 0.65f}, {"life", 45},
          {"level", 0.f},
          {"vfx.color", 6}, {"vfx.coloramt", 25}, {"vfx.colorrate", 40},
          {"vfx.reverb", 2}, {"vfx.rvmix", 22}, {"vfx.rvdecay", 3.f}, {"vfx.rvsize", 55}}},
        {"Glockenspiel Stars", "Bells",
         "Soft plastic mallets on a glockenspiel, a shimmer trailing upwards: stars over a lullaby",
         {{"model", 1}, {"octave", 2}, {"hardness", 0.3f}, {"decay", 0.5f}, {"width", 0.7f}, {"life", 45},
          {"level", 6.f},
          {"vfx.reverb", 6}, {"vfx.rvmix", 20}, {"vfx.rvdecay", 4.f}, {"vfx.rvsize", 60}}},
        // ---- plucked, hand drums, gamelan, glass
        {"Kalimba Hearth", "Plucked",
         "A thumb piano with its bottle-cap buzzers, warm and close, beside the fire",
         {{"model", 4}, {"octave", 1}, {"buzz", 0.35f}, {"body", 0.55f}, {"proximity", 0.6f}, {"life", 55}, {"wear", 40},
          {"level", 3.5f},
          {"vfx.color", 1}, {"vfx.coloramt", 18}, {"vfx.colorrate", 35},
          {"vfx.reverb", 4}, {"vfx.rvmix", 16}, {"vfx.rvdecay", 1.2f}, {"vfx.rvsize", 35}}},
        {"Handpan Tide", "World",
         "Fingers on a handpan with a little of a tongue drum's tank, the other fields ringing along, washed by a slow cloud",
         {{"model", 5}, {"modelb", 7}, {"blend", 0.25f}, {"sympathy", 0.45f}, {"decay", 0.5f}, {"width", 0.65f}, {"life", 50},
          {"level", -19.f},
          {"vfx.reverb", 5}, {"vfx.rvmix", 24}, {"vfx.rvdecay", 5.f}, {"vfx.rvsize", 60}}},
        {"Gendèr Ombak", "World",
         "Paired bronze keys beating against each other over bamboo tubes: the shimmer of a Balinese gendèr",
         {{"model", 7}, {"damper", 0.5f}, {"beat", 0.5f}, {"decay", 0.5f}, {"width", 0.7f}, {"life", 50}, {"wear", 35},
          {"level", 1.5f},
          {"vfx.reverb", 2}, {"vfx.rvmix", 20}, {"vfx.rvdecay", 2.8f}, {"vfx.rvsize", 55}}},
        {"Glass Harmonics", "Ambient",
         "Water-tuned wine glasses with a breath of crotales, struck lightly, their chords held in a halo and a cloud",
         {{"model", 9}, {"modelb", 9}, {"blend", 0.25f}, {"octave", 1}, {"hardness", 0.4f}, {"decay", 0.55f},
          {"width", 0.75f}, {"life", 50}, {"level", 0.f},
          {"vfx.color", 5}, {"vfx.coloramt", 40}, {"vfx.colorrate", 60},
          {"vfx.reverb", 5}, {"vfx.rvmix", 26}, {"vfx.rvdecay", 6.f}, {"vfx.rvsize", 65}}},
    };
    return kPresets;
}

}  // namespace pnb
