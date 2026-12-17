// Penombre — "Strings" engine: digital waveguide strings (docs/strings/README.md).
//
// BowedWG — a bowed string as two loops of travelling velocity waves meeting at the bow
// (McIntyre, Schumacher & Woodhouse 1983; Smith 1986; Woodhouse 2003):
//
//     bridge |<--------- A: beta P / 2 ---------->| bow |<---------- B: (1 - beta) P / 2 ---------->| finger / nut
//
//   * each loop is one fractional delay line (Lagrange cubic read) with its end reflection: -g (1 - p) / (1 - p z^-1),
//     the string's frequency-dependent losses split between the two ends (design from the decay time of the fundamental
//     and of a high partial). The phase delay of the reflections at f0 is taken off the lines: the loop is exactly
//     one period long at the played pitch (fractional MIDI notes are exact);
//   * torsional waves (Woodhouse & Gallucio; Serafin & Smith): a second, faster and lossier pair of loops. The bow grips
//     the string's surface, whose velocity is transverse + torsional: torsion adds an admittance at the contact and
//     absorbs the irregular slips (smoother, more stable Helmholtz motion);
//   * the bow junction: the string velocity at the contact is v = v_h + Y f (v_h: incoming waves, Y = 1 / (2 Z)
//     (+ torsion)). Friction: hyperbolic law mu(u) = mu_d + (mu_s - mu_d) v0 / (v0 + u) (u: sliding speed) with a
//     simplified thermal softening of the rosin (Smith & Woodhouse 2000: the friction falls as the contact heats during
//     each slip) and rosin-grain noise. Stick while the force needed stays under F mu_s; slip speed = the larger root of
//     u + c mu(u) = |v_h - v_b| (c = Y F; closed form, a quadratic); hysteresis: a slipping contact keeps slipping while
//     that root exists (Friedlander / McIntyre-Woodhouse rule). Energy: |reflections| < 1, the junction only exchanges
//     work with the moving bow: stable for any bow input.
//   * an external force at the bow point (col legno: the wood of the bow striking).
//   * output: force on the bridge, Z (incoming - reflected) at the bridge end.
//
// PluckedSDL — a plucked string (finger, nail, plectrum, harp, pizzicato) as two single-delay loops, one per
// polarisation (vertical: towards the soundboard, coupled to the body, faster decay; horizontal: slower; slightly
// different lengths: beats and double decay, Weinreich 1977). Excitation: the finger releases the string over a release
// time (Cuzzucoli & Lombardo 1999; Evangelista & Eckerholm 2010): a raised-cosine velocity pulse and its reflection from
// the far end (comb at the plucking point, sin(n pi beta)), plus a short nail / plectrum noise. Tension modulation makes
// loud plucks start slightly sharp (Tolonen, Valimaki & Karjalainen 2000).
//
// Real-time safe: the lines live in memory given by the owner (attach); no allocation here.
#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>

#include "../../dsp/Dsp.h"

