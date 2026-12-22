// Penombre — Piano: the 4-lane vector (dsp/Simd4.h).
// One piano voice is four waveguide "lanes" (up to three unison strings + one horizontal polarisation) that share
// the same filters: processing them as one 4-vector costs the same as one string.
#pragma once

#include "../../dsp/Simd4.h"

namespace pnb {
namespace piano {
using namespace simd;
}  // namespace piano
}  // namespace pnb
