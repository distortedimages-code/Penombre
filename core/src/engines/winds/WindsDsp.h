// Penombre — "Winds": small DSP pieces of the wind models (docs/winds/README.md).
//
// Line       power-of-two delay line, integer and 4-point Lagrange reads (smooth under modulation)
// Bore       digital waveguide of an air column: excitation end <-> (register vent) <-> far end, with the
//            loop filters of the far end (visco-thermal losses + radiation, tone-hole lattice cutoff), an optional
//            register vent (a small side hole at a pressure node of the wanted mode, Benade's register key) and
//            the wave arriving at the far end (what the bell / the first open holes radiate).
// Loop-filter design and complex responses, so that the loop of every note is tuned EXACTLY at its frequency
// (the phase of the filters, the vent and the lumped elements of the excitation end are taken out of the delay).
#pragma once

#include <cmath>
#include <complex>
#include <cstdint>
#include <vector>

#include "../../dsp/Dsp.h"

namespace pnb {
namespace winds {

using cpx = std::complex<double>;

/// Delay line. push() writes; tap(k) = sample written k pushes ago (0 = latest).
/// A path of total delay D samples (written at n, read at n + D BEFORE the push of n + D) reads tap(D - 1).
class Line {
public:
    void init(int maxDelay) {
        int n = 8;
        while (n < maxDelay + 8) n <<= 1;
        buf_.assign((size_t)n, 0.f);
        mask_ = n - 1;
        w_ = 0;
    }
    void clear() { std::fill(buf_.begin(), buf_.end(), 0.f); }
    int capacity() const { return mask_ - 6; }
    inline void push(float x) { w_ = (w_ + 1) & mask_; buf_[(size_t)w_] = x; }
    inline float tap(int k) const { return buf_[(size_t)((w_ - k) & mask_)]; }
    /// Read of a path delay D >= 2 (fractional): 4-point Lagrange around D - 1.
    inline float lagrange(float D) const {
        const float q = D - 1.f;
        const int i = (int)q;
        const float f = q - (float)i;
        const float xm = tap(i - 1), x0 = tap(i), x1 = tap(i + 1), x2 = tap(i + 2);
        const float fm1 = f - 1.f, fm2 = f - 2.f, fp1 = f + 1.f;
        return xm * (-f * fm1 * fm2 * (1.f / 6.f)) + x0 * (fp1 * fm1 * fm2 * 0.5f) + x1 * (-fp1 * f * fm2 * 0.5f) +
               x2 * (fp1 * f * fm1 * (1.f / 6.f));
    }
    /// Linear read of a path delay D >= 1.
    inline float linear(float D) const {
        const float q = D - 1.f;
        const int i = (int)q;
        const float f = q - (float)i;
        const float a = tap(i), b = tap(i + 1);
        return a + (b - a) * f;
    }

private:
    std::vector<float> buf_;
    int mask_ = 7, w_ = 0;
};

// ---------------------------------------------------------------------------------------------------------------
/// One-pole low-pass y = b x + a y1 (DC gain b / (1 - a)).
struct OnePoleLp {
    float b = 1.f, a = 0.f, y = 0.f;
    inline float tick(float x) { y = b * x + a * y; return y; }
    cpx response(double w) const { return cpx(b, 0.0) / (1.0 - (double)a * std::exp(cpx(0.0, -w))); }
};

/// Biquad (direct form I, normalised a0 = 1) with its complex response.
struct Bq {
    float b0 = 1.f, b1 = 0.f, b2 = 0.f, a1 = 0.f, a2 = 0.f;
    float x1 = 0.f, x2 = 0.f, y1 = 0.f, y2 = 0.f;
    inline float tick(float x) {
        const float y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1; x1 = x; y2 = y1; y1 = y;
        return y;
    }
    void reset() { x1 = x2 = y1 = y2 = 0.f; }
    void lowpass(double f, double q, double fs) {
        const double w = kTwoPi * std::min(f, 0.45 * fs) / fs, c = std::cos(w), al = std::sin(w) / (2.0 * q);
        const double a0 = 1.0 + al;
        b0 = (float)((1.0 - c) * 0.5 / a0); b1 = (float)((1.0 - c) / a0); b2 = b0;
        a1 = (float)(-2.0 * c / a0); a2 = (float)((1.0 - al) / a0);
    }
    void highpass(double f, double q, double fs) {
        const double w = kTwoPi * std::min(f, 0.45 * fs) / fs, c = std::cos(w), al = std::sin(w) / (2.0 * q);
        const double a0 = 1.0 + al;
        b0 = (float)((1.0 + c) * 0.5 / a0); b1 = (float)(-(1.0 + c) / a0); b2 = b0;
        a1 = (float)(-2.0 * c / a0); a2 = (float)((1.0 - al) / a0);
    }
    void bandpass(double f, double q, double fs) {  // peak gain 1
        const double w = kTwoPi * std::min(f, 0.45 * fs) / fs, c = std::cos(w), al = std::sin(w) / (2.0 * q);
        const double a0 = 1.0 + al;
        b0 = (float)(al / a0); b1 = 0.f; b2 = (float)(-al / a0);
        a1 = (float)(-2.0 * c / a0); a2 = (float)((1.0 - al) / a0);
    }
    void peak(double f, double q, double db, double fs) {
        const double A = std::pow(10.0, db / 40.0), w = kTwoPi * std::min(f, 0.45 * fs) / fs;
        const double c = std::cos(w), al = std::sin(w) / (2.0 * q), a0 = 1.0 + al / A;
        b0 = (float)((1.0 + al * A) / a0); b1 = (float)(-2.0 * c / a0); b2 = (float)((1.0 - al * A) / a0);
        a1 = (float)(-2.0 * c / a0); a2 = (float)((1.0 - al / A) / a0);
    }
    cpx response(double w) const {
        const cpx z1 = std::exp(cpx(0.0, -w)), z2 = z1 * z1;
        return ((double)b0 + (double)b1 * z1 + (double)b2 * z2) / (1.0 + (double)a1 * z1 + (double)a2 * z2);
    }
};

/// One-pole loss filter g (1 - a) / (1 - a z^-1) whose magnitude is G1 at w1 and G2 at w2 (G2 <= G1 < 1).
inline OnePoleLp designLoss(double G1, double w1, double G2, double w2, double maxA = 0.995) {
    OnePoleLp f;
    G1 = std::min(G1, 0.99995);
    G2 = std::min(G2, G1 * 0.99999);
    const double r = (G1 * G1) / (G2 * G2), c1 = std::cos(w1), c2 = std::cos(w2);
    // (1 - r) a^2 + 2 (r c1 - c2) a + (1 - r) = 0
    const double A = 1.0 - r, B = 2.0 * (r * c1 - c2), C = 1.0 - r;
    double a = 0.0;
    if (std::fabs(A) > 1e-12) {
        const double disc = std::max(0.0, B * B - 4.0 * A * C);
        const double r1 = (-B + std::sqrt(disc)) / (2.0 * A), r2 = (-B - std::sqrt(disc)) / (2.0 * A);
        a = (r1 >= 0.0 && r1 < 1.0) ? r1 : ((r2 >= 0.0 && r2 < 1.0) ? r2 : 0.0);
    }
    a = std::min(a, maxA);
    const double mag1 = (1.0 - a) / std::sqrt(1.0 - 2.0 * a * c1 + a * a);
    const double g = G1 / std::max(mag1, 1e-9);
    f.a = (float)a;
    f.b = (float)(g * (1.0 - a));
    return f;
}

/// Phase delay (samples) of a response at w (positive = delay).
inline double phaseDelay(cpx h, double w) { return -std::arg(h) / w; }

// ---------------------------------------------------------------------------------------------------------------
/// The air column as a digital waveguide. Wave variables are pressure waves, normalised by the excitation.
/// Without vent: one loop line (round trip D) and the far-end filter. With a vent at l1 samples from the
/// excitation: lines A (excitation -> vent), A' (vent -> excitation), B (vent -> far end -> vent).
struct Bore {
    Line A, Ab, B;
    int l1 = 0;               // one-way samples to the vent (0 = no vent)
    float D = 64.f;           // round-trip delay of B (fractional, samples): read with Lagrange
    float Dt = 64.f;          // target of D (glides)
    float endSign = -1.f;     // -1 open far end, +1 stopped (closed) far end
    OnePoleLp loss;           // visco-thermal + radiation losses of the round trip
    Bq lattice;               // tone-hole lattice cutoff (2nd order)
    bool useLattice = true;
    // vent: hole inertance mu (seconds, normalised by the bore impedance), resistance rh, open amount
    float ventMu = 1e9f, ventRh = 0.f, ventK1 = 0.f, ventK2 = 0.f, ventK3 = 1.f;
    float ventW = 0.f, ventP = 0.f;
    // far-end tap (what the bell / the open holes radiate) and its previous value
    float tapOut = 0.f, tapPrev = 0.f;
    int tapD = 32;

