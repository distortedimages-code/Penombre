// Penombre — "Ondes": an expressive monophonic instrument after the Ondes Martenot (1928).
//
// Signal path (all at the internal rate):
//   * source: one phase-continuous master phase (double precision) feeding a bandlimited ADDITIVE
//     oscillator (up to 128 harmonics, complex-phasor recurrence, per-harmonic amplitudes ramped
//     per control sub-block). The timbre "drawer" (Onde, Creux, Gambe, Nasillard, Octaviant) is a
//     mix of harmonic tables computed once (Fourier series of the reference shapes) times
//     frequency-dependent formant weights (nasal resonances of Gambe / Nasillard), a Brillance tilt
//     relative to the fundamental and an anti-alias taper => no aliasing by construction.
//     Souffle = white noise through two band-passes tracking f0 and 2*f0 (breath following pitch).
//     Slight heterodyne-like instability: slow zero-mean pitch drift + tiny jitter.
//   * playing: last-note priority note stack, legato. "Clavier" = discrete pitches; "Ruban" = the
//     ribbon glissando: a 2nd-order (mass/finger) pitch follower whose settling time is the Ruban
//     time whatever the interval (constant time per interval, smooth start, tiny overshoot).
//     Touche = two cascaded one-poles (soft, vocal S-shaped attack and release); velocity sets the
//     intensity, Expression scales it (modulatable). Finger vibrato: rate wander, per-cycle depth /
//     rate scatter, slight asymmetry, physiological tremor, onset delay + fade-in, re-established
//     after legato changes; always centred on the pitch.
//   * diffuseurs (mixable): Principal (cone EQ + gentle saturation), Résonance (4 spring lanes of
//     32 stretched dispersive allpasses in a feedback delay loop), Métallique (48-mode inharmonic gong
//     driven by the signal with quadratic mode coupling), Palme (12 chromatic sympathetic strings,
//     Karplus-Strong loops with long decay). Palme and Métallique ring on after the note.
#pragma once

#include <cstdint>
#include <vector>

#include "Instrument.h"

namespace pnb {
namespace ondes {

constexpr int kMaxHarm = 128;     // additive partials (multiple of 4)
constexpr int kTimbres = 5;       // additive timbres (Souffle is the noise path)
constexpr int kSub = 16;          // control sub-block, samples at the internal rate
constexpr int kStack = 16;        // held-notes stack
constexpr int kSpringLanes = 4;
constexpr int kSpringStages = 32;
constexpr int kSpringRing = 64;   // per-stage history (power of two, > max stretch K)
constexpr int kGongModes = 160;  // multiple of 8
constexpr int kStrings = 12;

/// Smooth gaussian random signal (two cascaded one-poles), unit variance, ticked at a given rate.
struct SlowNoise {
    Rng rng;
    float y1 = 0.f, y2 = 0.f, a = 0.01f, norm = 1.f;
    void setup(float hz, float rate, uint32_t seed);
    inline float tick() {
        y1 += a * (rng.gauss() - y1);
        y2 += a * (y1 - y2);
        return y2 * norm;
    }
    void reset() { y1 = y2 = 0.f; }
};

/// Dispersive spring tank: 4 lanes (2 per channel) of stretched first-order allpasses in feedback loops.
class SpringTank {
public:
    void prepare(float sr);
    void reset();
    /// x: mono input. Adds to l / r.
    void tick(float x, float& l, float& r);

private:
    float buf_[kSpringStages][kSpringRing][kSpringLanes];
    float a_[kSpringLanes] = {}, fb_[kSpringLanes] = {}, lp_[kSpringLanes] = {}, hp_[kSpringLanes] = {};
    float lpC_ = 0.f, hpC_ = 0.f;
    int K_ = 1, w_ = 0, delay_[kSpringLanes] = {};
    int decim_ = 1, cnt_ = 0;          // the tank runs near 48 kHz whatever the internal rate
    float accIn_ = 0.f, holdL_ = 0.f, holdR_ = 0.f;
    DelayLine loop_[kSpringLanes];
    Biquad inHp_, preLp_, outLpL_, outLpR_;
};

/// Inharmonic gong plate: SoA modal bank with a gentle quadratic coupling.
class Gong {
public:
    void prepare(float sr);
    void reset();
    void tick(float x, float& l, float& r);
    void flush();

private:
    alignas(16) float c1_[kGongModes], c2_[kGongModes], g_[kGongModes], pl_[kGongModes], pr_[kGongModes];
    alignas(16) float y1_[kGongModes], y2_[kGongModes];
    float e1_ = 0.f, e2_ = 0.f, prevY_ = 0.f, hpC_ = 0.f, hpS_ = 0.f;
    Biquad qHp_;
    DcBlocker dcL_, dcR_;
};

/// Palme: 12 chromatic sympathetic strings (driven Karplus-Strong loops).
class Palme {
public:
    void prepare(float sr);
    void reset();
    void tick(float x, float& l, float& r);

private:
    DelayLine line_[kStrings];
    float d_[kStrings] = {}, rho_[kStrings] = {}, lp_[kStrings] = {}, pl_[kStrings] = {}, pr_[kStrings] = {};
    float c_ = 0.f, gin_ = 0.f;
    Biquad inBp_;
};

}  // namespace ondes

class Ondes : public Instrument {
public:
    static constexpr const char* kId = "ondes";
    static constexpr const char* kName = "Ondes";

