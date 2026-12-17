// Penombre — "Strings" engine: instrument data (see Models.h; sources in docs/strings/README.md).
#include "Models.h"

#include <algorithm>
#include <cmath>

namespace pnb {
namespace strings {

namespace {
// Open strings: pitch, impedance sqrt(T mu) from typical tensions and linear densities (violin E 0.18 .. G 0.34 kg/s,
// cello A 0.5 .. C 1.35, bass G 1.7 .. E 4), decay of the fundamental on the instrument (open string).
const ModelData kModels[kNumModels] = {
    {"Violin", 4, {{55.f, 0.34f, 2.6f}, {62.f, 0.22f, 2.3f}, {69.f, 0.185f, 2.0f}, {76.f, 0.18f, 1.7f}},
     0.328f, 55.f, 103.f, false, false, 0.38f, 0.16f, 4000.f, 4.8f,
     0.025f, 0.64f, 0.22f, 5.8f, 17.f, 0.07f, 0.0025f, 0.0f, 1.0f},
    {"Viola", 4, {{48.f, 0.55f, 3.0f}, {55.f, 0.38f, 2.7f}, {62.f, 0.28f, 2.4f}, {69.f, 0.22f, 2.1f}},
     0.37f, 48.f, 93.f, false, false, 0.38f, 0.18f, 3600.f, 4.6f,
     0.029f, 0.65f, 0.22f, 5.5f, 17.f, 0.08f, 0.0027f, 0.0f, 1.0f},
    {"Cello", 4, {{36.f, 1.35f, 6.0f}, {43.f, 0.95f, 5.0f}, {50.f, 0.70f, 4.2f}, {57.f, 0.50f, 3.5f}},
     0.69f, 36.f, 84.f, false, false, 0.36f, 0.22f, 3000.f, 4.4f,
     0.052f, 0.70f, 0.26f, 5.3f, 19.f, 0.15f, 0.003f, 0.0f, 1.0f},
    {"Double Bass", 4, {{28.f, 4.0f, 8.0f}, {33.f, 3.0f, 7.0f}, {38.f, 2.3f, 6.0f}, {43.f, 1.7f, 5.0f}},
     1.05f, 26.f, 67.f, false, false, 0.42f, 0.35f, 2000.f, 4.0f,
     0.085f, 0.62f, 0.26f, 5.0f, 16.f, 0.24f, 0.0035f, 0.0f, 1.0f},
    {"Viol", 7, {{33.f, 1.4f, 4.0f}, {38.f, 1.1f, 3.6f}, {43.f, 0.9f, 3.2f}, {48.f, 0.75f, 3.0f}, {52.f, 0.6f, 2.6f},
                 {57.f, 0.5f, 2.3f}, {62.f, 0.42f, 2.0f}},
     0.69f, 33.f, 80.f, false, true, 0.62f, 0.12f, 3000.f, 3.2f,
     0.065f, 0.65f, 0.20f, 5.0f, 5.f, 0.13f, 0.0028f, 0.0f, 1.0f},
    {"Harp", 1, {{24.f, 1.0f, 8.0f}},
     1.0f, 24.f, 103.f, true, false, 1.0f, 0.3f, 3000.f, 3.0f,
     0.0f, 0.65f, 0.2f, 5.0f, 0.f, 0.0f, 0.0016f, 0.0016f, 1.0f},
    {"Nylon Guitar", 6, {{40.f, 0.6f, 6.0f}, {45.f, 0.45f, 5.5f}, {50.f, 0.38f, 5.0f}, {55.f, 0.35f, 4.2f}, {59.f, 0.30f, 3.4f},
                         {64.f, 0.25f, 2.8f}},
     0.65f, 40.f, 88.f, true, true, 0.85f, 0.22f, 3000.f, 3.0f,
     0.0f, 0.65f, 0.2f, 5.2f, 7.f, 0.125f, 0.0009f, 0.0012f, 1.0f},
    {"Steel Guitar", 6, {{40.f, 0.9f, 9.0f}, {45.f, 0.7f, 8.0f}, {50.f, 0.55f, 7.0f}, {55.f, 0.45f, 6.0f}, {59.f, 0.30f, 5.0f},
                         {64.f, 0.25f, 4.5f}},
     0.645f, 40.f, 88.f, true, true, 0.85f, 0.75f, 3000.f, 3.0f,
     0.0f, 0.65f, 0.2f, 5.2f, 7.f, 0.105f, 0.0005f, 0.0005f, 1.0f},
};

// Bodies. Low modes ordered by importance (a section's light bodies keep the first six).
// Violin: Bissinger (2008, 17 violins): A0 ~ 274 Hz, CBR ~ 405 Hz, B1- ~ 472 Hz, B1+ ~ 541 Hz; A1 ~ 460 Hz;
// bridge hill 2-3 kHz (Jansson 2004, Woodhouse 2005). Viola: scaled by its larger body (A0 ~ 230 Hz).
// Cello: A0 ~ 100 Hz, main corpus modes 170-220 Hz (Bynum & Rossing 1997; wolf near 175 Hz).
// Double bass: A0 ~ 58 Hz, corpus modes ~ 100-130 Hz (Askenfelt 1982).
// Viol: flat back, thin top, A0 ~ 115 Hz, strong nasal region ~ 1.3 kHz (orders of magnitude).
// Harp: soundbox and soundboard modes 90 .. 1000 Hz, dark radiation (Le Carrou et al. 2007-2009; Firth 1977).
// Guitars: peaks of the measured bridge mobilities (Torres / flamenco guitars, Zenodo 10.5281/zenodo.4604577):
// ~98, 199, 238, 319, 390, 407, 455, 505, 580, 625, 705, 776, 886, 1030 Hz; steel-string: Rossing, Popp & Polstein.
const BodySpec kBodies[kNumModels] = {
    // violin
    {16, {{540.f, 30.f, 1.0f}, {472.f, 33.f, 0.85f}, {275.f, 17.f, 0.75f}, {1040.f, 38.f, 0.6f}, {405.f, 30.f, 0.18f},
          {460.f, 25.f, 0.22f}, {660.f, 36.f, 0.45f}, {760.f, 40.f, -0.5f}, {870.f, 42.f, 0.55f}, {1250.f, 44.f, 0.5f},
          {1460.f, 44.f, -0.45f}, {1710.f, 45.f, 0.5f}, {330.f, 24.f, 0.15f}, {595.f, 35.f, -0.35f}, {950.f, 40.f, -0.4f},
          {2050.f, 40.f, 0.42f}},
     2500.f, 1.3f, 7.f, 900.f, 5600.f, 4.5f, 0.9f, 0.2f, 210.f},
    // viola
    {16, {{455.f, 30.f, 1.0f}, {398.f, 32.f, 0.85f}, {230.f, 17.f, 0.8f}, {880.f, 38.f, 0.55f}, {342.f, 30.f, 0.18f},
          {385.f, 25.f, 0.22f}, {560.f, 36.f, 0.45f}, {645.f, 40.f, -0.5f}, {740.f, 42.f, 0.55f}, {1060.f, 44.f, 0.5f},
          {1240.f, 44.f, -0.45f}, {1450.f, 45.f, 0.5f}, {280.f, 24.f, 0.18f}, {505.f, 35.f, -0.35f}, {800.f, 40.f, -0.4f},
          {1750.f, 40.f, 0.42f}},
     2100.f, 1.2f, 6.f, 760.f, 4800.f, 5.f, 0.85f, 0.2f, 175.f},
    // cello
    {16, {{208.f, 28.f, 1.0f}, {172.f, 30.f, 0.9f}, {102.f, 16.f, 0.85f}, {148.f, 28.f, 0.2f}, {420.f, 34.f, 0.6f},
          {285.f, 30.f, 0.5f}, {520.f, 36.f, -0.45f}, {640.f, 38.f, 0.5f}, {345.f, 30.f, -0.35f}, {760.f, 40.f, 0.45f},
          {900.f, 40.f, -0.4f}, {1060.f, 42.f, 0.45f}, {240.f, 26.f, 0.3f}, {1250.f, 42.f, 0.4f}, {1480.f, 40.f, -0.35f},
          {1750.f, 40.f, 0.35f}},
     1500.f, 1.1f, 6.f, 450.f, 3900.f, 7.f, 0.8f, 0.22f, 78.f},
    // double bass
    {16, {{120.f, 26.f, 1.0f}, {98.f, 28.f, 0.9f}, {58.f, 14.f, 0.9f}, {142.f, 28.f, 0.5f}, {185.f, 30.f, 0.55f},
          {230.f, 32.f, -0.45f}, {290.f, 34.f, 0.5f}, {360.f, 36.f, 0.45f}, {82.f, 24.f, 0.2f}, {450.f, 38.f, -0.4f},
          {560.f, 38.f, 0.4f}, {680.f, 40.f, -0.35f}, {800.f, 40.f, 0.35f}, {950.f, 40.f, 0.3f}, {1120.f, 40.f, -0.3f},
          {1320.f, 40.f, 0.28f}},
     900.f, 1.0f, 5.f, 280.f, 2700.f, 10.f, 0.75f, 0.24f, 45.f},
    // viol (bass viol)
    {16, {{245.f, 26.f, 1.0f}, {205.f, 26.f, 0.85f}, {115.f, 16.f, 0.8f}, {160.f, 26.f, 0.45f}, {300.f, 30.f, 0.6f},
          {370.f, 32.f, -0.5f}, {450.f, 34.f, 0.55f}, {540.f, 36.f, 0.5f}, {650.f, 38.f, -0.45f}, {780.f, 40.f, 0.5f},
          {920.f, 40.f, 0.45f}, {1100.f, 42.f, -0.45f}, {1300.f, 42.f, 0.6f}, {1520.f, 42.f, 0.45f}, {1780.f, 42.f, -0.4f},
          {2100.f, 40.f, 0.35f}},
     1350.f, 1.5f, 8.f, 520.f, 4600.f, 6.f, 0.9f, 0.24f, 90.f},
    // harp
    {14, {{190.f, 18.f, 1.0f}, {95.f, 12.f, 0.85f}, {250.f, 20.f, 0.8f}, {320.f, 22.f, 0.7f}, {140.f, 16.f, 0.6f},
          {400.f, 24.f, 0.6f}, {480.f, 26.f, -0.5f}, {600.f, 28.f, 0.5f}, {730.f, 30.f, 0.45f}, {870.f, 30.f, -0.4f},
          {1050.f, 32.f, 0.4f}, {1250.f, 32.f, 0.35f}, {1500.f, 32.f, -0.3f}, {1800.f, 32.f, 0.3f}},
     850.f, 0.8f, 3.f, 480.f, 3200.f, 9.f, 0.7f, 0.3f, 55.f},
    // nylon guitar (measured Torres / flamenco bridge mobilities)
    {16, {{199.f, 18.f, 1.0f}, {98.f, 17.f, 0.85f}, {407.f, 38.f, 0.6f}, {505.f, 45.f, 0.62f}, {238.f, 13.f, 0.45f},
          {319.f, 10.f, 0.45f}, {455.f, 31.f, 0.55f}, {580.f, 42.f, 0.45f}, {625.f, 47.f, 0.4f}, {705.f, 60.f, 0.38f},
          {776.f, 62.f, 0.45f}, {886.f, 57.f, 0.35f}, {1030.f, 62.f, 0.3f}, {346.f, 13.f, 0.35f}, {173.f, 6.f, 0.4f},
          {1200.f, 55.f, -0.3f}},
     2600.f, 0.9f, 2.f, 1100.f, 5200.f, 6.f, 0.75f, 0.2f, 70.f},
    // steel-string guitar
    {16, {{190.f, 20.f, 1.0f}, {105.f, 16.f, 0.8f}, {225.f, 22.f, 0.5f}, {380.f, 34.f, 0.6f}, {290.f, 26.f, 0.5f},
          {450.f, 38.f, 0.55f}, {520.f, 40.f, -0.45f}, {610.f, 44.f, 0.5f}, {700.f, 46.f, 0.45f}, {820.f, 50.f, -0.4f},
          {960.f, 52.f, 0.45f}, {1150.f, 55.f, 0.4f}, {1350.f, 55.f, -0.35f}, {1600.f, 55.f, 0.35f}, {1900.f, 55.f, 0.35f},
          {2250.f, 50.f, 0.3f}},
     3000.f, 1.0f, 3.f, 1200.f, 7500.f, 5.f, 0.85f, 0.2f, 75.f},
};

// Register calibration (dB) at MIDI notes lo + 6 k, bowed (arco) and plucked (pizzicato / the plucked instruments),
// written by tests/engines/strings (mode "calibrate"; iterate: the corrections it prints include the current table).
const float kCalBow[kNumModels][kCalPoints] = {
    {2.1f, 1.1f, 5.1f, 1.5f, 3.1f, 2.5f, 0.5f, 2.8f, 2.2f, 2.2f, 2.2f, 2.2f, 2.2f, 2.2f},          // Violin
    {1.5f, 0.2f, 3.6f, 2.6f, 2.3f, 4.9f, 2.4f, 8.8f, 3.2f, 3.2f, 3.2f, 3.2f, 3.2f, 3.2f},          // Viola
    {-1.4f, -0.9f, 0.1f, 0.7f, 1.3f, 1.0f, -1.7f, 0.4f, 3.9f, 3.9f, 3.9f, 3.9f, 3.9f, 3.9f},       // Cello
    {-7.5f, -6.8f, -3.1f, -2.3f, -2.8f, 0.0f, -3.2f, -0.8f, -0.8f, -0.8f, -0.8f, -0.8f, -0.8f, -0.8f},  // Double Bass
    {-3.7f, -1.9f, -2.5f, -3.2f, 0.4f, 1.5f, -0.1f, -1.1f, 0.1f, 0.1f, 0.1f, 0.1f, 0.1f, 0.1f},    // Viol
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},                                                  // Harp
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},                                                  // Nylon Guitar
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},                                                  // Steel Guitar
};
const float kCalPluck[kNumModels][kCalPoints] = {
    {-1.2f, -5.4f, -6.5f, -11.4f, -13.4f, -11.9f, -12.4f, -13.4f, -14.0f, -14.0f, -14.0f, -14.0f, -14.0f, -14.0f},  // Violin
    {0.4f, -3.9f, -4.0f, -8.1f, -11.6f, -9.6f, -12.5f, -10.3f, -9.1f, -9.1f, -9.1f, -9.1f, -9.1f, -9.1f},          // Viola
    {-5.2f, -1.2f, 0.3f, -3.9f, -5.3f, -9.6f, -9.5f, -6.8f, -4.2f, -4.2f, -4.2f, -4.2f, -4.2f, -4.2f},             // Cello
    {-7.9f, -4.9f, -1.8f, 0.4f, -1.4f, -1.8f, -4.9f, -3.0f, -3.0f, -3.0f, -3.0f, -3.0f, -3.0f, -3.0f},             // Double Bass
    {-4.8f, -2.1f, -0.7f, -2.7f, -3.6f, -8.3f, -11.5f, -11.5f, -9.7f, -9.7f, -9.7f, -9.7f, -9.7f, -9.7f},          // Viol
    {4.3f, 5.4f, 7.8f, 8.9f, 9.5f, 12.0f, 13.6f, 16.1f, 12.4f, 13.2f, 11.5f, 17.3f, 14.1f, 19.6f},                // Harp
    {6.4f, 9.7f, 8.5f, 13.8f, 13.5f, 14.4f, 14.9f, 13.0f, 15.5f, 15.5f, 15.5f, 15.5f, 15.5f, 15.5f},              // Nylon Guitar
    {1.4f, 2.8f, 4.8f, 8.8f, 7.2f, 8.3f, 10.1f, 9.2f, 8.0f, 8.0f, 8.0f, 8.0f, 8.0f, 8.0f},                        // Steel Guitar
};
}  // namespace

