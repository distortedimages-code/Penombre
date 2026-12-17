// Penombre — room-acoustics measurements for the voice effects tests (docs/VOICE_FX.md).
//  * T60 per octave band: Schroeder backward integration, line fit between -5 and -25 dB (T20, ISO 3382).
//  * Normalised echo density profile (Abel & Huang 2006): fraction of samples beyond one standard deviation
//    in a 20 ms Hann window, divided by erfc(1/sqrt 2); 1 = Gaussian (fully diffuse) reverberation.
//  * Flutter: normalised autocorrelation of the late tail (decay removed), largest value at lags 2..250 ms.
//  * Isolated modes: Welch spectrum of the late tail against its 1/3-octave smoothed version (largest peak, dB).
//  * Inter-channel correlation of the tail.
//  * Pitch wobble: frequency of a sine through the effect, per 100 ms window (zero-padded FFT, parabolic peak).
#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

#include "../../core/src/dsp/Dsp.h"

namespace pnbm {

inline void fft(std::vector<std::complex<double>>& a, bool inverse) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const double ang = 2 * M_PI / (double)len * (inverse ? 1 : -1);
        const std::complex<double> wl(std::cos(ang), std::sin(ang));
        for (size_t i = 0; i < n; i += len) {
            std::complex<double> w(1);
            for (size_t j = 0; j < len / 2; ++j) {
                const auto u = a[i + j], v = a[i + j + len / 2] * w;
                a[i + j] = u + v;
                a[i + j + len / 2] = u - v;
                w *= wl;
            }
        }
    }
    if (inverse)
        for (auto& x : a) x /= (double)n;
}

/// Octave band (two cascaded RBJ band-passes, Q = sqrt 2).
inline std::vector<float> octaveBand(const std::vector<float>& x, float fc, float sr) {
    pnb::Biquad a, b;
    a.set(pnb::Biquad::BandPass, fc, 1.414f, 0.f, sr);
    b.set(pnb::Biquad::BandPass, fc, 1.414f, 0.f, sr);
    std::vector<float> y(x.size());
    for (size_t i = 0; i < x.size(); ++i) y[i] = b.tick(a.tick(x[i]));
    return y;
}

/// T60 (s) from the Schroeder curve of `x`, fitted between dbHi and dbLo (T20: -5 .. -25 dB).
inline double t60(const std::vector<float>& x, float sr, double dbHi = -5.0, double dbLo = -25.0) {
    std::vector<double> e(x.size());
    double acc = 0.0;
    for (size_t i = x.size(); i-- > 0;) { acc += (double)x[i] * x[i]; e[i] = acc; }
    if (acc <= 0.0) return 0.0;
    double sx = 0, sy = 0, sxx = 0, sxy = 0;
    int n = 0;
    for (size_t i = 0; i < e.size(); ++i) {
        const double db = 10.0 * std::log10(std::max(e[i] / acc, 1e-30));
        if (db > dbHi) continue;
        if (db < dbLo) break;
        const double t = (double)i / sr;
        sx += t; sy += db; sxx += t * t; sxy += t * db; ++n;
    }
    if (n < 10) return 0.0;
    const double slope = (n * sxy - sx * sy) / (n * sxx - sx * sx);
    return slope < 0.0 ? -60.0 / slope : 0.0;
}

inline double bandT60(const std::vector<float>& L, const std::vector<float>& R, float fc, float sr) {
    std::vector<float> m(L.size());
    for (size_t i = 0; i < L.size(); ++i) m[i] = 0.5f * (L[i] + R[i]);
    return t60(octaveBand(m, fc, sr), sr);
}

