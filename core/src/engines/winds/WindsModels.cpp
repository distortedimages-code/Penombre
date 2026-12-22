// Penombre — "Winds": data of the instruments (docs/winds/README.md for the sources of each value).
#include "WindsModels.h"

namespace pnb {
namespace winds {

namespace {
constexpr float kNone = 200.f;
// name, family, lo, hi, reg2, reg3, mult{}, cone, stopped, x0, lv, radius, openRad, cutoff,
// reedF, reedQ, zeta, psi, gLo, gHi, xi, y0, loopGain, pLo, pHi, vesselQ,
// noise, chiff, vibBreath, vibCents, vibRate, speak, levelDb
const ModelSpec kSpecs[kNumModels] = {
    {"Flute", kJet, 60, 96, 74, 86, {1, 2, 3}, 0, 0, 0.f, 0.f, 0.0095f, 0.0060f, 2100.f,
     0, 0, 0, 0, 0, 0, 0.55f, 0.45f, 7.0f, 0.35f, 1.60f, 0,
     0.30f, 0.30f, 0.055f, 3.f, 5.0f, 0.05f, 0.f},
    {"Alto Flute", kJet, 55, 91, 69, 81, {1, 2, 3}, 0, 0, 0.f, 0.f, 0.0125f, 0.0080f, 1600.f,
     0, 0, 0, 0, 0, 0, 0.55f, 0.40f, 7.0f, 0.35f, 1.60f, 0,
     0.42f, 0.30f, 0.050f, 3.f, 4.8f, 0.06f, 0.f},
    {"Bass Flute", kJet, 48, 84, 62, 74, {1, 2, 3}, 0, 0, 0.f, 0.f, 0.0165f, 0.0100f, 1100.f,
     0, 0, 0, 0, 0, 0, 0.55f, 0.35f, 7.0f, 0.35f, 1.60f, 0,
     0.55f, 0.30f, 0.045f, 2.f, 4.6f, 0.08f, 0.f},
    {"Clarinet", kReed, 50, 91, 69, kNone, {1, 3, 1}, 0, 0, 0.f, 0.015f, 0.0075f, 0.0055f, 1500.f,
     2500.f, 0.30f, 0.35f, 0.f, 0.40f, 0.64f, 0, 0, 0, 0, 0, 0,
     0.12f, 0.15f, 0.0f, 0.f, 5.0f, 0.03f, 0.f},
    {"Bass Clarinet", kReed, 34, 74, 53, kNone, {1, 3, 1}, 0, 0, 0.f, 0.030f, 0.0115f, 0.0090f, 900.f,
     1500.f, 0.35f, 0.40f, 0.f, 0.40f, 0.62f, 0, 0, 0, 0, 0, 0,
     0.14f, 0.15f, 0.0f, 0.f, 5.0f, 0.05f, 0.f},
    {"Oboe", kReed, 58, 84, 75, kNone, {1, 2, 1}, 1, 0, 0.14f, 0.0467f, 0.0040f, 0.0040f, 900.f,
     3000.f, 0.80f, 1.20f, 1.f, 0.47f, 0.58f, 0, 0, 0, 0, 0, 0,
     0.10f, 0.15f, 0.045f, 3.f, 5.2f, 0.03f, 0.f},
    {"English Horn", kReed, 52, 79, 69, kNone, {1, 2, 1}, 1, 0, 0.18f, 0.0600f, 0.0050f, 0.0050f, 750.f,
     2200.f, 0.80f, 1.20f, 1.f, 0.47f, 0.58f, 0, 0, 0, 0, 0, 0,
     0.10f, 0.15f, 0.045f, 3.f, 5.0f, 0.04f, 0.f},
    {"Bassoon", kReed, 43, 67, 53, kNone, {1, 2, 1}, 1, 0, 0.25f, 0.0833f, 0.0060f, 0.0060f, 450.f,
     1300.f, 0.80f, 1.20f, 1.f, 0.475f, 0.52f, 0, 0, 0, 0, 0, 0,
     0.10f, 0.15f, 0.040f, 3.f, 5.0f, 0.05f, 0.f},
    {"Recorder", kJet, 65, 91, 77, 88, {1, 2, 3}, 0, 0, 0.f, 0.f, 0.0085f, 0.0055f, 2200.f,
     0, 0, 0, 0, 0, 0, 0.55f, 0.30f, 7.0f, 0.50f, 1.25f, 0,
     0.18f, 0.40f, 0.020f, 1.f, 5.2f, 0.03f, 0.f},
    {"Pan Flute", kJet, 55, 91, kNone, kNone, {1, 3, 5}, 0, 1, 0.f, 0.f, 0.0070f, 0.0070f, 0.f,
     0, 0, 0, 0, 0, 0, 0.55f, 0.35f, 7.0f, 0.35f, 1.60f, 0,
     0.85f, 0.55f, 0.070f, 5.f, 5.2f, 0.05f, 0.f},
    {"Shakuhachi", kJet, 62, 88, 74, 86, {1, 2, 3}, 0, 0, 0.f, 0.f, 0.0100f, 0.0065f, 1900.f,
     0, 0, 0, 0, 0, 0, 0.55f, 0.50f, 7.0f, 0.35f, 1.60f, 0,
     0.60f, 0.55f, 0.030f, 16.f, 4.2f, 0.07f, 0.f},
    {"Bansuri", kJet, 55, 88, 67, 79, {1, 2, 3}, 0, 0, 0.f, 0.f, 0.0115f, 0.0075f, 1700.f,
     0, 0, 0, 0, 0, 0, 0.55f, 0.45f, 7.0f, 0.35f, 1.60f, 0,
     0.50f, 0.40f, 0.035f, 10.f, 5.0f, 0.07f, 0.f},
    {"Ocarina", kVessel, 60, 93, kNone, kNone, {1, 1, 1}, 0, 0, 0.f, 0.f, 0.f, 0.f, 0.f,
     0, 0, 0, 0, 0, 0, 0.55f, 0.30f, 7.0f, 0.35f, 1.60f, 40.f,
     0.70f, 0.30f, 0.050f, 3.f, 5.0f, 0.04f, 0.f},
    {"Harmonium", kFree, 29, 96, kNone, kNone, {1, 1, 1}, 0, 0, 0.f, 0.f, 0.f, 0.f, 0.f,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0.55f, 1.35f, 0,
     0.10f, 0.10f, 0.f, 0.f, 5.0f, 0.08f, 0.f},
    {"Accordion", kFree, 41, 96, kNone, kNone, {1, 1, 1}, 0, 0, 0.f, 0.f, 0.f, 0.f, 0.f,
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0.55f, 1.35f, 0,
     0.14f, 0.10f, 0.f, 0.f, 5.0f, 0.04f, 0.f},
    {"Pipe Organ", kPipes, 36, 96, kNone, kNone, {1, 1, 1}, 0, 0, 0.f, 0.f, 0.f, 0.f, 0.f,
     0, 0, 0, 0, 0, 0, 0.55f, 0.30f, 3.0f, 1.f, 1.f, 0,
     0.20f, 0.35f, 0.f, 0.f, 5.0f, 0.05f, 0.f},
};
}  // namespace

const ModelSpec& modelSpec(int m) {
    if (m < 0) m = 0;
    if (m >= kNumModels) m = kNumModels - 1;
    return kSpecs[m];
}

}  // namespace winds
}  // namespace pnb
