// Penombre — Piano: physical data of the six instruments (see PianoModels.h, docs/piano/README.md §2).
#include "PianoModels.h"

#include <algorithm>
#include <cmath>

namespace pnb {
namespace piano {

namespace {

// clang-format off
const ModelSpec kModels[kNumModels] = {
    // Concert Grand (about 2.7 m): long strings, lowest inharmonicity, long aftersound, open lid
    {"Concert Grand", true,
     -7.972f, 0.0842f, -8.483f, -0.0752f,  29, 47,
     {2.00f, 1.45f, 0.62f, 0.190f, 0.051f}, {1800.f, 1150.f, 760.f, 720.f, 700.f},
     {36.f, 32.f, 27.f, 21.f, 14.f, 8.f, 4.f, 1.8f}, {12.f, 10.5f, 8.f, 6.f, 4.f, 2.4f, 1.3f, 0.6f},
     {700.f, 1800.f, 5000.f}, {10.f, 7.5f, 3.5f}, {2.5f, 3.0f, 3.6f}, {25.f, 60.f, 900.f}, 0.25f,
     0.122f, 0.080f, 0.7f, 0.25f, 0.f, 0.f, 88, 0.85f,
     46.f, 21.f, 35.f, 32.f, {180.f, 520.f, 2600.f}, {0.9f, 1.0f, 0.8f}, {1.5f, -1.0f, 1.5f}, 0.09f,
     {92.f, 175.f, 330.f, 700.f, 1450.f, 2900.f}, 1.0f, 0.75f, 1.f},
    // Parlour Grand (about 1.7 m): shorter bass strings (higher B), warmer, shorter sustain
    {"Parlour Grand", true,
     -7.875f, 0.0850f, -7.706f, -0.085f,  28, 46,
     {1.40f, 1.10f, 0.60f, 0.185f, 0.050f}, {1500.f, 1050.f, 740.f, 700.f, 690.f},
     {28.f, 26.f, 23.f, 18.f, 12.f, 7.f, 3.5f, 1.6f}, {9.f, 8.f, 7.f, 5.2f, 3.5f, 2.1f, 1.1f, 0.55f},
     {650.f, 1700.f, 4500.f}, {9.5f, 7.3f, 3.5f}, {2.5f, 3.0f, 3.6f}, {25.f, 60.f, 900.f}, 0.25f,
     0.122f, 0.082f, 0.9f, 0.3f, 0.05f, 0.f, 87, 1.0f,
     55.f, 23.f, 32.f, 40.f, {200.f, 600.f, 2400.f}, {0.9f, 1.0f, 0.8f}, {2.0f, 0.f, 1.0f}, 0.08f,
     {95.f, 185.f, 350.f, 720.f, 1500.f, 3000.f}, 1.0f, 0.7f, 1.f},
    // Upright (about 1.25 m): vertical board, back cavity, boxier case
    {"Upright", false,
     -7.506f, 0.0810f, -7.013f, -0.075f,  27, 45,
     {1.20f, 0.98f, 0.52f, 0.170f, 0.050f}, {1350.f, 1000.f, 700.f, 680.f, 660.f},
     {22.f, 21.f, 19.f, 15.f, 10.f, 6.f, 3.f, 1.4f}, {7.f, 6.5f, 5.5f, 4.4f, 3.0f, 1.8f, 1.0f, 0.5f},
     {600.f, 1500.f, 4000.f}, {9.f, 7.f, 3.4f}, {2.5f, 3.0f, 3.6f}, {24.f, 56.f, 850.f}, 0.25f,
     0.125f, 0.085f, 1.3f, 0.35f, 0.10f, 0.f, 86, 1.15f,
     70.f, 26.f, 28.f, 52.f, {115.f, 430.f, 1800.f}, {1.6f, 1.2f, 0.9f}, {3.5f, 2.5f, -1.5f}, 0.07f,
     {118.f, 230.f, 450.f, 900.f, 1800.f, 3400.f}, 1.2f, 0.6f, 1.f},
    // Felt Upright: the upright with a felt moderator strip between hammers and strings, heard close
    {"Felt Upright", false,
     -7.506f, 0.0810f, -7.013f, -0.075f,  27, 45,
     {1.20f, 0.98f, 0.52f, 0.170f, 0.050f}, {1350.f, 1000.f, 700.f, 680.f, 660.f},
     {22.f, 21.f, 19.f, 15.f, 10.f, 6.f, 3.f, 1.4f}, {7.f, 6.5f, 5.5f, 4.4f, 3.0f, 1.8f, 1.0f, 0.5f},
     {600.f, 1500.f, 4000.f}, {9.f, 7.f, 3.4f}, {2.5f, 3.0f, 3.6f}, {24.f, 56.f, 850.f}, 0.25f,
     0.125f, 0.085f, 1.4f, 0.35f, 0.15f, 0.45f, 86, 1.15f,
     70.f, 26.f, 28.f, 52.f, {115.f, 430.f, 1800.f}, {1.6f, 1.2f, 0.9f}, {4.0f, 3.0f, -3.0f}, 0.07f,
     {118.f, 230.f, 450.f, 900.f, 1800.f, 3400.f}, 2.3f, 0.6f, 1.f},
    // Old Upright (small, aged): high inharmonicity, hard grooved hammers, worn dampers, uneven tuning
    {"Old Upright", false,
     -7.264f, 0.0820f, -6.571f, -0.070f,  26, 44,
     {1.05f, 0.88f, 0.48f, 0.160f, 0.048f}, {1200.f, 900.f, 650.f, 620.f, 600.f},
     {14.f, 14.f, 13.f, 11.f, 7.5f, 4.5f, 2.3f, 1.1f}, {5.f, 4.8f, 4.2f, 3.4f, 2.4f, 1.5f, 0.8f, 0.4f},
     {450.f, 1100.f, 3000.f}, {8.5f, 6.5f, 3.3f}, {2.6f, 3.1f, 3.7f}, {38.f, 95.f, 1400.f}, 0.22f,
     0.125f, 0.088f, 3.5f, 0.8f, 0.55f, 0.f, 84, 1.3f,
     75.f, 28.f, 22.f, 58.f, {125.f, 470.f, 1500.f}, {1.6f, 1.4f, 1.0f}, {3.0f, 3.5f, 2.0f}, 0.055f,
     {125.f, 240.f, 470.f, 950.f, 1900.f, 3600.f}, 1.5f, 0.55f, 1.f},
    // Prepared (a parlour grand with objects between the strings)
    {"Prepared", true,
     -7.875f, 0.0850f, -7.706f, -0.085f,  28, 46,
     {1.40f, 1.10f, 0.60f, 0.185f, 0.050f}, {1500.f, 1050.f, 740.f, 700.f, 690.f},
     {28.f, 26.f, 23.f, 18.f, 12.f, 7.f, 3.5f, 1.6f}, {9.f, 8.f, 7.f, 5.2f, 3.5f, 2.1f, 1.1f, 0.55f},
     {650.f, 1700.f, 4500.f}, {9.5f, 7.3f, 3.5f}, {2.5f, 3.0f, 3.6f}, {25.f, 60.f, 900.f}, 0.25f,
     0.122f, 0.082f, 0.9f, 0.3f, 0.05f, 0.f, 87, 1.0f,
     55.f, 23.f, 32.f, 40.f, {200.f, 600.f, 2400.f}, {0.9f, 1.0f, 0.8f}, {2.0f, 0.f, 1.0f}, 0.08f,
     {95.f, 185.f, 350.f, 720.f, 1500.f, 3000.f}, 1.0f, 0.7f, 1.f},
};
// clang-format on

const char* kPrepNames[kNumPreps] = {"Bolts", "Screws", "Rubber", "Paper", "Mixed"};

// Level trims (dB) at keys 21, 27, ..., 105, 111 (calibration: a single note at velocity 0.8, default parameters,
// peaks at -15 dBFS; tests/engines/piano "calib" prints this table).
// clang-format off
const float kTrim[kNumModels][16] = {
    {-2.05f, -2.31f, -2.13f, 0.05f, 1.53f, 1.68f, 1.89f, 2.05f, 2.03f, 1.52f, 2.71f, 4.50f, 5.15f, 7.05f, 9.02f, 9.37f},
    {-2.59f, -2.78f, -3.03f, -1.29f, 0.39f, 0.80f, 1.07f, 1.64f, 2.22f, 2.22f, 3.44f, 5.14f, 6.11f, 7.65f, 9.08f, 9.43f},
    {-2.72f, -3.47f, -3.16f, -2.21f, -1.66f, -1.03f, 0.23f, 1.30f, 1.76f, 2.29f, 3.01f, 4.72f, 7.29f, 9.30f, 10.57f, 10.97f},
    {-4.59f, -5.41f, -5.05f, -3.85f, -2.83f, -2.15f, -1.10f, -0.28f, 0.06f, 1.09f, 2.44f, 4.61f, 7.24f, 9.37f, 11.04f, 11.51f},
    {-5.28f, -5.69f, -4.89f, -3.73f, -2.94f, -1.99f, -0.64f, 0.27f, 0.55f, 1.10f, 1.26f, 2.26f, 4.78f, 6.95f, 8.32f, 8.73f},
    {2.15f, 2.09f, 2.39f, 3.93f, 5.88f, 6.51f, 6.63f, 6.87f, 7.10f, 7.82f, 8.81f, 9.16f, 8.79f, 9.23f, 11.31f, 13.33f},
};
// clang-format on

inline float clampf_(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }

/// Piecewise-linear interpolation over anchors at keys k[0..n-1] (values v), clamped at the ends.
float interp(const float* k, const float* v, int n, float x) {
    if (x <= k[0]) return v[0];
    for (int i = 1; i < n; ++i)
        if (x <= k[i]) return v[i - 1] + (v[i] - v[i - 1]) * (x - k[i - 1]) / (k[i] - k[i - 1]);
    return v[n - 1];
}
/// Same in the log domain (positive quantities).
float interpLog(const float* k, const float* v, int n, float x) {
    float lv[8];
    for (int i = 0; i < n; ++i) lv[i] = std::log(v[i]);
    return std::exp(interp(k, lv, n, x));
}

const float kK5[5] = {21.f, 40.f, 60.f, 84.f, 108.f};
const float kK8[8] = {21.f, 33.f, 45.f, 57.f, 69.f, 81.f, 93.f, 105.f};
const float kK3[3] = {21.f, 60.f, 108.f};

}  // namespace

const float* hammerOverride = nullptr;

const ModelSpec& modelSpec(int m) {
    if (m < 0) m = 0;
    if (m >= kNumModels) m = kNumModels - 1;
    return kModels[m];
}

const char* prepName(int p) { return kPrepNames[p < 0 ? 0 : (p >= kNumPreps ? kNumPreps - 1 : p)]; }

float inharmonicity(int model, float note) {
    const ModelSpec& s = modelSpec(model);
    const float n = clampf_(note, 21.f, 108.f);
    return std::exp(s.lnBt + s.st * (n - 60.f)) + std::exp(s.lnBb + s.sb * (n - 21.f));
}

float stretchCents(int model, float note) {
    // Railsback-like average curve (Railsback 1938; Martin & Ward 1961): about -30 cents at A0, +30 at C8,
    // flat around the temperament octave; scaled per instrument (more stretch where B is larger).
    const float n = clampf_(note, 21.f, 108.f);  // outside the keyboard: the offset of its last key
    float d;
    if (n >= 69.f) d = 1.21f * (std::exp((n - 69.f) / 12.f) - 1.f);
    else d = -0.56f * (std::exp((69.f - n) / 12.f) - 1.f);
    return d * modelSpec(model).stretch;
}

float levelTrimDb(int model, float note) {
    const float* t = kTrim[model < 0 ? 0 : (model >= kNumModels ? kNumModels - 1 : model)];
    const float x = (clampf_(note, 21.f, 111.f) - 21.f) / 6.f;
    const int i = (int)x;
    if (i >= 15) return t[15];
    const float f = x - (float)i;
    return t[i] + (t[i + 1] - t[i]) * f;
}

void zoneWeights(float note, float* w) {
    const float x = clampf_((note - 21.f) / 87.f, 0.f, 1.f) * 3.f;
    for (int z = 0; z < 4; ++z) {
        const float d = std::fabs(x - (float)z);
        w[z] = d < 1.f ? 1.f - d : 0.f;
    }
}

KeyPhysics keyPhysics(int model, float note) {
    const ModelSpec& s = modelSpec(model);
    const float n = clampf_(note, 21.f, 108.f);
    KeyPhysics k;
    k.B = inharmonicity(model, note);
    k.strings = note < (float)s.bichord - 0.5f ? 1 : (note < (float)s.trichord - 0.5f ? 2 : 3);
    k.length = interpLog(kK5, s.len, 5, n);
    k.tension = interpLog(kK5, s.tension, 5, n);
    const float f0 = 440.f * std::exp2((note - 69.f) / 12.f);
    k.Z = k.tension / (2.f * k.length * std::max(f0, 8.f));
    // outside the piano range the impedance keeps the value of the nearest real string
    if (note < 21.f) k.Z = k.tension / (2.f * k.length * 27.5f);
    if (note > 108.f) k.Z = k.tension / (2.f * k.length * 4186.f);
    k.t60After = interpLog(kK8, s.t60After, 8, n);
    k.t60Prompt = interpLog(kK8, s.t60Prompt, 8, n);
    k.hfCorner = interpLog(kK3, s.hfCorner, 3, n);
    float hm[3] = {s.hamMass[0], s.hamMass[1], s.hamMass[2]}, hp[3] = {s.hamP[0], s.hamP[1], s.hamP[2]},
          hf[3] = {s.hamF1[0], s.hamF1[1], s.hamF1[2]};
    if (hammerOverride) {
        for (int i = 0; i < 3; ++i) { hm[i] = hammerOverride[i]; hp[i] = hammerOverride[3 + i]; hf[i] = hammerOverride[6 + i]; }
    }
    k.hamMass = 1e-3f * interpLog(kK3, hm, 3, n);
    k.hamP = interp(kK3, hp, 3, n);
    const float f1 = interpLog(kK3, hf, 3, n);
    k.hamK = f1 * std::pow(1000.f, k.hamP);  // F = K u^p, F(1 mm) = f1
    k.strike = n <= 72.f ? s.strikeMid : s.strikeMid + (s.strikeTop - s.strikeMid) * (n - 72.f) / 36.f;
    // first longitudinal mode: c_L / c_T = sqrt(E / stress) ~ 15 for plain steel; lower for wound bass strings
    const float kL[3] = {21.f, 45.f, 64.f}, vL[3] = {11.f, 13.5f, 15.f};
    k.longRatio = interp(kL, vL, 3, n);
    k.trim = std::pow(10.f, levelTrimDb(model, note) / 20.f);
    return k;
}

}  // namespace piano
}  // namespace pnb
