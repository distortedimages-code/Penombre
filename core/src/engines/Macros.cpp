// Penombre — first layer (8 primary controls) of every sound engine. See Macros.h.
#include "Macros.h"

#include <cstring>

namespace pnb {

namespace {
struct Tgt { const char* id; float depth; };
struct Item {
    const char* id;    // detail parameter id (direct item) or the new macro's id
    const char* name;  // macro display name (French; unused for a direct item)
    Tgt t[5];          // macro targets; t[0].id == nullptr: direct item
};
struct Layer { const char* engine; Item items[8]; };

// depth = normalised offset at +100 % (negative: the macro lowers that parameter)
const Layer kLayers[] = {
    {"feutre", {
        {"model", nullptr, {}},
        {"felt", nullptr, {}},
        {"m_touch", "Toucher", {{"hardness", 0.35f}, {"velotimbre", 0.2f}, {"bright", 0.2f}}},
        {"m_colour", "Couleur", {{"bright", 0.4f}, {"proximity", 0.2f}, {"hardness", 0.1f}}},
        {"m_resonance", "Résonance", {{"resonance", 0.4f}, {"pedal", 0.5f}, {"sustain", 0.25f}, {"damper", -0.2f}}},
        {"mech", nullptr, {}},
        {"m_space", "Distance", {{"proximity", -0.45f}, {"width", 0.25f}, {"body", 0.2f}}},
        {"m_age", "Âge", {{"detune", 0.4f}, {"stretch", 0.2f}, {"damper", -0.25f}}},
    }},
    {"archet", {
        {"model", nullptr, {}},
        {"m_pressure", "Pression", {{"pressure", 0.45f}, {"speed", 0.25f}}},
        {"position", nullptr, {}},
        {"rosin", nullptr, {}},
        {"m_expr", "Expression", {{"vibrato", 0.4f}, {"vibdelay", -0.3f}, {"human", 0.3f}}},
        {"m_body", "Corps", {{"body", 0.4f}, {"proximity", -0.3f}, {"damping", -0.2f}}},
        {"mute", nullptr, {}},
        {"m_length", "Longueur", {{"attack", 0.4f}, {"release", 0.35f}}},
    }},
    {"matiere", {
        {"resonator", nullptr, {}},
        {"exciter", nullptr, {}},
        {"material", nullptr, {}},
        {"m_strike", "Frappe", {{"hardness", 0.4f}, {"velotimbre", 0.2f}, {"noise", 0.1f}}},
        {"m_ring", "Résonance", {{"damping", -0.45f}, {"release", 0.3f}}},
        {"m_colour", "Couleur", {{"bright", 0.45f}, {"inharm", 0.2f}}},
        {"size", nullptr, {}},
        {"m_motion", "Mouvement", {{"tremdepth", 0.4f}, {"tremrate", 0.3f}, {"width", 0.2f}}},
    }},
    {"poly60", {
        {"cutoff", nullptr, {}},
        {"res", nullptr, {}},
        {"m_contour", "Contour", {{"env", 0.35f}, {"decay", 0.3f}}},
        {"m_length", "Longueur", {{"attack", 0.4f}, {"release", 0.45f}, {"sustain", 0.1f}}},
        {"m_thick", "Épaisseur", {{"sub", 0.6f}, {"pulse", 0.5f}, {"pw", 0.3f}, {"noise", 0.05f}}},
        {"m_motion", "Mouvement", {{"lfovcf", 0.3f}, {"lfodco", 0.12f}, {"lforate", 0.2f}}},
        {"chorus", nullptr, {}},
        {"age", nullptr, {}},
    }},
    {"minotaure", {
        {"cutoff", nullptr, {}},
        {"emph", nullptr, {}},
        {"m_contour", "Contour", {{"contour", 0.4f}, {"fdec", 0.3f}}},
        {"m_thick", "Épaisseur", {{"beat", 0.35f}, {"noise", 0.05f}, {"mix", 0.15f}}},
        {"m_length", "Longueur", {{"adec", 0.4f}, {"release", 0.4f}, {"fdec", 0.2f}}},
        {"glide", nullptr, {}},
        {"drive", nullptr, {}},
        {"m_weight", "Poids", {{"bass", 0.4f}, {"drive", 0.15f}}},
    }},
    {"ondes", {
        {"m_timbre", "Timbre", {{"creux", 0.4f}, {"gambe", 0.3f}, {"nasillard", 0.3f}, {"onde", -0.4f}}},
        {"souffle", nullptr, {}},
        {"brillance", nullptr, {}},
        {"m_vibrato", "Vibrato", {{"vibrato", 0.45f}, {"irregular", 0.3f}, {"vibdelay", -0.2f}}},
        {"mode", nullptr, {}},
        {"ruban", nullptr, {}},
        {"m_speakers", "Diffuseurs", {{"metal", 0.5f}, {"palme", 0.4f}, {"principal", -0.3f}}},
        {"m_length", "Longueur", {{"attack", 0.4f}, {"release", 0.45f}}},
    }},
    {"choeur", {
        {"vowel", nullptr, {}},
        {"register", nullptr, {}},
        {"m_breath", "Souffle", {{"breath", 0.45f}, {"whisper", 0.3f}, {"brightness", -0.1f}}},
        {"m_ensemble", "Ensemble", {{"ensemble", 0.4f}, {"singers", 0.4f}, {"spread", 0.4f}, {"width", 0.2f}}},
        {"movement", nullptr, {}},
        {"m_vibrato", "Vibrato", {{"vibrato", 0.45f}, {"drift", 0.3f}}},
        {"formant", nullptr, {}},
        {"m_length", "Longueur", {{"attack", 0.45f}, {"release", 0.45f}}},
    }},
    {"friction", {
        {"model", nullptr, {}},
        {"exciter", nullptr, {}},
        {"m_pressure", "Pression", {{"force", 0.4f}, {"speed", 0.25f}}},
        {"position", nullptr, {}},
        {"m_colour", "Couleur", {{"hardness", 0.35f}, {"hfdamping", -0.35f}, {"grain", 0.15f}}},
        {"m_body", "Corps", {{"body", 0.4f}, {"damping", -0.2f}}},
        {"m_halo", "Halo", {{"sympathy", 0.45f}, {"halo", 0.4f}}},
        {"m_expr", "Expression", {{"vibrato", 0.45f}, {"glide", 0.15f}}},
    }},
    {"lames", {
        {"model", nullptr, {}},
        {"blend", nullptr, {}},
        {"m_strike", "Frappe", {{"hardness", 0.4f}, {"dynamics", 0.1f}, {"proximity", 0.15f}}},
        {"position", nullptr, {}},
        {"m_ring", "Tenue", {{"decay", 0.4f}, {"hfdamp", -0.3f}, {"damper", -0.35f}, {"sympathy", 0.2f}}},
        {"m_body", "Caisse", {{"body", 0.4f}, {"resonator", 0.4f}, {"mech", 0.25f}}},
        {"m_char", "Caractère", {{"buzz", 0.45f}, {"beat", 0.3f}, {"detune", 0.25f}, {"nonlin", 0.3f}}},
        {"m_space", "Espace", {{"width", 0.4f}, {"proximity", -0.35f}}},
    }},
};
}  // namespace

namespace {
template <class ItemT>
void addItems(ParamBuilder& b, const ItemT* items) {
    ParamLayout& layout = b.layout();
    b.setSection("Macros");
    for (int k = 0; k < 8; ++k) {
        const ItemT& it = items[k];
        if (!it.id) continue;
        if (!it.t[0].id) {  // a detail parameter shown in the first layer
            const int i = layout.indexOf(b.prefix() + it.id);
            if (i >= 0) layout.defMutable(i).primary = k;
            continue;
        }
        const int m = b.first() + b.f(it.id, it.name, -100.f, 100.f, 0.f, 1.f, "%");
        layout.defMutable(m).primary = k;
        for (const auto& t : it.t) {
            if (!t.id) break;
            const int target = layout.indexOf(b.prefix() + t.id);
            if (target >= 0) layout.macroRoutes.push_back(MacroRoute{m, target, t.depth});
        }
    }
}
}  // namespace

void addEngineLayer(ParamBuilder& b, const char* engineId) {
    const Layer* L = nullptr;
    for (const Layer& l : kLayers)
        if (!std::strcmp(l.engine, engineId)) L = &l;
    if (!L) return;  // no entry: the engine declares its own layer (addLayer) or shows its detail pages only
    addItems(b, L->items);
}

void addLayer(ParamBuilder& b, const LayerItem (&items)[8]) {
    struct View {
        const char* id;
        const char* name;
        MacroTarget t[5];
    };
    View v[8];
    for (int k = 0; k < 8; ++k) {
        v[k].id = items[k].id;
        v[k].name = items[k].name;
        for (int j = 0; j < 5; ++j) v[k].t[j] = items[k].targets[j];
    }
    addItems(b, v);
}

}  // namespace pnb
