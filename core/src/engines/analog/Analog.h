// Penombre — "Analog": analog synthesizers modelled at the component level (docs/analog/README.md).
//
// Models (choice "model"):
//   Poly 4-Pole     a polyphonic synthesizer of voice cards: two VCO cores per card (saw, pulse with PWM,
//                   triangle, sub flip-flop, hard sync), noise, an OTA-cascade 4-pole filter with its resonance
//                   VCA, two RC contour generators, an OTA VCA (VoiceCard.h)
//   Poly 2-Pole     the same cards with a 2-pole state-variable filter (LP / notch / HP): warm brass and pads
//   Mono Synth      one card played monophonically: last-note priority, legato, RC glide, accent with its
//                   capacitor (successive accents climb), transistor-ladder filter: the bass of Penombre
//   String Machine  divide-down top-octave generator, phase-locked octaves, staircase saws of the divider chain,
//                   a keyer per key, formant networks (Violin, Viola, Cello, Horn) (StringMachine.h); its ensemble
//                   is the track's voice effect (vfx.chorus = Ensemble)
// Every card is a different circuit (tolerances from the instance seed, scaled by Wear), cards are assigned in
// rotation like a real poly, every note varies (Organic: start phases, contour timing, pitch, cutoff), every core
// drifts with its temperature. MPE: pressure -> cutoff and VCA, timbre -> cutoff, bend -> pitch.
#pragma once

#include <cstdint>
#include <vector>

#include "../../organic/Organic.h"
#include "../../presets/Preset.h"
#include "../Instrument.h"
#include "AnalogDsp.h"
#include "StringMachine.h"
#include "VoiceCard.h"

namespace pnb {

class Analog : public Instrument {
public:
    static constexpr const char* kId = "analog";
    static constexpr const char* kName = "Analog";

    enum Model { kPoly4 = 0, kPoly2, kMono, kStrings, kNumModels };
    enum Param {
        kModel = 0, kFilter,                                                                  // Model
        kRange, kSaw, kPulse, kTri, kSub, kPw, kPwm, kVco2, kWave2, kInterval, kDetune, kSync, kNoise,  // Oscillators
        kCutoff, kRes, kEnvAmt, kKeyTrack, kVelCut, kDrive, kMode2p, kLowCut,                 // Filter
        kFAttack, kFDecay, kFSustain, kFRelease,                                              // Filter envelope
        kAttack, kDecay, kSustain, kRelease, kVelAmp,                                         // Amp envelope
        kLfoRate, kLfoWave, kLfoDelay, kVibrato, kLfoCut,                                     // LFO
        kGlide, kGlideMode, kTrigger, kAccent,                                                // Glide / Mono
        kViolin, kViola, kCello, kHorn,                                                       // String machine
        kVoices, kSpread, kLevel,                                                             // Voices
        kLife, kWear,                                                                         // Organic
        kNumParams
    };
    static constexpr int kCards = 12;
    static constexpr int kStep = 16;  // internal samples per control step

    static void addParams(ParamBuilder& b);
    static const std::vector<Preset>& presets();

    Analog();
    void prepare(double sampleRate, int maxBlock) override;
    void reset() override;
    void setParams(const float* p) override;
    void noteOn(float note, float velocity) override;
    void noteOff(float note) override;
    void allNotesOff(bool hard) override;
    void process(float* outL, float* outR, int numSamples) override;
    /// Eco: host rate. High: 2x. Ultra: 4x (the filter stages, the mixer and the VCA are nonlinear).
    int oversampling(int quality) const override { return quality <= 0 ? 1 : (quality == 1 ? 2 : 4); }
    bool isSilent() const override;
    void setInstanceSeed(uint32_t seed) override;
    void noteExpression(float note, float pressure, float timbre, float bend) override;

