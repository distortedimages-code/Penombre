// Penombre — first layer (8 primary controls) of every sound engine. See Macros.h.
#include "Macros.h"

namespace pnb {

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
