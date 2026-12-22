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
        // ---- flutes
        {"Night Flute", "Flute", "A concert flute heard close, breath on the edge, its vibrato arriving late, in a dark hall",
         {{"level", -3}, {"model", 0}, {"breath", 50}, {"air", 50}, {"tongue", 35}, {"attack", 0.07f}, {"release", 0.35f},
          {"vibrato", 45}, {"vibdelay", 0.6f}, {"wander", 50}, {"life", 55},
          {"vfx.reverb", 2}, {"vfx.rvsize", 75}, {"vfx.rvdecay", 4.5f}, {"vfx.rvpredelay", 30}, {"vfx.rvdamp", 50},
          {"vfx.rvmix", 30}}},
        {"Alto Lullaby", "Flute", "The alto flute's low, round voice, almost whispered; the room swells softly behind each note",
         {{"level", -3.5}, {"model", 1}, {"breath", 42}, {"air", 55}, {"tongue", 20}, {"attack", 0.12f}, {"release", 0.5f},
          {"vibrato", 35}, {"vibdelay", 0.8f}, {"tone", 40},
          {"vfx.color", 6}, {"vfx.coloramt", 35}, {"vfx.colorrate", 35},
          {"vfx.reverb", 4}, {"vfx.rvsize", 55}, {"vfx.rvdecay", 2.2f}, {"vfx.rvmix", 22}}},
        {"Bass Flute Murmur", "Flute", "A bass flute low and breathy, more air than tone at first: shadows for slow pads",
         {{"level", -3}, {"model", 2}, {"breath", 45}, {"air", 70}, {"chiff", 45}, {"tongue", 15}, {"attack", 0.18f},
          {"release", 0.8f}, {"vibrato", 20}, {"vibdelay", 1.f}, {"tone", 35}, {"life", 60},
          {"vfx.chorus", 4}, {"vfx.chdepth", 30}, {"vfx.chmix", 30},
          {"vfx.reverb", 5}, {"vfx.rvsize", 80}, {"vfx.rvdecay", 7}, {"vfx.rvpredelay", 45}, {"vfx.rvmix", 38}}},
        {"Bamboo Breath", "Breath", "A shakuhachi: noisy muraiki attacks, notes that rise from below (nayashi), a slow yuri",
         {{"level", -3.5}, {"model", 10}, {"breath", 55}, {"air", 70}, {"chiff", 75}, {"tongue", 10}, {"attack", 0.1f},
          {"release", 0.6f}, {"bendin", 45}, {"vibrato", 40}, {"vibrate", 4.2f}, {"vibdelay", 0.7f}, {"wander", 70},
          {"life", 65},
          {"vfx.reverb", 2}, {"vfx.rvsize", 85}, {"vfx.rvdecay", 5.5f}, {"vfx.rvpredelay", 55}, {"vfx.rvdamp", 55},
          {"vfx.rvmix", 32}}},
        {"Bansuri Dawn", "Breath", "A bamboo flute gliding into its notes, warm and airy, with an early-morning stillness",
         {{"level", -4.5}, {"model", 11}, {"breath", 50}, {"air", 55}, {"chiff", 40}, {"tongue", 25}, {"bendin", 30}, {"glide", 0.12f},
          {"vibrato", 45}, {"vibdelay", 0.5f}, {"wander", 55},
          {"vfx.reverb", 3}, {"vfx.rvsize", 60}, {"vfx.rvdecay", 2.8f}, {"vfx.rvpredelay", 20}, {"vfx.rvmix", 26}}},
        {"Pan Pipes in Fog", "Breath", "Stopped cane pipes, hollow and breathy, blurred by a slow chorus and a cloud of reverb",
         {{"level", -4.5}, {"model", 9}, {"breath", 52}, {"air", 50}, {"chiff", 60}, {"tongue", 45}, {"vibrato", 50}, {"vibdelay", 0.4f},
          {"vfx.chorus", 4}, {"vfx.chrate", 0.3f}, {"vfx.chdepth", 40}, {"vfx.chmix", 35},
          {"vfx.reverb", 5}, {"vfx.rvsize", 75}, {"vfx.rvdecay", 6}, {"vfx.rvpredelay", 35}, {"vfx.rvmix", 36}}},
        {"Ocarina Clay", "Breath", "A clay vessel flute, almost a pure tone; the harmony around it rings in sympathy",
         {{"level", -6.5}, {"model", 12}, {"breath", 48}, {"air", 40}, {"tongue", 40}, {"vibrato", 40}, {"vibdelay", 0.5f},
          {"vfx.color", 5}, {"vfx.coloramt", 40}, {"vfx.colorrate", 55},
          {"vfx.reverb", 4}, {"vfx.rvsize", 50}, {"vfx.rvdecay", 2.f}, {"vfx.rvmix", 22}}},
        // ---- reeds
        {"Clarinet Low Voice", "Reed", "A clarinet in its dark chalumeau, straight tone, warmed by a little tape, in a chamber",
         {{"level", -1.5}, {"model", 3}, {"breath", 50}, {"tone", 42}, {"air", 30}, {"tongue", 40}, {"attack", 0.06f}, {"release", 0.3f},
          {"vibrato", 0}, {"life", 55},
          {"vfx.color", 1}, {"vfx.coloramt", 20}, {"vfx.colorrate", 30},
          {"vfx.reverb", 3}, {"vfx.rvsize", 55}, {"vfx.rvdecay", 2.4f}, {"vfx.rvmix", 24}}},
        {"Bass Clarinet Shadow", "Bass", "The bass clarinet's soft, hollow depths for slow lines under the harmony",
         {{"level", 6}, {"model", 4}, {"breath", 48}, {"tone", 38}, {"air", 35}, {"tongue", 30}, {"attack", 0.08f}, {"release", 0.5f},
          {"vfx.reverb", 2}, {"vfx.rvsize", 70}, {"vfx.rvdecay", 3.8f}, {"vfx.rvpredelay", 20}, {"vfx.rvlow", 40},
          {"vfx.rvmix", 25}}},
        {"Oboe Elegy", "Reed", "A singing oboe with a free, late vibrato, plaintive and close, in a warm hall",
         {{"level", -4.5}, {"model", 5}, {"breath", 50}, {"tone", 45}, {"tongue", 45}, {"attack", 0.05f}, {"release", 0.3f},
          {"vibrato", 50}, {"vibdelay", 0.35f}, {"wander", 45},
          {"vfx.reverb", 2}, {"vfx.rvsize", 65}, {"vfx.rvdecay", 3.2f}, {"vfx.rvpredelay", 25}, {"vfx.rvmix", 26}}},
        {"Cor Anglais Distance", "Reed", "The cor anglais far away across a vast space: a lonely, veiled melody",
         {{"level", -5}, {"model", 6}, {"breath", 46}, {"tone", 40}, {"tongue", 30}, {"attack", 0.08f}, {"release", 0.5f},
          {"vibrato", 40}, {"vibdelay", 0.5f},
          {"vfx.reverb", 5}, {"vfx.rvsize", 85}, {"vfx.rvdecay", 7.5f}, {"vfx.rvpredelay", 60}, {"vfx.rvdamp", 60},
          {"vfx.rvmix", 40}}},
        // ---- reed organs
        {"Harmonium Hymn", "Reed Organ", "A pump harmonium, 8' and a celeste beating slowly, a soft 16' below: chords that breathe",
         {{"level", -7}, {"model", 13}, {"r16", 35}, {"r8", 100}, {"r8c", 70}, {"detune", 6}, {"wind", 45}, {"attack", 0.08f},
          {"release", 0.25f}, {"air", 30},
          {"vfx.reverb", 3}, {"vfx.rvsize", 65}, {"vfx.rvdecay", 3.5f}, {"vfx.rvpredelay", 15}, {"vfx.rvmix", 28}}},
        {"Reed Organ Dust", "Reed Organ", "An old parlour reed organ, a little out of tune, heard through dust and a small room",
         {{"level", -5}, {"model", 13}, {"r8", 100}, {"r8b", 60}, {"r4", 35}, {"wind", 65}, {"wear", 70}, {"life", 60},
          {"attack", 0.1f}, {"release", 0.3f}, {"air", 45}, {"tone", 40},
          {"vfx.color", 2}, {"vfx.coloramt", 35}, {"vfx.colorrate", 40},
          {"vfx.reverb", 4}, {"vfx.rvsize", 40}, {"vfx.rvdecay", 1.6f}, {"vfx.rvmix", 20}}},
        {"Musette Evening", "Reed Organ", "An accordion in musette: three reeds beating, the bellows turning now and then",
         {{"level", -7}, {"model", 14}, {"r8", 100}, {"r8b", 80}, {"r8c", 80}, {"detune", 12}, {"wind", 45}, {"attack", 0.04f},
          {"release", 0.15f}, {"air", 30},
          {"vfx.reverb", 4}, {"vfx.rvsize", 60}, {"vfx.rvdecay", 2.4f}, {"vfx.rvmix", 22}}},
        // ---- pipe organ
        {"Chapel Organ", "Organ", "A small chapel organ, principal and stopped flute on a gently breathing wind, in stone",
         {{"level", -11.5}, {"model", 15}, {"r8", 85}, {"r8b", 70}, {"wind", 35}, {"chiff", 35}, {"width", 70},
          {"vfx.reverb", 2}, {"vfx.rvsize", 85}, {"vfx.rvdecay", 6}, {"vfx.rvpredelay", 30}, {"vfx.rvlow", 60},
          {"vfx.rvmix", 34}}},
        {"Celeste Pipes", "Organ", "Narrow string pipes and their celeste rank, a slow tremulant, dissolving into a cloud",
         {{"level", -10.5}, {"model", 15}, {"r8", 0}, {"r8c", 100}, {"r8b", 45}, {"detune", 5}, {"tremolo", 25}, {"tremrate", 4.8f},
          {"wind", 30}, {"chiff", 20}, {"width", 80},
          {"vfx.reverb", 5}, {"vfx.rvsize", 80}, {"vfx.rvdecay", 8}, {"vfx.rvpredelay", 40}, {"vfx.rvmix", 40}}},
    };
    return kPresets;
}

}  // namespace pnb