namespace pnb {
namespace strings {

/// Power-of-two circular buffer (memory owned elsewhere). Delay 1 = the last sample written.
struct Line {
    float* buf = nullptr;
    int mask = 0, w = 0;
    void attach(float* mem, int size) { buf = mem; mask = size - 1; w = 0; }
    void clear() { if (buf) std::memset(buf, 0, sizeof(float) * (size_t)(mask + 1)); w = 0; }
    void scale(float g) { for (int i = 0; i <= mask; ++i) buf[i] *= g; }
    inline void write(float x) { buf[w] = x; w = (w + 1) & mask; }
    inline float tap(int k) const { return buf[(w - k) & mask]; }
    /// Lagrange 3rd order, d >= 2.
    inline float readCubic(float d) const {
        const int i = (int)d;
        const float f = d - (float)i;
        const float xm1 = buf[(w - i + 1) & mask], x0 = buf[(w - i) & mask];
        const float x1 = buf[(w - i - 1) & mask], x2 = buf[(w - i - 2) & mask];
        const float fm1 = f - 1.f, fm2 = f - 2.f, fp1 = f + 1.f;
        const float a = fm1 * fm2, b = fp1 * f;
        return -0.16666667f * f * a * xm1 + 0.5f * fp1 * a * x0 - 0.5f * b * fm2 * x1 + 0.16666667f * b * fm1 * x2;
    }
    /// Linear, d >= 1.
    inline float readLinear(float d) const {
        const int i = (int)d;
        const float f = d - (float)i;
        const float a = buf[(w - i) & mask], b = buf[(w - i - 1) & mask];
        return a + (b - a) * f;
    }
};

/// One-pole loss filter H(z) = g (1 - p) / (1 - p z^-1) meeting |H(w0)| = G0 and |H(w1)| = G1 (G1 <= G0).
struct Loss { float g = 1.f, p = 0.f; };
Loss designLoss(float G0, float w0, float G1, float w1);
/// Phase delay (samples) of 1 / (1 - p z^-1) at w (rad/sample).
inline float onePoleDelay(float p, float w) {
    if (p <= 0.f || w <= 0.f) return p / (1.f - p);
    return std::atan2(p * std::sin(w), 1.f - p * std::cos(w)) / w;
}
/// Round-trip gain of a string whose partial at f (Hz) has decay time t60 (s), period f0.
inline float loopGain(float t60, float f0) { return std::pow(10.f, -3.f / (std::max(t60, 1e-3f) * std::max(f0, 1.f))); }

/// Fast white noise (LCG), -1..1.
struct Noise {
    uint32_t s = 22222u;
    inline float next() { s = s * 1664525u + 1013904223u; return (float)(int32_t)s * (1.f / 2147483648.f); }
};

// ---------------------------------------------------------------------------
struct BowedSetup {
    float Z = 0.3f;              // characteristic impedance (kg/s)
    Loss loss;                   // per-end reflection loss (designed for the whole loop by the owner)
    bool torsion = false;
    float torsRatio = 4.5f;      // torsional / transverse wave speed
    float torsRho = 0.35f;       // Y_torsion / Y_transverse at the contact
    float torsG = 0.96f;         // per-end torsional reflection gain
    float muS = 0.8f, muD = 0.35f, v0 = 0.1f;
    float thermal = 0.f;         // thermal softening (relative friction drop of hot rosin, 0..0.4)
    float thermTau = 1.2e-3f;    // contact temperature time constant (s)
    float pRef = 0.02f;          // frictional power (W) giving a unit contact temperature
    float noiseHz = 3500.f;      // rosin noise bandwidth
    float hairK = 0.f;           // bow-hair tangential stiffness (N/m); 0 = rigid hair
    float hairR = 1.f;           // bow-hair damping (N s/m)
    bool cubic = true;           // Lagrange 3rd-order fractional delays (false: linear, cheaper: Eco quality)
};

class BowedWG {
public:
    /// Memory: 4 lines of `lineSize` floats (power of two).
    void attach(float* mem, int lineSize);
    void prepare(float fs);
    void clear();
    void setup(const BowedSetup& s);
    /// Seeds the rosin noise.
    void seed(uint32_t s) { nz_.s = s * 2654435761u + 12345u; }
    /// Geometry reached at the end of the next process() call: period P (samples, the played pitch), bow position
    /// beta (relative to the vibrating length, from the bridge). jump: start there (no ramp).
    void setGeometry(float period, float beta, bool jump);
    /// Renders n samples: bow velocity vb (m/s, signed) and force F (N) ramp linearly from their previous values to
    /// vb1, F1; nz = relative rosin-noise level (ramped); ext = force pulse at the bow (N, may be null).
    /// Adds the bridge force (N) to out.
    void process(int n, float vb1, float F1, float nz1, const float* ext, float* out);
    /// Sets the per-end loss now (ramped over the next block).
    void setLoss(const Loss& l) { lossT_ = l; }

