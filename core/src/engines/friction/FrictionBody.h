// Penombre — "Friction" engine: instrument body (radiation of the bridge force, and the body modes the strings feel).
//
// The bridge force drives a bank of body modes written as complex one-pole resonators
//   z_k <- rho_k e^{i theta_k} z_k + (1 - rho_k) x,   radiated_L/R = sum_k gL/R_k Im(z_k)
// (a rotation per sample: well conditioned at low frequencies / high rates, retunable without bursts because the
// state is amplitude and phase). The modes are the signature low modes of the family (A0 cavity mode, CBR,
// B1-/B1+ corpus bending modes), a seeded dense region with alternating-sign gains, and the broad "bridge hill".
// A non-resonant direct path (high-passed force) completes the radiation.
//
// Two-way coupling (M2): the signature low modes are also appended to each string's modal system with their modal
// masses at the bridge (bridgeCouplingFor), coupled through a stiff bridge spring contact (closed-form solve): they
// shape the string's motion (wolf notes, bridge admittance); this bank shapes the radiation of the summed bridge force.
#pragma once

#include <cstdint>

#include "../../dsp/Dsp.h"
#include "ModalBowedString.h"

namespace pnb {
namespace friction {

constexpr int kBodyModes = 32;

enum BodyKind { kBodyViolin = 0, kBodyViola, kBodyCello, kBodyBass, kBodyNone, kNumBodyKinds };

/// The body as the bridge sees it, for the two-way coupling inside each string: the signature low modes
/// (A0, CBR, B1-, B1+) and the bridge hill, with their effective masses at the bridge. `amount` is Corps (0..1):
/// a livelier body is also a lighter one at the bridge, so Corps near 1 can produce a wolf note (cello B1 modes).
/// kind kBodyNone gives no coupling.
BridgeCoupling bridgeCouplingFor(int kind, float amount);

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
