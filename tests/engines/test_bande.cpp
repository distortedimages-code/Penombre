// Penombre — offline test for the "Bande" tape echo (pnb::TapeEcho).
// Build: g++ -std=c++17 -O2 -Wall -Wextra -I/home/user/Penombre tests/engines/test_bande.cpp core/src/fx/TapeEcho.cpp
// Renders /home/user/Penombre/renders/bande_*.wav (48 kHz) and prints objective measurements.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include "core/src/fx/TapeEcho.h"
#include "tests/TestUtil.h"

using pnb::TapeEcho;

namespace {

const std::string kOut = "/home/user/Penombre/renders/";
constexpr int kSr = 48000;

// ---------------------------------------------------------------- material
/// Plucked-string-like tone (decaying harmonics + short noise burst), added into x at t0.
void addPluck(std::vector<float>& x, double t0, float hz, float amp, uint32_t seed = 1) {
    pnb::Rng rng(seed);
    const int start = (int)(t0 * kSr);
    const int len = (int)(1.6 * kSr);
    for (int i = 0; i < len && start + i < (int)x.size(); ++i) {
        const double t = (double)i / kSr;
        double s = 0.0;
        for (int h = 1; h <= 14; ++h) {
            const double f = hz * h * std::sqrt(1.0 + 0.0004 * h * h);
            if (f > 0.45 * kSr) break;
            s += std::sin(2.0 * pnb::kPiD * f * t + 0.3 * h) * std::exp(-t * (2.0 + 0.9 * h)) / (double)h;
        }
        const double atk = std::min(1.0, t / 0.002);
        const double burst = (t < 0.006) ? rng.bi() * 0.4 * (1.0 - t / 0.006) : 0.0;
        x[(size_t)(start + i)] += amp * (float)(atk * s * 0.75 + burst);
    }
}
void addClick(std::vector<float>& x, double t0, float amp) {
    const int s = (int)(t0 * kSr);
    // short raised-cosine pulse (0.5 ms) — band-limited "click"
    const int w = 24;
    for (int i = 0; i < w; ++i)
        if (s + i < (int)x.size()) x[(size_t)(s + i)] += amp * (float)(0.5 - 0.5 * std::cos(2.0 * pnb::kPiD * (i + 0.5) / w));
}
void addSine(std::vector<float>& x, double t0, double t1, double hz, float amp) {
    const int a = (int)(t0 * kSr), b = std::min((int)x.size(), (int)(t1 * kSr));
    const int fade = (int)(0.01 * kSr);
    for (int i = a; i < b; ++i) {
        float g = 1.f;
        if (i - a < fade) g = (float)(i - a) / fade;
        if (b - i < fade) g = std::min(g, (float)(b - i) / fade);
        x[(size_t)i] += amp * g * (float)std::sin(2.0 * pnb::kPiD * hz * (i - a) / kSr);
    }
}
/// Short melodic phrase (A minor), 120 bpm eighth notes.
void addPhrase(std::vector<float>& x, double t0, int bars = 1, float amp = 0.3f) {
    const int notes[] = {57, 60, 64, 69, 67, 64, 62, 64, 57, 60, 64, 72, 71, 67, 64, 62};
    for (int b = 0; b < bars; ++b)
        for (int i = 0; i < 8; ++i) {
            const int n = notes[(b * 8 + i) % 16];
            addPluck(x, t0 + b * 2.0 + i * 0.25, pnb::midiToHz((float)n), amp * (i % 4 == 0 ? 1.f : 0.8f), 7 + i);
        }
}

// ---------------------------------------------------------------- rig
struct Rig {
    pnb::ParamLayout layout;
    std::vector<float> p;
    TapeEcho fx;
    int sr;
    explicit Rig(int sampleRate = kSr, double bpm = 120.0) : sr(sampleRate) {
        p = pnbtest::defaultParams(TapeEcho::addParams, layout, "fx.bande.");
        fx.prepare(sr, 32);
        fx.setTempo(bpm);
    }
    /// Processes stereo in place, calling auto(sampleIndex, params) before each 32-sample block.
    void run(std::vector<float>& L, std::vector<float>& R, const std::function<void(int, std::vector<float>&)>& autom = {},
             const std::function<void(int)>& perBlock = {}) {
        const int n = (int)L.size();
        for (int i = 0; i < n; i += 32) {
            const int m = std::min(32, n - i);
            if (autom) autom(i, p);
            fx.setParams(p.data());
            fx.process(L.data() + i, R.data() + i, m);
            if (perBlock) perBlock(i);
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

/// Zero-crossing frequency (rising) between samples [a, b): returns mean frequency.
double zcFreq(const std::vector<float>& x, int a, int b, int sr) {
    double first = -1, last = -1;
    int count = 0;
    for (int i = std::max(a, 1); i < b; ++i) {
        if (x[(size_t)i - 1] < 0.f && x[(size_t)i] >= 0.f) {
            const double t = (i - 1) + x[(size_t)i - 1] / (double)(x[(size_t)i - 1] - x[(size_t)i]);
            if (first < 0) first = t;
            else ++count;
            last = t;
        }
    }
    if (count < 1) return 0.0;
    return count * (double)sr / (last - first);
}

/// Zero-crossing instants (rising, interpolated) of a band-limited tone.
std::vector<double> zeroCrossings(const std::vector<float>& x, int a, int b) {
    std::vector<double> z;
    for (int i = std::max(a, 1); i < b; ++i)
        if (x[(size_t)i - 1] < 0.f && x[(size_t)i] >= 0.f)
            z.push_back((i - 1) + x[(size_t)i - 1] / (double)(x[(size_t)i - 1] - x[(size_t)i]));
    return z;
}

/// Band-pass a signal with an RBJ biquad at sample rate fs (zero-phase not needed here).
std::vector<double> biquadFilter(const std::vector<double>& x, pnb::Biquad::Type t, double f, double q, double fs) {
    pnb::Biquad b;
    b.set(t, (float)f, (float)q, 0.f, (float)fs);
    std::vector<double> y(x.size());
    double z1 = 0, z2 = 0;
    for (size_t i = 0; i < x.size(); ++i) {
        const double yy = b.b0 * x[i] + z1;
        z1 = b.b1 * x[i] - b.a1 * yy + z2;
        z2 = b.b2 * x[i] - b.a2 * yy;
        y[i] = yy;
    }
    return y;
}

/// Max of |second difference| in [a, b) (click detector for smooth material).
float maxD2(const std::vector<float>& x, int a, int b) {
    float m = 0.f;
    for (int i = std::max(a, 2); i < std::min(b, (int)x.size()); ++i)
        m = std::max(m, std::fabs(x[(size_t)i] - 2.f * x[(size_t)i - 1] + x[(size_t)i - 2]));
    return m;
}
/// Click score: max over [a,b) of |d2[n]| / rms(d2 over n +- 10 ms). A steady tone gives ~1.4-2.5
/// whatever its level or pitch; a discontinuity stands out (> 5).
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
        best = std::max(best, (float)(d / std::max(std::sqrt(ms), 5e-5)));  // floor: ignore near-silence
    }
    return best;
}
[[maybe_unused]] float maxD1(const std::vector<float>& x, int a, int b) {
    float m = 0.f;
    for (int i = std::max(a, 1); i < std::min(b, (int)x.size()); ++i) m = std::max(m, std::fabs(x[(size_t)i] - x[(size_t)i - 1]));
    return m;
}

}  // namespace

int main() {
    pnb::ScopedNoDenormals nd;
    int failures = 0;
    auto check = [&](bool ok, const char* what) {
        if (!ok) { std::printf("  !! FAIL: %s\n", what); ++failures; }
    };

    // ======================================================== 1. echo time accuracy
    std::printf("== Echo time accuracy (clicks, heads 1+2+3, feedback 0)\n");
    for (int mode = 0; mode < 3; ++mode) {
        Rig r;
        r.p[TapeEcho::kHeads] = 6;  // 1+2+3
        r.p[TapeEcho::kFeedback] = 0.f;
        r.p[TapeEcho::kWow] = 0.f;
        r.p[TapeEcho::kFlutter] = 0.f;
        r.p[TapeEcho::kHiss] = 0.f;
        r.p[TapeEcho::kWear] = 0.f;
        double expect;
        const char* label;
        if (mode == 0) { r.p[TapeEcho::kSync] = 0.f; r.p[TapeEcho::kTime] = 250.f; expect = 0.25; label = "free 250 ms"; }
        else if (mode == 1) { r.p[TapeEcho::kSync] = 0.f; r.p[TapeEcho::kTime] = 60.f; expect = 0.06; label = "free 60 ms"; }
        else { r.p[TapeEcho::kSync] = 1.f; r.p[TapeEcho::kDivision] = 8.f; expect = 0.375; label = "sync 1/8. @120"; }
        const int n = (int)(3.0 * kSr);
        std::vector<float> L(n, 0.f), R(n, 0.f);
        const double tc = 0.5;
        addClick(L, tc, 0.5f);
        addClick(R, tc, 0.5f);
        std::vector<float> in = L;
        r.run(L, R);
        // reference: centre of the input click
        const double ref = tc * kSr + 11.5;
        std::printf("  %-16s", label);
        double worst = 0;
        for (int k = 1; k <= 3; ++k) {
            const int c = (int)(ref + k * expect * kSr);
            int best = c;
            float bv = 0.f;
            for (int i = c - 600; i < c + 600; ++i) {
                const float v = std::fabs(L[(size_t)i] + R[(size_t)i]);
                if (v > bv) { bv = v; best = i; }
            }
            // parabolic refinement on |x|
            const double y0 = std::fabs(L[(size_t)best - 1] + R[(size_t)best - 1]), y1 = bv,
                         y2 = std::fabs(L[(size_t)best + 1] + R[(size_t)best + 1]);
            const double d = 0.5 * (y0 - y2) / (y0 - 2 * y1 + y2);
            const double t = ((best + d) - ref) / kSr;
            const double err = (t - k * expect) * 1000.0;
            worst = std::max(worst, std::fabs(err));
            std::printf("  head%d %.2f ms (err %+.3f ms)", k, t * 1000.0, err);
        }
        std::printf("\n");
        check(worst < 0.5, "echo time error < 0.5 ms");
    }

    // ======================================================== 2. scene: three heads
    std::printf("== Renders\n");
    {
        Rig r;
        r.p[TapeEcho::kSync] = 0.f;
        r.p[TapeEcho::kTime] = 250.f;
        r.p[TapeEcho::kHeads] = 6;
        r.p[TapeEcho::kFeedback] = 45.f;
        r.p[TapeEcho::kWidth] = 70.f;
        const int n = 12 * kSr;
        std::vector<float> L(n, 0.f), R(n, 0.f);
        addPhrase(L, 0.2, 2);
        R = L;
        r.run(L, R);
        save("bande_3heads.wav", L, R);
        check(finiteAll(L) && finiteAll(R), "3heads finite");
    }
    // ======================================================== 3. runaway 105 %
    {
        Rig r;
        r.p[TapeEcho::kSync] = 1.f;
        r.p[TapeEcho::kDivision] = 8.f;
        r.p[TapeEcho::kHeads] = 5;  // 1+3
        r.p[TapeEcho::kFeedback] = 105.f;
        r.p[TapeEcho::kDrive] = 50.f;
        const int n = 20 * kSr;
        std::vector<float> L(n, 0.f), R(n, 0.f);
        addPhrase(L, 0.2, 1);
        R = L;
        r.run(L, R, [&](int s, std::vector<float>& p) {
            // pull feedback back down at 16 s, like a player riding the intensity knob
            p[TapeEcho::kFeedback] = s < 16 * kSr ? 105.f : 60.f;
        });
        save("bande_runaway105.wav", L, R);
        check(finiteAll(L) && finiteAll(R), "runaway finite");
    }
    // ======================================================== 4. time sweep (pitch glide) + pitch tracking
    {
        Rig r;
        r.p[TapeEcho::kSync] = 0.f;
        r.p[TapeEcho::kTime] = 300.f;
        r.p[TapeEcho::kHeads] = 0;
        r.p[TapeEcho::kFeedback] = 55.f;
        const int n = 14 * kSr;
        std::vector<float> L(n, 0.f), R(n, 0.f);
        addPhrase(L, 0.2, 3);
        R = L;
        r.run(L, R, [&](int s, std::vector<float>& p) {
            const double t = (double)s / kSr;
            double ms = 300;
            if (t > 3.0 && t < 6.0) ms = 300 + (t - 3.0) / 3.0 * 400;      // slow turn to 700 ms
            else if (t >= 6.0 && t < 7.0) ms = 700 - (t - 6.0) * 600;     // fast turn to 100 ms
            else if (t >= 7.0 && t < 10.0) ms = 100;
            else if (t >= 10.0) ms = 450;                                  // jump: motor glides
            p[TapeEcho::kTime] = (float)ms;
        });
        save("bande_timesweep.wav", L, R);
        check(finiteAll(L) && finiteAll(R), "timesweep finite");
    }
    // pitch tracking during a speed glide: measured instantaneous frequency vs v(t)/v(t_rec)
    {
        Rig r;
        r.p[TapeEcho::kSync] = 0.f;
        r.p[TapeEcho::kTime] = 300.f;
        r.p[TapeEcho::kHeads] = 0;
        r.p[TapeEcho::kFeedback] = 0.f;
        r.p[TapeEcho::kWow] = 0.f;
        r.p[TapeEcho::kFlutter] = 0.f;
        r.p[TapeEcho::kHiss] = 0.f;
        r.p[TapeEcho::kWear] = 0.f;
        const int n = 6 * kSr;
        std::vector<float> L(n, 0.f), R(n, 0.f);
        addSine(L, 0.0, 6.0, 1000.0, 0.25f);
        R = L;
        std::vector<double> vlog;  // motor speed per block
        r.run(L, R, [&](int s, std::vector<float>& p) {
            const double t = (double)s / kSr;
            p[TapeEcho::kTime] = (float)(t < 2.0 ? 300.0 : (t < 2.5 ? 300.0 + (t - 2.0) * 2.0 * 300.0 : 600.0));
        }, [&](int) { vlog.push_back(r.fx.motorSpeed()); });
        // cumulative tape position per block (cells)
        std::vector<double> X(vlog.size() + 1, 0.0);
        for (size_t b = 0; b < vlog.size(); ++b) X[b + 1] = X[b] + vlog[b] * 32.0;
        auto speedAt = [&](double sample) {  // block log -> linear interpolation (value logged at block end)
            const double xb = std::max(0.0, sample / 32.0 - 1.0);
            const size_t b = std::min((size_t)xb, vlog.size() - 2);
            return vlog[b] + (xb - (double)b) * (vlog[b + 1] - vlog[b]);
        };
        const std::vector<double> z = zeroCrossings(L, (int)(1.0 * kSr), (int)(5.5 * kSr));
        double maxErr = 0, sumErr = 0;
        int cnt = 0;
        double maxGlide = 0;
        for (size_t i = 4; i + 4 < z.size(); i += 4) {
            const double t = z[i];
            const double f = 8.0 * kSr / (z[i + 4] - z[i - 4]);
            // when was the material under head 1 recorded?  X(t) - D = X(t_rec) (+ latency)
            const double tm = t - 40.0;  // ~ playback chain group delay
            const double xb = tm / 32.0;
            const size_t b = std::min((size_t)xb, X.size() - 2);
            const double xNow = X[b] + (xb - b) * (X[b + 1] - X[b]);
            const double target = xNow - r.fx.cellsPerUnit();
            // binary search for t_rec
            size_t lo = 0, hi = b;
            while (hi - lo > 1) { const size_t mid = (lo + hi) / 2; if (X[mid] < target) lo = mid; else hi = mid; }
            const double frac = (target - X[lo]) / std::max(1e-9, X[lo + 1] - X[lo]);
            const double tRec = (lo + frac) * 32.0 - r.fx.latencySamples();
            const double ratio = speedAt(tm) / speedAt(tRec);
            const double cents = 1200.0 * std::log2(f / (1000.0 * ratio));
            maxErr = std::max(maxErr, std::fabs(cents));
            maxGlide = std::max(maxGlide, std::fabs(1200.0 * std::log2(ratio)));
            sumErr += std::fabs(cents);
            ++cnt;
        }
        std::printf("== Pitch follows tape speed during a 300->600 ms glide (pitch dips down to %.0f cents):\n"
                    "   measured vs v(t)/v(t_rec): mean |err| %.2f cents, max %.2f cents\n",
                    maxGlide, sumErr / std::max(1, cnt), maxErr);
        check(maxErr < 15.0, "glide pitch error < 15 cents");
    }
    // ======================================================== 5. motor stop & restart
    {
        Rig r;
        r.p[TapeEcho::kSync] = 1.f;
        r.p[TapeEcho::kDivision] = 7.f;  // 1/8
        r.p[TapeEcho::kHeads] = 3;       // 1+2
        r.p[TapeEcho::kFeedback] = 60.f;
        const int n = 12 * kSr;
        std::vector<float> L(n, 0.f), R(n, 0.f);
        addPhrase(L, 0.2, 2);
        R = L;
        std::vector<double> vlog;
        r.run(L, R, [&](int s, std::vector<float>& p) {
            const double t = (double)s / kSr;
            p[TapeEcho::kMotor] = (t > 3.0 && t < 6.0) ? 0.f : 1.f;
        }, [&](int) { vlog.push_back(r.fx.motorSpeed()); });
        save("bande_motor.wav", L, R);
        // spin-down time: from 3 s until speed < 1 % of nominal
        const double v0 = vlog[(size_t)(2.9 * kSr / 32)];
        double tStop = -1, tUp = -1;
        for (size_t b = (size_t)(3.0 * kSr / 32); b < vlog.size(); ++b)
            if (vlog[b] < 0.01 * v0) { tStop = b * 32.0 / kSr - 3.0; break; }
        for (size_t b = (size_t)(6.0 * kSr / 32); b < vlog.size(); ++b)
            if (vlog[b] > 0.98 * v0) { tUp = b * 32.0 / kSr - 6.0; break; }
        double over = 0;
        for (size_t b = (size_t)(6.0 * kSr / 32); b < (size_t)(8.0 * kSr / 32); ++b) over = std::max(over, vlog[b] / v0 - 1.0);
        std::printf("== Motor: spin-down to 1%% in %.2f s, spin-up to 98%% in %.2f s, overshoot %.1f %%\n", tStop, tUp, over * 100);
        check(tStop > 0.4 && tStop < 2.2, "spin-down 0.5..2 s");
        check(finiteAll(L) && finiteAll(R), "motor finite");
    }
    // ======================================================== 6. loop + varispeed + reverse
    {
        Rig r;
        r.p[TapeEcho::kSync] = 1.f;
        r.p[TapeEcho::kDivision] = 8.f;
        r.p[TapeEcho::kHeads] = 0;
        r.p[TapeEcho::kFeedback] = 50.f;
        r.p[TapeEcho::kLoopLen] = 4.f;  // 3 beats
        r.p[TapeEcho::kOverdub] = 60.f;
        const int n = 24 * kSr;
        std::vector<float> L(n, 0.f), R(n, 0.f);
        addPhrase(L, 0.2, 2);
        addPluck(L, 13.0, pnb::midiToHz(76), 0.25f, 3);  // overdubbed note while looping
        addPluck(L, 13.5, pnb::midiToHz(79), 0.25f, 4);
        R = L;
        r.run(L, R, [&](int s, std::vector<float>& p) {
            const double t = (double)s / kSr;
            p[TapeEcho::kLoop] = (t > 4.2 && t < 21.0) ? 1.f : 0.f;
            double vs = 0;
            if (t > 7.0 && t < 9.0) vs = -12.0 * (t - 7.0) / 2.0;   // slow down an octave
            else if (t >= 9.0 && t < 10.0) vs = -12.0 + 19.0 * (t - 9.0);
            else if (t >= 10.0 && t < 12.0) vs = 7.0;
            p[TapeEcho::kVarispeed] = (float)vs;
            p[TapeEcho::kReverse] = (t > 15.0 && t < 19.0) ? 1.f : 0.f;
        });
        save("bande_loop.wav", L, R);
        check(finiteAll(L) && finiteAll(R), "loop finite");
    }
    // ======================================================== 7. freeze
    {
        Rig r;
        r.p[TapeEcho::kSync] = 1.f;
        r.p[TapeEcho::kDivision] = 10.f;  // 1/4
        r.p[TapeEcho::kHeads] = 4;        // 2+3
        r.p[TapeEcho::kFeedback] = 70.f;
        r.p[TapeEcho::kLoopLen] = 5.f;    // 4 beats
        const int n = 16 * kSr;
        std::vector<float> L(n, 0.f), R(n, 0.f);
        addPhrase(L, 0.2, 2);
        addPhrase(L, 6.2, 2, 0.35f);  // ignored while frozen
        R = L;
        r.run(L, R, [&](int s, std::vector<float>& p) {
            const double t = (double)s / kSr;
            p[TapeEcho::kFreeze] = (t > 4.4 && t < 12.0) ? 1.f : 0.f;
        });
        save("bande_freeze.wav", L, R);
        check(finiteAll(L) && finiteAll(R), "freeze finite");
    }

    // ======================================================== 8. loop pitch ratio vs speed ratio
    std::printf("== Loop varispeed: pitch ratio vs tape speed ratio (440 Hz captured)\n");
    for (float st : {7.f, -12.f, 12.f, -5.f}) {
        Rig r;
        r.p[TapeEcho::kSync] = 1.f;
        r.p[TapeEcho::kDivision] = 8.f;
        r.p[TapeEcho::kHeads] = 0;
        r.p[TapeEcho::kFeedback] = 0.f;
        r.p[TapeEcho::kWow] = 0.f;
        r.p[TapeEcho::kFlutter] = 0.f;
        r.p[TapeEcho::kHiss] = 0.f;
        r.p[TapeEcho::kWear] = 0.f;
        r.p[TapeEcho::kLoopLen] = 5.f;
        const int n = 9 * kSr;
        std::vector<float> L(n, 0.f), R(n, 0.f);
        addSine(L, 0.0, 3.0, 440.0, 0.25f);
        R = L;
        double v0 = 0, v1 = 0;
        r.run(L, R, [&](int s, std::vector<float>& p) {
            const double t = (double)s / kSr;
            p[TapeEcho::kFreeze] = t > 2.5 ? 1.f : 0.f;
            p[TapeEcho::kVarispeed] = t > 3.5 ? st : 0.f;
        }, [&](int s) {
            if (s == (int)(2.4 * kSr) / 32 * 32) v0 = r.fx.motorSpeed();
            if (s == (int)(7.0 * kSr) / 32 * 32) v1 = r.fx.motorSpeed();
        });
        // measure in a window fully inside the captured sine (loop = 2 s of a 3 s tone)
        const double f0 = zcFreq(L, (int)(1.5 * kSr), (int)(2.4 * kSr), kSr);
        const double f1 = zcFreq(L, (int)(6.5 * kSr), (int)(7.0 * kSr), kSr);
        const double pr = f1 / f0, sr = v1 / v0, ideal = std::exp2(st / 12.0);
        std::printf("  varispeed %+5.1f st: f %.2f -> %.2f Hz  pitch ratio %.5f  speed ratio %.5f  (ideal %.5f)  err %.2f cents\n",
                    st, f0, f1, pr, sr, ideal, 1200.0 * std::log2(pr / sr));
        check(std::fabs(1200.0 * std::log2(pr / sr)) < 3.0, "loop pitch ratio == speed ratio (< 3 cents)");
    }

    // ======================================================== 9. wow & flutter
    std::printf("== Wow & flutter (3150 Hz, head 1, measured on the echo)\n");
    for (int variant = 0; variant < 3; ++variant) {
        Rig r;
        r.p[TapeEcho::kSync] = 0.f;
        r.p[TapeEcho::kTime] = 300.f;
        r.p[TapeEcho::kHeads] = 0;
        r.p[TapeEcho::kFeedback] = 0.f;
        r.p[TapeEcho::kHiss] = 0.f;
        const char* label = "default (30/30)";
        if (variant == 1) { r.p[TapeEcho::kWow] = 100.f; r.p[TapeEcho::kFlutter] = 100.f; label = "wow/flutter 100"; }
        if (variant == 2) { r.p[TapeEcho::kWow] = 0.f; r.p[TapeEcho::kFlutter] = 0.f; label = "wow/flutter 0"; }
        const int n = 22 * kSr;
        std::vector<float> L(n, 0.f), R(n, 0.f);
        addSine(L, 0.0, 22.0, 3150.0, 0.2f);
        R = L;
        r.run(L, R);
        const std::vector<double> z = zeroCrossings(L, 2 * kSr, 21 * kSr);
        // per-cycle frequency, resampled at 1 kHz by linear interpolation
        std::vector<double> tf, ff;
        for (size_t i = 1; i < z.size(); ++i) { tf.push_back(0.5 * (z[i] + z[i - 1]) / kSr); ff.push_back(kSr / (z[i] - z[i - 1])); }
        std::vector<double> dev;
        size_t j = 0;
        for (double t = tf.front(); t < tf.back(); t += 0.001) {
            while (j + 1 < tf.size() && tf[j + 1] < t) ++j;
            const double a = (t - tf[j]) / (tf[j + 1] - tf[j]);
            dev.push_back(ff[j] + a * (ff[j + 1] - ff[j]));
        }
        double mean = 0;
        for (double d : dev) mean += d;
        mean /= dev.size();
        for (double& d : dev) d = d / mean - 1.0;
        // unweighted: 0.5..200 Hz ; weighted ~ IEC 386 / DIN 45507 (peak at 4 Hz): HP 0.8 Hz + 2x BP around 4 Hz
        std::vector<double> u = biquadFilter(dev, pnb::Biquad::HighPass, 0.5, 0.707, 1000.0);
        u = biquadFilter(u, pnb::Biquad::LowPass, 200.0, 0.707, 1000.0);
        std::vector<double> w = biquadFilter(dev, pnb::Biquad::BandPass, 4.0, 0.55, 1000.0);
        w = biquadFilter(w, pnb::Biquad::LowPass, 60.0, 0.707, 1000.0);
        auto rmsPk = [](const std::vector<double>& v, double& rms, double& pk2s) {
            double s = 0;
            const size_t a = v.size() / 10;
            std::vector<double> absv;
            for (size_t i = a; i < v.size(); ++i) { s += v[i] * v[i]; absv.push_back(std::fabs(v[i])); }
            rms = std::sqrt(s / (v.size() - a));
            std::sort(absv.begin(), absv.end());
            pk2s = absv[(size_t)(0.95 * absv.size())];  // 2-sigma-like peak
        };
        double ur, up, wr, wp;
        rmsPk(u, ur, up);
        rmsPk(w, wr, wp);
        std::printf("  %-16s unweighted rms %.3f %% (95%% pk %.3f %%)   weighted rms %.3f %% (95%% pk %.3f %%)\n", label, ur * 100,
                    up * 100, wr * 100, wp * 100);
        if (variant == 0) check(wp * 100 > 0.08 && wp * 100 < 0.35, "default weighted W&F within 0.1..0.3 %");
    }

    // ======================================================== 10. clicks on toggles
    std::printf("== Click check on toggles (sine 220 Hz input; click score = |d2| / local rms(d2), tone ~2, click > 5)\n");
    float worstA = 0.f, worstB = 0.f;
    for (int run = 0; run < 2; ++run) {
        Rig r;
        r.p[TapeEcho::kSync] = 0.f;
        r.p[TapeEcho::kTime] = 280.f;
        r.p[TapeEcho::kFeedback] = 40.f;
        r.p[TapeEcho::kHiss] = 0.f;
        r.p[TapeEcho::kWear] = 0.f;
        r.p[TapeEcho::kOverdub] = run == 0 ? 70.f : 0.f;
        const int n = 27 * kSr;
        std::vector<float> L(n, 0.f), R(n, 0.f);
        addSine(L, 0.0, 27.0, 220.0, 0.25f);
        R = L;
        struct Ev { double t; const char* what; };
        std::vector<Ev> evs;
        double win = 1.5;
        if (run == 0) {
            // structural toggles: checked over 1.5 s (covers head crossfades, splices, several loop passes)
            evs = {{3.0, "heads 1 -> 1+2+3"}, {4.5, "heads -> 2"},        {6.0, "Boucle on (capture)"},
                   {9.0, "Gel on (in loop)"},  {11.0, "Gel off"},          {13.0, "Boucle off (unroll)"},
                   {15.0, "Gel on (capture)"}, {17.0, "Gel off (exit)"},   {19.0, "Largeur 50 -> 100"},
                   {20.5, "Feedback 40 -> 0"}, {22.0, "Saturation 35->80"}, {24.0, "Effacement 100->30"}};
            r.run(L, R, [&](int s, std::vector<float>& p) {
                const double t = (double)s / kSr;
                p[TapeEcho::kHeads] = t < 3.0 ? 0.f : (t < 4.5 ? 6.f : 1.f);
                p[TapeEcho::kLoop] = (t >= 6.0 && t < 13.0) ? 1.f : 0.f;
                p[TapeEcho::kFreeze] = ((t >= 9.0 && t < 11.0) || (t >= 15.0 && t < 17.0)) ? 1.f : 0.f;
                p[TapeEcho::kWidth] = t >= 19.0 ? 100.f : 50.f;
                p[TapeEcho::kFeedback] = t >= 20.5 ? 0.f : 40.f;
                p[TapeEcho::kDrive] = t >= 22.0 ? 80.f : 35.f;
                p[TapeEcho::kErase] = t >= 24.0 ? 30.f : 100.f;
            });
            save("bande_toggles.wav", L, R);
        } else {
            // speed-changing toggles (the tape passes through zero speed): checked for an immediate
            // discontinuity (150 ms); later, material recorded at low speed legitimately plays back as a chirp.
            win = 0.15;
            evs = {{3.0, "Boucle on (od 0)"}, {5.0, "Inverse on"},  {8.0, "Inverse off"},     {11.0, "Boucle off"},
                   {13.0, "Moteur off"},      {15.5, "Moteur on"},  {19.0, "Sync on (glide)"}, {22.0, "Varispeed +7"},
                   {24.5, "Division 1/4->1/16"}};
            r.run(L, R, [&](int s, std::vector<float>& p) {
                const double t = (double)s / kSr;
                p[TapeEcho::kLoop] = (t >= 3.0 && t < 11.0) ? 1.f : 0.f;
                p[TapeEcho::kReverse] = (t >= 5.0 && t < 8.0) ? 1.f : 0.f;
                p[TapeEcho::kMotor] = (t >= 13.0 && t < 15.5) ? 0.f : 1.f;
                p[TapeEcho::kSync] = t >= 19.0 ? 1.f : 0.f;
                p[TapeEcho::kDivision] = t >= 24.5 ? 4.f : 10.f;
                p[TapeEcho::kVarispeed] = t >= 22.0 ? 7.f : 0.f;
            });
            save("bande_toggles_speed.wav", L, R);
        }
        const float base = std::max(clickScore(L, (int)(1.5 * kSr), (int)(2.9 * kSr), kSr), clickScore(R, (int)(1.5 * kSr), (int)(2.9 * kSr), kSr));
        std::printf("  [%s] baseline click score %.2f\n", run == 0 ? "structural, 1.5 s windows" : "speed, 150 ms windows", base);
        for (const Ev& e : evs) {
            const int a = (int)((e.t - 0.005) * kSr), b = (int)((e.t + win) * kSr);
            const float m = std::max(clickScore(L, a, b, kSr), clickScore(R, a, b, kSr));
            const float d2 = std::max(maxD2(L, a, b), maxD2(R, a, b));
            if (run == 0) worstA = std::max(worstA, m);
            else worstB = std::max(worstB, m);
            std::printf("  %-22s click score %5.2f   max|d2| %.5f\n", e.what, m, d2);
        }
    }
    check(worstA < 5.f, "no click on structural toggles (click score < 5)");
    check(worstB < 5.f, "no immediate click on speed toggles (click score < 5)");

    // ======================================================== 11. 110 % feedback for 60 s
    {
        Rig r;
        r.p[TapeEcho::kSync] = 0.f;
        r.p[TapeEcho::kTime] = 200.f;
        r.p[TapeEcho::kHeads] = 6;
        r.p[TapeEcho::kFeedback] = 110.f;
        r.p[TapeEcho::kBass] = 6.f;
        r.p[TapeEcho::kDrive] = 0.f;  // least saturation = worst case
        const int n = 60 * kSr;
        std::vector<float> L(n, 0.f), R(n, 0.f);
        addPhrase(L, 0.1, 1);
        R = L;
        pnbtest::Timer tm;
        r.run(L, R);
        const double sec = tm.seconds();
        std::printf("== 110 %% feedback, 60 s (heads 1+2+3, bass +6 dB, saturation 0):\n  ");
        float pk = 0;
        for (int s = 0; s < 60; s += 6) {
            double sum = 0;
            float p = 0;
            for (int i = s * kSr; i < (s + 1) * kSr; ++i) { sum += (double)L[(size_t)i] * L[(size_t)i]; p = std::max(p, std::fabs(L[(size_t)i])); }
            pk = std::max(pk, p);
            std::printf("t=%2ds rms %5.1f dB  ", s, 10 * std::log10(sum / kSr + 1e-20));
            if (s == 24) std::printf("\n  ");
        }
        float pkAll = 0;
        for (int i = 0; i < n; ++i) pkAll = std::max(pkAll, std::max(std::fabs(L[(size_t)i]), std::fabs(R[(size_t)i])));
        std::printf("\n  overall peak %.3f (%.2f dBFS), finite=%d, CPU realtime factor %.1fx (%.2f %% of a core)\n", pkAll,
                    20 * std::log10(pkAll), (int)(finiteAll(L) && finiteAll(R)), 60.0 / sec, sec / 60.0 * 100);
        check(finiteAll(L) && finiteAll(R) && pkAll < 1.0f, "110 % feedback stays bounded and finite");
        std::vector<float> l20(L.begin(), L.begin() + 20 * kSr), r20(R.begin(), R.begin() + 20 * kSr);
        save("bande_runaway110.wav", l20, r20);
    }

    {
        Rig r;
        r.p[TapeEcho::kSync] = 0.f;
        r.p[TapeEcho::kTime] = 200.f;
        r.p[TapeEcho::kHeads] = 6;
        r.p[TapeEcho::kFeedback] = 110.f;
        const int n = 60 * kSr;
        std::vector<float> L(n, 0.f), R(n, 0.f);
        addPhrase(L, 0.1, 1);
        R = L;
        r.run(L, R);
        float pk = 0;
        double s2 = 0;
        for (int i = 30 * kSr; i < n; ++i) { pk = std::max(pk, std::fabs(L[(size_t)i])); s2 += (double)L[(size_t)i] * L[(size_t)i]; }
        std::printf("== 110 %% feedback, 60 s, neutral tone / default saturation: last 30 s peak %.2f dBFS, rms %.2f dBFS, finite=%d\n",
                    20 * std::log10(pk), 10 * std::log10(s2 / (30.0 * kSr)), (int)(finiteAll(L) && finiteAll(R)));
        check(finiteAll(L) && pk < 1.f, "110 % neutral bounded");
    }
    // threshold of self-oscillation: tail growth per second at 90 / 100 / 105 % (click excitation, heads 1)
    for (float fb : {90.f, 100.f, 105.f}) {
        Rig r;
        r.p[TapeEcho::kSync] = 0.f;
        r.p[TapeEcho::kTime] = 250.f;
        r.p[TapeEcho::kFeedback] = fb;
        r.p[TapeEcho::kHiss] = 0.f;
        r.p[TapeEcho::kWear] = 0.f;
        const int n = 12 * kSr;
        std::vector<float> L(n, 0.f), R(n, 0.f);
        addClick(L, 0.1, 0.05f);
        R = L;
        r.run(L, R);
        auto rmsAt = [&](double t0) {
            double s = 0;
            for (int i = (int)(t0 * kSr); i < (int)((t0 + 1.0) * kSr); ++i) s += (double)L[(size_t)i] * L[(size_t)i];
            return 10 * std::log10(s / kSr + 1e-30);
        };
        std::printf("== feedback %5.1f %%: tail level 2-3 s %.1f dB, 10-11 s %.1f dB  (%+.2f dB/s)\n", fb, rmsAt(2.0), rmsAt(10.0),
                    (rmsAt(10.0) - rmsAt(2.0)) / 8.0);
    }
    // ======================================================== 12. CPU (default settings, 3 heads) + other rates
    {
        Rig r;
        r.p[TapeEcho::kHeads] = 6;
        const int n = 30 * kSr;
        std::vector<float> L(n, 0.f), R(n, 0.f);
        for (int b = 0; b < 15; ++b) addPhrase(L, b * 2.0, 1);
        R = L;
        pnbtest::Timer tm;
        r.run(L, R);
        const double sec = tm.seconds();
        std::printf("== CPU (48 kHz, heads 1+2+3, defaults): realtime factor %.1fx (%.2f %% of a core)\n", 30.0 / sec,
                    sec / 30.0 * 100);
    }
    for (int sr : {44100, 96000}) {
        Rig r(sr);
        r.p[TapeEcho::kSync] = 0.f;
        r.p[TapeEcho::kTime] = 250.f;
        r.p[TapeEcho::kFeedback] = 0.f;
        r.p[TapeEcho::kWow] = 0.f;
        r.p[TapeEcho::kFlutter] = 0.f;
        r.p[TapeEcho::kHiss] = 0.f;
        r.p[TapeEcho::kWear] = 0.f;
        const int n = 2 * sr;
        std::vector<float> L(n, 0.f), R(n, 0.f);
        const int c = sr / 2;
        for (int i = 0; i < 24; ++i) L[(size_t)(c + i)] = R[(size_t)(c + i)] = 0.5f * (float)(0.5 - 0.5 * std::cos(2.0 * pnb::kPiD * (i + 0.5) / 24));
        pnbtest::Timer tm;
        r.run(L, R);
        const double sec = tm.seconds();
        int best = 0;
        float bv = 0;
        for (int i = c + sr / 8; i < n; ++i) if (std::fabs(L[(size_t)i]) > bv) { bv = std::fabs(L[(size_t)i]); best = i; }
        const double t = (best - (c + 11.5)) * 1000.0 / sr;
        std::printf("== %d Hz: echo at %.2f ms (set 250), finite=%d, realtime factor %.1fx\n", sr, t,
                    (int)(finiteAll(L) && finiteAll(R)), 2.0 / sec);
        check(std::fabs(t - 250.0) < 0.6 && finiteAll(L), "other sample rates ok");
    }

    std::printf("\n%s (%d failure%s)\n", failures ? "SOME CHECKS FAILED" : "ALL CHECKS PASSED", failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
