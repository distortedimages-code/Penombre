// Penombre — Voices: the physical model of one voice (docs/voices/README.md).
//
//  * Glottis: Liljencrants-Fant (LF) flow-derivative pulse (Fant, Liljencrants & Lin 1985), shaped by the single
//    parameter Rd (Fant 1995, "The LF-model revisited"): pressed (Rd 0.3) .. modal (1) .. breathy (2.7). The LF equations
//    are solved once per Rd (table) and the pulse is generated sample by sample with exact recursions, period by period
//    (jitter, shimmer, pitch updates happen at period boundaries, as in a real glottis).
//  * Vocal tract: Kelly-Lochbaum tube (Kelly & Lochbaum 1962), one sample of delay per section and direction, section
//    length c / fs_tract (3.6 mm at 96 kHz: 38..56 sections), pressure waves, losses per section that grow as the duct
//    narrows, a time-varying glottal reflection (the open glottis damps the formants: source-tract interaction), a
//    frequency-dependent lip radiation (one-pole model of an open pipe end), and a nasal tract coupled at the velum by a
//    three-port junction (humming "mm", "n", "ng", nasalised vowels).
//  * Area functions: 64-point log-area tables per vowel and voice class (VoicesAreas.inc, fitted by
//    tests/engines/voices/fit_areas.py), morphed in the log-area domain, then modified by the articulators: jaw (F1
//    tuning of high voices), epilarynx narrowing (singer's formant, Sundberg 1974), lips / tongue tip / dorsum closures,
//    velum, per-note articulatory variation, and the khöömei shaping of the overtone singer.
#pragma once

#include <cstdint>

#include "../../dsp/Dsp.h"

namespace pnb {
namespace voices {

constexpr float kSoundSpeed = 35000.f;  // cm/s, warm humid air (Story 2008)
constexpr int kMaxN = 72;               // oral sections (20.5 cm at 110 kHz)
constexpr int kMaxNasal = 44;           // nasal sections
constexpr int kDense = 64;              // points of the area tables
constexpr int kNumVowels = 6;           // table order: A E I O Ou U
constexpr int kNumClasses = 3;          // men, women, children

enum VoiceClass { kMen = 0, kWomen, kChildren };
enum TableVowel { kTA = 0, kTE, kTI, kTO, kTOu, kTU };

/// Total tube length (cm) of a voice class, glottis to the end of the lip zone.
float classLength(int cls);
/// Nasal tract length (cm) of a voice class, velum to nostrils.
float nasalLength(int cls);
/// Log-area table (kDense points) of a vowel for a class.
const float* areaTable(int cls, int vowel);

/// The vowel position of the engine (0..6, circular: A O Ou U I E A) -> two table vowels and a blend.
void vowelPair(float pos, int& v0, int& v1, float& t);

// ---------------------------------------------------------------------------------------------------------------
// Glottis
/// One LF pulse in normalised time (T0 = 1) and amplitude (Ee = 1).
struct LfShape {
    float tp = 0.4f, te = 0.6f, ta = 0.03f;  ///< flow peak, main excitation, return-phase time constant
    float alpha = 0.f, eps = 30.f;           ///< growth of the open phase, decay of the return phase
    float e0 = 1.f;                          ///< amplitude of the open-phase sinusoid
    float up = 0.2f;                         ///< peak flow
};
/// LF parameters for Rd (0.3 .. 2.7, clamped), interpolated from a table solved once (first call: not real-time).
LfShape lfShape(float rd);
/// Forces the construction of the static tables (call from prepare()).
void initTables();

/// The glottal source of one singer: LF flow derivative, period by period.
struct Glottis {
    // per-period parameters (samples at the tract rate)
    float T = 200.f, te = 120.f, tp = 80.f, ta = 6.f;
    float ee = 0.f, e0 = 0.f, retK = 0.f, yEnd = 0.f, q = 1.f;
    float rotRe = 1.f, rotIm = 0.f, zRe = 1.f, zIm = 0.f, y = 0.f;
    float t = 0.f;       ///< time since the period started (samples)
    float flow = 0.f;    ///< running glottal flow (integral of the derivative), for the noise and the reflection
    float upInv = 1.f;   ///< 1 / peak flow of the current period
    bool open = true;
    bool voiced = false; ///< false: no pulses (silent glottis, breath only)

