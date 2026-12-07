// Penombre — "Friction" engine: instrument body (M1: one-way coupling from the bridge force).
//
// The bridge force drives a bank of body modes written as complex one-pole resonators
//   z_k <- rho_k e^{i theta_k} z_k + (1 - rho_k) x,   radiated_L/R = sum_k gL/R_k Im(z_k)
// (a rotation per sample: well conditioned at low frequencies / high rates, retunable without bursts because the
// state is amplitude and phase). The modes are the signature low modes of the family (A0 cavity mode, CBR,
// B1-/B1+ corpus bending modes), a seeded dense region with alternating-sign gains, and the broad "bridge hill".
// A non-resonant direct path (high-passed force) completes the radiation.
//
// M2 note: for bidirectional coupling the same modal data (frequency, damping, modal mass seen at the bridge) can be
// appended to the string's modal system; the bridge then becomes a second rank-1 contact (2x2 closed-form solve).
#pragma once

#include <cstdint>

#include "../../dsp/Dsp.h"

namespace pnb {
namespace friction {

constexpr int kBodyModes = 32;

enum BodyKind { kBodyViolin = 0, kBodyViola, kBodyCello, kBodyBass, kBodyNone, kNumBodyKinds };

class FrictionBody {
public:
    void prepare(float fs);
    void reset();
    /// kind: BodyKind, amount 0..1 (Corps: resonance Q and share of the resonant radiation).
    void design(int kind, float amount);
    /// in: bridge force (already scaled). Adds the radiated signal into L / R.
    void process(const float* in, float* L, float* R, int n);
    float level() const { return level_; }
    int kind() const { return kind_; }

private:
    float fs_ = 48000.f;
    int kind_ = -1, n_ = 0;
    float amount_ = -1.f;
    alignas(32) float zr_[kBodyModes] = {}, zi_[kBodyModes] = {};
    alignas(32) float cr_[kBodyModes] = {}, ci_[kBodyModes] = {};
    alignas(32) float b_[kBodyModes] = {}, gl_[kBodyModes] = {}, gr_[kBodyModes] = {};
    float hpA_ = 0.f, hpS_ = 0.f, dirG_ = 0.f, resG_ = 1.f;
    float lpA_ = 0.f, lpL_ = 0.f, lpR_ = 0.f;
    float x1_ = 0.f, xs_ = 0.f, aLow_ = 0.f, lowMix_ = 0.f;
    Svf svfL_, svfR_;
    float level_ = 0.f;
};

}  // namespace friction
}  // namespace pnb
