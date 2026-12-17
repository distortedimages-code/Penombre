// Penombre — offline harness for the "Strings" engine: host simulation (32-sample host blocks, events, oversampled
// engine + decimation), parameters by id (macros applied as the host does), presets, analysis helpers.
#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include "../../../core/src/dsp/Oversampler.h"
#include "../../../core/src/engines/strings/Strings.h"
#include "../../TestUtil.h"

namespace srig {

using namespace pnb;

struct Rig {
    ParamLayout layout;
    int first = 0, count = 0;
    std::vector<float> norm;   // normalised values of the engine's parameters (macros included)
    std::vector<float> P;      // plain values given to the engine (macros applied)
    Strings eng;
    int os = 1;
    double host = 48000.0;
    Oversampler dL, dR;
    std::vector<float> iL, iR;
    struct Ev { double t; int type; float a, b, c, d; };
    std::vector<Ev> ev;
    std::function<void(double, Strings&)> hook;
    // presets set the voice effects too: kept here for the record (the engine has no voice effects of its own)
    std::vector<std::pair<std::string, float>> vfx;

    explicit Rig(int quality = 1, double hostRate = 48000.0, uint32_t seed = 0x50454E4Fu + 977u + 131u) : host(hostRate) {
        ParamBuilder b(layout, "t2.strings.", "T2", "Strings");
        Strings::addParams(b);
        first = b.first();
        count = layout.size() - first;
        norm.resize((size_t)count);
        P.resize((size_t)count);
        for (int i = 0; i < count; ++i) norm[(size_t)i] = layout.toNorm(first + i, layout.def(first + i).def);
        apply();
        os = eng.oversampling(quality);
        eng.setInstanceSeed(seed);
        eng.prepare(host * os, 32 * os);
        eng.setParams(P.data());
        dL.prepare(os, 32);
        dR.prepare(os, 32);
        iL.resize((size_t)(32 * os));
        iR.resize((size_t)(32 * os));
    }
    int index(const std::string& id) const {
        const int i = layout.indexOf("t2.strings." + id);
        return i < 0 ? -1 : i - first;
    }
    /// Plain values with the macros applied (as Engine::updateModulation does).
    void apply() {
        std::vector<float> off((size_t)count, 0.f);
        for (const auto& r : layout.macroRoutes) {
            const int m = r.macro - first, t = r.target - first;
            if (m < 0 || m >= count || t < 0 || t >= count) continue;
            off[(size_t)t] += layout.toPlain(r.macro, norm[(size_t)m]) * 0.01f * r.depth;
        }
        for (int i = 0; i < count; ++i)
            P[(size_t)i] = layout.toPlain(first + i, std::min(1.f, std::max(0.f, norm[(size_t)i] + off[(size_t)i])));
    }
    void set(const std::string& id, float plain) {
        const int i = index(id);
        if (i < 0) { std::printf("  (unknown parameter %s)\n", id.c_str()); return; }
        norm[(size_t)i] = layout.toNorm(first + i, plain);
        apply();
        eng.setParams(P.data());
    }
    float get(const std::string& id) const { const int i = index(id); return i < 0 ? 0.f : P[(size_t)i]; }
    void defaults() {
        for (int i = 0; i < count; ++i) norm[(size_t)i] = layout.toNorm(first + i, layout.def(first + i).def);
        vfx.clear();
        apply();
        eng.setParams(P.data());
    }
    void preset(const Preset& pr) {
        defaults();
        for (const auto& v : pr.values) {
            const std::string id = v.id;
            if (id.rfind("vfx.", 0) == 0 || id.rfind("mix.", 0) == 0) { vfx.push_back({id, v.value}); continue; }
            const int i = index(id);
            if (i < 0) { std::printf("  preset %s: unknown parameter %s\n", pr.name, v.id); continue; }
            norm[(size_t)i] = layout.toNorm(first + i, v.value);
        }
        apply();
        eng.setParams(P.data());
    }
    void on(double t, float n, float v) { ev.push_back({t, 0, n, v, 0, 0}); }
    void off(double t, float n) { ev.push_back({t, 1, n, 0, 0, 0}); }
    void note(double t, double dur, float n, float v) { on(t, n, v); off(t + dur, n); }
    void param(double t, const std::string& id, float v) { ev.push_back({t, 2, (float)index(id), v, 0, 0}); }
    void expr(double t, float n, float pr, float tb, float bend) { ev.push_back({t, 3, n, pr, tb, bend}); }
    void gesture(double t, bool active, float speed, float pos, float press) {
        ev.push_back({t, 4, active ? 1.f : 0.f, speed, pos, press});
    }
    void harmony(double t, std::vector<float> chord, std::vector<float> scale) {
        // encoded later through the hook list
        harm.push_back({t, chord, scale});
    }
    struct H { double t; std::vector<float> c, s; };
    std::vector<H> harm;
    void render(double secs, std::vector<float>& L, std::vector<float>& R) {
        std::stable_sort(ev.begin(), ev.end(), [](const Ev& a, const Ev& b) { return a.t < b.t; });
        std::stable_sort(harm.begin(), harm.end(), [](const H& a, const H& b) { return a.t < b.t; });
        const int nb = (int)(secs * host / 32.0);
        L.assign((size_t)nb * 32, 0.f);
        R.assign((size_t)nb * 32, 0.f);
        size_t e = 0, h = 0;
        for (int b = 0; b < nb; ++b) {
            const double t = b * 32.0 / host;
            while (h < harm.size() && harm[h].t <= t) {
                eng.setHarmonyPitches(harm[h].c.data(), (int)harm[h].c.size(), harm[h].s.data(), (int)harm[h].s.size(), 12.f);
                ++h;
            }
            const size_t e0 = e;
            while (e < ev.size() && ev[e].t <= t) ++e;
            bool pchg = false;
            for (size_t k = e0; k < e; ++k)
                if (ev[k].type == 2 && ev[k].a >= 0.f) {
                    const int i = (int)ev[k].a;
                    norm[(size_t)i] = layout.toNorm(first + i, ev[k].b);
                    pchg = true;
                }
            if (pchg) apply();
            eng.setParams(P.data());
            for (size_t k = e0; k < e; ++k) {
                const Ev& x = ev[k];
                if (x.type == 0) eng.noteOn(x.a, x.b);
                else if (x.type == 1) eng.noteOff(x.a);
                else if (x.type == 3) eng.noteExpression(x.a, x.b, x.c, x.d);
                else if (x.type == 4) {
                    Instrument::LiveGesture g;
                    g.active = x.a > 0.5f; g.speed = x.b; g.position = x.c; g.pressure = x.d;
                    eng.setLiveGesture(g);
                }
            }
            if (hook) hook(t, eng);
            std::fill(iL.begin(), iL.end(), 0.f);
            std::fill(iR.begin(), iR.end(), 0.f);
            if (!eng.isSilent()) eng.process(iL.data(), iR.data(), 32 * os);
            dL.downsample(iL.data(), &L[(size_t)b * 32], 32);
            dR.downsample(iR.data(), &R[(size_t)b * 32], 32);
        }
        ev.clear();
        harm.clear();
    }
};

// ---------------------------------------------------------------------------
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
inline double db(double x) { return 20.0 * std::log10(std::max(x, 1e-12)); }

/// Magnitude spectrum of x[a, a+n), n a power of two (Hann window, or none for an impulse response).
/// Returns |X| for bins 0..n/2 (Hann: scaled to sinusoid amplitude; rectangular: |X| unscaled).
inline std::vector<double> spectrum(const std::vector<float>& x, size_t a, int n, bool hann = true) {
    std::vector<std::complex<double>> v((size_t)n);
    for (int i = 0; i < n; ++i) {
        const double w = hann ? 0.5 - 0.5 * std::cos(2.0 * kPiD * i / (n - 1)) : 1.0;
        const size_t k = a + (size_t)i;
        v[(size_t)i] = k < x.size() ? w * x[k] : 0.0;
    }
    // iterative radix-2 FFT
    for (int i = 1, j = 0; i < n; ++i) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(v[(size_t)i], v[(size_t)j]);
    }
    for (int len = 2; len <= n; len <<= 1) {
        const double ang = -2.0 * kPiD / len;
        const std::complex<double> wl(std::cos(ang), std::sin(ang));
        for (int i = 0; i < n; i += len) {
            std::complex<double> w(1.0);
            for (int j = 0; j < len / 2; ++j) {
                const auto u = v[(size_t)(i + j)], t = w * v[(size_t)(i + j + len / 2)];
                v[(size_t)(i + j)] = u + t;
                v[(size_t)(i + j + len / 2)] = u - t;
                w *= wl;
            }
        }
    }
    std::vector<double> m((size_t)n / 2 + 1);
    for (int i = 0; i <= n / 2; ++i) m[(size_t)i] = std::abs(v[(size_t)i]) * (hann ? 4.0 / n : 1.0);
    return m;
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

/// Fundamental frequency near f0 (Hz): maximum of sum_k |X(k f)| / k over +-range cents (harmonic sieve), refined.
inline double pitchOf(const std::vector<float>& x, size_t a, size_t n, double f0, double sr, double range = 50.0, int K = 6) {
    auto score = [&](double c) {
        const double f = f0 * std::pow(2.0, c / 1200.0);
        double s = 0.0;
        for (int k = 1; k <= K; ++k) {
            if (k * f > 0.45 * sr) break;
            s += dftMag(x, a, n, k * f, sr) / std::sqrt((double)k);
        }
        return s;
    };
    double best = -1.0, bc = 0.0;
    for (double c = -range; c <= range; c += 2.0) {
        const double s = score(c);
        if (s > best) { best = s; bc = c; }
    }
    double lo = bc - 2.0, hi = bc + 2.0;
    for (int it = 0; it < 30; ++it) {
        const double m1 = lo + (hi - lo) * 0.382, m2 = lo + (hi - lo) * 0.618;
        if (score(m1) > score(m2)) hi = m2; else lo = m1;
    }
    return f0 * std::pow(2.0, 0.5 * (lo + hi) / 1200.0);
}

/// Spectral centroid (Hz) of x[a, a+n).
inline double centroid(const std::vector<float>& x, size_t a, int n, double sr) {
    const auto m = spectrum(x, a, n);
    double s = 0, w = 0;
    for (size_t i = 1; i < m.size(); ++i) {
        const double f = (double)i * sr / n;
        if (f < 50.0 || f > 12000.0) continue;
        s += f * m[i] * m[i];
        w += m[i] * m[i];
    }
    return w > 0 ? s / w : 0.0;
}

inline double correlation(const std::vector<float>& L, const std::vector<float>& R, size_t a, size_t b) {
    double sl = 0, sr = 0, slr = 0;
    b = std::min(b, L.size());
    for (size_t i = a; i < b; ++i) { sl += (double)L[i] * L[i]; sr += (double)R[i] * R[i]; slr += (double)L[i] * R[i]; }
    return (sl > 0 && sr > 0) ? slr / std::sqrt(sl * sr) : 1.0;
}

inline double rms(const std::vector<float>& x, size_t a, size_t b) {
    double s = 0;
    b = std::min(b, x.size());
    for (size_t i = a; i < b; ++i) s += (double)x[i] * x[i];
    return b > a ? std::sqrt(s / (double)(b - a)) : 0.0;
}

}  // namespace srig