    float retEps = 1.f, flowScale = 1.f;

    /// Starts a new period of T samples; t0 = fractional time already elapsed in it.
    void startPeriod(float periodSamples, float rd, float eeAmp, float t0);
    /// Next sample of the flow derivative. When t >= T after the call, the caller starts the next period with
    /// t0 = t - T (new pitch, jitter, shimmer, Rd).
    inline float tick() {
        float e;
        if (t < te) {
            const float zr = zRe * rotRe - zIm * rotIm;
            zIm = zRe * rotIm + zIm * rotRe;
            zRe = zr;
            e = e0 * zIm;
        } else {
            if (open) {  // first sample of the return phase
                open = false;
                y = std::exp(-retEps * (t - te));
            } else {
                y *= q;
            }
            e = -retK * (y - yEnd);
        }
        t += 1.f;
        flow += e * flowScale;
        return voiced ? e : 0.f;
    }
};

// ---------------------------------------------------------------------------------------------------------------
// Articulation -> area function
struct Articulation {
    float vowel = 0.f;     ///< 0..6 circular (A O Ou U I E A)
    float jaw = 0.f;       ///< 0..1: opens towards A, 1..1.5: wider than A (F1 tuning of high voices)
    float ring = 0.f;      ///< 0..1: epilarynx narrowing + wider pharynx (singer's formant)
    float lips = 0.f;      ///< 0..1 closure of the lips ("m")
    float tip = 0.f;       ///< 0..1 closure of the tongue tip ("n"); lateral "l" uses about 0.75
    float dorsum = 0.f;    ///< 0..1 closure of the tongue dorsum at the velum ("ng")
    float velum = 0.f;     ///< 0..1 opening of the velopharyngeal port
    float overtone = 0.f;  ///< 0..1 khöömei shaping (narrow tongue constriction, front cavity, small lip opening)
    float otPos = 0.5f;    ///< 0..1 position of that constriction (back .. front): tunes the front-cavity resonance
    float micro[3] = {0.f, 0.f, 0.f};  ///< smooth per-note deviation of the log-area (cosine series)
};
/// Areas (cm^2) of N oral sections for a class; returns the velopharyngeal port area (cm^2).
float buildAreas(int cls, const Articulation& a, int N, float* areas);
/// Nasal tract areas (cm^2) of M sections for a class.
void buildNasal(int cls, int M, float* areas);
/// Index of the oral junction where the nasal tract couples (between sections v-1 and v).
int velumIndex(int N);

// ---------------------------------------------------------------------------------------------------------------
/// Kelly-Lochbaum vocal tract with a nasal branch. Fixed-size storage, no allocation.
class Tract {
public:
    /// Sets the geometry of a new voice: rate, oral and nasal section counts. Clears the waves.
    void init(float fsTract, int N, int nasalN, int cls);
    void clear();
    int sections() const { return N_; }
    int nasalSections() const { return M_; }
    const float* areas() const { return A_; }  ///< current target areas (cm^2)
    float velum() const { return velT_; }
    float rate() const { return fs_; }

    /// New target areas (N oral, cm^2), port area and nasal areas; coefficients glide there over `ramp` samples.
    /// lossScale multiplies the wall / viscous bandwidths of the front half of the tract (overtone singing: < 1).
    void setAreas(const float* oral, float velumArea, float lossScale, int ramp);

    /// Renders n samples: src = glottal flow derivative (volume velocity units), rg = glottal reflection per sample
    /// (nullptr: constant rgConst). Adds the radiated output (lips + nostrils) times gain into out.
    void render(const float* src, const float* rg, float rgConst, float* out, int n);