/// Normalised echo density profile, one value per `hopMs`.
inline std::vector<double> echoDensity(const std::vector<float>& x, float sr, double winMs = 20.0, double hopMs = 1.0) {
    const int W = (int)(winMs * 0.001 * sr), H = std::max(1, (int)(hopMs * 0.001 * sr));
    std::vector<double> w((size_t)W);
    double sw = 0;
    for (int i = 0; i < W; ++i) { w[(size_t)i] = 0.5 - 0.5 * std::cos(2 * M_PI * (i + 0.5) / W); sw += w[(size_t)i]; }
    for (auto& v : w) v /= sw;
    const double erfcInv = 1.0 / std::erfc(1.0 / std::sqrt(2.0));
    std::vector<double> out;
    for (size_t s = 0; s + (size_t)W <= x.size(); s += (size_t)H) {
        double var = 0;
        for (int i = 0; i < W; ++i) var += w[(size_t)i] * (double)x[s + (size_t)i] * x[s + (size_t)i];
        const double sd = std::sqrt(var);
        double c = 0;
        for (int i = 0; i < W; ++i) if (std::fabs(x[s + (size_t)i]) > sd) c += w[(size_t)i];
        out.push_back(c * erfcInv);
    }
    return out;
}
/// Time (ms, window centre) at which the echo density first reaches `level`, measured from the first sound.
inline double mixingTimeMs(const std::vector<float>& x, float sr, double level = 0.9) {
    size_t first = 0;
    while (first < x.size() && std::fabs(x[first]) < 1e-7f) ++first;
    std::vector<float> y(x.begin() + (long)first, x.end());
    const auto ed = echoDensity(y, sr);
    for (size_t k = 0; k < ed.size(); ++k)
        if (ed[k] >= level) return (double)k + 10.0;
    return 1e9;
}
inline double meanEchoDensity(const std::vector<float>& x, float sr, double fromS, double toS) {
    const auto ed = echoDensity(x, sr);
    double s = 0; int n = 0;
    for (size_t k = (size_t)(fromS * 1000); k < std::min(ed.size(), (size_t)(toS * 1000)); ++k) { s += ed[k]; ++n; }
    return n ? s / n : 0.0;
}

/// Late tail with the exponential decay removed (T60 = t60 s), from t0 to t1 seconds.
inline std::vector<float> flattenedTail(const std::vector<float>& x, float sr, double t0, double t1, double t60s) {
    std::vector<float> y;
    const size_t a = (size_t)(t0 * sr), b = std::min(x.size(), (size_t)(t1 * sr));
    for (size_t i = a; i < b; ++i) y.push_back((float)(x[i] * std::pow(10.0, 3.0 * ((double)i / sr) / t60s)));
    return y;
}

/// Largest |normalised autocorrelation| at lags in [loMs, hiMs] of the spectrally whitened signal (its power
/// spectrum divided by its 1/3-octave average, so that the colour of the tail does not count: only a fine
/// periodic structure (flutter echo, comb) gives a peak).
inline double maxAutocorr(const std::vector<float>& y, float sr, double loMs = 2.0, double hiMs = 250.0) {
    size_t n = 1;
    while (n < 2 * y.size()) n <<= 1;
    std::vector<std::complex<double>> a(n);
    for (size_t i = 0; i < y.size(); ++i) a[i] = y[i];
    fft(a, false);
    std::vector<double> p(n / 2 + 1), c(n / 2 + 2, 0.0);
    for (size_t k = 0; k <= n / 2; ++k) p[k] = std::norm(a[k]);
    for (size_t k = 0; k <= n / 2; ++k) c[k + 1] = c[k] + p[k];
    const double df = sr / (double)n;
    for (size_t k = 0; k <= n / 2; ++k) {
        const double f = std::max(k * df, 20.0);
        size_t lo = (size_t)(f * std::pow(2.0, -1.0 / 6) / df), hi = std::min(n / 2, (size_t)(f * std::pow(2.0, 1.0 / 6) / df));
        if (hi <= lo) hi = lo + 1;
        const double m = (c[std::min(hi, n / 2) + 1] - c[lo]) / (double)(std::min(hi, n / 2) + 1 - lo);
        const double w = (k * df < 40.0 || k * df > 0.45 * sr) ? 0.0 : 1.0 / std::max(m, 1e-30);
        a[k] = p[k] * w;
        if (k > 0 && k < n / 2) a[n - k] = a[k];
    }
    fft(a, true);
    const double r0 = a[0].real();
    double mx = 0;
    for (size_t l = (size_t)(loMs * 0.001 * sr); l <= (size_t)(hiMs * 0.001 * sr) && l < y.size(); ++l) {
        const double norm = (double)y.size() / (double)(y.size() - l);  // unbiased
        mx = std::max(mx, std::fabs(a[l].real() / r0 * norm));
    }
    return mx;
}