    // ---- analysis
    /// Mean interval (samples) between the last `k` (<= 8) slip onsets, 0 when not available or irregular.
    float slipPeriod(int k, float expected) const;
    unsigned slips() const { return slips_; }
    float vb() const { return vb_; }
    float force() const { return F_; }
    float beta() const { return beta_; }
    float period() const { return period_; }
    bool stuck() const { return stuck_; }
    float temperature() const { return T_; }
    float energy() const;  // sum of squares of the line contents (relative)
    float minPeriod() const { return minP_; }

private:
    void computeDelays(float period, float beta, float& dA, float& dN, float& tA, float& tN);
    void run(int n, float vb1, float F1, float nz1, const float* ext, float* out);
    Line lb_, ln_, tb_, tn_;
    int lineSize_ = 0;
    float fs_ = 48000.f;
    BowedSetup s_;
    float Y_ = 1.f, Ytot_ = 1.f, Zt_ = 1.f;
    Loss loss_, lossT_;
    float ya_ = 0.f, yn_ = 0.f;  // reflection filter states
    float dA_ = 10.f, dN_ = 10.f, tA_ = 2.f, tN_ = 2.f;
    float period_ = 100.f, beta_ = 0.1f, minP_ = 8.f;
    float pd_ = 0.f, pdP_ = -1.f, pdPeriod_ = -1.f;  // cached phase delay of the reflections
    float vb_ = 0.f, F_ = 0.f, nzA_ = 0.f;
    float T_ = 0.f, kT_ = 0.f;
    float hairY_ = 0.f;  // hair deflection (m)
    float nl_ = 0.f, kN_ = 0.2f;
    bool stuck_ = true;
    Noise nz_;
    // slip-onset times (samples) for the player's ear
    double clock_ = 0.0;
    double onset_[9] = {};
    unsigned slips_ = 0;
};

// ---------------------------------------------------------------------------
struct PluckSetup {
    Loss lossV, lossH;           // per-period loss of each polarisation
    float detune = 1.0005f;      // horizontal / vertical period ratio
    float outH = 0.35f;          // radiation of the horizontal polarisation relative to the vertical
    float glide = 0.f;           // tension-modulation pitch rise (relative frequency at unit amplitude^2)
};

class PluckedSDL {
public:
    void attach(float* mem, int lineSize);  // 2 lines
    void prepare(float fs);
    void clear();
    void setup(const PluckSetup& s);
    void setPeriod(float period, bool jump);
    /// Starts a pluck: amplitude (velocity-wave units), pluck position beta (relative, from the bridge), release time
    /// (s), polarisation angle (rad, 0 = parallel to the soundboard), nail / plectrum noise (0..1), seed.
    /// The string keeps a part `keep` of its current vibration (re-plucking a ringing string).
    void pluck(float amp, float beta, float release, float angle, float noise, uint32_t seed, float keep);
    /// Damping of the loop (1 = free, < 1 extra loss per period), ramped over the next block.
    void setDamping(float perPeriod) { dampT_ = perPeriod; }
    void process(int n, float* out);
    float energy() const;
    float period() const { return period_; }

private:
    Line lv_, lh_;
    int lineSize_ = 0;
    float fs_ = 48000.f;
    PluckSetup s_;
    float period_ = 100.f, dV_ = 100.f, dH_ = 100.f;
    float yv_ = 0.f, yh_ = 0.f;
    float damp_ = 1.f, dampT_ = 1.f;
    // excitation
    float exT_ = 1e9f, exW_ = 10.f, exComb_ = 20.f, exAmp_ = 0.f, exV_ = 1.f, exH_ = 0.f;
    float nzAmp_ = 0.f, nzDec_ = 0.f, nzLp_ = 0.f, nzHp_ = 0.f;
    Noise nz_;
    float env_ = 0.f, amp0_ = 1e-6f, glideNow_ = 0.f;
};

}  // namespace strings
}  // namespace pnb
