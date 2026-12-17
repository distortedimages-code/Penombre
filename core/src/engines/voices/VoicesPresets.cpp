// Penombre — "Voices" factory presets (docs/voices/README.md).
// Values are plain (choices: index). Vowel: A 0, O 1, Ou 2, U 3, I 4, E 5 (circular, fractional = in between).
// Voice effects (vfx.*, docs/MOTEURS_V2.md): reverb 1 Plate, 2 Hall, 3 Chamber, 4 Wood Room, 5 Cloud; chorus 3 Ensemble.
#include "Voices.h"

namespace pnb {

const std::vector<Preset>& Voices::presets() {
    static const std::vector<Preset> kPresets = {
        // ---- choirs
        {"Pärt Boys", "Choir", "A boys' choir in straight tone on a dark 'ah', long and still, in a stone hall",
         {{"model", 5}, {"style", 0}, {"singers", 10}, {"vowel", 0.45f}, {"effort", 40}, {"breath", 22},
          {"vibrato", 5}, {"vibdelay", 1.2f}, {"scoop", 15}, {"ensemble", 30}, {"width", 75}, {"attack", 0.7f},
          {"release", 2.2f}, {"life", 45},
          {"vfx.reverb", 2}, {"vfx.rvsize", 80}, {"vfx.rvdecay", 6.5f}, {"vfx.rvpredelay", 35}, {"vfx.rvdamp", 45},
          {"vfx.rvmix", 36}}},
        {"Distant Women", "Choir", "Twelve women far away on a soft 'oo', melting into a cloud of reverb",
         {{"level", 2.5}, {"model", 1}, {"style", 0}, {"singers", 12}, {"vowel", 2}, {"effort", 30}, {"breath", 35}, {"vibrato", 16},
          {"vibrate", 5.2f}, {"ensemble", 50}, {"width", 90}, {"distance", 60}, {"attack", 1.3f}, {"release", 2.6f},
          {"vfx.reverb", 5}, {"vfx.rvsize", 85}, {"vfx.rvdecay", 9}, {"vfx.rvpredelay", 60}, {"vfx.rvdamp", 55},
          {"vfx.rvmix", 42}}},
        {"Soft Aah Choir", "Choir", "A mixed choir (sopranos to basses by pitch) on a warm, open 'ah'",
         {{"model", 0}, {"style", 0}, {"singers", 8}, {"vowel", 0.15f}, {"effort", 42}, {"breath", 25}, {"vibrato", 16},
          {"ensemble", 40}, {"width", 80}, {"attack", 0.7f}, {"release", 1.8f},
          {"vfx.reverb", 2}, {"vfx.rvsize", 70}, {"vfx.rvdecay", 4}, {"vfx.rvpredelay", 25}, {"vfx.rvmix", 30}}},
        {"Ooh Choir", "Choir", "The same choir on a round, covered 'oo': soft chords that never get in the way",
         {{"level", 1.5}, {"model", 0}, {"style", 0}, {"singers", 8}, {"vowel", 2}, {"effort", 38}, {"breath", 30}, {"vibrato", 14},
          {"ensemble", 40}, {"width", 80}, {"attack", 0.8f}, {"release", 2}, {"vfx.reverb", 2}, {"vfx.rvsize", 70},
          {"vfx.rvdecay", 4.5f}, {"vfx.rvpredelay", 25}, {"vfx.rvmix", 32}}},
        {"Cathedral Mm", "Choir", "Sixteen voices humming with closed mouths under a stone vault",
         {{"level", 3}, {"model", 0}, {"style", 0}, {"singers", 16}, {"hum", 100}, {"vowel", 1.5f}, {"effort", 45}, {"breath", 18},
          {"vibrato", 10}, {"ensemble", 50}, {"width", 100}, {"attack", 1.4f}, {"release", 3},
          {"vfx.reverb", 2}, {"vfx.rvsize", 90}, {"vfx.rvdecay", 8}, {"vfx.rvpredelay", 40}, {"vfx.rvmix", 40}}},
        // ---- soloists
        {"Intimate Solo", "Soloist", "A close, breathy woman's voice, almost spoken: quiet melodies at the edge of silence",
         {{"level", 3}, {"model", 2}, {"style", 2}, {"singers", 1}, {"mode", 1}, {"glide", 0.12f}, {"vowel", 0.7f}, {"effort", 35},
          {"breath", 45}, {"vibrato", 14}, {"vibdelay", 0.7f}, {"scoop", 50}, {"attack", 0.12f}, {"release", 0.6f},
          {"distance", 5}, {"vfx.reverb", 3}, {"vfx.rvsize", 35}, {"vfx.rvdecay", 1.6f}, {"vfx.rvmix", 18}}},
        {"Tenor Line", "Soloist", "A lyric tenor singing legato: warm 'ah', ringing, vibrato that comes late",
         {{"level", -2.5}, {"model", 3}, {"style", 1}, {"singers", 1}, {"mode", 1}, {"glide", 0.14f}, {"vowel", 0.3f}, {"effort", 60},
          {"breath", 12}, {"ring", 20}, {"vibrato", 48}, {"vibrate", 5.6f}, {"vibdelay", 0.35f}, {"attack", 0.15f},
          {"release", 0.8f}, {"vfx.reverb", 1}, {"vfx.rvdecay", 2.8f}, {"vfx.rvpredelay", 20}, {"vfx.rvmix", 22}}},
        {"Soprano Aria", "Soloist", "A classical soprano, bright and round, with a free singer's vibrato",
         {{"level", 1}, {"model", 1}, {"style", 1}, {"singers", 1}, {"mode", 1}, {"glide", 0.12f}, {"vowel", 0.2f}, {"effort", 62},
          {"breath", 10}, {"ring", 25}, {"vibrato", 58}, {"vibrate", 5.8f}, {"vibdelay", 0.25f}, {"scoop", 45},
          {"attack", 0.18f}, {"release", 0.9f},
          {"vfx.reverb", 2}, {"vfx.rvsize", 65}, {"vfx.rvdecay", 3.2f}, {"vfx.rvpredelay", 30}, {"vfx.rvmix", 26}}},
        {"Boy Treble", "Soloist", "A boy soprano alone, pure and fragile, almost without vibrato",
         {{"level", 1}, {"model", 5}, {"style", 0}, {"singers", 1}, {"mode", 1}, {"glide", 0.1f}, {"vowel", 1.6f}, {"effort", 45},
          {"breath", 25}, {"vibrato", 6}, {"vibdelay", 1}, {"scoop", 25}, {"attack", 0.2f}, {"release", 1.2f},
          {"vfx.reverb", 2}, {"vfx.rvsize", 80}, {"vfx.rvdecay", 5}, {"vfx.rvpredelay", 30}, {"vfx.rvmix", 32}}},
        {"Folk Voice", "Soloist", "A plain, slightly nasal folk voice, straight and honest, in a wooden room",
         {{"level", 2.5}, {"model", 2}, {"style", 2}, {"singers", 1}, {"mode", 1}, {"glide", 0.1f}, {"vowel", 0.4f}, {"nasal", 18},
          {"effort", 45}, {"breath", 30}, {"vibrato", 8}, {"vibdelay", 1}, {"scoop", 60}, {"attack", 0.1f},
          {"release", 0.5f}, {"vfx.reverb", 4}, {"vfx.rvsize", 30}, {"vfx.rvdecay", 1.2f}, {"vfx.rvmix", 16}}},
        // ---- drones
        {"Steppe Overtones", "Drone", "An overtone singer: a pressed drone whistling a melody of its own harmonics",
         {{"level", -2}, {"model", 4}, {"style", 3}, {"singers", 1}, {"vibrato", 0}, {"overtone", 8}, {"otmotion", 55},
          {"otfocus", 80}, {"effort", 70}, {"attack", 0.4f}, {"release", 1.2f}, {"scoop", 20},
          {"vfx.reverb", 2}, {"vfx.rvsize", 70}, {"vfx.rvdecay", 3.5f}, {"vfx.rvmix", 24}}},
        {"Humming Basses", "Drone", "Deep basses humming with closed mouths: a warm, slowly breathing floor",
         {{"level", 3}, {"model", 4}, {"style", 0}, {"singers", 8}, {"hum", 100}, {"vowel", 2}, {"effort", 40}, {"breath", 15},
          {"vibrato", 8}, {"ensemble", 40}, {"width", 60}, {"attack", 1}, {"release", 2},
          {"vfx.reverb", 2}, {"vfx.rvsize", 70}, {"vfx.rvdecay", 4.5f}, {"vfx.rvmix", 28}}},
        {"Ng Drone", "Drone", "Three low voices on a closed 'ng', the tongue slowly moving: meditation drone",
         {{"level", 1}, {"model", 4}, {"style", 0}, {"singers", 3}, {"hum", 100}, {"humtype", 2}, {"vowel", 1}, {"vdrift", 30},
          {"effort", 45}, {"breath", 15}, {"vibrato", 5}, {"ensemble", 35}, {"width", 50}, {"attack", 2},
          {"release", 3}, {"vfx.reverb", 2}, {"vfx.rvsize", 75}, {"vfx.rvdecay", 5}, {"vfx.rvmix", 30}}},
        // ---- breath and pads
        {"Whisper Choir", "Breath", "A dozen voices whispering a chord: wind with vowels, the pitch barely there",
         {{"level", 6}, {"model", 0}, {"style", 4}, {"singers", 12}, {"vowel", 2.5f}, {"vdrift", 40}, {"breath", 80}, {"effort", 40},
          {"ensemble", 60}, {"width", 100}, {"attack", 1.5f}, {"release", 2.5f},
          {"vfx.reverb", 5}, {"vfx.rvsize", 80}, {"vfx.rvdecay", 7}, {"vfx.rvpredelay", 30}, {"vfx.rvmix", 40}}},
        {"Breathy Altos", "Breath", "Four altos singing barely above a whisper, close and airy",
         {{"level", 1.5}, {"model", 2}, {"style", 2}, {"singers", 4}, {"vowel", 0.8f}, {"effort", 25}, {"breath", 60}, {"vibrato", 10},
          {"ensemble", 40}, {"width", 70}, {"attack", 0.5f}, {"release", 1.5f}, {"distance", 10},
          {"vfx.reverb", 3}, {"vfx.rvsize", 40}, {"vfx.rvdecay", 2}, {"vfx.rvmix", 22}}},
        {"Vowel Drift", "Pads", "Six voices drifting slowly through the vowels: a pad that keeps breathing",
         {{"model", 0}, {"style", 0}, {"singers", 6}, {"vowel", 0}, {"vdrift", 70}, {"effort", 40}, {"breath", 30},
          {"vibrato", 12}, {"ensemble", 45}, {"width", 85}, {"attack", 1.2f}, {"release", 2.5f},
          {"vfx.chorus", 3}, {"vfx.chrate", 0.4f}, {"vfx.chdepth", 30}, {"vfx.chmix", 25},
          {"vfx.reverb", 5}, {"vfx.rvsize", 75}, {"vfx.rvdecay", 6}, {"vfx.rvmix", 35}}},
    };
    return kPresets;
}

}  // namespace pnb