/// Largest peak (dB) of the Welch spectrum over its 1/3-octave smoothed version, between f0 and f1.
inline double spectralPeakDb(const std::vector<float>& y, float sr, double f0 = 200.0, double f1 = 5000.0, int seg = 8192) {
    std::vector<double> psd((size_t)seg / 2 + 1, 0.0);
    int count = 0;
    for (size_t s = 0; s + (size_t)seg <= y.size(); s += (size_t)seg / 2) {
        std::vector<std::complex<double>> a((size_t)seg);
        for (int i = 0; i < seg; ++i) a[(size_t)i] = y[s + (size_t)i] * (0.5 - 0.5 * std::cos(2 * M_PI * i / seg));
        fft(a, false);
        for (size_t k = 0; k < psd.size(); ++k) psd[k] += std::norm(a[k]);
        ++count;
    }
    if (!count) return 0.0;
    double worst = -100.0;
    const double df = sr / (double)seg;
    for (size_t k = (size_t)(f0 / df); k <= (size_t)(f1 / df) && k < psd.size(); ++k) {
        const double f = k * df;
        const size_t lo = (size_t)(f * std::pow(2.0, -1.0 / 6) / df), hi = (size_t)(f * std::pow(2.0, 1.0 / 6) / df);
        double m = 0; int c = 0;
        for (size_t j = lo; j <= hi && j < psd.size(); ++j) { m += psd[j]; ++c; }
        m /= std::max(1, c);
        worst = std::max(worst, 10.0 * std::log10(psd[k] / std::max(m, 1e-30)));
    }
    return worst;
}

inline double correlation(const std::vector<float>& a, const std::vector<float>& b, size_t i0, size_t i1) {
    double ab = 0, aa = 0, bb = 0;
    for (size_t i = i0; i < std::min(i1, a.size()); ++i) { ab += (double)a[i] * b[i]; aa += (double)a[i] * a[i]; bb += (double)b[i] * b[i]; }
    return ab / std::sqrt(std::max(aa * bb, 1e-300));
}

/// Frequency (Hz) of the strongest peak near f0 in each 100 ms window of x between t0 and t1.
inline std::vector<double> peakTrack(const std::vector<float>& x, float sr, double f0, double t0, double t1) {
    const int W = (int)(0.1 * sr), Z = 8;
    size_t n = 1;
    while (n < (size_t)(W * Z)) n <<= 1;
    std::vector<double> out;
    for (size_t s = (size_t)(t0 * sr); s + (size_t)W <= std::min(x.size(), (size_t)(t1 * sr)); s += (size_t)W / 2) {
        std::vector<std::complex<double>> a(n);
        for (int i = 0; i < W; ++i) a[(size_t)i] = x[s + (size_t)i] * (0.5 - 0.5 * std::cos(2 * M_PI * i / W));
        fft(a, false);
        const double df = sr / (double)n;
        const size_t lo = (size_t)(f0 * 0.9 / df), hi = (size_t)(f0 * 1.1 / df);
        size_t best = lo;
        for (size_t k = lo; k <= hi; ++k) if (std::abs(a[k]) > std::abs(a[best])) best = k;
        const double ym = std::log(std::abs(a[best - 1]) + 1e-30), y0 = std::log(std::abs(a[best]) + 1e-30),
                     yp = std::log(std::abs(a[best + 1]) + 1e-30);
        const double d = 0.5 * (ym - yp) / (ym - 2 * y0 + yp);
        out.push_back(((double)best + d) * df);
    }
    return out;
}

}  // namespace pnbm