const ModelData& modelData(int m) { return kModels[std::max(0, std::min(m, kNumModels - 1))]; }
const BodySpec& bodySpec(int m) { return kBodies[std::max(0, std::min(m, kNumModels - 1))]; }

int chooseString(const ModelData& md, float midi, bool preferStopped) {
    int s = 0;
    for (int i = 0; i < md.nStr; ++i)
        if (md.str[i].midi <= midi + 0.3f) s = i;
    if (preferStopped && s > 0 && std::fabs(midi - md.str[s].midi) < 0.3f) --s;
    // a fretted / stopped string is not played beyond about two octaves above its open pitch: move up
    while (s + 1 < md.nStr && midi - md.str[s].midi > 19.f) ++s;
    return s;
}

void harpString(float midi, float& Z, float& t60, float& t60Hi) {
    // concert harp: wire-wound bass (below ~ G2), gut middle, nylon top (Firth 1977; Le Carrou 2009)
    const float x = clampf((midi - 24.f) / 79.f, 0.f, 1.f);  // 0 = C1 .. 1 = G7
    Z = 1.6f * std::pow(0.12f, x);                                 // heavy bass wires .. light top strings
    t60 = midi < 43.f ? 14.f - 0.25f * (midi - 24.f) : 9.f * std::pow(0.3f, (midi - 43.f) / 60.f) + 0.6f;
    t60Hi = midi < 43.f ? 0.8f : 0.35f;
}

float registerGainDb(int m, float midi, bool plucked) {
    m = std::max(0, std::min(m, kNumModels - 1));
    const float* t = plucked ? kCalPluck[m] : kCalBow[m];
    const float x = (midi - kModels[m].lo) / 6.f;
    const int i = (int)std::floor(x);
    if (i < 0) return t[0];
    if (i >= kCalPoints - 1) return t[kCalPoints - 1];
    const float f = x - (float)i;
    return t[i] + (t[i + 1] - t[i]) * f;
}

}  // namespace strings
}  // namespace pnb
