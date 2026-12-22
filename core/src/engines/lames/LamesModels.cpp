// Penombre — "Lames": instruments as physical objects. See LamesModels.h.
#include "LamesModels.h"

#include <algorithm>
#include <cmath>

#include "LamesTables.h"

namespace pnb {
namespace lames {

namespace {

constexpr float kLn1000 = 6.9077553f;

/// A degenerate pair split by `split` (relative) whose members are driven with weights a and b (mode-shape factors at
/// the stroke): the two frequencies whose power-weighted mean (what the ear hears in an unresolved beating doublet) is
/// exactly the nominal one.
inline void splitPair(float split, float a, float b, float& lo, float& hi) {
    const float pa = a * a, pb = b * b, s = pa + pb > 1e-12f ? pa + pb : 1.f;
    lo = 1.f - split * pb / s;
    hi = 1.f + split * pa / s;
}
constexpr float kHalfPi = 1.57079633f;
const Material kSteel = {200e9f, 7850.f, 0.29f};
const Material kSpring = {206e9f, 7850.f, 0.29f};
const Material kBronze = {105e9f, 8700.f, 0.34f};   // high-tin bell bronze (gamelan keys)
const Material kB20 = {100e9f, 8600.f, 0.34f};      // B20 cymbal bronze (crotales)
const Material kGlass = {70e9f, 2500.f, 0.22f};
// Honduras rosewood along the grain (Holz, Acta Acustica 82, 1996: rho 0.95-1.1 t/m^3, c ~ 4300-4700 m/s); the shear
// modulus G_LT ~ E / 14 (wood: E / G 10 .. 20) is in the finite-element tables (LamesTunedTables.cpp)
const Material kRosewood = {19e9f, 1000.f, 0.29f};
const Material kAluminium = {69e9f, 2700.f, 0.33f};   // 6061-T6

// Generic strikers / pluckers (Excitateur). Masses and stiffnesses of the order of real mallet heads (Hertz contact
// K = 4/3 E* sqrt(R) for a sphere of radius R; felt and yarn: power laws of Stulov / Hall), tuned so that the
// contact times measured on a C6 glockenspiel bar at velocity 0.8 fall in the ranges reported for these mallets
// (tests/engines/test_lames.cpp, docs/lames/contact.csv).
const ExciterSpec kExciters[kNumExciters] = {
    {kStrike, 0.012f, 6e8f, 1.5f, 0.05f, 1.0f, 0.f, 0.f, 0.15f, 6000.f},       // Auto (replaced by the model's own)
    {kStrike, 0.020f, 1.0e10f, 1.5f, 0.02f, 1.0f, 0.f, 0.f, 0.25f, 9000.f},    // Brass: brass head, R ~ 10 mm
    {kStrike, 0.012f, 6e8f, 1.5f, 0.05f, 1.0f, 0.f, 0.f, 0.15f, 6000.f},       // Plastic: acrylic / lexan head
    {kStrike, 0.015f, 5e6f, 1.5f, 0.6f, 1.0f, 0.f, 0.f, 0.05f, 1500.f},        // Rubber: rubber ball
    {kStrike, 0.018f, 5e9f, 2.8f, 0.5f, 1.0f, 0.f, 0.f, 0.03f, 900.f},         // Yarn: yarn wound over a core
    {kStrike, 0.006f, 1e10f, 2.6f, 0.35f, 1.0f, 0.f, 0.f, 0.05f, 1200.f},      // Felt: felt hammer
    {kStrike, 0.008f, 3e8f, 1.5f, 0.08f, 1.0f, 0.f, 0.f, 0.2f, 5000.f},        // Wood: wooden stick / hammer
    {kStrike, 0.008f, 3e5f, 1.5f, 1.2f, 1.5f, 0.f, 0.f, 0.3f, 700.f},          // Finger: finger pad over bone
    {kPluck, 0.f, 3e4f, 1.3f, 1.5f, 0.1f, 1.5e-3f, 1e-3f, 0.25f, 2500.f},      // Thumb: thumb pad and nail rolling off
    {kPluck, 0.f, 2e8f, 1.5f, 0.02f, 0.015f, 2.5e-4f, 3e-5f, 0.4f, 6000.f},    // Pin: steel pin of a cylinder
};

// clang-format off
// Model table. Body modes: frequency (Hz), Q, modal mass (kg), output gain, pan, coupling to the rattling parts.
const ModelSpec kModels[kNumModels] = {
    // ---- Toy Piano: round steel rods clamped in a bar, struck by small wooden hammers, wooden case that rattles
    {"Toy Piano", kGeomRod, kSteel, 0.0042f, 0.0042f, 0.35f,
     2.2f, 523.f, 0.6f, 2e-4f, 3.f,
     kAuto, {0.95f, 0.82f, 0.45f}, 0.9f, 6.f, 0.f, 0.f,
     0, 0.f, 0.f,
     0.f, 0.6f, 0.09454f, 1.37f, 1.6f, 0.3f, 0.f,
     {8, {{182.f, 12.f, 0.15f, 1.f, -0.3f, 1.f}, {247.f, 15.f, 0.12f, 0.9f, 0.3f, 0.8f}, {331.f, 14.f, 0.10f, 0.8f, -0.1f, 1.f},
          {463.f, 18.f, 0.08f, 0.7f, 0.4f, 0.6f}, {612.f, 20.f, 0.07f, 0.6f, -0.4f, 0.5f}, {791.f, 22.f, 0.06f, 0.5f, 0.2f, 0.4f},
          {1043.f, 25.f, 0.05f, 0.4f, -0.2f, 0.3f}, {1382.f, 28.f, 0.04f, 0.3f, 0.1f, 0.2f}},
      0.f, 0.f, 0.f, 2, 0.002f, 2e-5f, {850.f, 1900.f, 3400.f}, 12.f, 0.f, 0.6f, 400.f, 1200.f}},
    // ---- Glockenspiel: free-free steel bars on cords, hard mallets
    {"Glockenspiel", kGeomBar, kSteel, 0.0085f, 0.030f, 0.f,
     7.f, 1047.f, 0.7f, 1.5e-4f, 4.f,
     kPlastic, {0.5f, 0.42f, 0.06f}, 0.12f, 18.f, 0.18f, 0.f,
     0, 0.f, 0.f,
     0.4f, 0.7f, 0.3618f, 0.02f, 1.f, 0.2f, 0.f,
     {5, {{310.f, 20.f, 0.4f, 0.6f, -0.4f, 0.f}, {520.f, 25.f, 0.3f, 0.5f, 0.3f, 0.f}, {880.f, 30.f, 0.25f, 0.4f, -0.2f, 0.f},
          {1450.f, 35.f, 0.2f, 0.3f, 0.4f, 0.f}, {2100.f, 40.f, 0.2f, 0.2f, -0.1f, 0.f}},
      0.f, 0.f, 0.f, 0, 0.f, 0.f, {0.f, 0.f, 0.f}, 1.f, 0.f, 0.15f, 600.f}},
    // ---- Celesta: thin steel plates over tuned wooden boxes, felt hammers, dampers
    {"Celesta", kGeomBar, kSteel, 0.005f, 0.032f, 0.f,
     3.5f, 523.f, 0.7f, 2e-4f, 5.f,
     kFelt, {0.5f, 0.47f, 0.1f}, 0.15f, 28.f, 0.1f, 0.f,
     2, 30.f, 1.2f,
     0.3f, 0.6f, 0.9995f, 1.7f, 1.f, 0.2f, 0.f,
     {6, {{112.f, 10.f, 0.6f, 0.8f, -0.3f, 0.f}, {176.f, 12.f, 0.5f, 0.7f, 0.3f, 0.f}, {263.f, 14.f, 0.4f, 0.6f, -0.1f, 0.f},
          {390.f, 16.f, 0.3f, 0.5f, 0.2f, 0.f}, {580.f, 18.f, 0.25f, 0.4f, -0.2f, 0.f}, {860.f, 20.f, 0.2f, 0.3f, 0.1f, 0.f}},
      0.f, 0.f, 0.f, 0, 0.f, 0.f, {0.f, 0.f, 0.f}, 1.f, 0.f, 0.5f, 250.f}},
    // ---- Music Box: steel comb teeth (lead-weighted in the bass) plucked by the pins of a cylinder
    {"Music Box", kGeomTipTine, kSteel, 0.00045f, 0.0012f, 1.f,
     2.5f, 1047.f, 0.5f, 3e-4f, 6.f,
     kPin, {0.985f, 0.95f, 0.65f}, 0.97f, 5.f, 0.f, 0.7f,
     0, 0.f, 0.f,
     0.6f, 0.35f, 0.01856f, -1.09f, 40.f, 0.6f, 0.f,
     {10, {{352.f, 9.f, 0.03f, 1.f, -0.2f, 0.f}, {497.f, 10.f, 0.028f, 0.95f, 0.3f, 0.f}, {688.f, 10.f, 0.025f, 0.9f, -0.3f, 0.f},
          {902.f, 11.f, 0.022f, 0.85f, 0.1f, 0.f}, {1187.f, 12.f, 0.02f, 0.8f, -0.1f, 0.f}, {1531.f, 12.f, 0.018f, 0.7f, 0.2f, 0.f},
          {1966.f, 13.f, 0.015f, 0.6f, -0.2f, 0.f}, {2540.f, 14.f, 0.012f, 0.5f, 0.2f, 0.f}, {3260.f, 15.f, 0.01f, 0.4f, -0.1f, 0.f},
          {4180.f, 16.f, 0.008f, 0.3f, 0.1f, 0.f}},
      0.f, 0.f, 0.f, 0, 0.f, 0.f, {0.f, 0.f, 0.f}, 1.f, 0.5f, 0.f, 300.f, 3000.f}},
    // ---- Kalimba: spring-steel tines on a bridge, box resonator with a sound hole, optional buzzers
    {"Kalimba", kGeomKalimba, kSpring, 0.0009f, 0.005f, -0.25f,
     3.f, 392.f, 0.5f, 3e-4f, 4.f,
     kThumb, {0.97f, 0.9f, 0.55f}, 0.85f, 20.f, 0.f, 0.f,
     0, 0.f, 0.f,
     0.5f, 0.45f, 0.02357f, -1.21f, 4.f, 0.5f, 0.f,
     {7, {{262.f, 15.f, 0.12f, 1.f, -0.2f, 1.f}, {381.f, 18.f, 0.12f, 0.9f, 0.2f, 0.8f}, {517.f, 20.f, 0.1f, 0.8f, -0.1f, 0.7f},
          {703.f, 22.f, 0.1f, 0.7f, 0.3f, 0.5f}, {948.f, 24.f, 0.08f, 0.6f, -0.3f, 0.4f}, {1296.f, 26.f, 0.08f, 0.5f, 0.1f, 0.3f},
          {1748.f, 28.f, 0.06f, 0.4f, -0.1f, 0.2f}},
      240.f, 10.f, 0.5f, 2, 0.003f, 1e-5f, {2400.f, 3900.f, 5600.f}, 35.f, 0.f, 0.f, 300.f, 1800.f, 0.04f}},
    // ---- Handpan: tuned note fields (1 : 2 : 3) on a nitrided steel shell, cavity with its Gu port, fingers
    {"Handpan", kGeomField, kSteel, 0.0012f, 0.f, 0.f,
     8.f, 220.f, 0.6f, 1e-4f, 3.f,
     kFinger, {0.15f, 0.45f, 0.92f}, 0.f, 25.f, 0.f, 0.f,
     0, 0.f, 0.f,
     0.3f, 0.7f, 0.3197f, 6.42f, 1.f, 0.8f, 1.f,
     {8, {{331.f, 30.f, 0.4f, 0.6f, -0.3f, 0.f}, {462.f, 32.f, 0.35f, 0.55f, 0.3f, 0.f}, {612.f, 35.f, 0.3f, 0.5f, -0.1f, 0.f},
          {788.f, 36.f, 0.3f, 0.45f, 0.4f, 0.f}, {1019.f, 38.f, 0.25f, 0.4f, -0.4f, 0.f}, {1302.f, 40.f, 0.25f, 0.35f, 0.2f, 0.f},
          {1651.f, 42.f, 0.2f, 0.3f, -0.2f, 0.f}, {2093.f, 44.f, 0.2f, 0.25f, 0.1f, 0.f}},
      85.f, 6.f, 0.25f, 0, 0.f, 0.f, {0.f, 0.f, 0.f}, 1.f, 0.f, 0.f, 300.f, 2500.f}},
    // ---- Tongue Drum: tongues cut in a steel tank, rubber mallets
    {"Tongue Drum", kGeomTongue, kSteel, 0.0025f, 0.035f, 0.5f,
     5.f, 262.f, 0.5f, 1.5e-4f, 3.f,
     kRubber, {0.97f, 0.85f, 0.45f}, 0.9f, 22.f, 0.15f, 0.f,
     0, 0.f, 0.f,
     0.3f, 0.6f, 0.2161f, 2.88f, 0.35f, 0.6f, 0.f,
     {8, {{283.f, 30.f, 0.5f, 0.6f, -0.3f, 0.f}, {397.f, 32.f, 0.45f, 0.55f, 0.3f, 0.f}, {534.f, 34.f, 0.4f, 0.5f, -0.1f, 0.f},
          {701.f, 35.f, 0.35f, 0.45f, 0.4f, 0.f}, {905.f, 36.f, 0.3f, 0.4f, -0.4f, 0.f}, {1158.f, 38.f, 0.3f, 0.35f, 0.2f, 0.f},
          {1460.f, 40.f, 0.25f, 0.3f, -0.2f, 0.f}, {1832.f, 42.f, 0.25f, 0.25f, 0.1f, 0.f}},
      115.f, 8.f, 1.1f, 0, 0.f, 0.f, {0.f, 0.f, 0.f}, 1.f, 0.f, 0.f, 300.f, 1500.f}},
    // ---- Gendèr (gamelan): crowned bronze keys on cords over bamboo tubes, padded wooden disc mallet, paired tuning
    {"Gendèr", kGeomBar, kBronze, 0.0055f, 0.05f, 0.3f,
     8.f, 300.f, 0.5f, 3e-4f, 3.f,
     kAuto, {0.5f, 0.4f, 0.08f}, 0.08f, 25.f, 0.12f, 5.5f,
     1, 35.f, 1.3f,
     0.3f, 0.6f, 0.3052f, 1.18f, 1.f, 0.4f, 0.f,
     {5, {{150.f, 15.f, 0.5f, 0.5f, -0.3f, 0.f}, {240.f, 18.f, 0.4f, 0.45f, 0.3f, 0.f}, {380.f, 20.f, 0.35f, 0.4f, -0.1f, 0.f},
          {610.f, 22.f, 0.3f, 0.35f, 0.2f, 0.f}, {930.f, 25.f, 0.25f, 0.3f, -0.2f, 0.f}},
      0.f, 0.f, 0.f, 0, 0.f, 0.f, {0.f, 0.f, 0.f}, 1.f, 0.f, 0.2f, 500.f}},
    // ---- Crotales: thick bronze discs clamped at the centre, brass mallets
    {"Crotales", kGeomDisc, kB20, 0.005f, 0.f, 0.f,
     14.f, 1047.f, 0.4f, 1.2e-4f, 2.5f,
     kBrass, {0.f, 0.08f, 0.5f}, 0.1f, 30.f, 0.f, 0.f,
     0, 0.f, 0.f,
     -0.1f, 0.5f, 0.4065f, -13.6f, 1.f, 0.f, 0.f,
     {0, {}, 0.f, 0.f, 0.f, 0, 0.f, 0.f, {0.f, 0.f, 0.f}, 1.f, 0.f, 0.f, 300.f}},
    // ---- Glasses: wine glasses (water-tuned), struck with a light wooden stick
    {"Glasses", kGeomGlass, kGlass, 0.0012f, 0.f, 0.f,
     6.f, 600.f, 0.5f, 1e-4f, 3.f,
     kWood, {0.f, 0.15f, 0.6f}, 0.f, 25.f, 0.f, 0.f,
     0, 0.f, 0.f,
     -0.4f, 0.6f, 0.2652f, 2.97f, 1.f, 0.f, 0.f,
     {0, {}, 0.f, 0.f, 0.f, 0, 0.f, 0.f, {0.f, 0.f, 0.f}, 1.f, 0.f, 0.f, 300.f}},
    // ---- Marimba: rosewood bars undercut to 1 : 4 : 10 on cords, a quarter-wave tube under each bar, yarn mallets.
    //      T60 of the bar alone 1.4 s at C4 (wood: eta 0.0055 makes every partial die ~ in proportion to its frequency:
    //      4 f1 lasts a quarter, 10 f1 a tenth of the fundamental); the tube draws as much again from the fundamental
    {"Marimba", kGeomBar, kRosewood, 0.022f, 0.052f, 0.f,
     1.4f, 262.f, 0.75f, 0.0055f, 2.f,
     kAuto, {0.5f, 0.42f, 0.1f}, 0.3f, 15.f, 0.12f, 0.f,
     1, 40.f, 1.0f,
     0.25f, 0.7f, 0.1524f, 0.95f, 1.f, 0.35f, 0.f,
     {4, {{96.f, 12.f, 1.5f, 0.35f, -0.3f, 0.f}, {171.f, 14.f, 1.2f, 0.3f, 0.3f, 0.f}, {283.f, 16.f, 1.f, 0.25f, -0.1f, 0.f},
          {455.f, 18.f, 0.8f, 0.2f, 0.2f, 0.f}},
      0.f, 0.f, 0.f, 0, 0.f, 0.f, {0.f, 0.f, 0.f}, 1.f, 0.f, 0.f, 250.f},
     0, 0.12f, 1.0f, 0.f, 20.f},
    // ---- Vibraphone: aluminium bars undercut to 1 : 4, tubes with motor-driven discs, cord mallets, damper bar + pedal.
    //      Bar alone on its cords: T60 20 s at F3 (aluminium: eta 3e-4); the open tube shortens the fundamental
    {"Vibraphone", kGeomBar, kAluminium, 0.0127f, 0.046f, 0.f,
     20.f, 175.f, 0.65f, 3e-4f, 3.f,
     kAuto, {0.5f, 0.42f, 0.08f}, 0.3f, 27.f, 0.1f, 0.f,
     1, 45.f, 1.0f,
     0.3f, 0.7f, 0.1455f, 0.79f, 1.f, 0.3f, 0.f,
     {4, {{118.f, 20.f, 2.f, 0.3f, -0.3f, 0.f}, {203.f, 22.f, 1.6f, 0.25f, 0.3f, 0.f}, {347.f, 25.f, 1.2f, 0.2f, -0.1f, 0.f},
          {612.f, 28.f, 1.f, 0.15f, 0.2f, 0.f}},
      0.f, 0.f, 0.f, 0, 0.f, 0.f, {0.f, 0.f, 0.f}, 1.f, 0.f, 0.f, 300.f},
     1, 0.18f, 0.7f, 0.f, 20.f},
};
// clang-format on

// The model's own striker when Excitateur = Auto (and the models whose auto is a generic one).
const ExciterSpec kToyHammer = {kStrike, 0.004f, 8e7f, 1.5f, 0.15f, 1.0f, 0.f, 0.f, 0.3f, 3000.f};
const ExciterSpec kCelestaHammer = {kStrike, 0.005f, 3e10f, 2.5f, 0.25f, 1.0f, 0.f, 0.f, 0.05f, 1500.f};
const ExciterSpec kPanggul = {kStrike, 0.030f, 3e7f, 1.5f, 0.3f, 0.9f, 0.f, 0.f, 0.15f, 2500.f};
// marimba: yarn wound over a rubber core on a rattan / birch shaft (head + effective shaft ~ 28 g); the yarn is a soft
// power-law layer (p ~ 2.6, like felt) over the core
const ExciterSpec kMarimbaMallet = {kStrike, 0.024f, 2e11f, 2.6f, 0.45f, 1.0f, 0.f, 0.f, 0.03f, 900.f};
// vibraphone: cord wound tightly over a rubber core: harder and lighter than the marimba's yarn
const ExciterSpec kVibeMallet = {kStrike, 0.022f, 8e10f, 2.4f, 0.3f, 1.0f, 0.f, 0.f, 0.04f, 1500.f};

// ---------------------------------------------------------------------------------------------------------------
// Euler-Bernoulli mode shapes in numerically stable form (for the modes above the tabulated ones), max |phi| = 1.
double freeFreeShape(double b, double x) {
    const double y = b * x, eb = std::exp(-b), sb = std::sin(b), cb = std::cos(b);
    const double sinhb = 0.5 * (1.0 / eb - eb), coshb = 0.5 * (1.0 / eb + eb);
    const double sigma = (coshb - cb) / (sinhb - sb);
    const double t1 = std::exp(y - b) * (cb - sb - eb) / (1.0 - eb * eb - 2.0 * sb * eb);
    return 0.5 * (t1 + 0.5 * (1.0 + sigma) * std::exp(-y) + std::cos(y) - sigma * std::sin(y));
}
double clampedFreeShape(double b, double x) {
    auto raw = [b](double xx) {
        const double y = b * xx, eb = std::exp(-b), sb = std::sin(b), cb = std::cos(b);
        const double sinhb = 0.5 * (1.0 / eb - eb), coshb = 0.5 * (1.0 / eb + eb);
        const double sigma = (coshb + cb) / (sinhb + sb);
        const double t1 = std::exp(y - b) * (sb - cb - eb) / (1.0 - eb * eb + 2.0 * sb * eb);
        return t1 + 0.5 * (1.0 + sigma) * std::exp(-y) - std::cos(y) + sigma * std::sin(y);
    };
    return raw(x) / raw(1.0);
}
inline double betaFF(int k) {  // k = 0..
    static const double t[5] = {4.730041, 7.853205, 10.995608, 14.137165, 17.278760};
    return k < 5 ? t[k] : (2.0 * k + 3.0) * kPiD * 0.5;
}
inline double betaCF(int k) {
    static const double t[5] = {1.875104, 4.694091, 7.854757, 10.995541, 14.137168};
    return k < 5 ? t[k] : (2.0 * k + 1.0) * kPiD * 0.5;
}

/// A beam table entry interpolated at the wanted geometry.
struct Beam {
    BeamEntry e;
    bool clamped = false;
    float shape(int k, float x) const {
        x = clampf(x, 0.f, 1.f);
        if (k < kShapeModes) {  // Catmull-Rom on the tabulated samples
            const float u = x * (float)(kShapePts - 1);
            int i = (int)u;
            if (i > kShapePts - 2) i = kShapePts - 2;
            const float t = u - (float)i;
            const float* s = e.shape[k];
            const float p0 = s[std::max(i - 1, 0)], p1 = s[i], p2 = s[i + 1], p3 = s[std::min(i + 2, kShapePts - 1)];
            return p1 + 0.5f * t * (p2 - p0 + t * (2.f * p0 - 5.f * p1 + 4.f * p2 - p3 + t * (3.f * (p1 - p2) + p3 - p0)));
        }
        return clamped ? (float)clampedFreeShape(betaCF(k), x) : (float)freeFreeShape(betaFF(k), x);
    }
    /// integral of the shape over [a, b] (Simpson, 16 intervals)
    float integral(int k, float a, float b) const {
        const int N = 16;
        const float h = (b - a) / (float)N;
        float s = shape(k, a) + shape(k, b);
        for (int i = 1; i < N; ++i) s += (i & 1 ? 4.f : 2.f) * shape(k, a + h * (float)i);
        return s * h / 3.f;
    }
};

void mix(BeamEntry& out, const BeamEntry& a, float wa, bool first) {
    if (first) {
        out.omega1 = wa * a.omega1;
        for (int k = 0; k < kModes; ++k) { out.ratio[k] = wa * a.ratio[k]; out.mass[k] = wa * a.mass[k]; out.part[k] = wa * a.part[k]; }
        for (int k = 0; k < kShapeModes; ++k)
            for (int i = 0; i < kShapePts; ++i) out.shape[k][i] = wa * a.shape[k][i];
        return;
    }
    out.omega1 += wa * a.omega1;
    for (int k = 0; k < kModes; ++k) { out.ratio[k] += wa * a.ratio[k]; out.mass[k] += wa * a.mass[k]; out.part[k] += wa * a.part[k]; }
    for (int k = 0; k < kShapeModes; ++k)
        for (int i = 0; i < kShapePts; ++i) out.shape[k][i] += wa * a.shape[k][i];
}
/// index and fraction of v in an ascending table
void locate(const float* t, int n, float v, int& i, float& f) {
    if (v <= t[0]) { i = 0; f = 0.f; return; }
    if (v >= t[n - 1]) { i = n - 2; f = 1.f; return; }
    i = 0;
    while (i < n - 2 && v > t[i + 1]) ++i;
    f = (v - t[i]) / (t[i + 1] - t[i]);
}
void interp1(const BeamEntry* tab, const float* axis, int n, float v, BeamEntry& out) {
    int i; float f;
    locate(axis, n, v, i, f);
    mix(out, tab[i], 1.f - f, true);
    mix(out, tab[i + 1], f, false);
}
void interpFF(float s, float prof, BeamEntry& out) {
    int i, j; float fs, fp;
    locate(kFFSlender, kFFNumS, s, i, fs);
    locate(kFFProfile, kFFNumP, prof, j, fp);
    mix(out, kFF[i][j], (1.f - fs) * (1.f - fp), true);
    mix(out, kFF[i + 1][j], fs * (1.f - fp), false);
    mix(out, kFF[i][j + 1], (1.f - fs) * fp, false);
    mix(out, kFF[i + 1][j + 1], fs * fp, false);
}
void interpRod(float s, float clamp01, BeamEntry& out) {
    int i; float fs;
    locate(kRodSlender, kRodNumS, s, i, fs);
    const float u = clampf(clamp01, 0.f, 1.f) * (float)(kRodNumK - 1);
    int j = std::min((int)u, kRodNumK - 2);
    const float fp = u - (float)j;
    mix(out, kRod[i][j], (1.f - fs) * (1.f - fp), true);
    mix(out, kRod[i + 1][j], fs * (1.f - fp), false);
    mix(out, kRod[i][j + 1], (1.f - fs) * fp, false);
    mix(out, kRod[i + 1][j + 1], fs * fp, false);
}

/// Marimba / vibraphone bar (table t) at slenderness s and geometry g; node of the fundamental and torsion factors.
void interpTuned(int t, float s, float g, BeamEntry& out, float* node = nullptr, float* tors = nullptr) {
    int i, j; float fs, fg;
    locate(kTunedSlender, kTunedNumS, s, i, fs);
    locate(kTunedGeom, kTunedNumG, g, j, fg);
    const float w[4] = {(1.f - fs) * (1.f - fg), fs * (1.f - fg), (1.f - fs) * fg, fs * fg};
    const int ii[4] = {i, i + 1, i, i + 1}, jj[4] = {j, j, j + 1, j + 1};
    for (int k = 0; k < 4; ++k) mix(out, kTuned[t][ii[k]][jj[k]], w[k], k == 0);
    if (node) {
        *node = 0.f;
        for (int k = 0; k < 4; ++k) *node += w[k] * kTunedNode[t][ii[k]][jj[k]];
    }
    if (tors)
        for (int n = 0; n < 3; ++n) {
            tors[n] = 0.f;
            for (int k = 0; k < 4; ++k) tors[n] += w[k] * kTunedTorsion[t][ii[k]][jj[k]][n];
        }
}

inline float posMap(const ModelSpec& s, float pos) {
    pos = clampf(pos, 0.f, 1.f);
    return pos < 0.3f ? lerpf(s.pos[0], s.pos[1], pos / 0.3f) : lerpf(s.pos[1], s.pos[2], (pos - 0.3f) / 0.7f);
}
inline float keyPan(const ModelSpec& s, int m, float f1) {
    const float oct = std::log2(std::max(f1, 20.f) / 523.25f);  // C5 = centre
    if (m == kHandpan || m == kTongue || m == kKalimba) {
        // notes alternate left / right around the instrument (kalimba tines, handpan ring, tongue drum)
        const int k = (int)std::lround(12.f * oct);
        const float side = (k & 1) ? 1.f : -1.f;
        const float spread = clampf(0.35f + 0.25f * std::fabs(oct), 0.f, 1.f);
        return clampf(side * spread * s.pan, -1.f, 1.f);
    }
    return clampf(oct / 2.f, -1.f, 1.f) * s.pan;
}

void sortSet(ModalSet& o) {
    for (int i = 1; i < o.n; ++i) {
        int j = i;
        while (j > 0 && o.f[j - 1] > o.f[j]) {
            std::swap(o.f[j - 1], o.f[j]); std::swap(o.sSup[j - 1], o.sSup[j]); std::swap(o.sEta[j - 1], o.sEta[j]); std::swap(o.sHf[j - 1], o.sHf[j]); std::swap(o.mass[j - 1], o.mass[j]);
            std::swap(o.phiS[j - 1], o.phiS[j]); std::swap(o.phiD[j - 1], o.phiD[j]); std::swap(o.rad[j - 1], o.rad[j]);
            std::swap(o.side[j - 1], o.side[j]); std::swap(o.body[j - 1], o.body[j]); std::swap(o.vol[j - 1], o.vol[j]);
            if (o.nlLow == j) o.nlLow = j - 1; else if (o.nlLow == j - 1) o.nlLow = j;
            if (o.nlHigh == j) o.nlHigh = j - 1; else if (o.nlHigh == j - 1) o.nlHigh = j;
            --j;
        }
    }
}

struct Adder {
    ModalSet& o;
    const ModelSpec& s;
    float f1, prox;
    int cap;
    void add(float ratio, float mass, float phiS, float phiD, float side, float body, float vol, float decayMul = 1.f,
             float radMul = 1.f) {
        if (o.n >= cap || ratio <= 0.f) return;
        const int i = o.n++;
        const float f = f1 * ratio;
        o.f[i] = f;
        lossComponents(s, f1, f, o.sSup[i], o.sEta[i], o.sHf[i]);
        o.sSup[i] *= decayMul; o.sEta[i] *= decayMul; o.sHf[i] *= decayMul;
        o.mass[i] = std::max(mass, 1e-7f);
        o.phiS[i] = phiS;
        o.phiD[i] = phiD;
        // radiation: model tilt, close microphones hear more of the upper partials
        const float tilt = s.radTilt + 0.35f * (prox - 0.5f);
        o.rad[i] = radMul * std::pow(std::max(ratio, 0.05f), tilt);
        o.side[i] = clampf(side, -1.f, 1.f);
        o.body[i] = body;
        o.vol[i] = vol;
    }
};

}  // namespace

const ExciterSpec& exciterSpec(int e) {
    e = std::max(0, std::min(e, (int)kNumExciters - 1));
    return kExciters[e];
}
const ModelSpec& modelSpec(int m) { return kModels[std::max(0, std::min(m, kNumModels - 1))]; }
const ExciterSpec& autoExciterOf(int m) {
    const ModelSpec& s = modelSpec(m);
    if (m == kToyPiano) return kToyHammer;
    if (m == kCelesta) return kCelestaHammer;
    if (m == kGender) return kPanggul;
    if (m == kMarimba) return kMarimbaMallet;
    if (m == kVibraphone) return kVibeMallet;
    return exciterSpec(s.autoExciter);
}

// second-order level calibration (dB / octave^2), fitted with the gain and the tilt
const float kGainCurve[kNumModels] = {-0.36f, 0.76f, -0.1f, 0.03f, -1.95f, 1.98f, -0.33f, 0.57f, 3.89f, -3.43f, 0.28f, 0.02f};

float gainCurve(int m) { return kGainCurve[std::max(0, std::min(m, kNumModels - 1))]; }

float levelTrimDb(int m, float f1) {
    const ModelSpec& s = modelSpec(m);
    const float oct = std::log2(std::max(f1, 20.f) / 523.25f);
    return s.gainTilt * oct + gainCurve(m) * oct * oct;
}

int blendPartner(int m) {
    static const int kPartner[kNumModels] = {kGlock, kToyPiano, kGlock, kKalimba, kMusicBox, kTongue, kHandpan, kCrotales,
                                             kGlasses, kCrotales, kVibraphone, kMarimba};
    return kPartner[std::max(0, std::min(m, kNumModels - 1))];
}

void lossComponents(const ModelSpec& s, float f1, float f, float& sup, float& eta, float& hf) {
    // (capped at 20 s: the law extrapolated to the lowest notes of the small instruments would ring for minutes)
    const float t60 = std::min(s.t60Cap, s.t60 * std::pow(std::max(f1, 20.f) / s.fRef, -s.t60Exp));
    const float target = kLn1000 / std::max(t60, 0.05f);
    const float f5 = f1 / 5000.f;
    sup = std::max(0.02f, target - kPi * s.eta * f1 - s.hf * f5 * f5);
    eta = kPi * s.eta * f;
    const float g = f / 5000.f;
    hf = s.hf * g * g;
}

float modeSigma(const ModelSpec& s, float f1, float f, float decay, float hfDamp) {
    float a, b, c;
    lossComponents(s, f1, f, a, b, c);
    return sigmaOf(a, b, c, decay, hfDamp);
}

float geometryOf(int m, float shape, float f1) {
    const ModelSpec& s = modelSpec(m);
    shape = clampf(shape, -1.f, 1.f);
    switch (s.geom) {
        case kGeomBar: return clampf(s.shapeNominal + shape, -1.f, 1.f);  // (tuned bars: -1 uniform .. 0 tuned .. +1)
        case kGeomRod: return clampf(s.shapeNominal + 0.65f * shape, 0.f, 1.f);
        case kGeomTipTine: {
            // lead weights on the low teeth: none above C6, up to mu = 1.8 two octaves lower
            const float note = 69.f + 12.f * std::log2(std::max(f1, 1.f) / 440.f);
            const float base = s.shapeNominal * 1.2f * clampf((84.f - note) / 24.f, 0.f, 1.f);
            return clampf(base * std::pow(4.f, shape) + std::max(0.f, shape) * 0.25f, 0.f, 1.8f);
        }
        case kGeomKalimba: return clampf(s.shapeNominal + shape, -1.f, 1.f);
        case kGeomTongue: return clampf(s.shapeNominal + 0.5f * shape, -0.3f, 0.7f);
        case kGeomGlass: return clampf(0.35f + 0.45f * shape, 0.f, 0.8f);  // water level h / H
        default: return shape;
    }
}

float objectLength(int m, float f1, float g) {
    const ModelSpec& s = modelSpec(m);
    const float E = s.geom == kGeomTongue ? s.mat.E / (1.f - s.mat.nu * s.mat.nu) : s.mat.E;
    const float c = std::sqrt(E / s.mat.rho);
    const float r0 = s.geom == kGeomRod ? 0.25f * s.h : s.h / std::sqrt(12.f);
    BeamEntry e;
    float L = std::sqrt(3.5f * c * r0 / (kTwoPi * f1));
    for (int it = 0; it < 4; ++it) {
        const float sl = s.h / L;
        switch (s.geom) {
            case kGeomBar:
                if (s.tuned >= 0) interpTuned(s.tuned, sl, g, e);
                else interpFF(sl, g, e);
                break;
            case kGeomRod: interpRod(sl, g, e); break;
            case kGeomTipTine: interp1(kTip, kTipMass, kTipNum, g, e); break;
            case kGeomKalimba: interp1(kKal, kKalShape, kKalNum, g, e); break;
            case kGeomTongue: interp1(kTong, kTongTaper, kTongNum, g, e); break;
            default: return 0.1f;
        }
        L = std::sqrt(e.omega1 * c * r0 / (kTwoPi * f1));
    }
    return L;
}

void designSet(int m, float f1, const DesignParams& dp, ModalSet& o) {
    const ModelSpec& s = modelSpec(m);
    o.n = 0;
    o.nlLow = o.nlHigh = -1;
    o.nlAlpha = 0.f;
    f1 = std::max(f1, 8.f);
    const int cap = std::max(4, std::min(dp.maxModes, kMaxSet));
    Adder ad{o, s, f1, dp.proximity, cap};
    const float x = clampf(posMap(s, dp.position) + dp.posJitter, 0.f, 1.f);
    const float detuneC = dp.detune;  // 0..1
    auto hz = [&](uint32_t k) { return hashUni(dp.seed * 2654435761u + k * 40503u + 17u); };
    o.pan = keyPan(s, m, f1);
    const float g = geometryOf(m, dp.shape, f1);

    if (s.geom <= kGeomTongue) {
        // ---------------- beams
        Beam b;
        b.clamped = s.geom != kGeomBar;
        const float L = objectLength(m, f1, g);
        const float sl = s.h / L;
        float nodeX = 0.224f, tors[3] = {1.f, 1.f, 1.f};
        switch (s.geom) {
            case kGeomBar:
                if (s.tuned >= 0) interpTuned(s.tuned, sl, g, b.e, &nodeX, tors);
                else interpFF(sl, g, b.e);
                break;
            case kGeomRod: interpRod(sl, g, b.e); break;
            case kGeomTipTine: interp1(kTip, kTipMass, kTipNum, g, b.e); break;
            case kGeomKalimba: interp1(kKal, kKalShape, kKalNum, g, b.e); break;
            default: interp1(kTong, kTongTaper, kTongNum, g, b.e); break;
        }
        // (bars wider in the bass: marimba, vibraphone)
        const float width = s.widthExp != 0.f ? s.width * std::pow(std::max(f1, 20.f) / s.fRef, -s.widthExp) : s.width;
        const float A0 = s.geom == kGeomRod ? 0.25f * kPi * s.h * s.h : s.h * width;
        const float mLin = s.mat.rho * A0 * L;  // rho A0 L
        o.length = L;
        o.width = s.geom == kGeomBar ? width : 0.f;
        o.massRef = b.e.mass[0] * mLin;
        const bool bar = s.geom == kGeomBar;
        const float xd = s.damperPos;
        const int nb = std::min(kModes, cap);
        // key mistuning (Désaccord): the whole key by up to +-25 cents, the upper partials spread a little more
        const float keyDet = detuneC * 25.f * (2.f * hz(1) - 1.f);
        for (int k = 0; k < nb; ++k) {
            float r = b.e.ratio[k];
            if (detuneC > 0.f && k > 0) r *= std::exp2(detuneC * 12.f * (2.f * hz(10u + (uint32_t)k) - 1.f) / 1200.f);
            if (k == 1 || k == 2) r *= std::exp2(dp.partialCents[k - 1] / 1200.f);  // the maker's tuning of the overtones
            r *= std::exp2(keyDet / 1200.f);
            const float M = b.e.mass[k] * mLin;
            const float phs = b.shape(k, x), phd = b.shape(k, xd);
            float side, body, vol;
            const float w = kTwoPi * f1 * r;
            if (bar) {
                side = 0.5f * (b.shape(k, 0.2f) - b.shape(k, 0.8f));
                body = 3000.f * (b.shape(k, nodeX) + b.shape(k, 1.f - nodeX));  // cords at the nodes of mode 1
                vol = width * L * b.integral(k, 0.38f, 0.62f);                  // under the resonator's mouth
            } else {
                side = 0.6f * (b.shape(k, 0.55f) - 0.5f * b.shape(k, 0.85f));
                body = w * w * mLin * b.e.part[k];                            // clamp / bridge reaction
                // a tongue is an opening of the tank: its net volume displacement pumps the cavity
                vol = s.geom == kGeomTongue ? s.width * L * b.e.part[k] : 0.f;
            }
            if (s.geom == kGeomRod) {
                // round rod: two bending polarisations, split by the clamp's asymmetry; the hammer drives both
                const float th = 0.35f + 0.3f * (hz(77) - 0.5f);
                const float split = (0.0006f + 0.0012f * hz(30u + (uint32_t)k)) * (1.f + 2.f * g);
                const float c = std::cos(th), sn = std::sin(th);
                float lo, hi;
                splitPair(split, c, sn, lo, hi);
                ad.add(r * lo, M, phs * c, phd * c, 0.5f + 0.5f * side, body * c, vol);
                ad.add(r * hi, M, phs * sn, phd * sn, -0.5f + 0.5f * side, body * sn, vol, 1.1f);
            } else {
                ad.add(r, M, phs, phd, side, body, vol);
            }
        }
        // torsional modes of bars and tongues, excited by an off-centre strike
        const float lat = s.lateral + 0.25f * dp.lateral;
        if ((s.geom == kGeomBar || s.geom == kGeomTongue) && std::fabs(lat) > 1e-3f) {
            const float G = s.mat.E / (2.f * (1.f + s.mat.nu));
            const float cs = std::sqrt(G / s.mat.rho);
            const float wd = width, h = s.h;
            const float J = wd * h * h * h / 3.f * (1.f - 0.63f * h / wd);
            const float Ip = wd * h * (wd * wd + h * h) / 12.f;
            const float ct = cs * std::sqrt(J / Ip);
            const float Mt = 2.f * s.mat.rho * Ip * L / (wd * wd);  // edge displacement normalisation
            for (int n = 1; n <= 3; ++n) {
                // (undercut bars: the thin middle lowers the torsion modes, Rayleigh factor of the tables)
                const float ft = (bar ? (float)n * ct / (2.f * L) : (float)(2 * n - 1) * ct / (4.f * L)) * tors[n - 1];
                const float sh = bar ? std::cos((float)n * kPi * x) : std::sin((float)(2 * n - 1) * kHalfPi * x);
                const float shd = bar ? std::cos((float)n * kPi * xd) : std::sin((float)(2 * n - 1) * kHalfPi * xd);
                ad.add(ft / f1, Mt, lat * sh, 0.3f * shd, (n & 1) ? 0.6f : -0.6f, 0.f, 0.f, 1.3f, 0.5f);
            }
        }
    } else if (s.geom == kGeomField) {
        // ---------------- handpan note field: tuned 1 : 2 : 3, then untuned dome modes
        struct FM { float r, mass, decay, rad; int kind; };
        static const FM kField[] = {
            {1.f, 1.f, 1.f, 1.f, 0},     {2.f, 0.85f, 1.15f, 0.8f, 1}, {3.f, 0.75f, 1.3f, 0.7f, 2},
            {3.86f, 0.7f, 1.8f, 0.4f, 3}, {4.52f, 0.7f, 2.f, 0.35f, 4}, {5.21f, 0.65f, 2.3f, 0.3f, 5},
            {5.95f, 0.65f, 2.6f, 0.25f, 6}, {6.83f, 0.6f, 3.f, 0.2f, 7}};
        const float M0 = 0.022f * std::pow(220.f / f1, 0.9f);
        const float R = 0.06f * std::sqrt(220.f / f1);
        o.length = 2.f * R;
        o.massRef = M0;
        const float rho = clampf(x, 0.f, 0.97f);
        const float al = 0.5f + 0.3f * dp.lateral;
        auto shapeAt = [](int kind, float r, float a) {
            switch (kind) {
                case 0: return std::cos(kHalfPi * r);
                case 1: return std::sin(kPi * r) * std::cos(a);
                case 2: return std::sin(kPi * r) * std::sin(a);
                case 3: return std::sin(kPi * r) * std::sin(kPi * r) * std::cos(2.f * a);
                case 4: return std::cos(1.5f * kPi * r);
                case 5: return std::pow(std::sin(kPi * r), 1.5f) * std::cos(3.f * a);
                case 6: return std::sin(2.f * kPi * r) * std::cos(a);
                default: return std::sin(2.f * kPi * r) * std::sin(a);
            }
        };
        const float w0 = kTwoPi * f1;
        for (const FM& fm : kField) {
            float r = fm.r;
            if (fm.kind == 1 || fm.kind == 2)
                r *= std::exp2((detuneC * 12.f * (2.f * hz(50u + (uint32_t)fm.kind) - 1.f) + dp.partialCents[fm.kind - 1]) / 1200.f);
            else if (fm.kind > 2) r *= std::exp2(detuneC * 30.f * (2.f * hz(50u + (uint32_t)fm.kind) - 1.f) / 1200.f);
            const float M = M0 * fm.mass;
            const float side = fm.kind == 1 ? 0.6f : (fm.kind == 2 ? -0.6f : (fm.kind == 3 ? 0.4f : (fm.kind & 1 ? 0.3f : -0.3f)));
            const float body = fm.kind == 0 ? 0.5f * w0 * w0 * M0 : (fm.kind == 4 ? 0.15f * w0 * w0 * r * r * M : 0.f);
            const float vol = fm.kind == 0 ? 0.3f * kPi * R * R : (fm.kind == 4 ? -0.08f * kPi * R * R : 0.f);
            // the palm covers the field: averaged over its area, about 0.6 of the axisymmetric mode's motion
            ad.add(r, M, shapeAt(fm.kind, rho, al), fm.kind == 0 ? 1.f : 0.6f, side, body, vol, fm.decay, fm.rad);
        }
        // shallow-shell nonlinearity: the fundamental drives the octave (1:2 internal resonance)
        o.nlLow = 0;
        o.nlHigh = 1;
        o.nlAlpha = s.nonlin * 2.f * clampf(dp.nonlin, 0.f, 1.f) * 4e5f * std::pow(f1 / 220.f, 1.5f);
    } else if (s.geom == kGeomDisc) {
        // ---------------- crotale: (n,0) modes as split degenerate pairs
        const float M0 = 0.05f * (1047.f / f1);
        o.massRef = M0;
        o.length = 0.1f * std::sqrt(1047.f / f1);
        const float th0 = kTwoPi * hz(3);       // orientation of the asymmetry
        const float rr = 1.f - 0.6f * x;         // strike radius / R
        const float thL = 0.6f, thR = 2.2f;      // virtual microphones around the disc
        for (int n = 2; n <= 9 && o.n + 1 < cap; ++n) {
            float r = n == 2 ? 1.f : (n == 3 ? 2.0f : (n == 4 ? 3.5f : 3.5f * std::pow((float)n / 4.f, 1.85f)));
            if (detuneC > 0.f && n > 2) r *= std::exp2(detuneC * 20.f * (2.f * hz(60u + (uint32_t)n) - 1.f) / 1200.f);
            const float split = 0.0008f + 0.0025f * hz(70u + (uint32_t)n);
            const float M = M0 * (1.f + 0.15f * (float)(n - 2));
            const float radial = std::pow(rr, (float)n - 1.f);
            const float fn = (float)n;
            const float c = std::cos(fn * (0.f - th0)), sn = std::sin(fn * (0.f - th0));
            const float cd = std::cos(fn * (kHalfPi - th0)), sd = std::sin(fn * (kHalfPi - th0));
            const float sideC = 0.5f * (std::cos(fn * (thL - th0)) - std::cos(fn * (thR - th0)));
            const float sideS = 0.5f * (std::sin(fn * (thL - th0)) - std::sin(fn * (thR - th0)));
            const float dm = 1.f + 0.08f * (float)(n - 2);
            float lo, hi;
            splitPair(split, c, sn, lo, hi);
            ad.add(r * lo, M, radial * c, 0.9f * cd, sideC, 0.f, 0.f, dm);
            ad.add(r * hi, M, radial * sn, 0.9f * sd, sideS, 0.f, 0.f, dm * 1.05f);
        }
    } else {
        // ---------------- wine glass: (n,0) shell modes, water-loaded, split pairs
        const float h = g;  // water level h / H
        auto ring = [](float n) { return n * (n * n - 1.f) / std::sqrt(n * n + 1.f); };
        auto load = [h](float n) { const float h2 = h * h; return 1.f + 2.5f * (2.f / n) * h2 * h2; };
        const float M0 = 0.015f * std::sqrt(600.f / f1);
        o.massRef = M0;
        o.length = 0.07f * std::sqrt(600.f / f1);
        const float th0 = kTwoPi * hz(5);
        const float depth = clampf(x, 0.f, 0.95f);
        const float thL = 0.5f, thR = 2.0f;
        for (int n = 2; n <= 8 && o.n + 1 < cap; ++n) {
            const float fn = (float)n;
            float r = std::pow(ring(fn) / ring(2.f), 0.9f) * std::sqrt(load(2.f) / load(fn));
            if (detuneC > 0.f && n > 2) r *= std::exp2(detuneC * 20.f * (2.f * hz(80u + (uint32_t)n) - 1.f) / 1200.f);
            const float split = 0.002f + 0.004f * hz(90u + (uint32_t)n);
            const float M = M0 * load(fn) * (1.f + 0.1f * (fn - 2.f));
            const float radial = std::pow(1.f - depth, fn - 1.f);
            const float c = std::cos(fn * (0.f - th0)), sn = std::sin(fn * (0.f - th0));
            const float sideC = 0.5f * (std::cos(fn * (thL - th0)) - std::cos(fn * (thR - th0)));
            const float sideS = 0.5f * (std::sin(fn * (thL - th0)) - std::sin(fn * (thR - th0)));
            const float dm = (1.f + 0.06f * (fn - 2.f)) * (1.f + 0.4f * h);
            float lo, hi;
            splitPair(split, c, sn, lo, hi);
            ad.add(r * lo, M, radial * c, c, sideC, 0.f, 0.f, dm);
            ad.add(r * hi, M, radial * sn, sn, sideS, 0.f, 0.f, dm * 1.05f);
        }
    }
    // the damper / hand: a dashpot whose resistance gives the fundamental the model's damped decay rate
    {
        int i0 = 0;
        for (int i = 1; i < o.n; ++i) if (o.f[i] < o.f[i0]) i0 = i;
        const float ph = std::max(std::fabs(o.phiD[i0]), 0.2f);
        o.damperR = o.n > 0 ? 2.f * s.damperSigma * o.mass[i0] / (ph * ph) : 0.f;
    }
    sortSet(o);
}

void morphSets(const ModalSet& a, const ModalSet& b, float t, ModalSet& o) {
    t = clampf(t, 0.f, 1.f);
    const int n = std::min(a.n, b.n);
    o.n = n;
    for (int i = 0; i < n; ++i) {
        o.f[i] = std::exp(lerpf(std::log(a.f[i]), std::log(b.f[i]), t));
        o.sSup[i] = lerpf(a.sSup[i], b.sSup[i], t);
        o.sEta[i] = lerpf(a.sEta[i], b.sEta[i], t);
        o.sHf[i] = lerpf(a.sHf[i], b.sHf[i], t);
        o.mass[i] = std::exp(lerpf(std::log(a.mass[i]), std::log(b.mass[i]), t));
        o.phiS[i] = lerpf(a.phiS[i], b.phiS[i], t);
        o.phiD[i] = lerpf(a.phiD[i], b.phiD[i], t);
        o.rad[i] = lerpf(a.rad[i], b.rad[i], t);
        o.side[i] = lerpf(a.side[i], b.side[i], t);
        o.body[i] = lerpf(a.body[i], b.body[i], t);
        o.vol[i] = lerpf(a.vol[i], b.vol[i], t);
    }
    const ModalSet& nl = t < 0.5f ? a : b;
    o.nlLow = nl.nlLow < n ? nl.nlLow : -1;
    o.nlHigh = nl.nlHigh < n ? nl.nlHigh : -1;
    o.nlAlpha = nl.nlAlpha * (t < 0.5f ? 1.f - 2.f * t : 2.f * t - 1.f);
    o.pan = lerpf(a.pan, b.pan, t);
    o.length = std::exp(lerpf(std::log(a.length), std::log(b.length), t));
    o.massRef = std::exp(lerpf(std::log(a.massRef), std::log(b.massRef), t));
    o.damperR = lerpf(a.damperR, b.damperR, t);
    o.width = lerpf(a.width, b.width, t);
}

int modeRatios(int m, float f1, float shape, float* ratios, int maxCount) {
    DesignParams dp;
    dp.shape = shape;
    dp.maxModes = kMaxSet;
    ModalSet s;
    designSet(m, f1, dp, s);
    const int n = std::min(s.n, maxCount);
    for (int i = 0; i < n; ++i) ratios[i] = s.f[i] / f1;
    return n;
}

}  // namespace lames
}  // namespace pnb
