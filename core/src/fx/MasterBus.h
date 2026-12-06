// Penombre — "Master" : bus de sortie (insert, traitement EN PLACE : ce n'est pas un effet 100 % wet).
//
//   Ton      inclinaison spectrale du 1er ordre (±6 dB aux extrêmes, 0 dB au pivot de 650 Hz,
//            strictement neutre à 0)
//   Colle    compresseur RMS doux, stéréo lié (chaîne latérale coupée sous 70 Hz pour ne pas pomper
//            sur la basse), genou de 12 dB, attaque 15 ms / relâchement 250 ms, rattrapage partiel
//   [suréchantillonnage 2x]
//   Chaleur  saturation asymétrique douce à pente unitaire (niveau des petits signaux inchangé,
//            crêtes arrondies, harmoniques paires), léger adoucissement des aigus, coupe-continu 5 Hz
//   Volume   gain de sortie, appliqué AVANT le limiteur : la sortie ne dépasse jamais le plafond
//   Plafond  limiteur à anticipation (1,5 ms) calculé sur le signal 2x (crêtes inter-échantillons),
//            écrêteur doux de sécurité, puis [décimation] et butée dure au plafond
//
// Latence fixe (sur-échantillonnage + anticipation) : latencySamples(), ~2,6 ms.
#pragma once

#include <cstdint>
#include <vector>

#include "../dsp/Oversampler.h"
#include "Effect.h"

namespace pnb {

class MasterBus : public StereoEffect {
public:
    static constexpr const char* kId = "master";
    static constexpr const char* kName = "Master";

    enum Param {
        kTone = 0,  // Ton (%)        -100..100
        kGlue,      // Colle (%)      0..100
        kWarmth,    // Chaleur (%)    0..100
        kCeiling,   // Plafond (dB)   -12..0
        kVolume,    // Volume (dB)    -24..+12
        kNumParams
    };

    static void addParams(ParamBuilder& b);

    void prepare(double sampleRate, int maxBlock) override;
    void reset() override;
    void setParams(const float* p) override;
    void process(float* L, float* R, int numSamples) override;

    // ---- introspection (tests / metering)
    /// Fixed latency in host-rate samples (oversampling filters + limiter look-ahead).
    int latencySamples() const { return (2 * osLatency_ + lookahead_ - 2) / 2; }
    float compressorGainDb() const { return grEnv_ + makeupDb_; }
    float limiterGainDb() const { return gainToDb(limGain_); }

private:
    static constexpr int kChunk = 64;            // internal block (host rate)
    static constexpr float kLookaheadMs = 1.5f;  // limiter look-ahead
    static constexpr float kLimThr = 0.977f;     // limiter target, relative to the ceiling (-0.2 dB)

    inline float slidingMin(float v);
    inline float boxAverage(float v);

    float sr_ = 48000.f;
    bool first_ = true;

    // targets (set in setParams) and per-sample smoothers
    float tiltAT_ = 1.f, tiltGT_ = 0.f, glueT_ = 0.f, warmT_ = 0.f, ceilT_ = 1.f, volT_ = 1.f;
    Smoother tiltA_, tiltG_, glue_, warm_, ceil_, vol_;

    // Ton: H(s) = A (s + wc/A) / (s + wc A) = A * HP + LP / A, one-pole at wc A (TPT, coefficient smoothed)
    OnePole toneL_, toneR_;
    float tiltCoef(float A) const;
    // Colle
    Svf scL_, scR_;
    float ms_ = 0.f, rmsCoef_ = 0.f, grEnv_ = 0.f, atkCoef_ = 0.f, relCoef_ = 0.f, makeupDb_ = 0.f;
    // 2x section
    Oversampler upOsL_, upOsR_, dnOsL_, dnOsR_;  // one instance per direction (each keeps its own filter state)
    int osLatency_ = 53;
    OnePole warmLpL_, warmLpR_;
    DcBlocker dcL_, dcR_;
    float bufL_[kChunk] = {}, bufR_[kChunk] = {};
    float upL_[2 * kChunk] = {}, upR_[2 * kChunk] = {};
    float pD_[kChunk] = {}, pTb_[kChunk] = {}, pHf_[kChunk] = {}, pVol_[kChunk] = {}, pCeil_[kChunk] = {};

    // limiter (runs at 2x)
    int lookahead_ = 144;           // even, so that the total latency is a whole number of samples
    std::vector<float> dlL_, dlR_;  // audio delay (lookahead - 1)
    int dlPos_ = 0;
    std::vector<float> dqVal_;      // monotonic deque for the sliding minimum
    std::vector<uint64_t> dqIdx_;
    int dqHead_ = 0, dqCount_ = 0;
    uint64_t n2_ = 0;
    std::vector<float> box_;
    double boxSum_ = 0.0;
    int boxPos_ = 0;
    float limEnv_ = 1.f, limRel_ = 0.f, limGain_ = 1.f;
};

}  // namespace pnb
