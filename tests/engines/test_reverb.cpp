// Penombre — offline test for the Clouds reverb port (pnb::CloudsReverb).
// Build: g++ -std=c++17 -O2 -Wall -Wextra -I/home/user/Penombre tests/engines/test_reverb.cpp core/src/fx/CloudsReverb.cpp
// Renders /home/user/Penombre/renders/reverb_*.wav (48 kHz) and prints objective measurements.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include "core/src/fx/CloudsReverb.h"
#include "tests/TestUtil.h"

using pnb::CloudsReverb;

namespace {

const std::string kOut = "/home/user/Penombre/renders/";
constexpr int kSr = 48000;

void addPluck(std::vector<float>& x, int sr, double t0, float hz, float amp, uint32_t seed = 1) {
    pnb::Rng rng(seed);
    const int start = (int)(t0 * sr);
    const int len = (int)(1.6 * sr);
    for (int i = 0; i < len && start + i < (int)x.size(); ++i) {
        const double t = (double)i / sr;
        double s = 0.0;
        for (int h = 1; h <= 14; ++h) {
            const double f = hz * h * std::sqrt(1.0 + 0.0004 * h * h);
            if (f > 0.45 * sr) break;
            s += std::sin(2.0 * pnb::kPiD * f * t + 0.3 * h) * std::exp(-t * (2.0 + 0.9 * h)) / (double)h;
        }
        const double atk = std::min(1.0, t / 0.002);
        const double burst = (t < 0.006) ? rng.bi() * 0.4 * (1.0 - t / 0.006) : 0.0;
        x[(size_t)(start + i)] += amp * (float)(atk * s * 0.75 + burst);
    }
}
void addPhrase(std::vector<float>& x, int sr, double t0, int bars = 1, float amp = 0.3f) {
    const int notes[] = {57, 60, 64, 69, 67, 64, 62, 64, 57, 60, 64, 72, 71, 67, 64, 62};
    for (int b = 0; b < bars; ++b)
        for (int i = 0; i < 8; ++i)
            addPluck(x, sr, t0 + b * 2.0 + i * 0.25, pnb::midiToHz((float)notes[(b * 8 + i) % 16]), amp * (i % 4 == 0 ? 1.f : 0.8f), 7 + i);
}

struct Rig {
    pnb::ParamLayout layout;
    std::vector<float> p;
    CloudsReverb fx;
    explicit Rig(int sr = kSr) {
        p = pnbtest::defaultParams(CloudsReverb::addParams, layout, "fx.reverb.");
        fx.prepare(sr, 32);
    }
    void run(std::vector<float>& L, std::vector<float>& R, const std::function<void(int, std::vector<float>&)>& autom = {}) {
        const int n = (int)L.size();
        for (int i = 0; i < n; i += 32) {
            const int m = std::min(32, n - i);
            if (autom) autom(i, p);
            fx.setParams(p.data());
            fx.process(L.data() + i, R.data() + i, m);
        }
    }
};

void save(const char* name, const std::vector<float>& L, const std::vector<float>& R) {
    pnbtest::writeWav(kOut + name, L, R, kSr);
    pnbtest::printStats(name, L, R);
}
bool finiteAll(const std::vector<float>& x) {
    for (float v : x) if (!std::isfinite(v)) return false;
    return true;
}

/// RT60 from the Schroeder energy-decay curve (T20 fit between -5 and -25 dB, x3).
double rt60(const std::vector<float>& L, const std::vector<float>& R, int sr, int start) {
    std::vector<double> e(L.size() - (size_t)start);
    for (size_t i = 0; i < e.size(); ++i) {
        const double a = L[(size_t)start + i], b = R[(size_t)start + i];
        e[i] = a * a + b * b;
    }
    for (size_t i = e.size() - 1; i > 0; --i) e[i - 1] += e[i];
    const double e0 = e[0];
    double t5 = -1, t25 = -1;
    for (size_t i = 0; i < e.size(); ++i) {
        const double db = 10 * std::log10(e[i] / e0 + 1e-30);
        if (t5 < 0 && db <= -5) t5 = (double)i / sr;
        if (t25 < 0 && db <= -25) { t25 = (double)i / sr; break; }
    }
    if (t5 < 0 || t25 < 0) return -1;
    return 3.0 * (t25 - t5);
}

/// Click score: max |d2| / local rms(d2) (+-10 ms), with a level floor.
float clickScore(const std::vector<float>& x, int a, int b, int sr) {
    const int k = sr / 100;
    a = std::max(a, k + 2);
    b = std::min(b, (int)x.size() - k - 1);
    std::vector<double> c(x.size() + 1, 0.0);
    for (size_t i = 2; i < x.size(); ++i) {
        const double d = x[i] - 2.0 * x[i - 1] + x[i - 2];
        c[i + 1] = c[i] + d * d;
    }
    float best = 0.f;
    for (int n = a; n < b; ++n) {
        const double d = std::fabs(x[(size_t)n] - 2.0 * x[(size_t)n - 1] + x[(size_t)n - 2]);
        const double ms = (c[(size_t)(n + k + 1)] - c[(size_t)(n - k)]) / (2 * k + 1);
        best = std::max(best, (float)(d / std::max(std::sqrt(ms), 5e-5)));
    }
    return best;
}

double rmsDb(const std::vector<float>& x, double t0, double t1, int sr) {
    double s = 0;
    const int a = (int)(t0 * sr), b = std::min((int)x.size(), (int)(t1 * sr));
    for (int i = a; i < b; ++i) s += (double)x[(size_t)i] * x[(size_t)i];
    return 10 * std::log10(s / std::max(1, b - a) + 1e-30);
}

}  // namespace

