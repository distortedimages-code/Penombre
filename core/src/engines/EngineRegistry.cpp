// Penombre — table of sound engines (order must match pnb::EngineType; docs/MOTEURS_V2.md).
#include "../Engine.h"
#include "../presets/Preset.h"
#include "Lames.h"
#include "analog/Analog.h"
#include "electric/Electric.h"
#include "piano/Piano.h"
#include "resonators/Resonators.h"
#include "strings/Strings.h"
#include "voices/Voices.h"
#include "winds/Winds.h"

namespace pnb {

namespace {
template <class T>
Instrument* make() { return new T(); }

template <class T>
EngineDesc desc() { return EngineDesc{T::kId, T::kName, &T::addParams, &make<T>, &T::presets}; }

const EngineDesc kEngines[kNumEngineTypes] = {
    desc<Piano>(),
    desc<Strings>(),
    desc<Winds>(),
    desc<Voices>(),
    EngineDesc{Lames::kId, Lames::kName, &Lames::addParams, &make<Lames>, nullptr},
    desc<Resonators>(),
    desc<Electric>(),
    desc<Analog>(),
};
}  // namespace

const EngineDesc& engineDesc(int type) {
    if (type < 0) type = 0;
    if (type >= kNumEngineTypes) type = kNumEngineTypes - 1;
    return kEngines[type];
}

}  // namespace pnb