    // ---- analysis (tests)
    int model() const { return model_; }
    int activeCards() const;
    /// Card playing a note (-1: none).
    int cardOf(float note) const;
    const analog::Card& card(int i) const { return cards_[i]; }
    const analog::StringMachine& strings() const { return strings_; }
    /// Deliberate static pitch error of card c's VCO 1 at a pitch (cents): tolerances of offset, scale and
    /// high-frequency tracking (what the tests remove to measure the synthesis itself).
    float cardCents(int c, float pitch) const;
    /// Deliberate static cutoff offset of card c (octaves).
    float cardCutOffset(int c) const;
    /// Test hook: gain applied before the output limiter. 1 in normal use.
    static float measureTrim;

private:
    struct Blk;
    void applyModelChange(int m);
    int filterOf(int model) const;
    float velGain(float v) const;
    void polyNoteOn(float note, float vel, const NoteVariation& v);
    void monoNoteOn(float note, float vel, const NoteVariation& v);
    void monoNoteOff(float note);
    void schedule(analog::Card& c, float note, float vel, const NoteVariation& v, bool steal);
    void beginNote(analog::Card& c);
    void setCardEnvelopes(analog::Card& c);
    void primeCard(analog::Card& c);
    void cardPitch(const analog::Card& c, float vib, float& dt1, float& dt2) const;
    float cardCut(const analog::Card& c) const;
    bool prepCard(analog::Card& c, const Blk& b);
    void filterStage(int n);
    void finishCard(analog::Card& c, int n, float* L, float* R);
    float lfoTick(int n);

    float fs_ = 96000.f, invFs_ = 1.f / 96000.f;
    bool prepared_ = false;
    float p_[kNumParams] = {};
    bool envDirty_ = true;
    int model_ = 0;
    Organic organic_;
    analog::BlepTable blep_;
    analog::Card cards_[kCards];
    /// One control step of a card: the filter input, coefficient and output, the contour, the VCA settings.
    struct Run {
        float x[kStep], g[kStep], y[kStep], a[kStep];
        float k0 = 0.f, dk = 0.f, m0 = 0.f, dm = 0.f, outG = 1.f, vg = 0.f, bleed = 0.f, pl = 1.f, pr = 1.f;
        bool live = false, done = false;
    };
    Run run_[kCards];
    Run idleRun_;              // an unused lane of the 4-card filter groups (silence, a quiet coefficient)
    float scratchY_[kStep];
    NoteVariation pendVar_[kCards];
    analog::StringMachine strings_;
    unsigned counter_ = 0;
    int rot_ = 0;               // rotating assignment pointer
    int lastCardOf_[128];       // the card that last played each key (Life 0: a repeated note returns to it)
    // mono
    float stack_[16];
    int stackN_ = 0;
    bool monoGate_ = false;
    float accCap_ = 0.f;        // the accent capacitor (charged by accented notes, slowly discharged)
    // LFO (one per instrument, as in the vintage polys)
    float lfoPhase_ = 0.f, lfoValue_ = 0.f, lfoRand_ = 0.f, lfoRandTarget_ = 0.f;
    double lfoClock_ = 1e9;     // seconds since the phrase began (LFO delay)
    Rng lfoRng_{0x1F0A55u};
    // smoothed globals (current values; ramps over each sub-block)
    float sSaw_ = 1.f, sPulse_ = 0.f, sTri_ = 0.f, sSub_ = 0.f, sVco2_ = 0.f, sNoise_ = 0.f, sTh_ = 0.5f;
    float sCut_ = 10.f, sRes_ = 0.f, sDrive_ = 0.3f, sLowCut_ = 10.f, sMode_ = 0.f;
    bool snap_ = true;
    // post
    OnePole lowCut_[2][2];
    DcBlocker dcL_, dcR_;
    float level_ = 1.f;
    float humSin_ = 0.f, humCos_ = 1.f, humS_ = 0.f, humC_ = 1.f;  // 50 Hz phasor and its per-sample rotation
    float makeup_ = 1.f, makeupFor_ = -1.f, levelGain_ = 1.f, levelFor_ = -1e9f;
    float bleed_ = 0.f, noiseFloor_ = 0.f, hum_ = 0.f, outFloor_ = 0.f, floorsFor_ = -1.f;
    Rng noiseRng_{0xA11A1061u};
    Drift tog_;                 // the string machine's clock
    float tail_ = 0.f;
    float mixL_[64] = {}, mixR_[64] = {};
    uint32_t seed_ = 0x0A7A1061u;
};

}  // namespace pnb
