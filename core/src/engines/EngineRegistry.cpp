// Penombre — table of sound engines (order must match pnb::EngineType).
#include "../Engine.h"
#include "BowedString.h"
#include "Choir.h"
#include "FeltPiano.h"
#include "Friction.h"
#include "Lames.h"
#include "Minotaure.h"
#include "ModalObject.h"
#include "Ondes.h"
#include "Poly60.h"

namespace pnb {

namespace {
template <class T>
Instrument* make() { return new T(); }

const EngineDesc kEngines[kNumEngineTypes] = {
    {FeltPiano::kId, FeltPiano::kName, &FeltPiano::addParams, &make<FeltPiano>},
    {BowedString::kId, BowedString::kName, &BowedString::addParams, &make<BowedString>},
    {ModalObject::kId, ModalObject::kName, &ModalObject::addParams, &make<ModalObject>},
    {Poly60::kId, Poly60::kName, &Poly60::addParams, &make<Poly60>},
    {Minotaure::kId, Minotaure::kName, &Minotaure::addParams, &make<Minotaure>},
    {Ondes::kId, Ondes::kName, &Ondes::addParams, &make<Ondes>},
    {Choir::kId, Choir::kName, &Choir::addParams, &make<Choir>},
    {Friction::kId, Friction::kName, &Friction::addParams, &make<Friction>},
    {Lames::kId, Lames::kName, &Lames::addParams, &make<Lames>},
};
}  // namespace

const EngineDesc& engineDesc(int type) {
    if (type < 0) type = 0;
    if (type >= kNumEngineTypes) type = kNumEngineTypes - 1;
    return kEngines[type];
}

}  // namespace pnb