    void init(int maxDelay, bool withVent) {
        B.init(maxDelay);
        A.init(withVent ? maxDelay / 2 + 8 : 8);
        Ab.init(withVent ? maxDelay / 2 + 8 : 8);
    }
    void clear() {
        A.clear(); Ab.clear(); B.clear();
        loss.y = 0.f;
        lattice.reset();
        ventW = ventP = 0.f;
        tapOut = tapPrev = 0.f;
    }
    /// Vent coefficients for a sample period T (seconds) and an open amount 0..1 (0 = closed).
    void setVent(float muOpen, float rh, float open, float T) {
        const float mu = open > 1e-4f ? muOpen / open : 1e9f;
        ventMu = mu;
        ventRh = rh * open;
        ventMuSamples = mu > 1e8f ? 1e9f : mu / T;
        const float d = mu / T + 0.5f * ventRh + 0.25f;
        ventK3 = 1.f / d;
        ventK1 = 0.5f * ventK3;
        ventK2 = (mu / T - 0.5f * ventRh) * ventK3;
    }
    inline float endFilter(float x) {
        float y = loss.tick(x);
        if (useLattice) y = lattice.tick(y);
        return endSign * y;
    }
    /// The wave arriving at the excitation end now.
    inline float ret() { return l1 > 0 ? Ab.tap(l1 - 1) : endFilter(B.lagrange(D)); }
    /// The excitation sends `pin` into the bore.
    inline void push(float pin) {
        if (l1 > 0) {
            const float a = A.tap(l1 - 1);                 // from the excitation side
            const float b = endFilter(B.lagrange(D));     // from the far side
            const float S = a + b;
            const float w = ventK1 * (S + ventP) + ventK2 * ventW;  // normalised hole flow (trapezoidal inertance)
            const float pJ = S - 0.5f * w;
            ventW = w;
            ventP = pJ;
            Ab.push(pJ - a);
            B.push(pJ - b);
            A.push(pin);
            tapPrev = tapOut;
            tapOut = B.tap(tapD);
        } else {
            B.push(pin);
            tapPrev = tapOut;
            tapOut = B.tap(tapD);
        }
    }
    /// Loop response seen from the excitation end at w (rad/sample) for a given B delay, without the excitation's
    /// own lumped elements. Used to tune the loop exactly.
    cpx loopResponse(double w, double dB) const {
        const cpx end = (double)endSign * loss.response(w) * (useLattice ? lattice.response(w) : cpx(1.0, 0.0));
        const cpx RB = end * std::exp(cpx(0.0, -w * dB));
        if (l1 <= 0) return RB;
        // shunt hole between two equal waveguides (admittances normalised by the bore's): bilinear s T
        const cpx z = std::exp(cpx(0.0, w));
        const cpx sT = 2.0 * (z - 1.0) / (z + 1.0);
        const cpx Yh = ventMuSamples > 1e8f ? cpx(0.0, 0.0) : 1.0 / ((double)ventMuSamples * sT + (double)ventRh);
        const cpx Yr = (1.0 - RB) / (1.0 + RB) + Yh;
        const cpx RJ = (1.0 - Yr) / (1.0 + Yr);
        return RJ * std::exp(cpx(0.0, -2.0 * w * (double)l1));
    }
    float ventMuSamples = 1e9f;  // mu / T (for loopResponse)
};

}  // namespace winds
}  // namespace pnb