int main() {
    pnb::ScopedNoDenormals nd;
    int failures = 0;
    auto check = [&](bool ok, const char* what) {
        if (!ok) { std::printf("  !! FAIL: %s\n", what); ++failures; }
    };

    // ======================================================== renders
    std::printf("== Renders\n");
    {   // default (Clouds character) on a pluck + a short phrase
        Rig r;
        const int n = 10 * kSr;
        std::vector<float> L(n, 0.f), R(n, 0.f);
        addPluck(L, kSr, 0.2, pnb::midiToHz(57), 0.3f, 3);
        addPhrase(L, kSr, 3.0, 1);
        R = L;
        std::vector<float> in = L;
        r.run(L, R);
        save("reverb_default.wav", L, R);
        std::printf("   input pluck peak %.1f dBFS -> reverb rms(0.2-1.2 s) %.1f dBFS\n", 20 * std::log10(0.3 * 0.75),
                    rmsDb(L, 0.2, 1.2, kSr));
        check(finiteAll(L) && finiteAll(R), "default finite");
    }
    {   // long decay, darker
        Rig r;
        r.p[CloudsReverb::kTime] = 98.f;
        r.p[CloudsReverb::kDamping] = 35.f;
        r.p[CloudsReverb::kPreDelay] = 40.f;
        r.p[CloudsReverb::kModulation] = 140.f;
        const int n = 20 * kSr;
        std::vector<float> L(n, 0.f), R(n, 0.f);
        addPhrase(L, kSr, 0.2, 2);
        R = L;
        r.run(L, R);
        save("reverb_long.wav", L, R);
        check(finiteAll(L) && finiteAll(R), "long finite");
    }
    {   // shimmer
        Rig r;
        r.p[CloudsReverb::kTime] = 90.f;
        r.p[CloudsReverb::kShimmer] = 70.f;
        r.p[CloudsReverb::kDamping] = 40.f;
        const int n = 20 * kSr;
        std::vector<float> L(n, 0.f), R(n, 0.f);
        addPhrase(L, kSr, 0.2, 2);
        R = L;
        r.run(L, R);
        save("reverb_shimmer.wav", L, R);
        check(finiteAll(L) && finiteAll(R), "shimmer finite");
    }
    {   // freeze: capture at 3 s, new input ignored, release at 11 s
        Rig r;
        r.p[CloudsReverb::kTime] = 85.f;
        const int n = 18 * kSr;
        std::vector<float> L(n, 0.f), R(n, 0.f);
        addPhrase(L, kSr, 0.2, 2);
        addPhrase(L, kSr, 6.0, 2, 0.35f);
        R = L;
        r.run(L, R, [&](int s, std::vector<float>& p) {
            const double t = (double)s / kSr;
            p[CloudsReverb::kFreeze] = (t > 3.0 && t < 11.0) ? 1.f : 0.f;
        });
        save("reverb_freeze.wav", L, R);
        std::printf("   freeze: rms 4-5 s %.1f dB, 9-10 s %.1f dB (drift %.2f dB over 5 s)\n", rmsDb(L, 4, 5, kSr),
                    rmsDb(L, 9, 10, kSr), rmsDb(L, 9, 10, kSr) - rmsDb(L, 4, 5, kSr));
        const float cs = std::max(clickScore(L, (int)(2.99 * kSr), (int)(3.3 * kSr), kSr), clickScore(L, (int)(10.99 * kSr), (int)(11.3 * kSr), kSr));
        std::printf("   freeze toggles click score %.2f (tone ~2, click > 5)\n", cs);
        check(finiteAll(L) && finiteAll(R), "freeze finite");
    }

    // ======================================================== RT60 vs Temps
    std::printf("== RT60 vs Temps (impulse, Schroeder T20 x3), damping 50 %% (default) and 0 %%\n");
    for (float t : {0.f, 10.f, 25.f, 50.f, 70.f, 85.f, 95.f, 100.f}) {
        double rts[2];
        for (int dmp = 0; dmp < 2; ++dmp) {
            Rig r;
            r.p[CloudsReverb::kTime] = t;
            r.p[CloudsReverb::kDamping] = dmp == 0 ? 50.f : 0.f;
            const int n = 40 * kSr;
            std::vector<float> L(n, 0.f), R(n, 0.f);
            L[(size_t)(0.1 * kSr)] = R[(size_t)(0.1 * kSr)] = 0.5f;
            r.run(L, R);
            rts[dmp] = rt60(L, R, kSr, (int)(0.1 * kSr));
        }
        std::printf("   Temps %5.1f %% (krt %.3f): RT60 %6.2f s (damping 50 %%)   %6.2f s (damping 0 %%)\n", t,
                    CloudsReverb::timeToKrt(t), rts[0], rts[1]);
    }

    // ======================================================== character preserved across sample rates
    std::printf("== Default settings across sample rates (impulse RT60; pluck tail level 0.3-3 s)\n");
    for (int sr : {32000, 44100, 48000, 96000}) {
        Rig r(sr);
        const int n = 12 * sr;
        std::vector<float> L(n, 0.f), R(n, 0.f);
        L[(size_t)(sr / 10)] = R[(size_t)(sr / 10)] = 0.5f;
        pnbtest::Timer tm;
        r.run(L, R);
        const double sec = tm.seconds();
        Rig r2(sr);
        std::vector<float> L2(4 * sr, 0.f), R2;
        addPluck(L2, sr, 0.1, 220.f, 0.3f, 3);
        R2 = L2;
        r2.run(L2, R2);
        std::printf("   %6d Hz: RT60 %.2f s, pluck tail rms %.2f dBFS, realtime factor %.0fx\n", sr, rt60(L, R, sr, sr / 10),
                    rmsDb(L2, 0.3, 3.0, sr), 12.0 / sec);
    }

    // ======================================================== stability
    {
        Rig r;
        r.p[CloudsReverb::kTime] = 100.f;
        r.p[CloudsReverb::kShimmer] = 100.f;
        r.p[CloudsReverb::kDamping] = 0.f;
        r.p[CloudsReverb::kModulation] = 200.f;
        const int n = 60 * kSr;
        std::vector<float> L(n, 0.f), R(n, 0.f);
        for (int b = 0; b < 10; ++b) addPhrase(L, kSr, b * 2.0, 1);
        R = L;
        pnbtest::Timer tm;
        r.run(L, R);
        const double sec = tm.seconds();
        float pk = 0;
        for (int i = 0; i < n; ++i) pk = std::max(pk, std::max(std::fabs(L[(size_t)i]), std::fabs(R[(size_t)i])));
        std::printf("== Worst case 60 s (Temps 100, shimmer 100, damping 0, mod 200, input for 20 s): peak %.2f dBFS,"
                    " rms 20-30 s %.1f dB, 50-60 s %.1f dB, finite=%d, CPU realtime factor %.0fx (%.2f %% of a core)\n",
                    20 * std::log10(pk), rmsDb(L, 20, 30, kSr), rmsDb(L, 50, 60, kSr), (int)(finiteAll(L) && finiteAll(R)),
                    60.0 / sec, sec / 60.0 * 100);
        check(finiteAll(L) && finiteAll(R) && pk < 4.f, "worst case bounded");
    }
    {
        Rig r;
        r.p[CloudsReverb::kTime] = 70.f;
        const int n = 70 * kSr;
        std::vector<float> L(n, 0.f), R(n, 0.f);
        addPhrase(L, kSr, 0.2, 2);
        R = L;
        r.run(L, R, [&](int s, std::vector<float>& p) { p[CloudsReverb::kFreeze] = s > 4 * kSr ? 1.f : 0.f; });
        const double a = rmsDb(L, 6, 8, kSr), b = rmsDb(L, 66, 68, kSr);
        std::printf("== Freeze 60 s: rms 6-8 s %.1f dB, 66-68 s %.1f dB (drift %+.2f dB), finite=%d\n", a, b, b - a,
                    (int)(finiteAll(L) && finiteAll(R)));
        check(finiteAll(L) && std::fabs(b - a) < 6.0, "freeze sustains (drift < 6 dB / 60 s)");
    }
    {   // click check on shimmer / freeze / predelay / colour toggles with a steady tone
        Rig r;
        const int n = 14 * kSr;
        std::vector<float> L(n, 0.f), R(n, 0.f);
        for (int i = 0; i < n; ++i) L[(size_t)i] = 0.2f * (float)std::sin(2.0 * pnb::kPiD * 220.0 * i / kSr);
        R = L;
        r.run(L, R, [&](int s, std::vector<float>& p) {
            const double t = (double)s / kSr;
            p[CloudsReverb::kShimmer] = (t > 3.0 && t < 6.0) ? 80.f : 0.f;
            p[CloudsReverb::kFreeze] = (t > 7.0 && t < 9.0) ? 1.f : 0.f;
            p[CloudsReverb::kColor] = t > 10.0 ? -60.f : 0.f;
            p[CloudsReverb::kWidth] = t > 12.0 ? 150.f : 100.f;
        });
        const float base = clickScore(L, 2 * kSr, (int)(2.9 * kSr), kSr);
        float worst = 0;
        for (double t : {3.0, 6.0, 7.0, 9.0, 10.0, 12.0}) worst = std::max(worst, clickScore(L, (int)((t - 0.005) * kSr), (int)((t + 0.3) * kSr), kSr));
        std::printf("== Toggle click score: baseline %.2f, worst around toggles %.2f (click > 5)\n", base, worst);
        check(worst < 5.f, "no clicks on reverb toggles");
    }

    std::printf("\n%s (%d failure%s)\n", failures ? "SOME CHECKS FAILED" : "ALL CHECKS PASSED", failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
