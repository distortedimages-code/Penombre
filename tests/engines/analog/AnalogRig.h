// Penombre — "Analog" tests: host simulation and measurement helpers (tests/engines/analog/test_analog.cpp).
#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "../../../core/src/dsp/Oversampler.h"
#include "../../../core/src/engines/analog/Analog.h"
#include "../../TestUtil.h"

namespace atest {

using namespace pnb;
using AN = Analog;

const uint32_t kSeed = 0x50454E4Fu + 977u * 2u + 131u * 7u;  // track 3, Analog slot (as in Engine.cpp)
extern int gFail;
extern bool gVerbose;

#define CHECK(cond, ...)                \
    do {                                \
        if (!(cond)) {                  \
            std::printf("  ** FAIL: "); \
            std::printf(__VA_ARGS__);   \
            std::printf("\n");          \
            ++atest::gFail;             \
        }                               \
    } while (0)

inline double db(double x) { return 20.0 * std::log10(std::max(x, 1e-12)); }

/// Host simulation: 32-sample host blocks, events, oversampled engine + decimation to the host rate.
struct Rig {
    ParamLayout layout;
    std::vector<float> P;
    std::unique_ptr<AN> eng;
    int os = 1;
    double host = 48000.0;
    Oversampler dL, dR;
    std::vector<float> iL, iR;
    struct Ev { double t; int type; float a, b, c, d; };
    std::vector<Ev> ev;
    std::function<void(double, AN&)> hook;
    float rawPeak = 0.f;

