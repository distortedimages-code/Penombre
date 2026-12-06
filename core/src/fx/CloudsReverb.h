// Penombre — "Réverbe" : réverbe de Mutable Instruments Clouds (portage MIT, third_party/clouds),
// enrichie : pré-délai, couleur d'entrée (inclinaison passe-haut / passe-bas), largeur stéréo,
// profondeur de modulation, shimmer (transposition à l'octave réinjectée dans l'entrée), gel infini.
// Réglages par défaut = caractère de la réverbe de Clouds (diffusion 0,7, amortissement 0,6 @ 32 kHz,
// gain d'entrée 0,2, gain de boucle 0,656 — soit le bouton "reverb" de Clouds vers 50 %).
// Sortie 100 % wet (effet de départ / send).
#pragma once

#include <vector>

#include "../../../third_party/clouds/pitch_shifter.h"
#include "../../../third_party/clouds/reverb.h"
#include "Effect.h"

namespace pnb {

class CloudsReverb : public StereoEffect {
public:
    static constexpr const char* kId = "reverb";
    static constexpr const char* kName = "Réverbe";

    enum Param {
        kPreDelay = 0,  // Pré-délai (ms)
        kTime,          // Temps (%)       -> gain de boucle krt = 0.995 t^0.6
        kDiffusion,     // Diffusion (%)   -> coefficient des passe-tout = 0.875 d
        kDamping,       // Amortiss. (%)   -> coefficient passe-bas Clouds (à 32 kHz) = 0.98 - 0.76 a
        kWidth,         // Largeur (%)
        kModulation,    // Modulation (%)  -> profondeur relative à l'original
        kShimmer,       // Shimmer (%)
        kFreeze,        // Gel
        kColor,         // Couleur (%)     -> < 0 : passe-bas, > 0 : passe-haut sur l'entrée
        kNumParams
    };

    static void addParams(ParamBuilder& b);

    void prepare(double sampleRate, int maxBlock) override;
    void reset() override;
    void setParams(const float* p) override;
    void process(float* L, float* R, int numSamples) override;

    /// Loop gain per half-loop (Clouds "reverb_time") for a given "Temps" value in percent.
    static float timeToKrt(float pct) { return 0.995f * std::pow(clampf(pct * 0.01f, 0.f, 1.f), 0.6f); }

private:
    static constexpr float kOutGain = 0.9f;
    static constexpr float kKrtDefault = 0.656f;  // krt at the default "Temps"
    static constexpr float kMaxPreDelayMs = 250.f;

    void updateFilters();
    static float levelComp(float krt);

    float sr_ = 48000.f;
    bool first_ = true;
    float prm_[kNumParams] = {};

    clouds::Reverb reverb_;
    clouds::PitchShifter shifter_;

    // pre-delay (mono)
    DelayLine pre_;
    Smoother preDelay_;
    // input colour
    Svf colLp_, colHp_;
    float lastColor_ = -999.f;
    // shimmer path
    Svf shHp_, shLp_;
    float shimFb_ = 0.f, shimEnv_ = 0.f, shimAtk_ = 0.f, shimRel_ = 0.f;
    Smoother shimGain_;
    // smoothed reverb controls
    Smoother krt_, kap_, freeze_, width_, mod_, lpc_, level_;
    int ctrlCount_ = 0;
};

}  // namespace pnb
