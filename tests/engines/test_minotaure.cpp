// Penombre — offline test / render bench for the "Minotaure" engine.
// Build: g++ -std=c++17 -O2 -Wall -Wextra -I/home/user/Penombre tests/engines/test_minotaure.cpp core/src/engines/Minotaure.cpp
#include <algorithm>
#include <complex>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include "../../core/src/dsp/Oversampler.h"
#include "../../core/src/engines/Minotaure.h"
#include "../TestUtil.h"

using namespace pnb;
using M = Minotaure;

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
    M eng;
    int factor = 1;
    ParamLayout layout;
    std::vector<float> p;
    Oversampler dsL, dsR;
    std::vector<float> iL, iR, hL, hR;
    using Auto = std::function<void(double, std::vector<float>&)>;
    double engSeconds = 0.0;  // time spent inside eng.process()

    explicit Rig(int quality) {
        p = pnbtest::defaultParams(&M::addParams, layout, "t1.minotaure.");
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
    void render(double seconds, std::vector<Ev> evs, std::vector<float>& L, std::vector<float>& R, Auto au = nullptr) {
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
float peakDb(const std::vector<float>& L, size_t from = 0, size_t to = ~size_t(0)) {
    float pk = 0;
    for (size_t i = from; i < std::min(L.size(), to); ++i) pk = std::max(pk, std::fabs(L[i]));
    return gainToDb(pk);
}
float rmsDb(const std::vector<float>& L, size_t from, size_t to) {
    double s = 0;
    to = std::min(to, L.size());
    for (size_t i = from; i < to; ++i) s += (double)L[i] * L[i];
    return (float)(10.0 * std::log10(s / (double)std::max<size_t>(1, to - from) + 1e-30));
}
/// Mean pitch (MIDI) from upward zero crossings in [t0, t1] (works on saw-like waves).
double pitchZc(const std::vector<float>& x, double t0, double t1) {
    std::vector<double> cr;
    for (size_t i = (size_t)(t0 * kSr) + 1; i < (size_t)(t1 * kSr) && i < x.size(); ++i)
        if (x[i - 1] < 0.f && x[i] >= 0.f) cr.push_back((double)(i - 1) + x[i - 1] / (double)(x[i - 1] - x[i]));
    if (cr.size() < 2) return 0.0;
    const double period = (cr.back() - cr.front()) / (double)(cr.size() - 1);
    return 69.0 + 12.0 * std::log2((double)kSr / period / 440.0);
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
std::vector<Ev> note(double t0, double t1, float n, float vel = 0.8f) { return {{t0, n, vel}, {t1, n, 0.f}}; }
void append(std::vector<Ev>& a, const std::vector<Ev>& b) { a.insert(a.end(), b.begin(), b.end()); }

// Open patch for oscillator measurements: VCO1 saw only, filter wide open, clean output.
void openPatch(std::vector<float>& p) {
    p[M::kWave1] = 0; p[M::kMix] = 0; p[M::kNoise] = 0;
    p[M::kCutoff] = 16000; p[M::kEmphasis] = 0; p[M::kContour] = 0; p[M::kKeyTrack] = 0; p[M::kVelVcf] = 0;
    p[M::kAAttack] = 0.002f; p[M::kASustain] = 100; p[M::kDrive] = 0; p[M::kBass] = 0;
}

// ---------------------------------------------------------------- tests
void testLevels() {
    std::printf("\n== Levels (defaults, quality high) ==\n");
    float lo = 200, hi = -200;
    for (float n : {24.f, 29.f, 36.f, 43.f, 48.f, 60.f}) {
        Rig r(1);
        std::vector<float> L, R;
        r.render(2.5, note(0.05, 1.8, n), L, R);
        const float pk = peakDb(L);
        lo = std::min(lo, pk); hi = std::max(hi, pk);
        std::printf("  single note %3.0f vel .8 : peak %6.2f dBFS  rms(0.2-1.5 s) %6.2f dBFS\n", n, pk,
                    rmsDb(L, (size_t)(0.25 * kSr), (size_t)(1.5 * kSr)));
    }
    check(lo > -15.5f && hi < -8.5f, "single-note peaks within -12 dBFS +-3 dB");
    for (float v : {0.2f, 0.5f, 1.0f}) {
        Rig q(1);
        std::vector<float> L, R;
        q.render(1.5, note(0.05, 1.0, 36, v), L, R);
        std::printf("  note 36 vel %.1f           : peak %6.2f dBFS\n", v, peakDb(L));
    }
}

void testTuning() {
    std::printf("\n== Tuning (VCO1 saw, filter open) ==\n");
    double worst0 = 0, worst1 = 0;
    for (int drift = 0; drift < 2; ++drift) {
        for (float n : {24.f, 28.f, 33.f, 36.f, 43.f, 48.f, 60.f, 69.f, 84.f}) {
            Rig r(1);
            r.eng.setDriftScale((float)drift);
            openPatch(r.p);
            std::vector<float> L, R;
            r.render(2.6, note(0.0, 2.6, n), L, R);
            const double f = peakFreq(L, (size_t)(0.4 * kSr), (size_t)(2.0 * kSr), hz(n));
            const double c = cents(f, hz(n));
            (drift ? worst1 : worst0) = std::max(drift ? worst1 : worst0, std::fabs(c));
            std::printf("  %s note %4.0f  expected %9.3f Hz  measured %9.3f Hz  error %+7.3f ct\n",
                        drift ? "drift on " : "drift off", n, hz(n), f, c);
        }
    }
    std::printf("  worst |error|: %.4f ct (no drift), %.3f ct (with analog drift)\n", worst0, worst1);
    check(worst0 < 1.0, "tuning error < 1 cent (drift off)");
    check(worst1 < 1.0, "tuning error < 1 cent (with drift, 2 s average)");
    // VCO2 octave and beat
    for (int oc = 0; oc < 3; ++oc) {
        Rig r(1);
        r.eng.setDriftScale(0);
        openPatch(r.p);
        r.p[M::kMix] = 100; r.p[M::kOctave2] = (float)oc; r.p[M::kBeat] = 10;
        std::vector<float> L, R;
        r.render(2.6, note(0.0, 2.6, 36), L, R);
        const double ex = hz(36 + 12 * (oc - 1) + 0.1);
        const double f = peakFreq(L, (size_t)(0.4 * kSr), (size_t)(2.0 * kSr), ex);
        std::printf("  VCO2 octave %+d, beat 10 ct: %.4f Hz (expect %.4f, %+.3f ct)\n", oc - 1, f, ex, cents(f, ex));
        check(std::fabs(cents(f, ex)) < 1.0, "VCO2 octave / beat tuning");
    }
}

void testAliasing() {
    std::printf("\n== Aliasing: 4 kHz VCO1 through ladder + output stage (non-harmonic / harmonic energy) ==\n");
    const size_t N = 65536;
    const int m = 5461;
    const double f0 = (double)kSr * m / N;
    const float n0 = (float)(69.0 + 12.0 * std::log2(f0 / 440.0));
    const char* wn[3] = {"saw", "square", "triangle"};
    for (int w = 0; w < 3; ++w) {
        for (int q = 0; q < 3; ++q) {
            for (int drive = 0; drive < 2; ++drive) {
                if (w > 0 && drive) continue;
                Rig r(q);
                r.eng.setDriftScale(0);
                openPatch(r.p);
                r.p[M::kWave1] = (float)w;
                if (drive) { r.p[M::kDrive] = 15; r.p[M::kBass] = 40; }
                std::vector<float> L, R;
                r.render(2.0, note(0.0, 2.0, n0), L, R);
                std::vector<std::complex<double>> a(N);
                const auto win = bhWindow(N);
                const size_t st = L.size() - N;
                for (size_t i = 0; i < N; ++i) a[i] = (double)L[st + i] * win[i];
                fft(a);
                double eH = 0, eN = 0, worst = 0, fund = 0;
                for (size_t k = 20; k < N / 2; ++k) {
                    const double e = std::norm(a[k]);
                    const size_t h = (k + m / 2) / m;
                    const bool harm = h >= 1 && (size_t)std::llabs((long long)k - (long long)(h * m)) <= 4;
                    if (harm) { eH += e; if (h == 1) fund = std::max(fund, e); }
                    else { eN += e; worst = std::max(worst, e); }
                }
                const double ratio = 10 * std::log10(eN / eH);
                std::printf("  %-8s x%d %s: non-harmonic %7.1f dB, worst spur %7.1f dB re fundamental\n", wn[w], r.factor,
                            drive ? "(Drive 15 %, Basses 40 %)" : "(clean output)          ", ratio,
                            10 * std::log10(worst / fund));
                if (q >= 1) check(ratio < -80.0, "non-harmonic energy < -80 dB");
            }
        }
    }
}

void testSelfOsc() {
    std::printf("\n== Ladder self-oscillation (VCOs muted, emphasis 100 %%, key track 100 %%, cutoff 65.4 Hz) ==\n");
    const float notes[5] = {24, 36, 48, 60, 72};
    double off[5];
    for (int i = 0; i < 5; ++i) {
        Rig r(2);
        r.eng.setVcoMute(true);
        openPatch(r.p);
        r.p[M::kEmphasis] = 100; r.p[M::kKeyTrack] = 100; r.p[M::kCutoff] = 65.406f;
        std::vector<float> L, R;
        r.render(5.0, note(0.0, 5.0, notes[i]), L, R);
        const double guess = fftPeak(L, (size_t)(3.0 * kSr), 15, 20000);
        const double f = peakFreq(L, (size_t)(3.0 * kSr), (size_t)(1.8 * kSr), guess, 0.01);
        off[i] = cents(f, hz(notes[i]));
        std::printf("  note %3.0f: osc %9.3f Hz (key %8.3f Hz)  offset %+7.2f ct  level %6.1f dBFS\n", notes[i], f,
                    hz(notes[i]), off[i], peakDb(L, (size_t)(3.0 * kSr)));
    }
    double worst = 0;
    for (int i = 0; i < 5; ++i) worst = std::max(worst, std::fabs(off[i] - off[1]));
    std::printf("  tracking: max deviation C1..C5 relative to C2 = %.2f ct\n", worst);
    check(worst < 10.0, "self-oscillation tracks the keyboard (< 10 ct over 4 octaves)");
}

void testFilterResponse() {
    std::printf("\n== Ladder: bass loss vs emphasis, compensation, Basses shelf ==\n");
    // C1 saw, filter at 250 Hz: RMS of the sustained part
    for (int comp = 0; comp < 2; ++comp) {
        std::printf("  %s:", comp ? "Compens. on " : "Compens. off");
        for (float e : {0.f, 50.f, 80.f, 95.f}) {
            Rig r(1);
            r.eng.setDriftScale(0);
            openPatch(r.p);
            r.p[M::kCutoff] = 250; r.p[M::kEmphasis] = e; r.p[M::kCompensate] = (float)comp;
            std::vector<float> L, R;
            r.render(1.5, note(0.0, 1.5, 24), L, R);
            std::printf("  emph %2.0f%% %6.2f dB", e, rmsDb(L, (size_t)(0.5 * kSr), (size_t)(1.4 * kSr)));
        }
        std::printf("\n");
    }
    for (float b : {0.f, 50.f, 100.f}) {
        Rig r(1);
        r.eng.setDriftScale(0);
        openPatch(r.p);
        r.p[M::kCutoff] = 400; r.p[M::kBass] = b;
        std::vector<float> L, R;
        r.render(1.5, note(0.0, 1.5, 24), L, R);
        const double f1 = dftMag(L, (size_t)(0.4 * kSr), bhWindow(48000), hz(24));
        const double f8 = dftMag(L, (size_t)(0.4 * kSr), bhWindow(48000), 8 * hz(24));
        std::printf("  Basses %3.0f%%: fundamental (32.7 Hz) %6.2f dB, 8th harmonic (262 Hz) %6.2f dB (re. full scale)\n", b,
                    gainToDb((float)(f1 / 48000 * 2 / 0.35875)), gainToDb((float)(f8 / 48000 * 2 / 0.35875)));
    }
}

void testGlide() {
    std::printf("\n== Glide / legato / last-note priority ==\n");
    Rig r(1);
    r.eng.setDriftScale(0);
    openPatch(r.p);
    r.p[M::kGlide] = 0.3f; r.p[M::kLegato] = 1;
    std::vector<Ev> e = {{0.0, 36, 0.8f}, {1.0, 48, 0.8f}, {2.0, 48, 0.f}, {3.0, 36, 0.f}};
    std::vector<float> L, R;
    r.render(3.5, e, L, R);
    // pitch along the glide (zero-crossing periods over 30 ms windows); glide = 0.3 s (tau = 0.1 s)
    std::printf("  36 held, 48 legato at 1.0 s (glide 0.3 s), 48 released at 2.0 s:\n   ");
    for (double t : {0.9, 1.05, 1.1, 1.2, 1.3, 1.5, 1.9, 2.1, 2.2, 2.4, 2.9}) std::printf(" %.2fs:%.2f", t, pitchZc(L, t, t + 0.03));
    std::printf("\n");
    const double p1 = pitchZc(L, 1.0 + 0.1, 1.0 + 0.13);  // ~1 tau after the start: ~63 % of 12 st
    std::printf("  after 1 tau: %.2f st of 12 (expect ~7.6)\n", p1 - 36.0);
    const double pEnd = pitchZc(L, 1.6, 1.95), pBack = pitchZc(L, 2.6, 2.95);
    check(std::fabs(pEnd - 48) < 0.02 && std::fabs(pBack - 36) < 0.02 && p1 - 36 > 6.5 && p1 - 36 < 8.5,
          "exponential glide reaches the target; releasing the top note returns to the held one");
}

void testContours() {
    std::printf("\n== Contours (A 0.25 s, D 0.5 s, S 50 %%, R 0.6 s) ==\n");
    Rig r(1);
    r.eng.setDriftScale(0);
    openPatch(r.p);
    r.p[M::kAAttack] = 0.25f; r.p[M::kADecay] = 0.5f; r.p[M::kASustain] = 50; r.p[M::kRelease] = 0.6f;
    std::vector<float> L, R;
    r.render(3.5, note(0.0, 2.0, 57), L, R);
    const size_t w = 480;
    std::vector<float> e(L.size() / w);
    for (size_t k = 0; k < e.size(); ++k) e[k] = rmsDb(L, k * w, (k + 1) * w);
    size_t ipk = 0;
    for (size_t k = 0; k < 100; ++k) if (e[k] > e[ipk]) ipk = k;
    size_t i60 = 200;
    while (i60 < e.size() && e[i60] > e[195] - 60.f) ++i60;
    std::printf("  amp peak at %.2f s, sustain %.2f dB re peak, release to -60 dB in %.2f s\n", ipk * 0.01, e[180] - e[ipk],
                (i60 - 200) * 0.01);
    check(ipk >= 22 && ipk <= 29 && std::fabs(e[180] - e[ipk] + 6.02f) < 0.6f && std::fabs((i60 - 200) * 0.01 - 0.6) < 0.07,
          "loudness contour times / sustain as set");
}

// ---------------------------------------------------------------- musical renders
void renderPedals() {
    Rig r(1);
    auto& p = r.p;
    p[M::kCutoff] = 300; p[M::kEmphasis] = 22; p[M::kContour] = 35; p[M::kFAttack] = 0.02f; p[M::kFDecay] = 1.2f;
    p[M::kFSustain] = 40; p[M::kAAttack] = 0.008f; p[M::kADecay] = 3.f; p[M::kASustain] = 90; p[M::kRelease] = 0.6f;
    p[M::kBeat] = 8; p[M::kBass] = 55; p[M::kDrive] = 12;
    std::vector<Ev> e;
    const float seq[8] = {24, 31, 29, 26, 24, 27, 22, 36};
    for (int i = 0; i < 8; ++i) append(e, note(0.1 + 1.6 * i, 0.1 + 1.6 * i + 1.35, seq[i], 0.65f + 0.05f * (float)(i % 3)));
    std::vector<float> L, R;
    r.render(14.0, e, L, R);
    save("minotaure_pedals.wav", L, R);
}

void renderPluck() {
    Rig r(1);
    auto& p = r.p;
    p[M::kWave2] = 1; p[M::kOctave2] = 0; p[M::kMix] = 35;
    p[M::kCutoff] = 120; p[M::kEmphasis] = 45; p[M::kContour] = 70; p[M::kFAttack] = 0.001f; p[M::kFDecay] = 0.18f;
    p[M::kFSustain] = 0; p[M::kAAttack] = 0.001f; p[M::kADecay] = 0.5f; p[M::kASustain] = 30; p[M::kRelease] = 0.08f;
    p[M::kVelVcf] = 70; p[M::kBass] = 45; p[M::kDrive] = 25; p[M::kKeyTrack] = 60;
    const float line[16] = {28, 28, 40, 28, 31, 28, 35, 38, 28, 28, 40, 33, 35, 31, 26, 27};
    std::vector<Ev> e;
    double t = 0.1;
    for (int k = 0; k < 32; ++k) {
        const float vel = (k % 4 == 0) ? 1.0f : ((k % 2) ? 0.45f : 0.7f);
        append(e, note(t, t + 0.12, line[k % 16], vel));
        t += 0.1875;
    }
    std::vector<float> L, R;
    r.render(t + 0.6, e, L, R);
    save("minotaure_pluck.wav", L, R);
}

void renderGlide() {
    Rig r(1);
    auto& p = r.p;
    p[M::kGlide] = 0.12f; p[M::kLegato] = 1; p[M::kCutoff] = 260; p[M::kEmphasis] = 35; p[M::kContour] = 40;
    p[M::kFDecay] = 0.9f; p[M::kFSustain] = 35; p[M::kADecay] = 2.f; p[M::kASustain] = 90; p[M::kRelease] = 0.3f;
    p[M::kWave2] = 1; p[M::kOctave2] = 2; p[M::kMix] = 30; p[M::kBass] = 50;
    const float line[12] = {24, 31, 36, 34, 31, 29, 27, 29, 31, 24, 22, 24};
    std::vector<Ev> e;
    double t = 0.1;
    for (int k = 0; k < 12; ++k) {  // overlapping notes => legato
        const double len = (k % 3 == 2) ? 0.9 : 0.5;
        e.push_back({t, line[k], 0.8f});
        e.push_back({t + len + 0.06, line[k], 0.f});
        t += len;
    }
    std::vector<float> L, R;
    r.render(t + 1.0, e, L, R);
    save("minotaure_glide.wav", L, R);
}

void renderResSweep() {
    Rig r(2);
    auto& p = r.p;
    p[M::kContour] = 0; p[M::kKeyTrack] = 0; p[M::kASustain] = 100; p[M::kRelease] = 0.5f; p[M::kBass] = 30;
    std::vector<Ev> e = note(0.1, 11.5, 24, 0.8f);
    append(e, note(6.0, 11.5, 31, 0.8f));
    std::vector<float> L, R;
    r.render(12.5, e, L, R, [](double t, std::vector<float>& q) {
        const double ph = std::fmod(t / 6.0, 1.0);
        const double tri = ph < 0.5 ? ph * 2 : 2 - ph * 2;
        q[M::kCutoff] = (float)(30.0 * std::pow(250.0, tri));
        q[M::kEmphasis] = (float)std::min(100.0, 60.0 + 40.0 * t / 5.0);
    });
    save("minotaure_res_sweep.wav", L, R);
}

void renderDrive() {
    Rig r(1);
    auto& p = r.p;
    p[M::kCutoff] = 500; p[M::kEmphasis] = 30; p[M::kContour] = 45; p[M::kFDecay] = 0.4f; p[M::kFSustain] = 30;
    p[M::kBass] = 60; p[M::kWave2] = 1;
    std::vector<Ev> e;
    for (int i = 0; i < 8; ++i) append(e, note(0.1 + 0.8 * i, 0.1 + 0.8 * i + 0.6, i % 2 ? 31.f : 24.f, 0.9f));
    std::vector<float> L, R;
    r.render(6.8, e, L, R, [](double t, std::vector<float>& q) { q[M::kDrive] = (float)std::min(100.0, t / 6.0 * 100.0); });
    save("minotaure_drive.wav", L, R);
}

void renderExtremes() {
    Rig r(2);
    auto& p = r.p;
    p[M::kEmphasis] = 100; p[M::kContour] = 100; p[M::kNoise] = 100; p[M::kVelVcf] = 100; p[M::kDrive] = 100;
    p[M::kBass] = 100; p[M::kCompensate] = 1; p[M::kFAttack] = 0.001f; p[M::kFDecay] = 0.002f; p[M::kAAttack] = 0.001f;
    p[M::kRelease] = 0.002f; p[M::kKeyTrack] = 100;
    std::vector<Ev> e;
    for (int k = 0; k < 60; ++k) e.push_back({0.07 * k, (float)(12 + (k * 11) % 96), k % 5 == 4 ? 0.f : 0.1f + 0.9f * (float)((k * 37) % 10) / 9.f});
    for (int k = 0; k < 96; ++k) e.push_back({4.3, (float)(12 + k), 0.f});
    std::vector<float> L, R;
    r.render(5.0, e, L, R, [](double t, std::vector<float>& q) {
        q[M::kCutoff] = (float)(20.0 * std::pow(800.0, 0.5 + 0.5 * std::sin(t * 13.0)));
        q[M::kWave1] = (float)((int)(t * 4) % 3);
        q[M::kWave2] = (float)((int)(t * 3) % 3);
        q[M::kOctave2] = (float)((int)(t * 5) % 3);
        q[M::kGlide] = t > 2.0 ? 0.05f : 0.f;
        q[M::kLegato] = t > 3.0 ? 1.f : 0.f;
    });
    save("minotaure_extremes.wav", L, R);
    std::vector<float> L2, R2;
    r.render(0.5, {}, L2, R2);
    check(r.eng.isSilent(), "isSilent() after release");
}

void testCpu() {
    std::printf("\n== CPU ==\n");
    for (int q = 1; q <= 2; ++q) {
        Rig r(q);
        r.p[M::kDrive] = 30; r.p[M::kWave2] = 2;
        std::vector<Ev> e;
        for (int i = 0; i < 40; ++i) append(e, note(0.5 * i, 0.5 * i + 0.45, (float)(24 + (i * 5) % 24)));
        std::vector<float> L, R;
        const double secs = 20.0;
        pnbtest::Timer tm;
        r.render(secs, e, L, R);
        const double el = tm.seconds();
        std::printf("  x%d: %.0f s audio: engine %.3f s (%.2f %% of a core, realtime x%.0f); with test decimators %.3f s\n",
                    r.factor, secs, r.engSeconds, 100.0 * r.engSeconds / secs, secs / r.engSeconds, el);
        if (q == 1) check(r.engSeconds / secs < 0.015, "engine < 1.5 % of a core at 2x (brief target)");
        if (q == 2) check(r.engSeconds / secs < 0.03, "engine < 3 % of a core at 4x (ultra)");
    }
}

}  // namespace

int main(int argc, char** argv) {
    ScopedNoDenormals nd;
    const std::string only = argc > 1 ? argv[1] : "";
    if (only == "alias") { testAliasing(); return 0; }
    if (only == "osc") { testSelfOsc(); return 0; }
    if (only == "filter") { testFilterResponse(); return 0; }
    if (only == "levels") { testLevels(); return 0; }
    if (only == "cpu") { testCpu(); return 0; }
    {
        ParamLayout l;
        ParamBuilder b(l, "t1.minotaure.", "T1", "Minotaure");
        M::addParams(b);
        std::printf("Minotaure: %d parameters\n", b.count());
        for (int i = 0; i < l.size(); ++i) {
            const ParamDef& d = l.def(i);
            std::printf("  %2d %-24s %-12s [%g .. %g] def %g %s\n", i, d.id.c_str(), d.name.c_str(), d.min, d.max, d.def,
                        d.unit.c_str());
        }
        check(b.count() == M::kNumParams && b.count() <= 26, "parameter count / enum order");
    }
    testLevels();
    testTuning();
    testAliasing();
    testSelfOsc();
    testFilterResponse();
    testGlide();
    testContours();
    std::printf("\n== Renders ==\n");
    renderPedals();
    renderPluck();
    renderGlide();
    renderResSweep();
    renderDrive();
    renderExtremes();
    testCpu();
    std::printf("\n%s (%d failure%s)\n", gFails ? "SOME CHECKS FAILED" : "ALL CHECKS PASSED", gFails, gFails == 1 ? "" : "s");
    return gFails ? 1 : 0;
}
