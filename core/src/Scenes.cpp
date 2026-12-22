// Penombre — factory scenes.
#include "Scenes.h"

namespace pnb {

namespace {

// Every scene starts its six tracks (muted ones too) from engine presets (sc.presets: track, engine id, preset
// name), applied before its own values; tests/test_presets.cpp checks every id, name and range. The sounds carry their own reverb
// (tN.vfx.*): the global room (Espace, reverb sends) is only a light glue here.
// fx.space.ir = index in kImpulses (ImpulseLibrary.h): 3 music room, 5 tunnel, 6 concert hall, 7 chapel,
// 8 reactor hall, 9 cathedral. g.tonic: 0 = C. g.scale: 0 major, 1 minor, 2 dorian.
// g.style: 0 Glass, 1 Part, 2 Frahm, 3 Reznor / Ross, 4 Free.
std::vector<Scene> makeScenes() {
    std::vector<Scene> s;

    // The first scene is what a new session opens with.
    s.push_back({"Penumbra", "Felt piano, a lone cello, a harp turning in the dark, women's voices far away.",
                 {{"t2.gate", 1.8f}, {"t2.mix.level", -7.f}, {"t3.mix.level", -14.f}, {"t4.mix.level", -15.f},
                  {"t5.mix.level", -13.f}},
                 {{0, "t1.fdens", 0.15f}},
                 {{0, "piano", "Lullaby Felt"}, {1, "strings", "Lament Cello"}, {2, "strings", "Harp Arpeggios"},
                  {3, "analog", "Round Sub Bass"}, {4, "voices", "Distant Women"}, {5, "electric", "Ondes Palme Halo"}}});

    s.push_back({"Felt & Swell", "A muffled piano alone, rocking and singing in long waves over humming voices.",
                 {{"g.tempo", 76.f}, {"g.tonic", 5.f}, {"g.scale", 0.f}, {"g.style", 2.f}, {"g.changes", 4.f},
                  {"g.bars", 2.f}, {"g.mutation", 0.2f},
                  {"t1.algo", 2.f}, {"t1.fost", 1.f}, {"t1.fmel", 0.7f}, {"t1.fswell", 16.f}, {"t1.fswdep", 0.75f},
                  {"t1.frub", 0.45f}, {"t1.fbreath", 0.3f}, {"t1.div", 3.f},
                  {"t2.mute", 1.f}, {"t3.mute", 1.f},
                  {"t4.bstyle", 0.f}, {"t4.brhy", 2.f}, {"t4.mix.level", -10.f}, {"t5.mix.level", -15.f},
                  {"fx.space.ir", 3.f}, {"fx.space.sympathy", 30.f}, {"fx.space.air", 25.f}},
                 {{0, "t1.fdens", 0.25f}},
                 {{0, "piano", "Night Felt"}, {3, "strings", "Low Strings"}, {4, "voices", "Cathedral Mm"},
                  {1, "strings", "Viola Elegy"}, {2, "strings", "Harp Arpeggios"}, {5, "electric", "Ondes Creux Voice"}}});

    s.push_back({"Additive Process", "Repeated figures that grow and shrink, three against two: grand piano, organ and marimba.",
                 {{"g.tempo", 132.f}, {"g.tonic", 9.f}, {"g.scale", 1.f}, {"g.style", 0.f}, {"g.changes", 4.f},
                  {"g.bars", 2.f},
                  {"t1.algo", 1.f}, {"t1.gfig", 3.f}, {"t1.gproc", 1.f}, {"t1.greps", 3.f}, {"t1.div", 3.f}, {"t1.oct", 3.f},
                  {"t2.algo", 1.f}, {"t2.gfig", 1.f}, {"t2.gproc", 0.f}, {"t2.div", 4.f}, {"t2.oct", 4.f}, {"t2.gate", 0.9f},
                  {"t2.mix.level", -2.f},
                  {"t3.algo", 1.f}, {"t3.gfig", 0.f}, {"t3.gproc", 3.f}, {"t3.gcross", 1.f}, {"t3.div", 3.f}, {"t3.oct", 5.f},
                  {"t3.mix.level", -10.f},
                  {"t4.bstyle", 6.f}, {"t4.brhy", 0.f}, {"t4.div", 2.f}, {"t4.mix.level", -10.f},
                  {"t5.mix.level", -15.f}, {"fx.echo.division", 10.f}, {"fx.echo.feedback", 30.f}, {"fx.space.ir", 6.f}},
                 {},
                 {{0, "piano", "Studio Grand"}, {1, "electric", "Soft Chapel"}, {2, "lames", "Glass Pulse"},
                  {3, "strings", "Low Strings"}, {4, "voices", "Ooh Choir"}, {5, "strings", "Spiccato Ostinato"}}});

    s.push_back({"Tintinnabuli", "One voice moves by step, another keeps to the triad; a bass sinks slowly, a bell tolls far off.",
                 {{"g.tempo", 58.f}, {"g.tonic", 2.f}, {"g.scale", 1.f}, {"g.style", 1.f}, {"g.changes", 8.f},
                  {"g.bars", 1.f},
                  {"t1.algo", 0.f}, {"t1.div", 2.f}, {"t1.steps", 4.f}, {"t1.pulses", 3.f}, {"t1.voicing", 2.f},
                  {"t1.harm", 6.f}, {"t1.style", 0.f}, {"t1.phrase", 2.f}, {"t1.phamt", 6.f}, {"t1.phlen", 2.f},
                  {"t1.gate", 1.8f},
                  {"t2.div", 1.f}, {"t2.steps", 4.f}, {"t2.pulses", 3.f}, {"t2.harm", 6.f}, {"t2.voicing", 1.f},
                  {"t2.phrase", 3.f}, {"t2.gate", 2.f}, {"t2.mix.level", -6.f},
                  {"t3.mute", 1.f},
                  {"t4.bstyle", 0.f}, {"t4.brhy", 2.f}, {"t4.mix.level", -11.f},
                  {"t5.div", 0.f}, {"t5.harm", 0.f}, {"t5.voicing", 3.f}, {"t5.mix.level", -8.f},
                  {"t6.mute", 0.f}, {"t6.div", 0.f}, {"t6.steps", 4.f}, {"t6.pulses", 1.f}, {"t6.phrase", 0.f},
                  {"t6.melody", 0.f}, {"t6.oct", 3.f}, {"t6.gate", 3.f}, {"t6.mix.level", -7.f},
                  {"fx.space.ir", 9.f}, {"fx.space.predelay", 30.f}},
                 {},
                 {{0, "piano", "Tintinnabuli"}, {1, "strings", "Distant Violin"}, {3, "strings", "Basses Drone"},
                  {4, "voices", "Pärt Boys"}, {2, "strings", "Harp Arpeggios"}, {5, "resonators", "Vesper Bell"}}});

    s.push_back({"Dark Pulse", "A stubborn bass in eighths, single piano notes lost in the echo, a pad that turns slowly.",
                 {{"g.tempo", 100.f}, {"g.tonic", 4.f}, {"g.scale", 1.f}, {"g.style", 3.f}, {"g.changes", 4.f},
                  {"g.bars", 2.f}, {"g.echoret", 1.0f},
                  {"t1.algo", 0.f}, {"t1.div", 4.f}, {"t1.steps", 16.f}, {"t1.pulses", 3.f}, {"t1.rotate", 2.f},
                  {"t1.oct", 5.f}, {"t1.melody", 0.4f}, {"t1.mix.echo", 0.45f},
                  {"t2.mute", 1.f},
                  {"t3.algo", 0.f}, {"t3.div", 0.f}, {"t3.steps", 1.f}, {"t3.pulses", 1.f}, {"t3.voicing", 4.f},
                  {"t3.style", 0.f}, {"t3.harm", 5.f}, {"t3.gate", 1.f}, {"t3.oct", 3.f}, {"t3.mix.level", -13.f},
                  {"t4.bstyle", 3.f}, {"t4.brhy", 0.f}, {"t4.div", 3.f}, {"t4.bdens", 0.9f}, {"t4.mix.level", -9.f},
                  {"t5.mute", 1.f},
                  {"t6.mute", 0.f}, {"t6.algo", 0.f}, {"t6.div", 3.f}, {"t6.steps", 16.f}, {"t6.pulses", 3.f},
                  {"t6.rotate", 5.f}, {"t6.oct", 3.f}, {"t6.mix.level", -11.f}, {"t6.mix.echo", 0.3f},
                  {"fx.echo.feedback", 55.f}, {"fx.echo.wow", 45.f}, {"fx.echo.wear", 40.f},
                  {"fx.space.ir", 8.f}, {"fx.space.lowcut", 180.f}},
                 {{0, "t3.mix.level", 0.08f}, {1, "t1.vel", 0.2f}},
                 {{0, "piano", "Dark Upright"}, {2, "analog", "Slow Sweep"}, {3, "analog", "Deep Pulse Bass"},
                  {5, "piano", "Gamelan Bolts"}, {1, "strings", "Tremolo Shadows"}, {4, "voices", "Breathy Altos"}}});

    s.push_back({"Ondes & Choir", "The ribbon sings a free line in glissandi above a choir of slow vowels.",
                 {{"g.tempo", 66.f}, {"g.tonic", 0.f}, {"g.scale", 2.f}, {"g.style", 4.f}, {"g.changes", 5.f},
                  {"g.bars", 1.f},
                  {"t1.algo", 0.f}, {"t1.div", 1.f}, {"t1.steps", 8.f}, {"t1.pulses", 3.f}, {"t1.voicing", 3.f},
                  {"t1.style", 7.f}, {"t1.gate", 1.6f}, {"t1.mix.level", -10.f},
                  {"t2.mute", 1.f}, {"t3.mute", 1.f},
                  {"t4.bstyle", 1.f}, {"t4.brhy", 2.f}, {"t4.mix.level", -14.f},
                  {"t5.div", 0.f}, {"t5.voicing", 4.f}, {"t5.mix.level", -10.f},
                  {"t6.mute", 0.f}, {"t6.div", 2.f}, {"t6.steps", 8.f}, {"t6.pulses", 3.f}, {"t6.phrase", 3.f},
                  {"t6.melody", 0.5f}, {"t6.gate", 1.8f}, {"t6.mix.level", -10.f}, {"fx.space.ir", 7.f}},
                 {},
                 {{0, "electric", "Dream Tines"}, {3, "voices", "Humming Basses"}, {4, "voices", "Soft Aah Choir"},
                  {5, "electric", "Ondes Palme Halo"},
                  {1, "strings", "Warm Section"}, {2, "strings", "Harp Arpeggios"}}});

    s.push_back({"Night Machines", "Old circuits only: a soft keyboard, a plucked pulse, a lonely lead, strings from a machine.",
                 {{"g.tempo", 88.f}, {"g.tonic", 0.f}, {"g.scale", 1.f}, {"g.style", 3.f}, {"g.changes", 4.f},
                  {"g.bars", 2.f}, {"g.mutation", 0.15f},
                  {"t1.algo", 2.f}, {"t1.fost", 1.f}, {"t1.fmel", 0.45f}, {"t1.frub", 0.15f}, {"t1.div", 3.f},
                  {"t1.mix.level", -7.f},
                  {"t2.div", 2.f}, {"t2.steps", 16.f}, {"t2.pulses", 5.f}, {"t2.phrase", 3.f}, {"t2.melody", 0.5f},
                  {"t2.gate", 1.6f}, {"t2.oct", 4.f}, {"t2.mix.level", -12.f}, {"t2.mix.echo", 0.25f},
                  {"t3.algo", 1.f}, {"t3.gfig", 0.f}, {"t3.gproc", 3.f}, {"t3.div", 4.f}, {"t3.oct", 4.f},
                  {"t3.mix.level", -14.f}, {"t3.mix.echo", 0.3f},
                  {"t4.bstyle", 3.f}, {"t4.brhy", 0.f}, {"t4.div", 3.f}, {"t4.bdens", 0.6f}, {"t4.mix.level", -9.f},
                  {"t5.mix.level", -11.f},
                  {"t6.div", 1.f}, {"t6.steps", 8.f}, {"t6.pulses", 3.f}, {"t6.mix.level", -12.f},
                  {"fx.echo.feedback", 45.f}, {"fx.echo.wow", 35.f}, {"fx.space.ir", 6.f}},
                 {{0, "t3.analog.cutoff", 0.12f}},
                 {{0, "analog", "Felt Synth"}, {1, "analog", "Lonely Lead"}, {2, "analog", "Glass Pulse"},
                  {3, "analog", "Deep Pulse Bass"}, {4, "analog", "Ensemble Strings"}, {5, "analog", "Sine Bells"}}});

    s.push_back({"Prepared Room", "A piano full of bolts, screws and paper, ticking bows, harmonics hanging in the air.",
                 {{"g.tempo", 84.f}, {"g.tonic", 7.f}, {"g.scale", 2.f}, {"g.style", 4.f}, {"g.changes", 3.f},
                  {"g.bars", 2.f}, {"g.mutation", 0.2f},
                  {"t1.algo", 0.f}, {"t1.div", 4.f}, {"t1.steps", 16.f}, {"t1.pulses", 7.f}, {"t1.style", 6.f},
                  {"t1.range", 2.f}, {"t1.melody", 0.5f}, {"t1.oct", 3.f},
                  {"t2.div", 0.f}, {"t2.steps", 2.f}, {"t2.pulses", 1.f}, {"t2.voicing", 2.f}, {"t2.style", 0.f},
                  {"t2.gate", 1.8f}, {"t2.oct", 5.f}, {"t2.mix.level", -12.f},
                  {"t3.algo", 0.f}, {"t3.div", 4.f}, {"t3.steps", 13.f}, {"t3.pulses", 5.f}, {"t3.oct", 5.f},
                  {"t3.mix.level", -10.f},
                  {"t4.bstyle", 1.f}, {"t4.brhy", 2.f}, {"t4.mix.level", -12.f}, {"t5.mute", 1.f}, {"fx.space.ir", 3.f}},
                 {{1, "t1.prob", 0.2f}},
                 {{0, "piano", "Cage Table"}, {1, "strings", "Harmonic Veil"}, {2, "strings", "Col Legno Pulse"},
                  {3, "strings", "Basses Drone"}, {4, "voices", "Whisper Choir"}, {5, "electric", "Ondes Métallique"}}});

    s.push_back({"Mechanical Lullaby", "A small music box winds up its arpeggios, a kalimba rocks by the fire, wooden bars keep the bass.",
                 {{"g.tempo", 70.f}, {"g.tonic", 5.f}, {"g.scale", 0.f}, {"g.style", 2.f}, {"g.changes", 4.f},
                  {"g.bars", 2.f}, {"g.mutation", 0.15f},
                  {"t1.algo", 1.f}, {"t1.gfig", 0.f}, {"t1.gproc", 1.f}, {"t1.greps", 2.f}, {"t1.div", 3.f}, {"t1.oct", 4.f},
                  {"t1.mix.level", -7.f}, {"t1.mix.pan", 0.2f},
                  {"t2.algo", 2.f}, {"t2.fost", 1.f}, {"t2.fmel", 0.5f}, {"t2.div", 3.f}, {"t2.oct", 3.f}, {"t2.frub", 0.25f},
                  {"t2.gate", 0.9f}, {"t2.mix.level", -7.f}, {"t2.mix.pan", -0.3f},
                  {"t3.mute", 1.f},
                  {"t4.bstyle", 0.f}, {"t4.brhy", 2.f}, {"t4.oct", 2.f}, {"t4.mix.level", -11.f},
                  {"t5.mix.level", -16.f},
                  {"t6.mute", 0.f}, {"t6.div", 1.f}, {"t6.steps", 16.f}, {"t6.pulses", 3.f}, {"t6.oct", 4.f},
                  {"t6.mix.level", -4.f}, {"fx.space.ir", 3.f}},
                 {},
                 {{0, "lames", "Music Box Memory"}, {1, "lames", "Kalimba Hearth"}, {2, "lames", "Midnight Vibes"},
                  {3, "lames", "Woody Bass"}, {4, "voices", "Distant Women"}, {5, "lames", "Glockenspiel Stars"}}});

    s.push_back({"Ombak", "Two bronze instruments interlock and beat together, a handpan turns, a small gong answers.",
                 {{"g.tempo", 100.f}, {"g.tonic", 2.f}, {"g.scale", 9.f}, {"g.style", 4.f}, {"g.changes", 2.f},
                  {"g.bars", 3.f}, {"g.mutation", 0.1f},
                  {"t1.algo", 0.f}, {"t1.div", 4.f}, {"t1.steps", 16.f}, {"t1.pulses", 9.f}, {"t1.rotate", 0.f},
                  {"t1.oct", 5.f}, {"t1.melody", 0.6f}, {"t1.phrase", 6.f}, {"t1.gate", 0.6f},
                  {"t1.mix.pan", -0.45f}, {"t1.mix.level", -4.f},
                  {"t2.algo", 0.f}, {"t2.div", 4.f}, {"t2.steps", 16.f}, {"t2.pulses", 7.f}, {"t2.rotate", 1.f},
                  {"t2.oct", 5.f}, {"t2.melody", 0.6f}, {"t2.phrase", 5.f}, {"t2.gate", 0.6f},
                  {"t2.mix.pan", 0.45f}, {"t2.mix.level", -4.f},
                  {"t3.algo", 0.f}, {"t3.div", 3.f}, {"t3.steps", 8.f}, {"t3.pulses", 5.f}, {"t3.oct", 4.f},
                  {"t3.voicing", 1.f}, {"t3.phrase", 3.f}, {"t3.mix.level", -3.f},
                  {"t4.bstyle", 1.f}, {"t4.brhy", 2.f}, {"t4.oct", 3.f}, {"t4.mix.level", -6.f},
                  {"t5.mute", 1.f},
                  {"t6.mute", 0.f}, {"t6.algo", 0.f}, {"t6.div", 2.f}, {"t6.steps", 16.f}, {"t6.pulses", 2.f},
                  {"t6.rotate", 3.f}, {"t6.oct", 4.f}, {"t6.mix.level", -7.f}, {"fx.space.ir", 6.f}},
                 {},
                 {{0, "lames", "Gendèr Ombak"}, {1, "lames", "Gendèr Ombak"}, {2, "lames", "Handpan Tide"},
                  {3, "lames", "Gendèr Ombak"}, {4, "lames", "Rolled Dusk"}, {5, "resonators", "Opera Gong Rise"}}});

    s.push_back({"Bronze Garden", "Bowls answer each other, wet glass sings above, small bells sink; now and then a great gong.",
                 {{"g.tempo", 72.f}, {"g.tonic", 4.f}, {"g.scale", 2.f}, {"g.style", 4.f}, {"g.changes", 3.f},
                  {"g.bars", 2.f}, {"g.mutation", 0.15f},
                  {"t1.algo", 0.f}, {"t1.div", 3.f}, {"t1.steps", 16.f}, {"t1.pulses", 6.f}, {"t1.style", 7.f},
                  {"t1.range", 2.f}, {"t1.oct", 4.f}, {"t1.phrase", 6.f}, {"t1.mix.level", -10.f},
                  {"t2.div", 1.f}, {"t2.steps", 8.f}, {"t2.pulses", 3.f}, {"t2.phrase", 3.f}, {"t2.melody", 0.5f},
                  {"t2.oct", 5.f}, {"t2.gate", 2.f}, {"t2.mix.level", -4.f},
                  {"t3.algo", 0.f}, {"t3.div", 4.f}, {"t3.steps", 13.f}, {"t3.pulses", 5.f}, {"t3.oct", 4.f},
                  {"t3.mix.level", -5.f},
                  {"t4.bstyle", 0.f}, {"t4.brhy", 2.f}, {"t4.oct", 2.f}, {"t4.mix.level", -12.f},
                  {"t5.div", 0.f}, {"t5.voicing", 3.f}, {"t5.oct", 5.f}, {"t5.mix.level", -8.f},
                  {"t6.mute", 0.f}, {"t6.div", 0.f}, {"t6.steps", 8.f}, {"t6.pulses", 1.f}, {"t6.oct", 2.f}, {"t6.phrase", 0.f},
                  {"t6.melody", 0.f}, {"t6.gate", 4.f}, {"t6.mix.level", -4.f}, {"fx.space.ir", 7.f}},
                 {},
                 {{0, "resonators", "Bowl Garden"}, {1, "resonators", "Armonica"}, {2, "resonators", "River Stones"},
                  {3, "voices", "Humming Basses"}, {4, "resonators", "Drowned Bells"}, {5, "resonators", "Night Tam-tam"}}});

    s.push_back({"Low Clouds", "Wind instruments only: a far cor anglais, a murmuring bass flute, a chapel organ that breathes.",
                 {{"g.tempo", 58.f}, {"g.tonic", 7.f}, {"g.scale", 5.f}, {"g.style", 1.f}, {"g.changes", 4.f},
                  {"g.bars", 3.f}, {"g.mutation", 0.2f},
                  {"t1.algo", 0.f}, {"t1.div", 2.f}, {"t1.steps", 12.f}, {"t1.pulses", 5.f}, {"t1.oct", 4.f},
                  {"t1.phrase", 5.f}, {"t1.melody", 0.55f}, {"t1.gate", 1.1f}, {"t1.mix.level", -5.f}, {"t1.mix.pan", 0.15f},
                  {"t2.div", 0.f}, {"t2.steps", 4.f}, {"t2.pulses", 2.f}, {"t2.oct", 3.f}, {"t2.phrase", 3.f},
                  {"t2.gate", 1.6f}, {"t2.mix.level", -7.f}, {"t2.mix.pan", -0.3f},
                  {"t3.algo", 0.f}, {"t3.div", 3.f}, {"t3.steps", 16.f}, {"t3.pulses", 3.f}, {"t3.oct", 5.f},
                  {"t3.phrase", 6.f}, {"t3.melody", 0.4f}, {"t3.gate", 1.4f}, {"t3.mix.level", -3.f}, {"t3.mix.pan", 0.4f},
                  {"t4.bstyle", 4.f}, {"t4.brhy", 0.f}, {"t4.oct", 2.f}, {"t4.mix.level", -11.f},
                  {"t5.div", 0.f}, {"t5.voicing", 2.f}, {"t5.oct", 4.f}, {"t5.mix.level", -13.f},
                  {"t6.mute", 0.f}, {"t6.div", 1.f}, {"t6.steps", 12.f}, {"t6.pulses", 2.f}, {"t6.oct", 5.f},
                  {"t6.phrase", 2.f}, {"t6.mix.level", -5.f}, {"fx.space.ir", 7.f}},
                 {},
                 {{0, "winds", "Cor Anglais Distance"}, {1, "winds", "Bass Flute Murmur"}, {2, "winds", "Pan Pipes in Fog"},
                  {3, "winds", "Bass Clarinet Shadow"}, {4, "winds", "Chapel Organ"}, {5, "winds", "Ocarina Clay"}}});

    s.push_back({"Steppe", "A throat singer finds a melody in the harmonics; a gut-strung viol answers, a bowl sings.",
                 {{"g.tempo", 60.f}, {"g.tonic", 2.f}, {"g.scale", 2.f}, {"g.style", 4.f}, {"g.changes", 2.f},
                  {"g.bars", 3.f},
                  {"t1.algo", 0.f}, {"t1.div", 3.f}, {"t1.steps", 16.f}, {"t1.pulses", 5.f}, {"t1.style", 7.f},
                  {"t1.phrase", 6.f}, {"t1.mix.level", -9.f},
                  {"t2.div", 2.f}, {"t2.steps", 8.f}, {"t2.pulses", 3.f}, {"t2.phrase", 5.f}, {"t2.melody", 0.55f},
                  {"t2.oct", 3.f}, {"t2.gate", 1.7f}, {"t2.mix.level", -7.f},
                  {"t3.algo", 0.f}, {"t3.div", 0.f}, {"t3.steps", 3.f}, {"t3.pulses", 1.f}, {"t3.oct", 4.f}, {"t3.gate", 2.5f},
                  {"t3.mix.level", -5.f}, {"t4.mute", 1.f},
                  {"t5.div", 0.f}, {"t5.voicing", 1.f}, {"t5.oct", 3.f}, {"t5.mix.level", -4.f}, {"fx.space.ir", 5.f}},
                 {},
                 {{0, "strings", "Harp Arpeggios"}, {1, "strings", "Gamba"}, {4, "voices", "Steppe Overtones"},
                  {2, "resonators", "Singing Bowl"}, {3, "voices", "Humming Basses"}, {5, "electric", "Ondes Palme Halo"}}});
    return s;
}

const std::vector<Scene>& all() {
    static const std::vector<Scene> scenes = makeScenes();
    return scenes;
}

}  // namespace

int numScenes() { return (int)all().size(); }
const Scene& scene(int i) {
    const auto& a = all();
    if (i < 0) i = 0;
    if (i >= (int)a.size()) i = (int)a.size() - 1;
    return a[(size_t)i];
}

}  // namespace pnb