    explicit Rig(int quality = 1, double hostRate = 48000.0, uint32_t seed = kSeed) : eng(new AN()), host(hostRate) {
        P = pnbtest::defaultParams(AN::addParams, layout, "t1.analog.");
        eng->setInstanceSeed(seed);
        os = eng->oversampling(quality);
        eng->prepare(host * os, 32 * os);
        eng->setParams(P.data());
        dL.prepare(os, 32);
        dR.prepare(os, 32);
        iL.resize((size_t)(32 * os));
        iR.resize((size_t)(32 * os));
    }
    int idx(const char* id) const { return layout.indexOf(std::string("t1.analog.") + id); }
    void set(const char* id, float v) {
        const int i = idx(id);
        if (i < 0) { std::printf("  unknown param %s\n", id); ++gFail; return; }
        P[(size_t)i] = v;
        eng->setParams(P.data());
    }
    float get(const char* id) const { return P[(size_t)idx(id)]; }
    /// Defaults, then the preset's engine values (vfx.* / mix.* are the track's, not the engine's).
    void preset(const Preset& pr) {
        ParamLayout l2;
        P = pnbtest::defaultParams(AN::addParams, l2, "t1.analog.");
        for (const auto& v : pr.values) {
            if (!std::strncmp(v.id, "vfx.", 4) || !std::strncmp(v.id, "mix.", 4)) continue;
            const int i = idx(v.id);
            if (i < 0) { std::printf("  preset %s: unknown id %s\n", pr.name, v.id); ++gFail; continue; }
            P[(size_t)i] = v.value;
        }
        eng->setParams(P.data());
    }
    void on(double t, float n, float v) { ev.push_back({t, 0, n, v, 0, 0}); }
    void off(double t, float n) { ev.push_back({t, 1, n, 0.f, 0, 0}); }
    void note(double t, double dur, float n, float v) { on(t, n, v); off(t + dur, n); }
    void param(double t, const char* id, float v) { ev.push_back({t, 2, (float)idx(id), v, 0, 0}); }
    void expr(double t, float n, float pr, float tb, float bend) { ev.push_back({t, 3, n, pr, tb, bend}); }
    void render(double secs, std::vector<float>& L, std::vector<float>& R) {
        std::stable_sort(ev.begin(), ev.end(), [](const Ev& a, const Ev& b) { return a.t < b.t; });
        const int nb = (int)(secs * host / 32.0);
        L.assign((size_t)nb * 32, 0.f);
        R.assign((size_t)nb * 32, 0.f);
        size_t e = 0;
        for (int b = 0; b < nb; ++b) {
            const double t = b * 32.0 / host;
            const size_t e0 = e;
            while (e < ev.size() && ev[e].t <= t + 1e-9) ++e;
            for (size_t k = e0; k < e; ++k)
                if (ev[k].type == 2 && ev[k].a >= 0) P[(size_t)ev[k].a] = ev[k].b;
            eng->setParams(P.data());
            for (size_t k = e0; k < e; ++k) {
                if (ev[k].type == 0) eng->noteOn(ev[k].a, ev[k].b);
                else if (ev[k].type == 1) eng->noteOff(ev[k].a);
                else if (ev[k].type == 3) eng->noteExpression(ev[k].a, ev[k].b, ev[k].c, ev[k].d);
            }
            if (hook) hook(t, *eng);
            std::fill(iL.begin(), iL.end(), 0.f);
            std::fill(iR.begin(), iR.end(), 0.f);
            if (!eng->isSilent()) eng->process(iL.data(), iR.data(), 32 * os);
            for (int i = 0; i < 32 * os; ++i) rawPeak = std::max(rawPeak, std::max(std::fabs(iL[(size_t)i]), std::fabs(iR[(size_t)i])));
            dL.downsample(iL.data(), &L[(size_t)b * 32], 32);
            dR.downsample(iR.data(), &R[(size_t)b * 32], 32);
        }
        ev.clear();
    }
};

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
inline double rmsOf(const std::vector<float>& x, size_t a, size_t n) {
    double s = 0.0;
    size_t c = 0;
    for (size_t i = a; i < a + n && i < x.size(); ++i, ++c) s += (double)x[i] * x[i];
    return c ? std::sqrt(s / (double)c) : 0.0;
}

// ---- spectra
/// In-place radix-2 FFT (n power of two).
inline void fft(std::vector<std::complex<double>>& X) {
    const size_t n = X.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(X[i], X[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const std::complex<double> w = std::polar(1.0, -2.0 * kPiD / (double)len);
        for (size_t i = 0; i < n; i += len) {
            std::complex<double> u = 1.0;
            for (size_t k = 0; k < len / 2; ++k) {
                const auto t = X[i + k + len / 2] * u;
                X[i + k + len / 2] = X[i + k] - t;
                X[i + k] += t;
                u *= w;
            }
        }
    }
}
/// Power spectrum of a segment with a 4-term Blackman-Harris window (side lobes -92 dB).
inline std::vector<double> powerSpectrum(const std::vector<float>& x, size_t a, size_t n) {
    std::vector<std::complex<double>> X(n);
    for (size_t i = 0; i < n; ++i) {
        const double t = 2.0 * kPiD * (double)i / (double)(n - 1);
        const double w = 0.35875 - 0.48829 * std::cos(t) + 0.14128 * std::cos(2 * t) - 0.01168 * std::cos(3 * t);
        X[i] = a + i < x.size() ? w * (double)x[a + i] : 0.0;
    }
    fft(X);
    std::vector<double> p(n / 2);
    for (size_t k = 0; k < n / 2; ++k) p[k] = std::norm(X[k]);
    return p;
}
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
    for (double c = -range; c <= range; c += 1.0) {
        const double m = dftMag(x, a, n, f0 * std::pow(2.0, c / 1200.0), sr);
        if (m > best) { best = m; bc = c; }
    }
    double lo = bc - 1.0, hi = bc + 1.0;
    for (int it = 0; it < 30; ++it) {
        const double m1 = lo + (hi - lo) * 0.382, m2 = lo + (hi - lo) * 0.618;
        if (dftMag(x, a, n, f0 * std::pow(2.0, m1 / 1200.0), sr) > dftMag(x, a, n, f0 * std::pow(2.0, m2 / 1200.0), sr)) hi = m2;
        else lo = m1;
    }
    return f0 * std::pow(2.0, 0.5 * (lo + hi) / 1200.0);
}
inline double cents(double f, double ref) { return 1200.0 * std::log2(f / ref); }
/// Spectral centroid (Hz), magnitude-weighted, Hann window, up to fmax.
inline double centroid(const std::vector<float>& x, size_t a, size_t n, double sr, double fmax = 12000.0) {
    std::vector<std::complex<double>> X(n);
    for (size_t i = 0; i < n; ++i) {
        const double h = 0.5 - 0.5 * std::cos(2.0 * kPiD * (double)i / (double)(n - 1));
        X[i] = a + i < x.size() ? h * (double)x[a + i] : 0.0;
    }
    fft(X);
    double sw = 0.0, sf = 0.0;
    for (size_t k = 2; k < n / 2; ++k) {
        const double f = (double)k * sr / (double)n;
        if (f > fmax) break;
        const double m = std::abs(X[k]);
        sw += m;
        sf += m * f;
    }
    return sw > 0.0 ? sf / sw : 0.0;
}

/// Click detector: the largest 1 ms frame of energy above 8 kHz in the 2 ms before .. 15 ms after each event, in dB
/// above the largest frame of the steady sound before (20-60 ms before) or after (30-80 ms after) the event. Maxima,
/// not means: a low sawtooth puts most of its high frequencies in the frames that hold its reset, so a periodic
/// waveform compares with itself (0 dB) and only a burst of its own stands out. High-frequency content more than
/// 70 dB below the sound's own level around the event is masked.
inline double clickAt(const std::vector<float>& x, const std::vector<double>& at, double sr = 48000.0) {
    Biquad h1, h2;
    h1.set(Biquad::HighPass, 8000.f, 0.5412f, 0.f, (float)sr);
    h2.set(Biquad::HighPass, 8000.f, 1.3066f, 0.f, (float)sr);
    const size_t F = (size_t)(sr / 1000.0);
    std::vector<double> e, ea;
    double acc = 0.0, aa = 0.0;
    for (size_t i = 0; i < x.size(); ++i) {
        const double h = h2.tick(h1.tick(x[i]));
        acc += h * h;
        aa += (double)x[i] * x[i];
        if ((i + 1) % F == 0) { e.push_back(acc); ea.push_back(aa); acc = aa = 0.0; }
    }
    double worst = -99.0;
    for (double t : at) {
        const long c = (long)std::lround(t * 1000.0);
        double ref = 0.0, ref2 = 0.0, lev = 0.0;
        int nl = 0;
        for (long k = c - 60; k < c + 80; ++k) {
            if (k < 0 || k >= (long)e.size()) continue;
            if (k < c - 20) ref = std::max(ref, e[(size_t)k]);
            if (k >= c + 30) ref2 = std::max(ref2, e[(size_t)k]);
            if (k < c + 20) { lev += ea[(size_t)k]; ++nl; }
        }
        ref = std::max(ref, ref2);
        lev = nl ? lev / nl : 0.0;
        const double floor = lev * 1e-7 + 1e-14;
        double mx = 0.0;
        for (long k = c - 2; k < c + 15; ++k)
            if (k >= 0 && k < (long)e.size()) mx = std::max(mx, e[(size_t)k]);
        const double d = 10.0 * std::log10((mx + floor) / (ref + floor));
        if (gVerbose) std::printf("      event %.3f s: %.1f dB\n", t, d);
        worst = std::max(worst, d);
    }
    return worst;
}

inline std::pair<double, double> meanStd(const std::vector<double>& v) {
    double m = 0, s2 = 0;
    for (double a : v) m += a;
    m /= (double)v.size();
    for (double a : v) s2 += (a - m) * (a - m);
    return {m, std::sqrt(s2 / (double)std::max<size_t>(1, v.size() - 1))};
}

}  // namespace atest