    /// Energy of the waves (to know when a released voice has died away).
    float energy() const;
    bool finite() const;

private:
    void computeMu(const float* areas, float* mu, int n, float bandwidth, float lossScale, bool frontScale);
    float fs_ = 96000.f;
    int N_ = 40, M_ = 28, v_ = 20, cls_ = 0;
    // waves: ping-pong buffers (index 0 / 1)
    alignas(16) float R_[2][kMaxN + 4] = {};
    alignas(16) float L_[2][kMaxN + 4] = {};
    alignas(16) float k_[kMaxN + 4] = {};
    alignas(16) float dk_[kMaxN + 4] = {};
    alignas(16) float kT_[kMaxN + 4] = {};
    alignas(16) float mu_[kMaxN + 4] = {};
    float A_[kMaxN + 4] = {};       ///< current areas (end of the ramp)
    float Aprev_[kMaxN + 4] = {};   ///< areas at the start of the ramp (3-port junction interpolation)
    int cur_ = 0;
    int rampLeft_ = 0, rampLen_ = 1;
    float lipA_ = 0.9f, lipLp_ = 0.f, aIn_ = 1.f, aOut_ = 1.f, aOutT_ = 1.f, aInT_ = 1.f;
    // nasal branch
    alignas(16) float NR_[2][kMaxNasal + 4] = {};
    alignas(16) float NL_[2][kMaxNasal + 4] = {};
    float kn_[kMaxNasal + 4] = {};
    float mun_[kMaxNasal + 4] = {};
    float An_[kMaxNasal + 4] = {};
    float vel_ = 0.f, velT_ = 0.f, velStart_ = 0.f;
    float nosA_ = 0.9f, nosLp_ = 0.f;
    bool noseOn_ = false;
    bool fresh_ = true;  ///< the first setAreas() after init() applies at once
    int noseIdle_ = 0;
};

// ---------------------------------------------------------------------------------------------------------------
// Analysis (frequency domain, exact for the digital tube): used by the engine's tuning loops and by the tests.
/// |U_lips / U_glottis| of an oral tube (closed glottis, lip radiation, the tract's losses) at frequency f (Hz).
float tubeGain(const float* areas, int N, float fsTract, float f, float lossScale = 1.f);
/// Antiresonances of a nasal consonant: frequencies (Hz) where the oral side branch, from the velum junction to the
/// lips (closed somewhere along the way), has a vanishing input impedance; returns the count (up to maxOut).
int branchZeros(const float* areas, int N, float fsTract, float* out, int maxOut, float fLo = 300.f, float fHi = 5000.f);
/// Resonances (peaks of tubeGain) between fLo and fHi, step df; returns the count (up to maxOut).
int tubeFormants(const float* areas, int N, float fsTract, float* out, int maxOut, float fLo = 80.f, float fHi = 5500.f,
                 float df = 4.f, float lossScale = 1.f);

/// First formant of a table vowel of a class at its nominal length (Hz) (computed once).
float nominalF1(int cls, int vowel);
/// Overtone (khöömei) shaping: the frequency of the focused resonance as a function of the shaping position m in 0..1,
/// for a tube of the class's nominal length at 96 kHz (computed once). Scale by (fsTract / N) / (96000 / Nnom).
float overtoneResonance(int cls, float m);
/// Inverse of overtoneResonance (monotonic): the position that places the resonance at f (nominal tube).
float overtonePosition(int cls, float f);
/// d(resonance)/d(position) of the nominal tube at position m (Hz per unit), for the tuning loop.
float overtoneSlope(int cls, float m);
/// The singer's ear: the frequency of the strongest resonance of a tube within +-span (relative) of f (Hz).
float resonanceNear(const float* areas, int N, float fsTract, float f, float span, float lossScale);
/// The vowel the overtone singer's tract starts from (rounded, wide pharynx: between Ou and U).
constexpr float kOvertoneVowel = 2.5f;

}  // namespace voices
}  // namespace pnb