    enum Param : int {
        pOnde, pCreux, pGambe, pNasillard, pOctaviant, pSouffle, pBrillance,  // Timbres
        pMode, pRuban, pOctave,                                              // Jeu
        pAttaque, pRelache, pExpression,                                     // Touche
        pVibrato, pVibVitesse, pVibDelai, pIrregularite,                     // Vibrato
        pPrincipal, pResonance, pMetallique, pPalme,                         // Diffuseurs
        kNumParams
    };
    enum Mode : int { kClavier = 0, kRubanMode = 1 };

    static void addParams(ParamBuilder& b);

    Ondes();
    void prepare(double sampleRate, int maxBlock) override;
    void reset() override;
    void setParams(const float* p) override;
    void noteOn(float note, float velocity) override;
    void noteOff(float note) override;
    void allNotesOff(bool hard) override;
    void process(float* outL, float* outR, int numSamples) override;
    int oversampling(int quality) const override { return quality <= 0 ? 1 : 2; }
    bool isSilent() const override;

private:
    void buildTables();
    void controlUpdate(int n);
    void startNote(float note, float vel, bool legato);
    void clearDiffuseurs();

    // --- configuration
    float sr_ = 48000.f, invSr_ = 1.f / 48000.f;
    float fLim_ = 18000.f;

    // --- parameters (plain) + smoothed copies
    float p_[kNumParams] = {};
    float lvl_[ondes::kTimbres] = {}, lvlS_ = 0.f;           // smoothed timbre levels (control rate)
    float brill_ = 0.5f;
    float diffT_[4] = {}, diffS_[4] = {}, diffA_ = 0.f;      // diffuseur level target / smoothed
    float exprS_ = 1.f, exprA_ = 0.f;

    // --- timbre tables (cos / sin Fourier coefficients of harmonic k+1), normalisation per timbre
    float tabA_[ondes::kTimbres][ondes::kMaxHarm];
    float tabB_[ondes::kTimbres][ondes::kMaxHarm];
    float tabNorm_[ondes::kTimbres] = {};

    // --- additive state
    alignas(16) float ca_[ondes::kMaxHarm], cb_[ondes::kMaxHarm], da_[ondes::kMaxHarm], db_[ondes::kMaxHarm];
    alignas(16) float ta_[ondes::kMaxHarm], tb_[ondes::kMaxHarm];
    int nHarm_ = 0, nTarget_ = 0;
    double phase_ = 0.0;
    float inc_ = 0.f, incStart_ = 0.f, incEnd_ = 0.f;

    // --- notes / pitch
    float stackNote_[ondes::kStack] = {}, stackVel_[ondes::kStack] = {};
    int nStack_ = 0;
    bool keyDown_ = false;
    float targetNote_ = 60.f;
    float glideX_ = 60.f, glideV_ = 0.f;
    bool pitchInit_ = false;
    float f0_ = 261.6f;

    // --- touche (intensity envelope)
    float intensity_ = 0.f;   // target intensity while key down
    float env1_ = 0.f, env2_ = 0.f;

    // --- vibrato / instability
    float vibPh_ = 0.f, vibTime_ = 0.f, vibOnset_ = 0.f, vibLegatoDip_ = 1.f;
    float vibCycDepth_ = 1.f, vibCycRate_ = 1.f, vibDepthS_ = 1.f, vibRateS_ = 1.f;
    ondes::SlowNoise nRate_, nDepth_, nDrift_, nTremor_;
    Rng rng_{0x51A7E5u};

    // --- souffle
    Svf sv1_, sv2_;
    float souffleG1_ = 0.f, souffleG2_ = 0.f;
    OnePole souffleLp_;
    Rng noise_{0xB4EA7u};

    // --- diffuseurs
    Biquad pEq_[4];     // Principal cone colouring
    DcBlocker pDc_;
    Biquad rEq_[2];     // Résonance direct path
    Biquad mEq_[2];     // Métallique direct path (cone + rim)
    ondes::SpringTank springs_;
    ondes::Gong gong_;
    ondes::Palme palme_;
    bool diffActive_[4] = {};

    // --- silence tracking
    int quietSamples_ = 0;
    bool silent_ = true;
};

}  // namespace pnb
