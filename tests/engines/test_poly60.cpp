// Penombre — offline test / render bench for the "Poly 60" engine.
// Build: g++ -std=c++17 -O2 -Wall -Wextra -I/home/user/Penombre tests/engines/test_poly60.cpp core/src/engines/Poly60.cpp
#include <algorithm>
#include <complex>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include "../../core/src/dsp/Oversampler.h"
#include "../../core/src/engines/Poly60.h"
#include "../TestUtil.h"

using namespace pnb;
using P = Poly60;

namespace {

const std::string kOut = "/home/user/Penombre/renders/";
constexpr int kSr = 48000;
constexpr int kBlock = 32;
int gFails = 0;

void check(bool ok, const char* what) {
    std::printf("  [%s] %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) ++gFails;
}

struct Ev { double t; float note; float vel; };  // vel <= 0 : note off

struct Rig {
    P eng;
    int factor = 1;
    ParamLayout layout;
    std::vector<float> p;
    Oversampler dsL, dsR;
    std::vector<float> iL, iR, hL, hR;
    std::vector<float> trace;  // optional per-block probe
    double engSeconds = 0.0;   // time spent inside eng.process()
    using Auto = std::function<void(double, std::vector<float>&)>;
    using Probe = std::function<float(P&)>;

    explicit Rig(int quality) {
        p = pnbtest::defaultParams(&P::addParams, layout, "t1.poly60.");
        factor = eng.oversampling(quality);
        eng.prepare((double)kSr * factor, kBlock * factor);
        dsL.prepare(factor, kBlock);
        dsR.prepare(factor, kBlock);
        iL.assign((size_t)(kBlock * factor), 0.f);
        iR = iL;
        hL.assign(kBlock, 0.f);
        hR = hL;
        eng.setParams(p.data());
    }
    void render(double seconds, std::vector<Ev> evs, std::vector<float>& L, std::vector<float>& R,
                Auto au = nullptr, Probe probe = nullptr) {
        std::stable_sort(evs.begin(), evs.end(), [](const Ev& a, const Ev& b) { return a.t < b.t; });
        size_t ei = 0;
        const long total = (long)(seconds * kSr);
        L.clear(); R.clear();
        L.reserve((size_t)total); R.reserve((size_t)total);
        for (long pos = 0; pos < total; pos += kBlock) {
            const int nb = (int)std::min<long>(kBlock, total - pos);
            if (au) au((double)pos / kSr, p);
            eng.setParams(p.data());
            int done = 0;
            while (done < nb) {
                while (ei < evs.size() && (long)std::llround(evs[ei].t * kSr) <= pos + done) {
                    if (evs[ei].vel > 0.f) eng.noteOn(evs[ei].note, evs[ei].vel);
                    else eng.noteOff(evs[ei].note);
                    ++ei;
                }
                int next = nb;
                if (ei < evs.size()) {
                    const long es = (long)std::llround(evs[ei].t * kSr) - pos;
                    if (es > done && es < nb) next = (int)es;
                }
                const int n = next - done;
                std::fill(iL.begin(), iL.end(), 0.f);
                std::fill(iR.begin(), iR.end(), 0.f);
                const auto t0 = std::chrono::steady_clock::now();
                eng.process(iL.data(), iR.data(), n * factor);
                engSeconds += std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
                dsL.downsample(iL.data(), hL.data() + done, n);
                dsR.downsample(iR.data(), hR.data() + done, n);
                done = next;
            }
            for (int i = 0; i < nb; ++i) { L.push_back(hL[(size_t)i]); R.push_back(hR[(size_t)i]); }
            if (probe) trace.push_back(probe(eng));
        }
    }
};

// ---------------------------------------------------------------- analysis helpers
void fft(std::vector<std::complex<double>>& a) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const double ang = -2.0 * kPiD / (double)len;
        const std::complex<double> wl(std::cos(ang), std::sin(ang));
        for (size_t i = 0; i < n; i += len) {
            std::complex<double> w(1.0);
            for (size_t j = 0; j < len / 2; ++j) {
                const auto u = a[i + j], v = a[i + j + len / 2] * w;
                a[i + j] = u + v;
                a[i + j + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}
std::vector<double> bhWindow(size_t n) {
    std::vector<double> w(n);
    for (size_t i = 0; i < n; ++i) {
        const double x = 2.0 * kPiD * (double)i / (double)(n - 1);
        w[i] = 0.35875 - 0.48829 * std::cos(x) + 0.14128 * std::cos(2 * x) - 0.01168 * std::cos(3 * x);
    }
    return w;
}
double dftMag(const std::vector<float>& x, size_t start, const std::vector<double>& win, double f) {
    const double ang = -2.0 * kPiD * f / kSr;
    const std::complex<double> rot(std::cos(ang), std::sin(ang));
    std::complex<double> ph(1.0), acc(0.0);
    for (size_t n = 0; n < win.size(); ++n) {
        acc += (double)x[start + n] * win[n] * ph;
        ph *= rot;
        if ((n & 1023) == 0) ph /= std::abs(ph);
    }
    return std::abs(acc);
}
/// Peak frequency near fGuess (+-span relative): coarse scan + golden-section refinement.
double peakFreq(const std::vector<float>& x, size_t start, size_t len, double fGuess, double span = 0.03) {
    const auto win = bhWindow(len);
    const double lo = fGuess * (1 - span), hi = fGuess * (1 + span);
    const int N = 160;
    double best = lo, bestM = -1;
    for (int i = 0; i <= N; ++i) {
        const double f = lo + (hi - lo) * i / N;
        const double m = dftMag(x, start, win, f);
        if (m > bestM) { bestM = m; best = f; }
    }
    double a = best - (hi - lo) / N, b = best + (hi - lo) / N;
    const double gr = 0.6180339887;
    double c = b - gr * (b - a), d = a + gr * (b - a);
    double fc = dftMag(x, start, win, c), fd = dftMag(x, start, win, d);
    for (int it = 0; it < 40; ++it) {
        if (fc > fd) { b = d; d = c; fd = fc; c = b - gr * (b - a); fc = dftMag(x, start, win, c); }
        else { a = c; c = d; fc = fd; d = a + gr * (b - a); fd = dftMag(x, start, win, d); }
    }
    return 0.5 * (a + b);
}
/// Strongest spectral peak between fLo and fHi (FFT, 2^16 points from start).
double fftPeak(const std::vector<float>& x, size_t start, double fLo, double fHi) {
    const size_t N = 65536;
    std::vector<std::complex<double>> a(N);
    const auto w = bhWindow(N);
    for (size_t i = 0; i < N; ++i) a[i] = (start + i < x.size()) ? x[start + i] * w[i] : 0.0;
    fft(a);
    size_t best = 1;
    double bm = 0;
    for (size_t k = (size_t)(fLo * N / kSr); k < (size_t)(fHi * N / kSr) && k < N / 2; ++k)
        if (std::abs(a[k]) > bm) { bm = std::abs(a[k]); best = k; }
    return (double)best * kSr / N;
}
double cents(double f, double ref) { return 1200.0 * std::log2(f / ref); }
double hz(double note) { return 440.0 * std::pow(2.0, (note - 69.0) / 12.0); }
float peakDb(const std::vector<float>& L, const std::vector<float>& R, size_t from = 0, size_t to = ~size_t(0)) {
    float pk = 0;
    for (size_t i = from; i < std::min(L.size(), to); ++i) pk = std::max(pk, std::max(std::fabs(L[i]), std::fabs(R[i])));
    return gainToDb(pk);
}
bool allFinite(const std::vector<float>& x) {
    for (float v : x) if (!std::isfinite(v)) return false;
    return true;
}
void save(const char* name, const std::vector<float>& L, const std::vector<float>& R) {
    pnbtest::writeWav(kOut + name, L, R, kSr);
    pnbtest::printStats(name, L, R);
    if (!allFinite(L) || !allFinite(R)) { std::printf("  NaN/Inf in %s\n", name); ++gFails; }
}
std::vector<Ev> chord(double t0, double t1, std::initializer_list<float> notes, float vel = 0.8f) {
    std::vector<Ev> e;
    for (float n : notes) { e.push_back({t0, n, vel}); e.push_back({t1, n, 0.f}); }
    return e;
}
void append(std::vector<Ev>& a, const std::vector<Ev>& b) { a.insert(a.end(), b.begin(), b.end()); }

// "Open" DCO-measurement patch: saw only, filter wide open, no chorus / age / modulation.
void openPatch(std::vector<float>& p) {
    p[P::kSaw] = 1; p[P::kPulse] = 0; p[P::kSub] = 0; p[P::kNoise] = 0;
    p[P::kCutoff] = 20000; p[P::kResonance] = 0; p[P::kEnvAmount] = 0; p[P::kKeyFollow] = 0;
    p[P::kChorus] = 0; p[P::kAge] = 0; p[P::kLfoDco] = 0; p[P::kLfoVcf] = 0;
    p[P::kAttack] = 0.002f; p[P::kSustain] = 100; p[P::kRelease] = 0.05f;
}

// ---------------------------------------------------------------- tests
void testLevels() {
    std::printf("\n== Levels (defaults, quality high) ==\n");
    float worst = -200, best = 200;
    for (float n : {36.f, 48.f, 60.f, 72.f, 84.f}) {
        Rig r(1);
        std::vector<float> L, R;
        r.render(2.5, chord(0.05, 1.8, {n}), L, R);
        const float pk = peakDb(L, R);
        worst = std::max(worst, pk); best = std::min(best, pk);
        std::printf("  single note %3.0f vel .8 : peak %6.2f dBFS\n", n, pk);
    }
    check(best > -15.5f && worst < -8.5f, "single-note peaks within -12 dBFS +-3 dB");
    Rig r(1);
    std::vector<float> L, R;
    r.render(3.0, chord(0.05, 2.2, {48, 55, 60, 64}), L, R);
    const float pk = peakDb(L, R);
    std::printf("  4-note chord (C3 G3 C4 E4)  : peak %6.2f dBFS\n", pk);
    check(pk < -2.f, "4-note chord peak <= ~-3 dBFS");
    // velocity response
    for (float v : {0.2f, 0.5f, 1.0f}) {
        Rig q(1);
        q.render(1.5, chord(0.05, 1.0, {60}, v), L, R);
        std::printf("  note 60 vel %.1f           : peak %6.2f dBFS\n", v, peakDb(L, R));
    }
}

void testTuning() {
    std::printf("\n== Tuning (saw, filter open, chorus off) ==\n");
    double worst = 0, worstAged = 0;
    for (int aged = 0; aged < 2; ++aged) {
        for (float n : {24.f, 36.f, 45.f, 57.f, 60.f, 69.f, 81.f, 93.f, 100.f}) {
            Rig r(1);
            openPatch(r.p);
            if (aged) r.p[P::kAge] = 25;
            std::vector<float> L, R;
            r.render(2.6, chord(0.0, 2.6, {n}), L, R);
            const double f = peakFreq(L, (size_t)(0.4 * kSr), (size_t)(2.0 * kSr), hz(n));
            const double c = cents(f, hz(n));
            if (aged) worstAged = std::max(worstAged, std::fabs(c)); else worst = std::max(worst, std::fabs(c));
            std::printf("  %s note %5.1f  expected %9.3f Hz  measured %9.3f Hz  error %+7.3f ct\n",
                        aged ? "Âge 25%" : "Âge 0  ", n, hz(n), f, c);
        }
    }
    std::printf("  worst |error|: %.4f ct (Âge 0), %.3f ct (Âge 25 %%, includes deliberate drift)\n", worst, worstAged);
    check(worst < 1.0, "tuning error < 1 cent (Âge 0)");
    check(worstAged < 3.0, "tuning error with default Âge stays within a few cents");
    // octave switch
    Rig r(1);
    openPatch(r.p);
    r.p[P::kOctave] = 0;
    std::vector<float> L, R;
    r.render(2.0, chord(0.0, 2.0, {60}), L, R);
    const double f = peakFreq(L, (size_t)(0.3 * kSr), (size_t)(1.5 * kSr), hz(48));
    std::printf("  16' on C4: %.3f Hz (expect %.3f)\n", f, hz(48));
    check(std::fabs(cents(f, hz(48))) < 1.0, "16' range is one octave down");
}

void testAliasing() {
    std::printf("\n== Aliasing: 4 kHz saw through the full voice (non-harmonic / harmonic energy) ==\n");
    const size_t N = 65536;
    const int m = 5461;  // f0 = 48000 * 5461 / 65536 = 3999.76 Hz: harmonics and aliases on exact bins
    const double f0 = (double)kSr * m / N;
    const float note = (float)(69.0 + 12.0 * std::log2(f0 / 440.0));
    for (int q = 0; q < 3; ++q) {
        Rig r(q);
        openPatch(r.p);
        std::vector<float> L, R;
        r.render(2.0, chord(0.0, 2.0, {note}), L, R);
        std::vector<std::complex<double>> a(N);
        const auto w = bhWindow(N);
        const size_t st = L.size() - N;
        for (size_t i = 0; i < N; ++i) a[i] = (double)L[st + i] * w[i];
        fft(a);
        double eH = 0, eN = 0, eNa = 0, worstBin = 0, fund = 0;
        for (size_t k = 20; k < N / 2; ++k) {
            const double e = std::norm(a[k]);
            const size_t h = (k + m / 2) / m;
            const bool harm = h >= 1 && (size_t)std::llabs((long long)k - (long long)(h * m)) <= 4;
            if (harm) { eH += e; if (h == 1) fund = std::max(fund, e); }
            else { eN += e; if ((double)k * kSr / N < 20000.0) eNa += e; worstBin = std::max(worstBin, e); }
        }
        const double ratio = 10 * std::log10(eN / eH), ratioA = 10 * std::log10(eNa / eH);
        std::printf("  x%d (%s): non-harmonic %7.1f dB (0-20 kHz: %7.1f dB), worst spur %7.1f dB re fundamental\n",
                    r.factor, q == 0 ? "eco  " : (q == 1 ? "high " : "ultra"), ratio, ratioA,
                    10 * std::log10(worstBin / fund));
        if (q >= 1) check(ratio < -80.0, "non-harmonic energy < -80 dB");
    }
}

void testSelfOsc() {
    std::printf("\n== Filter self-oscillation pitch tracking (res 100 %%, key follow 100 %%, cutoff 261.6 Hz) ==\n");
    const float notes[6] = {36, 48, 60, 72, 84, 96};
    double off[6];
    for (int i = 0; i < 6; ++i) {
        const float n = notes[i];
        Rig r(1);
        openPatch(r.p);
        r.p[P::kSaw] = 0;
        r.p[P::kResonance] = 100;
        r.p[P::kKeyFollow] = 100;
        r.p[P::kCutoff] = 261.63f;
        std::vector<float> L, R;
        r.render(3.0, chord(0.0, 3.0, {n}), L, R);
        const double guess = fftPeak(L, (size_t)(1.5 * kSr), 20, 20000);
        const double f = peakFreq(L, (size_t)(1.5 * kSr), (size_t)(1.2 * kSr), guess, 0.01);
        off[i] = cents(f, hz(n));
        std::printf("  note %3.0f: osc %9.3f Hz (key %8.3f Hz)  offset %+7.2f ct  level %6.1f dBFS\n", n, f, hz(n), off[i],
                    peakDb(L, R, (size_t)(1.5 * kSr)));
    }
    double worst = 0;
    for (int i = 0; i < 5; ++i) worst = std::max(worst, std::fabs(off[i] - off[2]));
    std::printf("  tracking: max deviation C2..C6 relative to C4 = %.2f ct (C7: %+.2f ct)\n", worst, off[5] - off[2]);
    check(worst < 10.0, "self-oscillation tracks the keyboard (< 10 ct over C2..C6)");
}

void testChorus() {
    std::printf("\n== Chorus: LFO rate / delay range (engine probe) + end-to-end delay estimate ==\n");
    const char* names[4] = {"off", "I", "II", "I+II"};
    for (int mode = 1; mode <= 3; ++mode) {
        Rig r(1);
        openPatch(r.p);
        r.p[P::kSaw] = 0;
        r.p[P::kNoise] = 60;
        r.p[P::kChorus] = (float)mode;
        r.p[P::kBbdNoise] = 0;
        std::vector<float> L, R;
        r.render(6.0, chord(0.0, 6.0, {60}), L, R, nullptr, [](P& e) { return e.chorusDelayMs(); });
        // probe: delay min/max and LFO rate from mean crossings
        const auto& t = r.trace;
        const size_t s0 = t.size() / 6;
        float lo = 1e9f, hi = -1e9f;
        for (size_t i = s0; i < t.size(); ++i) { lo = std::min(lo, t[i]); hi = std::max(hi, t[i]); }
        const float mid = 0.5f * (lo + hi);
        int cross = 0;
        long first = -1, last = -1;
        for (size_t i = s0 + 1; i < t.size(); ++i)
            if (t[i - 1] < mid && t[i] >= mid) { if (first < 0) first = (long)i; last = (long)i; ++cross; }
        const double rate = cross > 1 ? (cross - 1) / ((double)(last - first) * kBlock / kSr) : 0.0;
        // end-to-end: delay of (L-R)/2 against (L+R)/2 by windowed cross-correlation
        std::vector<float> dry(L.size()), wet(L.size());
        for (size_t i = 0; i < L.size(); ++i) { dry[i] = 0.5f * (L[i] + R[i]); wet[i] = 0.5f * (L[i] - R[i]); }
        const int win = mode == 3 ? 384 : 1024;
        float elo = 1e9f, ehi = -1e9f;
        for (size_t c = (size_t)kSr; c + (size_t)win + 400 < L.size(); c += 192) {
            double bestV = -1;
            int bestLag = 0;
            std::vector<double> cc(300, 0.0);
            for (int lag = 40; lag < 300; ++lag) {
                double acc = 0;
                for (int i = 0; i < win; ++i) acc += (double)wet[c + (size_t)i + (size_t)lag] * dry[c + (size_t)i];
                cc[(size_t)lag] = acc;
                if (acc > bestV) { bestV = acc; bestLag = lag; }
            }
            double fr = 0;
            if (bestLag > 40 && bestLag < 299) {
                const double y0 = cc[(size_t)bestLag - 1], y1 = cc[(size_t)bestLag], y2 = cc[(size_t)bestLag + 1];
                const double den = y0 - 2 * y1 + y2;
                if (std::fabs(den) > 1e-12) fr = 0.5 * (y0 - y2) / den;
            }
            const float ms = (float)((bestLag + fr) * 1000.0 / kSr);
            elo = std::min(elo, ms); ehi = std::max(ehi, ms);
        }
        std::printf("  mode %-4s: probe delay %.2f..%.2f ms, LFO %.3f Hz | end-to-end delay %.2f..%.2f ms\n",
                    names[mode], lo, hi, rate, elo, ehi);
        const float expLo[4] = {0, 2.0f, 1.66f, 3.3f}, expHi[4] = {0, 5.0f, 5.35f, 3.7f};
        const double expRate[4] = {0, 0.513, 0.863, 9.75};
        check(std::fabs(lo - expLo[mode]) < 0.08f && std::fabs(hi - expHi[mode]) < 0.08f &&
                  std::fabs(rate - expRate[mode]) < 0.05 * expRate[mode],
              "chorus delay range and LFO rate as designed");
        check(std::fabs(elo - expLo[mode]) < 0.25f && std::fabs(ehi - expHi[mode]) < 0.25f,
              "end-to-end wet delay matches");
    }
}


/// 10 ms RMS envelope in dB.
std::vector<float> envDb(const std::vector<float>& x) {
    const size_t w = 480;
    std::vector<float> e(x.size() / w);
    for (size_t k = 0; k < e.size(); ++k) {
        double s = 0;
        for (size_t i = 0; i < w; ++i) s += (double)x[k * w + i] * x[k * w + i];
        e[k] = (float)(10 * std::log10(s / w + 1e-30));
    }
    return e;
}

void testEnvelopeLfo() {
    std::printf("\n== Envelope timing (A 0.3 s, D 0.6 s, S 50 %%, R 0.8 s) and LFO delay ==\n");
    {
        Rig r(1);
        openPatch(r.p);
        r.p[P::kAttack] = 0.3f; r.p[P::kDecay] = 0.6f; r.p[P::kSustain] = 50; r.p[P::kRelease] = 0.8f;
        std::vector<float> L, R;
        r.render(4.0, chord(0.0, 2.5, {69}), L, R);
        const auto e = envDb(L);  // 10 ms frames
        size_t ipk = 0;
        for (size_t k = 0; k < 150; ++k) if (e[k] > e[ipk]) ipk = k;
        const float sus = e[220];  // 2.2 s
        size_t i60 = 250;
        while (i60 < e.size() && e[i60] > e[245] - 60.f) ++i60;
        std::printf("  attack peak at %.2f s, sustain %.2f dB re peak, release to -60 dB in %.2f s\n", ipk * 0.01,
                    sus - e[ipk], (i60 - 250) * 0.01);
        check(ipk >= 27 && ipk <= 34 && std::fabs(sus - e[ipk] + 6.02f) < 0.6f && std::fabs((i60 - 250) * 0.01 - 0.8) < 0.08,
              "ADSR times / sustain level as set");
    }
    {
        Rig r(1);
        openPatch(r.p);
        r.p[P::kLfoDco] = 60; r.p[P::kLfoRate] = 5.f; r.p[P::kLfoDelay] = 1.5f;
        std::vector<float> L, R;
        r.render(3.0, chord(0.0, 3.0, {69}), L, R);
        auto dev = [&](double t0, double t1) {  // pitch spread (cents) from zero-crossing periods
            double lo = 1e9, hi = -1e9;
            double last = -1;
            for (size_t i = (size_t)(t0 * kSr) + 1; i < (size_t)(t1 * kSr); ++i)
                if (L[i - 1] < 0 && L[i] >= 0) {
                    const double t = (double)(i - 1) + L[i - 1] / (double)(L[i - 1] - L[i]);
                    if (last > 0) { const double c = cents(kSr / (t - last), 440.0); lo = std::min(lo, c); hi = std::max(hi, c); }
                    last = t;
                }
            return hi - lo;
        };
        const double early = dev(0.25, 0.55), late = dev(2.0, 2.9);
        std::printf("  vibrato (LFO->DCO 60 %%, delay 1.5 s): pitch swing %.1f ct in 0.25-0.55 s, %.1f ct after 2 s\n", early, late);
        check(early < 3.0 && late > 50.0, "LFO delay fades the modulation in");
    }
    {
        // BBD hiss: side channel energy 2-8 kHz on a dark note, Bruit BBD 0 vs 100 %
        double e[2], sig = 0;
        for (int k = 0; k < 2; ++k) {
            Rig r(1);
            openPatch(r.p);
            r.p[P::kCutoff] = 300; r.p[P::kChorus] = 1; r.p[P::kBbdNoise] = k ? 100.f : 0.f;
            std::vector<float> L, R;
            r.render(2.0, chord(0.0, 2.0, {48}), L, R);
            const size_t N = 65536, st = 24000;
            std::vector<std::complex<double>> a(N);
            const auto w = bhWindow(N);
            for (size_t i = 0; i < N; ++i) a[i] = 0.5 * (L[st + i] - R[st + i]) * w[i];
            fft(a);
            double s = 0;
            for (size_t b = 2000 * N / kSr; b < 8000 * N / kSr; ++b) s += std::norm(a[b]);
            e[k] = s;
            if (k) { sig = 0; for (size_t i = 0; i < N; ++i) sig += 0.25 * (double)(L[st + i] + R[st + i]) * (L[st + i] + R[st + i]); sig /= N; }
            if (k) std::printf("  BBD hiss at 100 %%: %.1f dBFS rms (2-8 kHz, side) vs note %.1f dBFS rms\n",
                               10 * std::log10(s / (0.375 * (double)N * N / 2) + 1e-30), 10 * std::log10(sig));
        }
        std::printf("  BBD hiss (side, 2-8 kHz) on a note: +%.1f dB with Bruit BBD 100 %% vs 0 %%\n", 10 * std::log10(e[1] / e[0]));
    }
}

// ---------------------------------------------------------------- musical renders
void renderStrings(int mode, const char* file) {
    Rig r(1);
    auto& p = r.p;
    p[P::kSaw] = 1; p[P::kPulse] = 0; p[P::kSub] = 0;
    p[P::kHpf] = 1; p[P::kCutoff] = 3200; p[P::kResonance] = 8; p[P::kEnvAmount] = 12; p[P::kKeyFollow] = 40;
    p[P::kAttack] = 0.35f; p[P::kDecay] = 2.0f; p[P::kSustain] = 85; p[P::kRelease] = 1.4f;
    p[P::kLfoRate] = 5.2f; p[P::kLfoDelay] = 1.0f; p[P::kLfoDco] = 18;
    p[P::kChorus] = (float)mode;
    std::vector<Ev> e;
    append(e, chord(0.2, 3.0, {48, 55, 60, 64, 71}, 0.75f));    // Cmaj7
    append(e, chord(3.1, 5.9, {45, 52, 60, 64, 67}, 0.7f));     // Am7
    append(e, chord(6.0, 8.8, {41, 53, 57, 60, 64}, 0.75f));    // Fmaj7
    append(e, chord(8.9, 11.5, {43, 50, 59, 62, 67}, 0.8f));    // G
    std::vector<float> L, R;
    r.render(14.0, e, L, R);
    save(file, L, R);
}

void renderBrass() {
    Rig r(1);
    auto& p = r.p;
    p[P::kSaw] = 1; p[P::kCutoff] = 520; p[P::kResonance] = 22; p[P::kEnvAmount] = 55; p[P::kKeyFollow] = 45;
    p[P::kAttack] = 0.07f; p[P::kDecay] = 0.5f; p[P::kSustain] = 62; p[P::kRelease] = 0.28f;
    p[P::kLfoDco] = 10; p[P::kLfoDelay] = 0.6f; p[P::kChorus] = 1; p[P::kVelVcf] = 40;
    std::vector<Ev> e;
    const double beat = 0.45;
    double t = 0.2;
    const float prog[4][4] = {{53, 57, 60, 65}, {55, 58, 62, 67}, {57, 60, 64, 69}, {55, 59, 62, 67}};
    for (int bar = 0; bar < 4; ++bar) {
        const float* c = prog[bar];
        append(e, chord(t, t + 0.25, {c[0], c[1], c[2], c[3]}, 0.95f)); t += beat;
        append(e, chord(t, t + 0.18, {c[0], c[1], c[2], c[3]}, 0.65f)); t += beat * 0.5;
        append(e, chord(t, t + 1.0, {c[0], c[1], c[2], c[3]}, 0.85f)); t += beat * 2.5;
    }
    std::vector<float> L, R;
    r.render(t + 1.5, e, L, R);
    save("poly60_brass.wav", L, R);
}

void renderPwmPad() {
    Rig r(1);
    auto& p = r.p;
    p[P::kSaw] = 0; p[P::kPulse] = 1; p[P::kPwAmount] = 75; p[P::kPwmSource] = 1; p[P::kSub] = 35;
    p[P::kCutoff] = 2300; p[P::kResonance] = 12; p[P::kEnvAmount] = 8; p[P::kKeyFollow] = 30;
    p[P::kAttack] = 0.6f; p[P::kDecay] = 3.0f; p[P::kSustain] = 90; p[P::kRelease] = 2.0f;
    p[P::kLfoRate] = 0.7f; p[P::kLfoDelay] = 0.f; p[P::kChorus] = 2;
    std::vector<Ev> e;
    append(e, chord(0.2, 4.5, {50, 57, 62, 65, 69}, 0.7f));
    append(e, chord(4.6, 9.0, {46, 53, 58, 62, 65}, 0.7f));
    std::vector<float> L, R;
    r.render(12.0, e, L, R);
    save("poly60_pwm_pad.wav", L, R);
}

void renderResSweep() {
    Rig r(1);
    auto& p = r.p;
    p[P::kSaw] = 1; p[P::kSub] = 40; p[P::kEnvAmount] = 0; p[P::kKeyFollow] = 0;
    p[P::kAttack] = 0.01f; p[P::kSustain] = 100; p[P::kRelease] = 0.5f; p[P::kChorus] = 0;
    std::vector<Ev> e = chord(0.1, 13.0, {36}, 0.8f);
    append(e, chord(6.5, 13.0, {43}, 0.8f));
    std::vector<float> L, R;
    r.render(14.0, e, L, R, [](double t, std::vector<float>& q) {
        const double ph = std::fmod(t / 6.5, 1.0);
        const double tri = ph < 0.5 ? ph * 2 : 2 - ph * 2;
        q[P::kCutoff] = (float)(40.0 * std::pow(300.0, tri));
        q[P::kResonance] = (float)(t < 6.5 ? 70 + 30 * (t / 6.5) : 100);
    });
    save("poly60_res_sweep.wav", L, R);
}

void renderBass() {
    Rig r(1);
    auto& p = r.p;
    p[P::kOctave] = 0; p[P::kSaw] = 1; p[P::kPulse] = 0; p[P::kSub] = 70;
    p[P::kCutoff] = 300; p[P::kResonance] = 35; p[P::kEnvAmount] = 48; p[P::kKeyFollow] = 50;
    p[P::kAttack] = 0.0015f; p[P::kDecay] = 0.28f; p[P::kSustain] = 25; p[P::kRelease] = 0.09f;
    p[P::kChorus] = 0; p[P::kVelVcf] = 50;
    const float line[16] = {36, 36, 48, 36, 39, 36, 43, 46, 36, 36, 48, 41, 43, 39, 34, 35};
    std::vector<Ev> e;
    double t = 0.1;
    for (int k = 0; k < 32; ++k) {
        const float n = line[k % 16];
        const float vel = (k % 4 == 0) ? 1.0f : ((k % 2) ? 0.55f : 0.75f);
        append(e, chord(t, t + 0.16, {n}, vel));
        t += 0.2;
    }
    std::vector<float> L, R;
    r.render(t + 0.6, e, L, R);
    save("poly60_bass.wav", L, R);
}

void renderExtremes() {
    Rig r(2);
    auto& p = r.p;
    p[P::kVoices] = 12; p[P::kPulse] = 1; p[P::kPwmSource] = 2; p[P::kPwAmount] = 100; p[P::kSub] = 100;
    p[P::kNoise] = 100; p[P::kResonance] = 100; p[P::kEnvAmount] = 100; p[P::kLfoVcf] = 100; p[P::kLfoDco] = 100;
    p[P::kLfoRate] = 20; p[P::kLfoDelay] = 0; p[P::kVelVcf] = 100; p[P::kAge] = 100; p[P::kBbdNoise] = 100;
    p[P::kAttack] = 0.0015f; p[P::kDecay] = 0.05f; p[P::kSustain] = 50; p[P::kRelease] = 0.0015f;
    std::vector<Ev> e;
    for (int k = 0; k < 40; ++k) e.push_back({0.05 * k, (float)(24 + (k * 7) % 84), 0.1f + 0.9f * (float)((k * 37) % 10) / 9.f});
    for (int k = 0; k < 40; ++k) e.push_back({2.5 + 0.03 * k, (float)(24 + (k * 7) % 84), 0.f});
    std::vector<float> L, R;
    r.render(5.0, e, L, R, [](double t, std::vector<float>& q) {
        q[P::kCutoff] = (float)(20.0 * std::pow(1000.0, 0.5 + 0.5 * std::sin(t * 9.0)));
        q[P::kOctave] = (float)((int)(t * 3) % 3);
        q[P::kChorus] = (float)((int)(t * 2) % 4);
        q[P::kHpf] = (float)((int)(t * 5) % 4);
        q[P::kVcaMode] = t > 3.5 ? 1.f : 0.f;
        q[P::kResonance] = t > 4.0 ? 0.f : 100.f;
    });
    save("poly60_extremes.wav", L, R);
    // silence detection after everything is released
    check(r.eng.isSilent() || r.eng.activeVoices() == 0, "voices end after release");
}

void testCpu() {
    std::printf("\n== CPU ==\n");
    for (int q = 1; q <= 2; ++q) {
        Rig r(q);
        r.p[P::kPulse] = 1; r.p[P::kPwmSource] = 1; r.p[P::kPwAmount] = 50; r.p[P::kSub] = 30;
        r.p[P::kLfoDco] = 10; r.p[P::kLfoVcf] = 10; r.p[P::kChorus] = 1;
        std::vector<float> L, R;
        const double secs = 20.0;
        pnbtest::Timer tm;
        r.render(secs, chord(0.0, secs, {48, 52, 55, 59, 62, 67}), L, R);
        const double el = tm.seconds();
        const double es = r.engSeconds;
        std::printf("  x%d: 6 voices + chorus, %.0f s audio: engine %.3f s -> realtime x%.1f, %.2f %% core (%.2f %%/voice);"
                    " with test decimators %.3f s\n", r.factor, secs, es, secs / es, 100.0 * es / secs, 100.0 * es / secs / 6.0, el);
        if (q == 1) check(es / secs / 6.0 < 0.015, "< 1.5 % of a core per voice at 2x");
    }
}

}  // namespace

int main(int argc, char** argv) {
    ScopedNoDenormals nd;
    const std::string only = argc > 1 ? argv[1] : "";
    if (only == "alias") { testAliasing(); return 0; }
    if (only == "osc") { testSelfOsc(); return 0; }
    if (only == "env") { testEnvelopeLfo(); return 0; }
    if (only == "cpu") { testCpu(); return 0; }
    {
        ParamLayout l;
        ParamBuilder b(l, "t1.poly60.", "T1", "Poly 60");
        P::addParams(b);
        std::printf("Poly 60: %d parameters\n", b.count());
        for (int i = 0; i < l.size(); ++i) {
            const ParamDef& d = l.def(i);
            std::printf("  %2d %-22s %-12s [%g .. %g] def %g %s\n", i, d.id.c_str(), d.name.c_str(), d.min, d.max, d.def,
                        d.unit.c_str());
        }
        check(b.count() == P::kNumParams && b.count() <= 26, "parameter count / enum order");
    }
    testLevels();
    testTuning();
    testAliasing();
    testSelfOsc();
    testChorus();
    testEnvelopeLfo();
    std::printf("\n== Renders ==\n");
    renderStrings(1, "poly60_strings_chorus1.wav");
    renderStrings(2, "poly60_strings_chorus2.wav");
    renderStrings(3, "poly60_strings_chorus12.wav");
    renderBrass();
    renderPwmPad();
    renderResSweep();
    renderBass();
    renderExtremes();
    testCpu();
    std::printf("\n%s (%d failure%s)\n", gFails ? "SOME CHECKS FAILED" : "ALL CHECKS PASSED", gFails, gFails == 1 ? "" : "s");
    return gFails ? 1 : 0;
}
