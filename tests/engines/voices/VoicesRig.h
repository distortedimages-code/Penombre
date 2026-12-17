// Penombre — Voices tests: host simulation and measurement helpers (tests/engines/voices/test_voices.cpp).
#pragma once

#include <algorithm>
#include <complex>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#include "../../../core/src/dsp/Oversampler.h"
#include "../../../core/src/engines/voices/Voices.h"
#include "../../TestUtil.h"

namespace vt {

using namespace pnb;

/// Host simulation: 32-sample host blocks split at the events (as Engine does), oversampled engine + decimation.
struct Rig {
    ParamLayout layout;
    std::vector<float> P;
    Voices eng;
    int os = 1;
    double host = 48000.0;
    Oversampler dL, dR;
    std::vector<float> iL, iR;
    struct Ev { double t; int type; float a, b, c, d; };
    std::vector<Ev> ev;
    std::function<void(double, Voices&)> hook;

    explicit Rig(int quality = 1, double hostRate = 48000.0, uint32_t seed = 0x50454E4Fu) : host(hostRate) {
        P = pnbtest::defaultParams(Voices::addParams, layout, "t1.voices.");
        eng.setInstanceSeed(seed);
        os = eng.oversampling(quality);
        eng.prepare(host * os, 32 * os);
        eng.setParams(P.data());
        dL.prepare(os, 32);
        dR.prepare(os, 32);
        iL.resize((size_t)(32 * os));
        iR.resize((size_t)(32 * os));
    }
    int idx(const char* id) const {
        const int i = layout.indexOf(std::string("t1.voices.") + id);
        if (i < 0) std::printf("  ?? unknown parameter %s\n", id);
        return i;
    }
    void set(const char* id, float v) { const int i = idx(id); if (i >= 0) P[(size_t)i] = v; }
    float get(const char* id) const { const int i = idx(id); return i >= 0 ? P[(size_t)i] : 0.f; }
    /// Applies a preset: defaults first, then its values (voice effects and body are not part of this engine).
    void preset(const Preset& pr) {
        for (int i = 0; i < layout.size(); ++i) P[(size_t)i] = layout.def(i).def;
        for (const auto& v : pr.values) {
            if (!std::strncmp(v.id, "vfx.", 4) || !std::strncmp(v.id, "mix.", 4)) continue;
            set(v.id, v.value);
        }
        eng.setParams(P.data());
    }
    void on(double t, float n, float v) { ev.push_back({t, 0, n, v, 0, 0}); }
    void off(double t, float n) { ev.push_back({t, 1, n, 0, 0, 0}); }
    void note(double t, double dur, float n, float v) { on(t, n, v); off(t + dur, n); }
    void param(double t, const char* id, float v) { ev.push_back({t, 2, (float)idx(id), v, 0, 0}); }
    void expr(double t, float n, float p, float tb, float b) { ev.push_back({t, 3, n, p, tb, b}); }
    void render(double secs, std::vector<float>& L, std::vector<float>& R) {
        std::stable_sort(ev.begin(), ev.end(), [](const Ev& a, const Ev& b) { return a.t < b.t; });
        const int nb = (int)(secs * host / 32.0);
        L.assign((size_t)nb * 32, 0.f);
        R.assign((size_t)nb * 32, 0.f);
        size_t e = 0;
        for (int b = 0; b < nb; ++b) {
            const double t0 = b * 32.0 / host;
            // parameters at block start
            for (size_t k = e; k < ev.size() && ev[k].t < t0 + 32.0 / host; ++k)
                if (ev[k].type == 2 && ev[k].a >= 0.f) P[(size_t)ev[k].a] = ev[k].b;
            eng.setParams(P.data());
            if (hook) hook(t0, eng);
            std::fill(iL.begin(), iL.end(), 0.f);
            std::fill(iR.begin(), iR.end(), 0.f);
            int pos = 0;
            while (pos < 32) {
                while (e < ev.size() && ev[e].t <= t0 + pos / host) {
                    const Ev& x = ev[e++];
                    if (x.type == 0) eng.noteOn(x.a, x.b);
                    else if (x.type == 1) eng.noteOff(x.a);
                    else if (x.type == 3) eng.noteExpression(x.a, x.b, x.c, x.d);
                }
                int next = 32;
                if (e < ev.size()) {
                    const int off = (int)std::ceil((ev[e].t - t0) * host);
                    if (off > pos && off < next) next = off;
                }
                if (!eng.isSilent()) eng.process(&iL[(size_t)(pos * os)], &iR[(size_t)(pos * os)], (next - pos) * os);
                pos = next;
            }
            dL.downsample(iL.data(), &L[(size_t)b * 32], 32);
            dR.downsample(iR.data(), &R[(size_t)b * 32], 32);
        }
        ev.clear();
    }
};

inline double db(double x) { return 20.0 * std::log10(std::max(x, 1e-12)); }
inline std::vector<float> mono(const std::vector<float>& L, const std::vector<float>& R) {
    std::vector<float> m(L.size());
    for (size_t i = 0; i < L.size(); ++i) m[i] = 0.5f * (L[i] + R[i]);
    return m;
}
inline float peakOf(const std::vector<float>& L, const std::vector<float>& R, size_t a = 0, size_t b = (size_t)-1) {
    float p = 0.f;
    b = std::min(b, L.size());
    for (size_t i = a; i < b; ++i) p = std::max(p, std::max(std::fabs(L[i]), std::fabs(R[i])));
    return p;
}
inline double rmsOf(const std::vector<float>& x, size_t a, size_t b) {
    double s = 0.0;
    b = std::min(b, x.size());
    for (size_t i = a; i < b; ++i) s += (double)x[i] * x[i];
    return std::sqrt(s / std::max<size_t>(1, b - a));
}

// ---------------------------------------------------------------------------------------------------------------
// Spectral helpers
inline double dftMag(const std::vector<float>& x, size_t a, size_t n, double f, double sr) {
    std::complex<double> acc = 0.0, rot = std::polar(1.0, -2.0 * kPiD * f / sr), ph = 1.0;
    for (size_t i = 0; i < n && a + i < x.size(); ++i) {
        const double h = 0.5 - 0.5 * std::cos(2.0 * kPiD * (double)i / (double)(n - 1));
        acc += h * (double)x[a + i] * ph;
        ph *= rot;
        if ((i & 1023) == 1023) ph /= std::abs(ph);
    }
    return std::abs(acc) * 4.0 / (double)n;
}
/// Frequency of the strongest spectral peak within +-range cents of f0 (Hann window, golden-section refinement).
inline double peakFreq(const std::vector<float>& x, size_t a, size_t n, double f0, double sr, double range = 60.0) {
    double best = -1.0, bc = 0.0;
    for (double c = -range; c <= range; c += 2.0) {
        const double m = dftMag(x, a, n, f0 * std::pow(2.0, c / 1200.0), sr);
        if (m > best) { best = m; bc = c; }
    }
    double lo = bc - 2.0, hi = bc + 2.0;
    for (int it = 0; it < 30; ++it) {
        const double m1 = lo + (hi - lo) * 0.382, m2 = lo + (hi - lo) * 0.618;
        if (dftMag(x, a, n, f0 * std::pow(2.0, m1 / 1200.0), sr) > dftMag(x, a, n, f0 * std::pow(2.0, m2 / 1200.0), sr)) hi = m2;
        else lo = m1;
    }
    return f0 * std::pow(2.0, 0.5 * (lo + hi) / 1200.0);
}
inline double cents(double f, double ref) { return 1200.0 * std::log2(f / ref); }

/// Pitch from the first few harmonics: weighted mean of their refined frequencies divided by their number.
inline double pitchOf(const std::vector<float>& x, size_t a, size_t n, double f0, double sr) {
    double sw = 0.0, sf = 0.0;
    for (int h = 1; h <= 4; ++h) {
        if (h * f0 > 0.4 * sr) break;
        const double f = peakFreq(x, a, n, h * f0, sr, 40.0) / h;
        const double w = dftMag(x, a, n, f * h, sr);
        sw += w;
        sf += w * f;
    }
    return sw > 0.0 ? sf / sw : f0;
}

/// Power spectrum (Welch, Hann, nfft) of x[a, b), averaged.
inline std::vector<double> welch(const std::vector<float>& x, size_t a, size_t b, int nfft) {
    std::vector<double> ps((size_t)nfft / 2 + 1, 0.0);
    std::vector<std::complex<double>> buf((size_t)nfft);
    int count = 0;
    for (size_t s = a; s + (size_t)nfft <= b; s += (size_t)nfft / 2) {
        for (int i = 0; i < nfft; ++i) {
            const double h = 0.5 - 0.5 * std::cos(2.0 * kPiD * i / (nfft - 1));
            buf[(size_t)i] = h * x[s + (size_t)i];
        }
        // radix-2 FFT
        for (int i = 1, j = 0; i < nfft; ++i) {
            int bit = nfft >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap(buf[(size_t)i], buf[(size_t)j]);
        }
        for (int len = 2; len <= nfft; len <<= 1) {
            const std::complex<double> w = std::polar(1.0, -2.0 * kPiD / len);
            for (int i = 0; i < nfft; i += len) {
                std::complex<double> wn = 1.0;
                for (int k = 0; k < len / 2; ++k) {
                    const auto u = buf[(size_t)(i + k)], v = buf[(size_t)(i + k + len / 2)] * wn;
                    buf[(size_t)(i + k)] = u + v;
                    buf[(size_t)(i + k + len / 2)] = u - v;
                    wn *= w;
                }
            }
        }
        for (int k = 0; k <= nfft / 2; ++k) ps[(size_t)k] += std::norm(buf[(size_t)k]);
        ++count;
    }
    for (double& p : ps) p /= std::max(1, count);
    return ps;
}

/// Spectral centroid (Hz) of x[a, b) up to fmax.
inline double centroid(const std::vector<float>& x, size_t a, size_t b, double sr, double fmax = 8000.0) {
    const int nfft = 4096;
    const auto ps = welch(x, a, b, nfft);
    double sw = 0.0, sf = 0.0;
    for (size_t k = 1; k < ps.size(); ++k) {
        const double f = (double)k * sr / nfft;
        if (f > fmax) break;
        sw += ps[k];
        sf += ps[k] * f;
    }
    return sw > 0.0 ? sf / sw : 0.0;
}

/// LPC formants: x[a, b) decimated to sr / dec (windowed-sinc low-pass), pre-emphasis, autocorrelation LPC of order p
/// (Levinson), formants = peaks of the LPC envelope 1/|A| (bandwidth estimated at -3 dB) between fLo and fHi.
inline std::vector<double> lpcFormants(const std::vector<float>& x, size_t a, size_t b, double sr, int dec, int p,
                                       double fLo = 150.0, double fHi = 4800.0, std::vector<double>* env = nullptr,
                                       double preEmphasis = 0.94) {
    const double fs = sr / dec;
    // decimate
    const int taps = 64 * dec + 1;
    std::vector<double> h((size_t)taps);
    const double fc = 0.45 / dec;
    for (int i = 0; i < taps; ++i) {
        const double m = i - (taps - 1) / 2.0;
        const double s = m == 0.0 ? 2.0 * fc : std::sin(2.0 * kPiD * fc * m) / (kPiD * m);
        h[(size_t)i] = s * (0.42 - 0.5 * std::cos(2.0 * kPiD * i / (taps - 1)) + 0.08 * std::cos(4.0 * kPiD * i / (taps - 1)));
    }
    std::vector<double> y;
    for (size_t i = a + (size_t)taps; i < b; i += (size_t)dec) {
        double acc = 0.0;
        for (int k = 0; k < taps; ++k) acc += h[(size_t)k] * x[i - (size_t)k];
        y.push_back(acc);
    }
    // pre-emphasis + Hamming
    for (size_t i = y.size() - 1; i > 0; --i) y[i] -= preEmphasis * y[i - 1];
    const size_t n = y.size();
    for (size_t i = 0; i < n; ++i) y[i] *= 0.54 - 0.46 * std::cos(2.0 * kPiD * (double)i / (double)(n - 1));
    std::vector<double> r((size_t)p + 1, 0.0);
    for (int k = 0; k <= p; ++k)
        for (size_t i = (size_t)k; i < n; ++i) r[(size_t)k] += y[i] * y[i - (size_t)k];
    r[0] *= 1.0 + 1e-9;
    std::vector<double> A((size_t)p + 1, 0.0), tmp((size_t)p + 1);
    A[0] = 1.0;
    double E = r[0];
    for (int i = 1; i <= p; ++i) {
        double acc = r[(size_t)i];
        for (int j = 1; j < i; ++j) acc += A[(size_t)j] * r[(size_t)(i - j)];
        const double k = -acc / E;
        tmp = A;
        for (int j = 1; j < i; ++j) A[(size_t)j] = tmp[(size_t)j] + k * tmp[(size_t)(i - j)];
        A[(size_t)i] = k;
        E *= 1.0 - k * k;
    }
    auto envAt = [&](double f) {
        std::complex<double> s = 0.0;
        for (int k = 0; k <= p; ++k) s += A[(size_t)k] * std::polar(1.0, -2.0 * kPiD * f * k / fs);
        return -20.0 * std::log10(std::abs(s));
    };
    std::vector<double> F;
    const double df = 2.0;
    double e0 = envAt(fLo - df), e1 = envAt(fLo);
    for (double f = fLo; f < std::min(fHi, 0.5 * fs); f += df) {
        const double e2 = envAt(f + df);
        if (e1 > e0 && e1 >= e2) {
            const double den = e0 - 2.0 * e1 + e2;
            F.push_back(f + (den != 0.0 ? 0.5 * (e0 - e2) / den * df : 0.0));
        }
        if (env) env->push_back(e1);
        e0 = e1;
        e1 = e2;
    }
    return F;
}

/// Click detector: energy above 15 kHz in 1 ms frames relative to the median of the surrounding sounding frames (dB).
/// pct: the reference is this percentile of the neighbouring frames (0.5 = median; 0.9 for voices, whose glottal closures
/// are small periodic bursts of high-frequency energy).
inline double clickIndexDb(const std::vector<float>& x, double fromSec = 0.0, double pct = 0.5, float hpHz = 15000.f) {
    Biquad h1, h2;
    h1.set(Biquad::HighPass, hpHz, 0.5412f, 0.f, 48000.f);
    h2.set(Biquad::HighPass, hpHz, 1.3066f, 0.f, 48000.f);
    const size_t F = 48;
    std::vector<double> e, lv;
    double acc = 0.0, lev = 0.0;
    for (size_t i = 0; i < x.size(); ++i) {
        const double hh = h2.tick(h1.tick(x[i]));
        acc += hh * hh;
        lev = std::max(lev, (double)std::fabs(x[i]));
        if ((i + 1) % F == 0) { e.push_back(acc); lv.push_back(lev); acc = 0.0; lev = 0.0; }
    }
    double best = 1.0;
    for (size_t i = std::max<size_t>(10, (size_t)(fromSec * 1000.0)); i + 10 < e.size(); ++i) {
        if (lv[i] < 3e-4) continue;
        if (e[i] < (double)F * 1e-12) continue;
        std::vector<double> w;
        for (size_t k = i - 10; k < i + 10; ++k)
            if (lv[k] >= 3e-4) w.push_back(e[k]);
        if (w.size() < 8) continue;
        const size_t q = std::min(w.size() - 1, (size_t)(pct * (double)w.size()));
        std::nth_element(w.begin(), w.begin() + (long)q, w.end());
        best = std::max(best, e[i] / (w[q] + 1e-14));
    }
    return 10.0 * std::log10(best);
}

inline double correlation(const std::vector<float>& L, const std::vector<float>& R, size_t a, size_t b) {
    double sl = 0, sr = 0, sll = 0, srr = 0, slr = 0;
    b = std::min(b, L.size());
    const double n = (double)(b - a);
    for (size_t i = a; i < b; ++i) {
        sl += L[i]; sr += R[i]; sll += (double)L[i] * L[i]; srr += (double)R[i] * R[i]; slr += (double)L[i] * R[i];
    }
    const double cl = sll - sl * sl / n, cr = srr - sr * sr / n, c = slr - sl * sr / n;
    return c / std::sqrt(std::max(cl * cr, 1e-30));
}

}  // namespace vt
