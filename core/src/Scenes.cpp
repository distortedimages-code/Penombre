// Penombre — factory scenes.
#include "Scenes.h"

namespace pnb {

namespace {

// A scene may start a track from an engine preset (applied before its own values), e.g.
//   sc.presets = {{0, "piano", "Felt Lullaby"}, {1, "strings", "Quiet Cello"}};
// Espace rooms (fx.space.ir = index in kImpulses, ImpulseLibrary.h): 3 Salon de musique, 5 Tunnel,
// 6 Salle de concert, 7 Chapelle, 8 Hall du réacteur, 9 Cathédrale.
std::vector<Scene> makeScenes() {
    std::vector<Scene> s;

    s.push_back({"Pénombre", "La scène par défaut : piano feutré, violon intime, figures en boucle, basse, chœur.", {}, {}});

    s.push_back({"Feutre & houle",
                 "Piano feutré seul en ostinato balancé, mélodie chantée, longues houles dynamiques, chœur lointain.",
                 {{"g.tempo", 76.f}, {"g.tonic", 5.f}, {"g.scale", 0.f}, {"g.style", 2.f}, {"g.changes", 4.f},
                  {"g.bars", 2.f}, {"g.mutation", 0.2f},
                  {"t1.algo", 2.f}, {"t1.fost", 1.f}, {"t1.fmel", 0.7f}, {"t1.fswell", 16.f}, {"t1.fswdep", 0.75f},
                  {"t1.frub", 0.45f}, {"t1.fbreath", 0.3f}, {"t1.div", 3.f},
                  {"t2.mute", 1.f}, {"t3.mute", 1.f},
                  {"t4.bstyle", 0.f}, {"t4.brhy", 2.f}, {"t4.mix.level", -16.f},
                  {"t5.mix.level", -16.f}, {"t5.mix.reverb", 0.7f},
                  {"t1.feutre.pedal", 0.6f}, {"t1.feutre.felt", 0.75f}, {"t1.feutre.proximity", 0.85f},
                  {"t1.feutre.mech", 0.6f}, {"t1.mix.reverb", 0.38f}, {"fx.rev.time", 65.f}, {"fx.rev.predelay", 20.f},
                  {"fx.space.ir", 3.f}, {"fx.space.sympathy", 30.f}, {"fx.space.air", 25.f}, {"t1.mix.space", 0.4f}},
                 {{0, "t1.fdens", 0.25f}}});

    s.push_back({"Processus additif",
                 "Figures répétées qui grandissent puis rétrécissent, contre-voix 3 contre 2, harmonie lente et médiantes.",
                 {{"g.tempo", 132.f}, {"g.tonic", 9.f}, {"g.scale", 1.f}, {"g.style", 0.f}, {"g.changes", 4.f},
                  {"g.bars", 2.f},
                  {"t1.algo", 1.f}, {"t1.gfig", 3.f}, {"t1.gproc", 1.f}, {"t1.greps", 3.f}, {"t1.div", 3.f}, {"t1.oct", 3.f},
                  {"t2.algo", 1.f}, {"t2.gfig", 1.f}, {"t2.gproc", 0.f}, {"t2.div", 4.f}, {"t2.oct", 5.f}, {"t2.gate", 0.9f},
                  {"t3.algo", 1.f}, {"t3.gfig", 0.f}, {"t3.gproc", 3.f}, {"t3.gcross", 1.f}, {"t3.div", 3.f},
                  {"t3.mix.level", -10.f}, {"t2.mix.engine", 2.f}, {"t2.mix.level", -9.f},
                  {"fx.echo.division", 10.f}, {"fx.echo.feedback", 30.f},
                  {"t4.bstyle", 6.f}, {"t4.brhy", 0.f}, {"t4.div", 2.f},
                  {"t5.mute", 1.f}, {"fx.space.ir", 6.f}},
                 {}});

    s.push_back({"Tintinnabuli",
                 "Une voix mélodique par degrés conjoints et sa voix-triade, sur une basse qui descend lentement.",
                 {{"g.tempo", 58.f}, {"g.tonic", 2.f}, {"g.scale", 1.f}, {"g.style", 1.f}, {"g.changes", 8.f},
                  {"g.bars", 1.f},
                  {"t1.algo", 0.f}, {"t1.div", 2.f}, {"t1.steps", 4.f}, {"t1.pulses", 3.f}, {"t1.voicing", 2.f},
                  {"t1.harm", 6.f}, {"t1.style", 0.f}, {"t1.phrase", 2.f}, {"t1.phamt", 6.f}, {"t1.phlen", 2.f},
                  {"t1.gate", 1.8f},
                  {"t2.div", 1.f}, {"t2.steps", 4.f}, {"t2.pulses", 3.f}, {"t2.harm", 6.f}, {"t2.voicing", 1.f},
                  {"t2.phrase", 3.f}, {"t2.gate", 2.f},
                  {"t3.mute", 1.f},
                  {"t4.bstyle", 0.f}, {"t4.brhy", 2.f},
                  {"t5.div", 0.f}, {"t5.harm", 0.f}, {"t5.voicing", 3.f},
                  {"t2.archet.vibrato", 0.3f}, {"t2.archet.proximity", 0.75f}, {"t2.mix.reverb", 0.55f},
                  {"fx.rev.time", 75.f}, {"fx.rev.damping", 60.f},
                  {"fx.space.ir", 9.f}, {"fx.space.predelay", 30.f}, {"t2.mix.space", 0.5f}, {"t1.mix.space", 0.4f}},
                 {}});

    s.push_back({"Pulsation sombre",
                 "Basse en croches obstinées, notes de piano isolées dans l'écho, nappe analogique qui respire.",
                 {{"g.tempo", 100.f}, {"g.tonic", 4.f}, {"g.scale", 1.f}, {"g.style", 3.f}, {"g.changes", 4.f},
                  {"g.bars", 2.f}, {"g.echoret", 1.0f},
                  {"t1.algo", 0.f}, {"t1.div", 4.f}, {"t1.steps", 16.f}, {"t1.pulses", 3.f}, {"t1.rotate", 2.f},
                  {"t1.oct", 5.f}, {"t1.melody", 0.4f}, {"t1.mix.echo", 0.45f},
                  {"t2.mute", 1.f},
                  {"t3.algo", 0.f}, {"t3.div", 0.f}, {"t3.steps", 1.f}, {"t3.pulses", 1.f}, {"t3.voicing", 4.f},
                  {"t3.style", 0.f}, {"t3.harm", 5.f}, {"t3.gate", 1.f}, {"t3.oct", 3.f}, {"t3.mix.level", -12.f},
                  {"t4.bstyle", 3.f}, {"t4.brhy", 0.f}, {"t4.div", 3.f}, {"t4.bdens", 0.9f}, {"t4.mix.level", -9.f},
                  {"t4.minotaure.drive", 35.f}, {"fx.echo.feedback", 55.f}, {"fx.echo.wow", 45.f}, {"fx.echo.wear", 40.f},
                  {"t5.mute", 1.f}, {"fx.space.ir", 8.f}, {"fx.space.lowcut", 180.f}},
                 {{0, "t3.mix.level", 0.08f}, {1, "t1.vel", 0.2f}}});

    s.push_back({"Ondes & chœur",
                 "Les Ondes chantent une ligne libre en glissandi au-dessus d'un chœur de voyelles.",
                 {{"g.tempo", 66.f}, {"g.tonic", 0.f}, {"g.scale", 2.f}, {"g.style", 4.f}, {"g.changes", 5.f},
                  {"g.bars", 1.f},
                  {"t1.mute", 1.f}, {"t2.mute", 1.f}, {"t3.mute", 1.f},
                  {"t4.bstyle", 1.f}, {"t4.brhy", 2.f}, {"t4.mix.level", -18.f},
                  {"t5.div", 0.f}, {"t5.voicing", 4.f}, {"t5.mix.level", -10.f},
                  {"t6.mute", 0.f}, {"t6.div", 2.f}, {"t6.steps", 8.f}, {"t6.pulses", 3.f}, {"t6.phrase", 3.f},
                  {"t6.melody", 0.5f}, {"t6.gate", 1.8f}, {"t6.mix.level", -9.f},
                  {"t6.ondes.palme", 0.5f}, {"fx.rev.time", 70.f}, {"fx.rev.shimmer", 15.f},
                  {"fx.space.ir", 7.f}, {"t6.mix.space", 0.45f}},
                 {}});

    // "Lames" engine (index 8): physical models of uncommon tuned percussion
    s.push_back({"Berceuse mécanique",
                 "Boîte à musique en arpèges qui grandissent, kalimba qui berce, tambour à langues en basse, chœur lointain.",
                 {{"g.tempo", 70.f}, {"g.tonic", 5.f}, {"g.scale", 0.f}, {"g.style", 2.f}, {"g.changes", 4.f},
                  {"g.bars", 2.f}, {"g.mutation", 0.15f},
                  {"t1.algo", 1.f}, {"t1.gfig", 0.f}, {"t1.gproc", 1.f}, {"t1.greps", 2.f}, {"t1.div", 3.f}, {"t1.oct", 5.f},
                  {"t1.mix.engine", 8.f}, {"t1.lames.model", 3.f}, {"t1.lames.sympathy", 0.45f}, {"t1.mix.level", -3.f},
                  {"t1.mix.pan", 0.2f}, {"t1.mix.reverb", 0.45f}, {"t1.mix.echo", 0.12f},
                  {"t2.algo", 2.f}, {"t2.fost", 1.f}, {"t2.fmel", 0.5f}, {"t2.div", 3.f}, {"t2.oct", 4.f}, {"t2.frub", 0.25f},
                  {"t2.mix.engine", 8.f}, {"t2.lames.model", 4.f}, {"t2.lames.buzz", 0.15f}, {"t2.mix.level", -6.f},
                  {"t2.mix.pan", -0.3f}, {"t2.mix.reverb", 0.35f},
                  {"t3.mute", 1.f},
                  {"t4.bstyle", 0.f}, {"t4.brhy", 2.f}, {"t4.oct", 3.f}, {"t4.mix.engine", 8.f}, {"t4.lames.model", 6.f},
                  {"t4.mix.level", -8.f}, {"t4.mix.reverb", 0.3f},
                  {"t5.mix.level", -20.f}, {"t5.mix.reverb", 0.8f},
                  {"fx.rev.time", 70.f}, {"fx.rev.predelay", 25.f}},
                 {{0, "t1.lames.m_ring", 0.25f}}});

    s.push_back({"Ombak",
                 "Deux gendèr qui s'imbriquent et battent ensemble, handpan en boucle, crotales rares au-dessus.",
                 {{"g.tempo", 100.f}, {"g.tonic", 2.f}, {"g.scale", 9.f}, {"g.style", 4.f}, {"g.changes", 2.f},
                  {"g.bars", 3.f}, {"g.mutation", 0.1f},
                  {"t1.algo", 0.f}, {"t1.div", 4.f}, {"t1.steps", 16.f}, {"t1.pulses", 9.f}, {"t1.rotate", 0.f},
                  {"t1.oct", 5.f}, {"t1.melody", 0.6f}, {"t1.phrase", 6.f},
                  {"t1.mix.engine", 8.f}, {"t1.lames.model", 7.f}, {"t1.lames.damper", 0.7f}, {"t1.mix.pan", -0.45f},
                  {"t1.mix.level", -6.f}, {"t1.mix.reverb", 0.3f},
                  {"t2.algo", 0.f}, {"t2.div", 4.f}, {"t2.steps", 16.f}, {"t2.pulses", 7.f}, {"t2.rotate", 1.f},
                  {"t2.oct", 5.f}, {"t2.melody", 0.6f}, {"t2.phrase", 5.f}, {"t2.gate", 0.6f},
                  {"t2.mix.engine", 8.f}, {"t2.lames.model", 7.f}, {"t2.lames.damper", 0.7f}, {"t2.mix.pan", 0.45f},
                  {"t2.mix.level", -6.f}, {"t2.mix.reverb", 0.3f},
                  {"t3.algo", 0.f}, {"t3.div", 3.f}, {"t3.steps", 8.f}, {"t3.pulses", 5.f}, {"t3.oct", 4.f},
                  {"t3.voicing", 1.f}, {"t3.phrase", 3.f}, {"t3.mix.engine", 8.f}, {"t3.lames.model", 5.f},
                  {"t3.mix.level", -7.f}, {"t3.mix.reverb", 0.35f},
                  {"t4.bstyle", 1.f}, {"t4.brhy", 2.f}, {"t4.oct", 3.f}, {"t4.mix.engine", 8.f}, {"t4.lames.model", 7.f},
                  {"t4.lames.damper", 0.2f}, {"t4.mix.level", -9.f},
                  {"t5.mute", 1.f},
                  {"t6.mute", 0.f}, {"t6.algo", 0.f}, {"t6.div", 2.f}, {"t6.steps", 16.f}, {"t6.pulses", 2.f},
                  {"t6.rotate", 3.f}, {"t6.oct", 6.f}, {"t6.mix.engine", 8.f}, {"t6.lames.model", 8.f},
                  {"t6.mix.level", -16.f}, {"t6.mix.reverb", 0.6f},
                  {"fx.rev.time", 55.f}},
                 {{0, "t3.lames.position", 0.2f}}});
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
