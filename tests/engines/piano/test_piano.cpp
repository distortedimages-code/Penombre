// Penombre — tests, measurements and renders of the "Piano" engine (docs/piano/README.md).
//   build: ninja -C build penombre_test_piano     run from the repository root:
//   build/tools/penombre_test_piano [quick] [only <test> ...] [calib] [renders] [probe]
// Writes the measurement tables docs/piano/*.csv, WAV renders to $PIANO_WAV_DIR (default /tmp/piano_wav) and, with
// "renders", MP3s to renders/piano_mp3/ (ffmpeg). The figures are drawn by tests/engines/piano/plot_piano.py.
#include <algorithm>
#include <atomic>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <new>
#include <string>
#include <vector>

#include "../../../core/src/engines/piano/Piano.h"
#include "../../TestUtil.h"

// ---------------------------------------------------------------------------
// Allocation counter (real-time check): every operator new while gCountAlloc is set is counted.
static std::atomic<long> gAllocs{0};
static std::atomic<bool> gCountAlloc{false};
void* operator new(std::size_t n) {
    if (gCountAlloc.load(std::memory_order_relaxed)) gAllocs.fetch_add(1, std::memory_order_relaxed);
    void* p = std::malloc(n ? n : 1);
    if (!p) throw std::bad_alloc();
    return p;
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void* operator new[](std::size_t n) {
    if (gCountAlloc.load(std::memory_order_relaxed)) gAllocs.fetch_add(1, std::memory_order_relaxed);
    void* p = std::malloc(n ? n : 1);
    if (!p) throw std::bad_alloc();
    return p;
}
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace {

using namespace pnb;
using namespace pnb::piano;
using PI = Piano;

std::string gWav = "/tmp/piano_wav/";
const std::string kDoc = "docs/piano/";
const std::string kMp3 = "renders/piano_mp3/";
int gFail = 0;
bool gQuick = false;

#define CHECK(cond, ...)                \
    do {                                \
        if (!(cond)) {                  \
            std::printf("  ** FAIL: "); \
            std::printf(__VA_ARGS__);   \
            std::printf("\n");          \
            ++gFail;                    \
        }                               \
    } while (0)

double db(double x) { return 20.0 * std::log10(std::max(x, 1e-12)); }
FILE* csv(const char* name, const char* header) {
    FILE* f = std::fopen((kDoc + name).c_str(), "w");
    if (f) std::fprintf(f, "%s\n", header);
    return f;
}

// ---------------------------------------------------------------------------
/// Host simulation: 32-sample host blocks (the engine's control rate), events at block boundaries.
struct Rig {
    ParamLayout layout;
    std::vector<float> P;
    PI eng;
    double sr = 48000.0;
    struct Ev { double t; int type; float a, b; };
    std::vector<Ev> ev;
    std::function<void(double, PI&)> hook;

    explicit Rig(int quality = 1, double rate = 48000.0, uint32_t seed = 0x50454E4Fu) : sr(rate) {
        P = pnbtest::defaultParams(PI::addParams, layout, "t1.piano.");
        eng.setInstanceSeed(seed);
        eng.oversampling(quality);
        eng.prepare(sr, 32);
        eng.setParams(P.data());
    }
    int idx(const char* id) const { return layout.indexOf(std::string("t1.piano.") + id); }
    void set(const char* id, float v) {
        const int i = idx(id);
        if (i < 0) { std::printf("unknown param %s\n", id); return; }
        P[(size_t)i] = v;
        eng.setParams(P.data());
    }
    /// Applies a preset's engine values (vfx.* / mix.* are the track's, ignored here).
    void preset(const Preset& pr) {
        for (int i = 0; i < layout.size(); ++i) P[(size_t)i] = layout.def(i).def;
        for (const auto& v : pr.values)
            if (std::strncmp(v.id, "vfx.", 4) && std::strncmp(v.id, "mix.", 4)) set(v.id, v.value);
        eng.setParams(P.data());
    }
    void on(double t, float n, float v) { ev.push_back({t, 0, n, v}); }
    void off(double t, float n) { ev.push_back({t, 1, n, 0.f}); }
    void note(double t, double dur, float n, float v) { on(t, n, v); off(t + dur, n); }
    void param(double t, const char* id, float v) { ev.push_back({t, 2, (float)idx(id), v}); }
    void render(double secs, std::vector<float>& L, std::vector<float>& R) {
        std::stable_sort(ev.begin(), ev.end(), [](const Ev& a, const Ev& b) { return a.t < b.t; });
        const int blk = 32;
        const int nb = (int)(secs * sr / blk);
        L.assign((size_t)nb * blk, 0.f);
        R.assign((size_t)nb * blk, 0.f);
        size_t e = 0;
        for (int b = 0; b < nb; ++b) {
            const double t = b * (double)blk / sr;
            const size_t e0 = e;
            while (e < ev.size() && ev[e].t <= t) ++e;
            for (size_t k = e0; k < e; ++k)
                if (ev[k].type == 2 && ev[k].a >= 0.f) P[(size_t)ev[k].a] = ev[k].b;
            eng.setParams(P.data());
            for (size_t k = e0; k < e; ++k) {
                if (ev[k].type == 0) eng.noteOn(ev[k].a, ev[k].b);
                else if (ev[k].type == 1) eng.noteOff(ev[k].a);
            }
            if (hook) hook(t, eng);
            if (!eng.isSilent()) eng.process(&L[(size_t)b * blk], &R[(size_t)b * blk], blk);
        }
        ev.clear();
    }
};

void saveWav(const std::string& name, const std::vector<float>& L, const std::vector<float>& R, int sr = 48000) {
    pnbtest::writeWav(gWav + name, L, R, sr);
}
std::vector<float> mono(const std::vector<float>& L, const std::vector<float>& R) {
    std::vector<float> m(L.size());
    for (size_t i = 0; i < L.size(); ++i) m[i] = 0.5f * (L[i] + R[i]);
    return m;
}
float peakOf(const std::vector<float>& L, const std::vector<float>& R, size_t a = 0, size_t b = (size_t)-1) {
    float p = 0.f;
    b = std::min(b, L.size());
    for (size_t i = a; i < b; ++i) p = std::max(p, std::max(std::fabs(L[i]), std::fabs(R[i])));
    return p;
}

// ---------------------------------------------------------------------------
// Spectral helpers
void fft(std::vector<std::complex<double>>& a) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const std::complex<double> w = std::polar(1.0, -2.0 * kPiD / (double)len);
        for (size_t i = 0; i < n; i += len) {
            std::complex<double> wk = 1.0;
            for (size_t k = 0; k < len / 2; ++k) {
                const auto u = a[i + k], v = a[i + k + len / 2] * wk;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                wk *= w;
            }
        }
    }
}
double dftMag(const std::vector<float>& x, size_t a, size_t n, double f, double sr) {
    std::complex<double> acc = 0.0, rot = std::polar(1.0, -2.0 * kPiD * f / sr), ph = 1.0;
    for (size_t i = 0; i < n && a + i < x.size(); ++i) {
        const double h = 0.5 - 0.5 * std::cos(2.0 * kPiD * (double)i / (double)(n - 1));
        acc += h * (double)x[a + i] * ph;
        ph *= rot;
        if ((i & 1023) == 1023) ph /= std::abs(ph);
    }
    return std::abs(acc) * 4.0 / (double)n;
}
/// Frequency of the strongest peak within +-range cents of f0 (Hann window, golden-section refinement).
double peakFreq(const std::vector<float>& x, size_t a, size_t n, double f0, double sr, double range = 40.0) {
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
double cents(double f, double ref) { return 1200.0 * std::log2(f / ref); }
/// Power-weighted mean frequency within +-range cents of f0 (pitch of a beating unison partial).
double centroidFreq(const std::vector<float>& x, size_t a, size_t n, double f0, double sr, double range = 12.0) {
    double sw = 0.0, sf = 0.0;
    for (double c = -range; c <= range; c += 0.25) {
        const double m = dftMag(x, a, n, f0 * std::pow(2.0, c / 1200.0), sr);
        sw += m * m;
        sf += m * m * c;
    }
    return f0 * std::pow(2.0, (sw > 0.0 ? sf / sw : 0.0) / 1200.0);
}
/// Spectral centroid (Hz) of x[a, a+n) (Hann, FFT), above `fmin`.
double spectralCentroid(const std::vector<float>& x, size_t a, size_t n, double sr, double fmin = 20.0) {
    std::vector<std::complex<double>> X(n);
    for (size_t i = 0; i < n; ++i)
        X[i] = (a + i < x.size() ? x[a + i] : 0.f) * (0.5 - 0.5 * std::cos(2.0 * kPiD * (double)i / (double)(n - 1)));
    fft(X);
    double sw = 0.0, sf = 0.0;
    for (size_t k = 1; k < n / 2; ++k) {
        const double f = (double)k * sr / (double)n;
        if (f < fmin) continue;
        const double m = std::abs(X[k]);
        sw += m;
        sf += m * f;
    }
    return sw > 0.0 ? sf / sw : 0.0;
}
/// Envelope (dB) of the partial near f (narrow band, heterodyne + 2nd-order low-pass) every `hop` samples.
std::vector<double> partialEnvelope(const std::vector<float>& x, double f, double sr, double bw, size_t hop) {
    std::vector<double> env;
    double re = 0, im = 0, re2 = 0, im2 = 0;
    const double a = 1.0 - std::exp(-2.0 * kPiD * bw / sr);
    double ph = 0.0;
    const double dph = 2.0 * kPiD * f / sr;
    for (size_t i = 0; i < x.size(); ++i) {
        const double c = std::cos(ph), s = std::sin(ph);
        ph += dph;
        if (ph > 2.0 * kPiD) ph -= 2.0 * kPiD;
        re += a * (x[i] * c - re);
        im += a * (-x[i] * s - im);
        re2 += a * (re - re2);
        im2 += a * (im - im2);
        if (i % hop == 0) env.push_back(db(2.0 * std::sqrt(re2 * re2 + im2 * im2)));
    }
    return env;
}
/// Least-squares slope (dB/s) of env over [t0, t1] s.
double slopeDbS(const std::vector<double>& env, double hopSec, double t0, double t1) {
    double sx = 0, sy = 0, sxx = 0, sxy = 0;
    int n = 0;
    for (size_t i = (size_t)(t0 / hopSec); i < env.size() && (double)i * hopSec <= t1; ++i) {
        const double x = (double)i * hopSec, y = env[i];
        sx += x; sy += y; sxx += x * x; sxy += x * y; ++n;
    }
    if (n < 3) return 0.0;
    return (n * sxy - sx * sy) / (n * sxx - sx * sx);
}

/// Click detector (as tests/engines/test_lames.cpp): energy above 15 kHz in 1 ms frames relative to the median of the
/// surrounding sounding frames (dB).
double clickIndexDb(const std::vector<float>& x, double fromSec = 0.0, double sr = 48000.0, double floorDb = -80.0) {
    Biquad h1, h2;
    h1.set(Biquad::HighPass, 15000.f, 0.5412f, 0.f, (float)sr);
    h2.set(Biquad::HighPass, 15000.f, 1.3066f, 0.f, (float)sr);
    const size_t F = (size_t)(sr / 1000.0);
    std::vector<double> e, lv;
    double acc = 0.0, lev = 0.0;
    for (size_t i = 0; i < x.size(); ++i) {
        const double h = h2.tick(h1.tick(x[i]));
        acc += h * h;
        lev = std::max(lev, (double)std::fabs(x[i]));
        if ((i + 1) % F == 0) { e.push_back(acc); lv.push_back(lev); acc = 0.0; lev = 0.0; }
    }
    double best = 1.0;
    for (size_t i = std::max<size_t>(10, (size_t)(fromSec * 1000.0)); i + 10 < e.size(); ++i) {
        if (lv[i] < 1e-4) continue;
        if (e[i] < (double)F * std::pow(10.0, floorDb / 10.0)) continue;  // inaudible high-frequency energy
        std::vector<double> w;
        for (size_t k = i - 10; k < i + 10; ++k)
            if (lv[k] >= 1e-4) w.push_back(e[k]);
        if (w.size() < 8) continue;
        std::nth_element(w.begin(), w.begin() + (long)(w.size() / 2), w.end());
        best = std::max(best, e[i] / (w[w.size() / 2] + 1e-14));
    }
    return 10.0 * std::log10(best);
}

const char* kShort[kNumModels] = {"concert", "parlour", "upright", "felt", "old", "prepared"};

/// A clean measurement rig: no organic variation, no key errors, no mechanics.
void cleanRig(Rig& rig, int model) {
    rig.set("model", (float)model);
    rig.set("life", 0.f);
    rig.set("wear", 0.f);
    rig.set("mechanics", 0.f);
}

/// One note: returns stereo render.
void playOne(int model, float note, float vel, double secs, std::vector<float>& L, std::vector<float>& R,
             std::function<void(Rig&)> cfg = nullptr, double hold = -1.0) {
    Rig rig(1);
    rig.set("model", (float)model);
    if (cfg) cfg(rig);
    if (hold > 0.0) rig.note(0.01, hold, note, vel);
    else rig.on(0.01, note, vel);
    rig.render(secs, L, R);
}

// ===========================================================================
void testProbe3() {
    std::printf("\n== Probe: envelopes of partials 1-3 for single-string notes\n");
    for (int note : {24, 33}) {
        Rig rig(1);
        cleanRig(rig, 0);
        rig.set("sympathy", 0.f);
        rig.set("phantom", 0.f);
        rig.on(0.01, (float)note, 0.7f);
        std::vector<float> L, R;
        rig.render(12.0, L, R);
        const auto mo = mono(L, R);
        const double f1 = midiToHz(rig.eng.tunedPitch((float)note));
        for (int k = 1; k <= 3; ++k) {
            const auto env = partialEnvelope(mo, f1 * k, 48000.0, std::min(8.0, 0.05 * f1), 480);
            std::printf("  n %d k %d:", note, k);
            for (double t = 0.1; t < 12.0; t += 0.8) std::printf(" %5.1f", env[(size_t)(t / 0.01)]);
            std::printf("\n");
        }
    }
}

void testProbe4() {
    std::printf("\n== Probe: click index per parameter jump\n");
    struct J { const char* id; float v; };
    const J js[] = {{"sustain", 100.f}, {"brightness", 0.f}, {"distance", 100.f}, {"width", 0.f}, {"soundboard", 100.f},
                    {"lid", 0.f}, {"sympathy", 100.f}, {"moderator", 100.f}, {"model", 2.f}, {"damper", 0.f}, {"stiffness", 200.f},
                    {"pedal", 100.f}};
    for (const J& j : js) {
        Rig rig(1);
        rig.set("life", 0.f);
        rig.set("mechanics", 0.f);
        for (float n : {45.f, 57.f, 64.f}) rig.on(0.05, n, 0.8f);
        rig.param(0.8, j.id, j.v);
        std::vector<float> L, R;
        rig.render(1.6, L, R);
        std::printf("  %-12s %.1f dB\n", j.id, std::max(clickIndexDb(L, 0.15), clickIndexDb(R, 0.15)));
    }
    for (int note : {21, 28, 33, 40}) {
        Rig rig(1);
        rig.set("life", 0.f);
        rig.set("mechanics", 0.f);
        rig.note(0.05, 0.6, (float)note, 0.9f);
        std::vector<float> L, R;
        rig.render(2.0, L, R);
        std::printf("  release %d: %.1f dB\n", note, std::max(clickIndexDb(L, 0.15), clickIndexDb(R, 0.15)));
        if (note == 21) saveWav("release21.wav", L, R);
    }
}

void testProbeRender() {
    std::printf("\n== Probe renders (WAV in %s)\n", gWav.c_str());
    for (int m : {0, 3, 2, 4}) {
        Rig rig(1);
        rig.set("model", (float)m);
        double t = 0.05;
        for (float note : {36.f, 60.f, 84.f}) for (float vel : {0.3f, 0.8f}) { rig.note(t, 1.6, note, vel); t += 2.2; }
        std::vector<float> L, R;
        rig.render(t + 1.0, L, R);
        saveWav(std::string("probe_notes_") + kShort[m] + ".wav", L, R);
        // a slow progression with a melody, pedal changes at each chord
        Rig r2(1);
        r2.set("model", (float)m);
        const float ch[4][4] = {{45.f, 52.f, 57.f, 60.f}, {41.f, 48.f, 57.f, 60.f}, {36.f, 43.f, 52.f, 55.f}, {43.f, 50.f, 55.f, 59.f}};
        const float mel[8] = {76.f, 72.f, 74.f, 71.f, 72.f, 67.f, 69.f, 71.f};
        for (int c = 0; c < 4; ++c) {
            const double t0 = 0.1 + 3.0 * c;
            r2.param(t0 - 0.08, "pedal", 0.f);
            r2.param(t0 + 0.05, "pedal", 100.f);
            for (int k = 0; k < 4; ++k) r2.note(t0 + 0.03 * k, 2.6, ch[c][k], 0.42f + 0.05f * (float)k);
            r2.note(t0 + 0.2, 1.3, mel[2 * c], 0.62f);
            r2.note(t0 + 1.6, 1.3, mel[2 * c + 1], 0.55f);
        }
        r2.render(15.0, L, R);
        saveWav(std::string("probe_phrase_") + kShort[m] + ".wav", L, R);
        std::printf("  %s: notes peak %.1f dBFS, phrase peak %.1f dBFS\n", kShort[m], db(peakOf(L, R)), db(peakOf(L, R)));
    }
}

void testProbeForce() {
    std::printf("\n== Probe: hammer force pulses -> %shammer_force.csv\n", gWav.c_str());
    FILE* f = std::fopen((gWav + "hammer_force.csv").c_str(), "w");
    std::vector<float> buf(2400);
    for (int m : {0, 3}) for (int note : {36, 60, 84}) for (float vel : {0.3f, 0.8f}) {
        std::fill(buf.begin(), buf.end(), 0.f);
        Voice::debugForce = buf.data();
        Voice::debugForceLen = (int)buf.size();
        Rig rig(1);
        cleanRig(rig, m);
        rig.on(0.0, (float)note, vel);
        std::vector<float> L, R;
        rig.render(0.06, L, R);
        Voice::debugForce = nullptr;
        if (f) { std::fprintf(f, "%s,%d,%.1f", kShort[m], note, vel); for (int i = 0; i < 480; ++i) std::fprintf(f, ",%.4f", buf[(size_t)i]); std::fprintf(f, "\n"); }
    }
    if (f) std::fclose(f);
}

void testProbePartials() {
    std::printf("\n== Probe: partial levels (dB re strongest), C4 v0.6, 0.05-0.4 s\n");
    for (float sb : {0.f, 50.f, 100.f}) for (float dist : {0.f, 35.f}) {
        Rig rig(1);
        cleanRig(rig, 0);
        rig.set("soundboard", sb);
        rig.set("distance", dist);
        rig.set("sympathy", 0.f);
        rig.on(0.0, 60.f, 0.6f);
        std::vector<float> L, R;
        rig.render(0.6, L, R);
        const auto mo = mono(L, R);
        const NoteSetup st = rig.eng.previewSetup(60.f, 0.6f);
        double a[16], mx = 0;
        for (int k = 1; k <= 16; ++k) {
            const double fk = k * st.f1[0] * std::sqrt((1 + st.B * k * k) / (1 + st.B));
            a[k - 1] = dftMag(mo, 2400, 16384, fk, 48000.0);
            mx = std::max(mx, a[k - 1]);
        }
        std::printf("  soundboard %3.0f distance %3.0f:", sb, dist);
        for (int k = 0; k < 16; ++k) std::printf(" %4.0f", db(a[k] / mx));
        std::printf("\n");
    }
}

float gHam[9];
void testProbeSlope() {
    if (const char* h = std::getenv("PIANO_HAMMER")) {
        if (std::sscanf(h, "%f,%f,%f,%f,%f,%f,%f,%f,%f", &gHam[0], &gHam[1], &gHam[2], &gHam[3], &gHam[4], &gHam[5], &gHam[6],
                        &gHam[7], &gHam[8]) == 9)
            hammerOverride = gHam;
    }
    std::printf("\n== Probe: partial levels without soundboard (dB re partial 1), 0.03-0.2 s\n");
    const float phantom = std::getenv("PIANO_PHANTOM") ? (float)std::atof(std::getenv("PIANO_PHANTOM")) : 50.f;
    for (int m : {0}) for (int note : {36, 60, 84, 96}) for (float vel : {0.3f, 0.6f, 1.0f}) {
        Rig rig(1);
        cleanRig(rig, m);
        rig.set("phantom", phantom);
        rig.set("soundboard", 0.f);
        rig.set("sympathy", 0.f);
        rig.on(0.0, (float)note, vel);
        std::vector<float> L, R;
        rig.render(0.3, L, R);
        const auto mo = mono(L, R);
        const NoteSetup st = rig.eng.previewSetup((float)note, vel);
        const int vi = rig.eng.voiceOf((float)note);
        std::printf("  %-7s n %d v %.1f (%.2f ms):", kShort[m], note, vel, vi >= 0 ? rig.eng.poolVoice(vi).lastContactTime() * 1e3 : 0.0);
        double a1 = 0;
        for (int k = 1; k <= 14; ++k) {
            const double fk = k * st.f1[0] * std::sqrt((1 + st.B * k * k) / (1 + st.B));
            if (fk > 15000) break;
            const double a = dftMag(mo, 1440, 8192, fk, 48000.0);
            if (k == 1) a1 = a;
            std::printf(" %4.0f", db(a / a1));
        }
        std::printf("\n");
    }
}

void testProbeTop() {
    std::printf("\n== Probe: top notes design\n");
    for (double sr : {48000.0, 96000.0}) for (int m : {0, 2}) for (int note : {100, 104, 108}) {
        Rig rig(1, sr);
        cleanRig(rig, m);
        rig.set("unison", 0.f);
        rig.on(0.0, (float)note, 0.8f);
        std::vector<float> L, R;
        rig.render(0.02, L, R);
        const int vi = rig.eng.voiceOf((float)note);
        const Voice& v = rig.eng.poolVoice(vi);
        std::printf("  sr %.0f %s n %d: M %d a %.3f Ln %d Lb %d:", sr, kShort[m], note, v.dispersionStages(), v.dispersionCoef(), v.loopNut(), v.loopBridge(0));
        for (int k = 1; k <= 3; ++k) std::printf("  k%d %+.1fc", k, cents(v.partialModel(k), v.partialTarget(k)));
        std::printf("\n");
    }
}

void testProbeStuck() {
    std::printf("\n== Probe: stuck voice\n");
    for (float strike : {-100.f, 0.f}) {
        Rig rig(1, 44100.0);
        const char* ids[] = {"model", "hardness", "dynamics", "strike", "moderator", "unacorda", "unison", "stiffness", "sustain",
                             "brightness", "stretch", "phantom", "life", "wear"};
        const float vals[] = {1, 88.7f, 76.2f, strike, 60.5f, 7.6f, 40.3f, 128.f, 87.f, 41.f, 170.8f, 0.f, 0.f, 0.f};
        for (int i = 0; i < 14; ++i) rig.set(ids[i], vals[i]);
        rig.set("sympathy", 0.f);
        rig.note(0.0, 0.2, 101.5f, 0.9f);
        for (double t = 1.0; t <= 61.0; t += 10.0) {
            std::vector<float> L, R;
            rig.render(10.0, L, R);
            const int vi = rig.eng.voiceOf(101.5f);
            int act = -1;
            for (int k = 0; k < PI::kPool; ++k) if (rig.eng.poolVoice(k).active()) act = k;
            std::printf("  strike %.0f t %.0f s: voice %d level %.3g peak out %.3g\n", strike, t, act, act >= 0 ? rig.eng.poolVoice(act).level() : 0.0,
                        peakOf(L, R));
            (void)vi;
            if (act >= 0 && t > 40) {
                const Voice& v = rig.eng.poolVoice(act);
                std::printf("    M %d a %.3f Ln %d Lb %d %d %d %d\n", v.dispersionStages(), v.dispersionCoef(), v.loopNut(), v.loopBridge(0), v.loopBridge(1), v.loopBridge(2), v.loopBridge(3));
            }
        }
    }
}

void testProbe() {
    std::printf("\n== Probe\n");
    for (int m : {0, 3}) {
        for (float note : {33.f, 48.f, 60.f, 72.f, 84.f, 96.f, 105.f}) {
            for (float vel : {0.3f, 0.8f}) {
                Rig rig(1);
                cleanRig(rig, m);
                rig.on(0.01, note, vel);
                std::vector<float> L, R;
                rig.render(1.0, L, R);
                const int vi = rig.eng.voiceOf(note);
                const Voice* v = vi >= 0 ? &rig.eng.poolVoice(vi) : nullptr;
                const auto mo = mono(L, R);
                const double cen = spectralCentroid(mo, (size_t)(0.02 * 48000), 8192, 48000.0);
                std::printf("  %-8s n %5.1f v %.1f: peak %6.1f dBFS  contact %5.2f ms  Fmax %6.1f N  M %2d a %+.3f  centroid %6.0f Hz\n",
                            kShort[m], note, vel, db(peakOf(L, R)), v ? v->lastContactTime() * 1e3 : -1.0,
                            v ? v->lastPeakForce() : -1.0, v ? v->dispersionStages() : -1, v ? v->dispersionCoef() : 0.f, cen);
            }
        }
    }
}


// ---------------------------------------------------------------------------
void testParams() {
    std::printf("\n== Parameters\n");
    ParamLayout lay;
    auto P = pnbtest::defaultParams(PI::addParams, lay, "t1.piano.");
    const char* ids[PI::kNumParams] = {"model", "hardness", "dynamics", "strike", "moderator", "unacorda", "unison",
                                       "stiffness", "sustain", "brightness", "stretch", "phantom", "soundboard", "lid",
                                       "distance", "width", "pedal", "autopedal", "sympathy", "damper", "mechanics",
                                       "pedalnoise", "relnoise", "prep", "prepamount", "preppos", "life", "wear", "voices"};
    for (int i = 0; i < PI::kNumParams && i < lay.size(); ++i) {
        const std::string want = std::string("t1.piano.") + ids[i];
        CHECK(lay.def(i).id == want, "param %d is %s, enum expects %s", i, lay.def(i).id.c_str(), want.c_str());
    }
    int primary = 0, macros = 0;
    for (int i = 0; i < lay.size(); ++i) {
        size_t chars = 0;
        for (unsigned char ch : lay.def(i).name) chars += (ch & 0xC0) != 0x80;
        CHECK(chars <= 12, "display name too long: %s", lay.def(i).name.c_str());
        if (lay.def(i).primary >= 0) ++primary;
        if (lay.def(i).id.find(".m_") != std::string::npos) ++macros;
    }
    CHECK(primary == 8, "%d primary controls", primary);
    CHECK(lay.def(0).primary == 0, "the model is not the first primary control");
    CHECK(lay.def(PI::kModel).choices.size() == (size_t)kNumModels, "model choices");
    std::printf("  %d parameters (%d engine + %d macros), %d models, 8 primary controls\n", lay.size(), PI::kNumParams, macros,
                kNumModels);
}

// ---------------------------------------------------------------------------
/// Partials of a note measured on the output: frequencies of partials 1..K (0 when not found).
struct Partials { std::vector<double> f, a; double B = 0.0, F = 0.0; };
Partials measurePartials(const std::vector<float>& x, double f1, double Bt, int Kmax, double t0, double sr = 48000.0) {
    Partials p;
    const size_t N = f1 < 70.0 ? 65536 : (f1 < 200.0 ? 32768 : 16384);
    const size_t a = (size_t)(t0 * sr);
    double amax = 0.0;
    for (int k = 1; k <= Kmax; ++k) {
        const double ft = k * f1 * std::sqrt((1.0 + Bt * k * k) / (1.0 + Bt));
        if (ft > 0.44 * sr || (k > 2 && ft > 9000.0)) break;
        const double f = peakFreq(x, a, N, ft, sr, 25.0);
        const double m = dftMag(x, a, N, f, sr);
        p.f.push_back(f);
        p.a.push_back(m);
        amax = std::max(amax, m);
    }
    // fit (f_k / k)^2 = F^2 (1 + B k^2) on the partials well above the floor (treble: the few partials there are)
    int strong = 0;
    for (size_t i = 0; i < p.f.size(); ++i) strong += p.a[i] >= amax * 3e-3 ? 1 : 0;
    const double floorRel = strong >= 3 ? 3e-3 : 1e-4;
    double sx = 0, sy = 0, sxx = 0, sxy = 0;
    int n = 0;
    for (size_t i = 0; i < p.f.size(); ++i) {
        if (p.a[i] < amax * floorRel) continue;
        const double k = (double)(i + 1), y = (p.f[i] / k) * (p.f[i] / k), xk = k * k;
        sx += xk; sy += y; sxx += xk * xk; sxy += xk * y; ++n;
    }
    if (n >= 2) {
        const double slope = (n * sxy - sx * sy) / (n * sxx - sx * sx), icpt = (sy - slope * sx) / n;
        p.B = slope / icpt;
        p.F = std::sqrt(icpt);
    }
    return p;
}

void testProbe2() {
    std::printf("\n== Probe: partials target / design / measured\n");
    for (int m : {0, 2}) for (int note : {21, 60, 72}) for (float ph : {0.f, 50.f}) {
        Rig rig(1);
        cleanRig(rig, m);
        rig.set("unison", 0.f);
        rig.set("sympathy", 0.f);
        rig.set("phantom", ph);
        rig.on(0.01, (float)note, 0.6f);
        std::vector<float> L, R;
        rig.render(1.6, L, R);
        const auto mo = mono(L, R);
        const int vi = rig.eng.voiceOf((float)note);
        const Voice& v = rig.eng.poolVoice(vi);
        const NoteSetup s = rig.eng.previewSetup((float)note, 0.6f);
        const Partials p = measurePartials(mo, s.f1[0], s.B, 16, 0.12);
        std::printf("  %s n %d phantom %.0f: M %d a %.3f Lb %d Ln %d\n", kShort[m], note, ph, v.dispersionStages(), v.dispersionCoef(), v.loopBridge(0), v.loopNut());
        double amax = 0; for (double a : p.a) amax = std::max(amax, a);
        for (size_t k = 0; k < p.f.size(); ++k)
            std::printf("    k %2zu target %8.2f model %+6.2f c  measured %+6.2f c  (%.0f dB)\n", k + 1, v.partialTarget((int)k + 1),
                        cents(v.partialModel((int)k + 1), v.partialTarget((int)k + 1)), cents(p.f[k], v.partialTarget((int)k + 1)), db(p.a[k] / amax));
    }
}

// Reference inharmonicity (approximate central values of published measurements, read from the curves of Young 1952,
// Fletcher, Blackham & Stratton 1962, Conklin 1996 and the two-asymptote fits of Rigaud, David & Daudet 2013):
// concert grand (about 2.7 m) and studio upright (about 1.25 m).
struct BRef { int model; int note; double B; };
const BRef kBRef[] = {
    {kConcertGrand, 21, 2.2e-4}, {kConcertGrand, 33, 1.2e-4}, {kConcertGrand, 45, 1.3e-4}, {kConcertGrand, 60, 3.5e-4},
    {kConcertGrand, 72, 9.0e-4}, {kConcertGrand, 84, 2.5e-3}, {kConcertGrand, 96, 7.0e-3}, {kConcertGrand, 108, 2.0e-2},
    {kUpright, 21, 8.0e-4},      {kUpright, 33, 4.0e-4},      {kUpright, 45, 3.0e-4},      {kUpright, 60, 6.0e-4},
    {kUpright, 72, 1.4e-3},      {kUpright, 84, 3.8e-3},      {kUpright, 96, 1.0e-2},      {kUpright, 108, 2.8e-2},
};

void testInharmonicity() {
    std::printf("\n== Inharmonicity and partial frequencies (measured on the output, Life 0, Wear 0, Unison 0)\n");
    FILE* f = csv("inharmonicite.csv", "modele,note,B_reference,B_cible,B_mesure,ecart_ref_pct,ecart_cible_pct,partiels,erreur_max_cents,erreur_rms_cents");
    FILE* fp = csv("partiels.csv", "modele,note,k,f_cible_hz,f_mesure_hz,erreur_cents");
    double worstRef = 0.0, worstTgt = 0.0, worstC = 0.0;
    for (const BRef& r : kBRef) {
        Rig rig(1);
        cleanRig(rig, r.model);
        rig.set("unison", 0.f);
        rig.set("sympathy", 0.f);
        const float vel = r.note >= 100 ? 1.f : 0.6f;
        rig.on(0.01, (float)r.note, vel);
        std::vector<float> L, R;
        rig.render(r.note < 40 ? 2.4 : 1.6, L, R);
        const auto mo = mono(L, R);
        const int vi = rig.eng.voiceOf((float)r.note);
        const NoteSetup s = rig.eng.previewSetup((float)r.note, vel);
        const double f1 = s.f1[0];
        const double Bt = s.B;
        const Partials p = measurePartials(mo, f1, Bt, 25, r.note >= 100 ? 0.03 : 0.12);
        double emax = 0.0, erms = 0.0;
        int ne = 0;
        double amax = 0.0;
        for (double a : p.a) amax = std::max(amax, a);
        for (size_t k = 0; k < p.f.size(); ++k) {
            const double kk = (double)(k + 1);
            const double ft = kk * f1 * std::sqrt((1.0 + Bt * kk * kk) / (1.0 + Bt));
            const double e = cents(p.f[k], ft);
            if (fp) std::fprintf(fp, "%s,%d,%d,%.3f,%.3f,%.3f\n", kShort[r.model], r.note, (int)kk, ft, p.f[k], e);
            if (p.a[k] < amax * 3e-3) continue;
            emax = std::max(emax, std::fabs(e));
            erms += e * e;
            ++ne;
        }
        erms = ne ? std::sqrt(erms / ne) : 0.0;
        if (r.note >= 100) {
            std::printf("    partial levels:");
            for (size_t k = 0; k < p.a.size(); ++k) std::printf(" %.0f dB", db(p.a[k] / std::max(1e-12, p.a[0])));
            std::printf("\n");
        }
        const double eRef = 100.0 * (p.B / r.B - 1.0), eTgt = 100.0 * (p.B / Bt - 1.0);
        std::printf("  %-8s n %3d: B ref %.2e  target %.2e  measured %.2e (%+5.1f %% ref, %+5.1f %% target)  %2d partials, "
                    "max err %.2f c, rms %.2f c  (M %d)\n", kShort[r.model], r.note, r.B, Bt, p.B, eRef, eTgt, ne, emax, erms,
                    vi >= 0 ? rig.eng.poolVoice(vi).dispersionStages() : -1);
        if (f) std::fprintf(f, "%s,%d,%.3e,%.3e,%.3e,%.2f,%.2f,%d,%.3f,%.3f\n", kShort[r.model], r.note, r.B, Bt, p.B, eRef, eTgt, ne,
                            emax, erms);
        if (r.note >= 96) {
            // the top notes again at 96 kHz: the loop is twice as long, the dispersion filter has room
            Rig r96(1, 96000.0);
            cleanRig(r96, r.model);
            r96.set("unison", 0.f);
            r96.set("sympathy", 0.f);
            r96.on(0.01, (float)r.note, vel);
            std::vector<float> L9, R9;
            r96.render(1.0, L9, R9);
            const Partials p9 = measurePartials(mono(L9, R9), f1, Bt, 25, 0.03, 96000.0);
            std::printf("    at 96 kHz: B measured %.2e (%+5.1f %% ref, %+5.1f %% target)\n", p9.B, 100.0 * (p9.B / r.B - 1.0),
                        100.0 * (p9.B / Bt - 1.0));
            CHECK(std::fabs(p9.B / r.B - 1.0) < 0.15, "%s note %d at 96 kHz: B %.2e vs reference %.2e", kShort[r.model], r.note, p9.B, r.B);
        }
        if (r.note < 108) worstRef = std::max(worstRef, std::fabs(eRef));
        if (r.note < 108) worstTgt = std::max(worstTgt, std::fabs(eTgt));
        if (r.note < 108) worstC = std::max(worstC, emax);
        // at 48 kHz the loop of the top note (11 samples) leaves too little room for its dispersion filter: that note is
        // checked at 96 kHz below (and its 48 kHz value reported)
        if (r.note < 108) CHECK(std::fabs(eRef) < 15.0, "%s note %d: B %.2e vs reference %.2e (%+.1f %%)", kShort[r.model], r.note, p.B, r.B, eRef);
    }
    if (f) std::fclose(f);
    if (fp) std::fclose(fp);
    std::printf("  worst (A0..C7 at 48 kHz): %.1f %% from the references, %.1f %% from the design targets, partial error max %.2f cents\n", worstRef,
                worstTgt, worstC);
}

// ---------------------------------------------------------------------------
void testPitch() {
    std::printf("\n== Pitch of partial 1 vs target (stretch + fractional notes), Life 0, Wear 0\n");
    FILE* f = csv("justesse.csv", "modele,note,cible_hz,mesure_hz,erreur_cents,stretch_cents,unisson");
    double worst = 0.0;
    const float notes[] = {21.f, 28.f, 33.25f, 40.f, 47.5f, 52.f, 60.f, 60.37f, 64.f, 69.f, 71.86f, 76.f, 83.14f, 88.f,
                           93.f, 99.5f, 105.f, 108.f};
    for (int m : {(int)kConcertGrand, (int)kUpright, (int)kFeltUpright, (int)kOldUpright}) {
        for (int uni = 0; uni < 2; ++uni) {
            for (float note : notes) {
                if (gQuick && ((int)(note * 4) % 3)) continue;
                Rig rig(1);
                cleanRig(rig, m);
                rig.set("sympathy", 0.f);
                if (!uni) rig.set("unison", 0.f);
                rig.on(0.01, note, 0.4f);
                std::vector<float> L, R;
                const double secs = note < 40.f ? 2.8 : (note < 80.f ? 1.6 : 1.0);
                rig.render(secs, L, R);
                const auto mo = mono(L, R);
                const double target = midiToHz(rig.eng.tunedPitch(note));
                const size_t N = note < 40.f ? 65536 : (note < 80.f ? 32768 : 16384);
                const double t0 = note < 40.f ? 1.0 : (note < 80.f ? 0.6 : 0.5);  // after the pitch glide of the attack
                const double meas = uni ? centroidFreq(mo, (size_t)(t0 * 48000), N, target, 48000.0, 10.0)
                                        : peakFreq(mo, (size_t)(t0 * 48000), N, target, 48000.0, 20.0);
                const double e = cents(meas, target);
                const double st = stretchCents(m, note);
                if (f) std::fprintf(f, "%s,%.2f,%.4f,%.4f,%.3f,%.2f,%d\n", kShort[m], note, target, meas, e, st, uni);
                if (!uni && m != kOldUpright) worst = std::max(worst, std::fabs(e));
                // the Old Upright's polarisations are split by up to ~3 cents on purpose (false beats): the peak can
                // land between them
                if (!uni) CHECK(std::fabs(e) < (m == kOldUpright ? 2.0 : 1.0), "%s note %.2f: %+.2f cents", kShort[m], note, e);
                if (note == 60.37f || note == 21.f || note == 108.f || note == 83.14f)
                    std::printf("  %-8s n %6.2f %s: target %9.3f Hz (stretch %+5.1f c)  measured %9.3f Hz  %+5.2f c\n", kShort[m],
                                note, uni ? "unison  " : "1 string", target, st, meas, e);
            }
        }
    }
    if (f) std::fclose(f);
    std::printf("  worst single-frequency error %.2f cents\n", worst);
}

// ---------------------------------------------------------------------------
/// Pitch glide of loud notes (tension modulation): partial-1 frequency over time, with and without the nonlinearity.
void testGlide() {
    std::printf("\n== Pitch glide (tension modulation): partial 1 vs time, velocity 1.0 / 0.5\n");
    FILE* f = csv("glissement.csv", "modele,note,velocite,t_s,ecart_cents");
    for (int note : {33, 60, 84, 105}) {
        for (float vel : {1.0f, 0.5f}) {
            Rig rig(1);
            cleanRig(rig, kConcertGrand);
            rig.set("sympathy", 0.f);
            rig.set("unison", 0.f);
            rig.on(0.01, (float)note, vel);
            std::vector<float> L, R;
            rig.render(note < 40 ? 3.0 : 1.6, L, R);
            const auto mo = mono(L, R);
            const double target = midiToHz(rig.eng.tunedPitch((float)note));
            std::printf("  n %3d v %.1f:", note, vel);
            const size_t N = note < 40 ? 16384 : 4096;
            for (double t : {0.05, 0.15, 0.3, 0.6, 1.0, 2.0}) {
                if ((t + (double)N / 48000.0) * 48000.0 > (double)mo.size()) break;
                const double fm = peakFreq(mo, (size_t)(t * 48000), N, target, 48000.0, 30.0);
                std::printf("  %.2fs %+5.2fc", t, cents(fm, target));
                if (f) std::fprintf(f, "concert,%d,%.1f,%.2f,%.3f\n", note, vel, t, cents(fm, target));
            }
            std::printf("\n");
        }
    }
    if (f) std::fclose(f);
}

// ---------------------------------------------------------------------------
/// Decay of partial 1: early (prompt sound) and late (aftersound) slopes, T60.
void testDecay() {
    std::printf("\n== Decay of partial 1 (key held): prompt sound and aftersound (Life 0, Wear 0)\n");
    FILE* f = csv("decroissance.csv", "modele,note,cordes,T60_debut_s,T60_fin_s,T60_cible_prompt,T60_cible_after,rapport");
    for (int m : {(int)kConcertGrand, (int)kUpright, (int)kFeltUpright}) {
        for (int note : {24, 36, 48, 60, 72, 84, 96}) {
            if (gQuick && note % 24) continue;
            Rig rig(1);
            cleanRig(rig, m);
            rig.set("sympathy", 0.f);
            rig.set("phantom", 0.f);
            rig.on(0.01, (float)note, 0.7f);
            std::vector<float> L, R;
            const KeyPhysics kp = keyPhysics(m, (float)note);
            const double secs = std::min(30.0, std::max(3.0, 0.9 * kp.t60After));
            rig.render(secs, L, R);
            const auto mo = mono(L, R);
            const double f1 = midiToHz(rig.eng.tunedPitch((float)note));
            const double hop = 0.01;
            const double bw = std::min(8.0, 0.05 * f1);
            const auto env = partialEnvelope(mo, f1, 48000.0, bw, (size_t)(hop * 48000));
            const double e1 = std::max(0.1, 0.5 / bw), e2 = e1 + std::min(0.25 * kp.t60Prompt, 1.5);
            const double l1 = std::max(0.45 * secs, 1.8 * kp.t60Prompt * 0.5), l2 = secs - 0.2;
            const double sEarly = slopeDbS(env, hop, e1, e2), sLate = slopeDbS(env, hop, l1, l2);
            const double tE = sEarly < 0 ? -60.0 / sEarly : 999.0, tL = sLate < 0 ? -60.0 / sLate : 999.0;
            std::printf("  %-8s n %3d (%d str): T60 early %6.2f s, late %6.2f s (ratio %.1f)  targets: prompt %5.2f s, after %5.2f s\n",
                        kShort[m], note, kp.strings, tE, tL, tL / tE, kp.t60Prompt, kp.t60After);
            if (f) std::fprintf(f, "%s,%d,%d,%.3f,%.3f,%.3f,%.3f,%.3f\n", kShort[m], note, kp.strings, tE, tL, kp.t60Prompt, kp.t60After,
                                tL / tE);
            if (m == kConcertGrand && note <= 84) CHECK(tL > 1.4 * tE, "no double decay on note %d (%.2f / %.2f s)", note, tE, tL);
        }
    }
    if (f) std::fclose(f);
}

// ---------------------------------------------------------------------------
/// Hammer force pulses (docs/piano/marteau.csv): total force on the strings, from the first contact.
void testHammer() {
    std::printf("\n== Hammer force pulses (docs/piano/marteau.csv)\n");
    FILE* f = csv("marteau.csv", "modele,note,velocite,t_ms,force_N");
    std::vector<float> buf(960);
    struct C { int m, note; float vel; };
    const C cs[] = {{0, 36, 0.3f}, {0, 36, 0.8f}, {0, 60, 0.3f}, {0, 60, 0.8f}, {0, 84, 0.3f}, {0, 84, 0.8f}, {0, 96, 0.8f},
                    {3, 60, 0.3f}, {3, 60, 0.8f}};
    for (const C& c : cs) {
        std::fill(buf.begin(), buf.end(), 0.f);
        Voice::debugForce = buf.data();
        Voice::debugForceLen = (int)buf.size();
        Rig rig(1);
        cleanRig(rig, c.m);
        rig.on(0.0, (float)c.note, c.vel);
        std::vector<float> L, R;
        rig.render(0.05, L, R);
        Voice::debugForce = nullptr;
        float pk = 0.f;
        for (size_t i = 0; i < 480; ++i) {
            pk = std::max(pk, buf[i]);
            if (f) std::fprintf(f, "%s,%d,%.1f,%.4f,%.4f\n", kShort[c.m], c.note, c.vel, (double)i / 48.0, buf[i]);
        }
        std::printf("  %-8s n %d v %.1f: peak force %.1f N\n", kShort[c.m], c.note, c.vel, pk);
    }
    if (f) std::fclose(f);
}

// ---------------------------------------------------------------------------
/// Reference peak of a single note at velocity 0.8: -15 dBFS + the 4 dB of kOutCal (Piano.cpp, 0.0072 / 0.0045).
constexpr double kLevelRef = -15.0 + 4.08;
/// Levels: a single note at velocity 0.8 (default parameters, Life 0) should peak around -15 dBFS over the whole
/// range; "calib" prints the per-register trim table for PianoModels.cpp (added to the current one).
void testLevels(bool calib) {
    std::printf("\n== Levels: single note at velocity 0.8, peak (dBFS), default parameters%s\n", calib ? " (calibration)" : "");
    FILE* f = calib ? nullptr : csv("niveaux.csv", "modele,note,crete_dbfs");
    double worst = 0.0;
    for (int m = 0; m < kNumModels; ++m) {
        double newTrim[16];
        std::printf("  %-8s", kShort[m]);
        for (int i = 0; i < 16; ++i) {
            const float key = std::min(108.f, 21.f + 6.f * (float)i);
            double pk = 0.0;
            // two seeds of the organic layer: the level of an average note
            for (int r = 0; r < 2; ++r) {
                Rig rig(1, 48000.0, 0x1234u + 77u * (uint32_t)r);
                rig.set("model", (float)m);
                rig.set("life", 0.f);
                rig.on(0.01, key, 0.8f);
                std::vector<float> L, R;
                rig.render(1.2, L, R);
                pk += 0.5 * db(peakOf(L, R));
            }
            newTrim[i] = levelTrimDb(m, key) + (kLevelRef - pk);
            std::printf(" %5.1f", pk);
            if (f) std::fprintf(f, "%s,%.0f,%.2f\n", kShort[m], key, pk);
            if (key <= 108.f) worst = std::max(worst, std::fabs(pk - kLevelRef));
            if (!calib) CHECK(std::fabs(pk - kLevelRef) < 2.5, "%s key %.0f: %.1f dBFS", kShort[m], key, pk);
        }
        std::printf("\n");
        if (calib) {
            // smooth (3-point) and print
            std::printf("    {");
            for (int i = 0; i < 16; ++i) {
                const double a = newTrim[std::max(0, i - 1)], b = newTrim[i], c = newTrim[std::min(15, i + 1)];
                std::printf("%.2ff%s", 0.25 * a + 0.5 * b + 0.25 * c, i < 15 ? ", " : "},\n");
            }
        }
    }
    if (f) std::fclose(f);
    std::printf("  worst deviation from %.1f dBFS: %.2f dB\n", kLevelRef, worst);
}

// ---------------------------------------------------------------------------
/// Velocity: hammer contact time, peak force, spectral centroid, level.
void testVelocity() {
    std::printf("\n== Velocity: contact time, force, spectral centroid (Life 0)\n");
    FILE* f = csv("velocite.csv", "modele,note,velocite,vitesse_m_s,contact_ms,force_N,centroide_hz,crete_dbfs");
    for (int m : {(int)kConcertGrand, (int)kFeltUpright, (int)kUpright}) {
        for (int note : {36, 60, 84, 96}) {
            double prevC = 0.0, prevT = 1e9;
            bool mono_ok = true;
            std::printf("  %-8s n %3d:", kShort[m], note);
            for (float vel : {0.15f, 0.3f, 0.5f, 0.7f, 0.85f, 1.0f}) {
                Rig rig(1);
                cleanRig(rig, m);
                rig.set("sympathy", 0.f);
                rig.on(0.01, (float)note, vel);
                std::vector<float> L, R;
                rig.render(0.6, L, R);
                const int vi = rig.eng.voiceOf((float)note);
                const double ct = vi >= 0 ? rig.eng.poolVoice(vi).lastContactTime() * 1e3 : 0.0;
                const double fm = vi >= 0 ? rig.eng.poolVoice(vi).lastPeakForce() : 0.0;
                const auto mo = mono(L, R);
                const double cen = spectralCentroid(mo, (size_t)(0.012 * 48000), 8192, 48000.0);
                const NoteSetup s = rig.eng.previewSetup((float)note, vel);
                std::printf("  v%.2f %.2fms %4.0fHz", vel, ct, cen);
                if (f) std::fprintf(f, "%s,%d,%.2f,%.3f,%.3f,%.2f,%.1f,%.2f\n", kShort[m], note, vel, s.hamSpeed, ct, fm, cen, db(peakOf(L, R)));
                if (cen < prevC * 0.94) mono_ok = false;  // the centroid may dip a little where a force null crosses a partial
                if (ct > prevT * 1.03) mono_ok = false;
                prevC = cen;
                prevT = ct;
            }
            std::printf("\n");
            CHECK(mono_ok, "%s note %d: centroid not rising / contact not shortening with velocity", kShort[m], note);
        }
    }
    if (f) std::fclose(f);
}

// ---------------------------------------------------------------------------
/// Organic layer: 8 identical repeated notes = 8 different notes of the same instrument.
void testOrganic() {
    std::printf("\n== Organic: 8 identical notes (C4, velocity 0.7, 0.8 s held, every 3 s)\n");
    (void)0;
    FILE* f = csv("organique.csv", "modele,life,note_i,centroide_hz,hauteur_cents,crete_db");
    for (int m : {(int)kConcertGrand, (int)kFeltUpright}) {
        for (float life : {0.f, 50.f, 100.f}) {
            Rig rig(1);
            rig.set("model", (float)m);
            rig.set("life", life);
            rig.set("sympathy", 0.f);
            // note starts on block boundaries (32 samples), the same offset for every note
            auto start = [&](int i) { return (75.0 + 4500.0 * i) * 32.0 / 48000.0; };
            for (int i = 0; i < 8; ++i) {
                rig.on(start(i), 60.f, 0.7f);
                rig.off((75.0 + 4500.0 * i + 1200.0) * 32.0 / 48000.0, 60.f);  // 0.8 s, on a block boundary
            }
            std::vector<float> L, R;
            rig.render(start(8), L, R);
            const auto mo = mono(L, R);
            const double target = midiToHz(rig.eng.tunedPitch(60.f));
            double c[8], p[8], a[8], mc = 0, mp = 0;
            for (int i = 0; i < 8; ++i) {
                const size_t s0 = (size_t)(75 + 4500 * i) * 32;
                c[i] = spectralCentroid(mo, s0 + 240, 8192, 48000.0);
                p[i] = cents(centroidFreq(mo, s0 + 4800, 16384, target, 48000.0, 10.0), target);
                a[i] = db(peakOf(L, R, s0, s0 + 24000));
                mc += c[i] / 8.0;
                mp += p[i] / 8.0;
                if (f) std::fprintf(f, "%s,%.0f,%d,%.2f,%.3f,%.2f\n", kShort[m], life, i, c[i], p[i], a[i]);
            }
            double sc = 0, sp = 0, sa = 0, ma = 0;
            for (int i = 0; i < 8; ++i) ma += a[i] / 8.0;
            for (int i = 0; i < 8; ++i) { sc += (c[i] - mc) * (c[i] - mc) / 7.0; sp += (p[i] - mp) * (p[i] - mp) / 7.0; sa += (a[i] - ma) * (a[i] - ma) / 7.0; }
            sc = 100.0 * std::sqrt(sc) / mc;
            sp = std::sqrt(sp);
            sa = std::sqrt(sa);
            std::printf("  %-8s Life %3.0f%%: centroid %6.1f Hz std %.2f %%, pitch std %.2f cents, peak std %.2f dB\n", kShort[m],
                        life, mc, sc, sp, sa);
            if (life == 50.f) {
                CHECK(sc >= 1.0 && sc <= 3.0, "%s Life 50: centroid std %.2f %% (target 1-3 %%)", kShort[m], sc);
                CHECK(sp < 2.0, "%s Life 50: pitch std %.2f cents", kShort[m], sp);
            }
            if (life == 0.f) {
                // identical notes: compare the renders sample by sample
                double worst = 0.0;
                const size_t len = (size_t)(1.5 * 48000);
                const size_t s0 = 75 * 32;
                size_t wk = 0;
                int wi = 0;
                for (int i = 1; i < 8; ++i) {
                    const size_t si = (size_t)(75 + 4500 * i) * 32;
                    for (size_t k = 0; k < len; ++k) {
                        const double d = std::fabs(mo[si + k] - mo[s0 + k]);
                        if (d > worst) { worst = d; wk = k; wi = i; }
                    }
                }
                std::printf("  (largest at note %d, %.4f s after the start)\n", wi, (double)wk / 48000.0);
                const double rel = db(worst / std::max(1e-9, (double)peakOf(L, R)));
                std::printf("  %-8s Life 0: largest sample difference between the 8 notes %.1f dB re peak\n", kShort[m], rel);
                CHECK(rel < -70.0, "%s Life 0: notes differ (%.1f dB)", kShort[m], rel);
                CHECK(sc < 0.01, "%s Life 0: centroid std %.3f %%", kShort[m], sc);
            }
        }
    }
    if (f) std::fclose(f);
}

// ---------------------------------------------------------------------------
void testClicks() {
    std::printf("\n== Clicks: voice stealing, release, pedal, parameter changes (click index, dB)\n");
    // 1. voice stealing: the stolen tail (difference of two renders) must fade without a click
    for (int m : {(int)kConcertGrand, (int)kFeltUpright, (int)kPrepared}) {
        auto render = [&](bool withOld, std::vector<float>& out) {
            Rig rig(1);
            cleanRig(rig, m);
            rig.set("voices", 1.f);
            rig.set("sympathy", 0.f);
            if (withOld) rig.on(0.0, 48.f, 1.f);
            rig.on(0.25, 55.f, 0.8f);
            std::vector<float> L, R;
            rig.render(1.2, L, R);
            out = mono(L, R);
        };
        std::vector<float> a, b;
        render(true, a);
        render(false, b);
        std::vector<float> d(a.size());
        for (size_t i = 0; i < a.size(); ++i) d[i] = a[i] - b[i];
        const double ci = clickIndexDb(d, 0.2);
        std::vector<float> cut = d;
        for (size_t i = (size_t)(0.25 * 48000) + 7; i < cut.size(); ++i) cut[i] = 0.f;
        const double cc = clickIndexDb(cut, 0.2);
        std::printf("  steal  %-8s stolen tail %.1f dB (the same tail cut dead: %.1f dB)\n", kShort[m], ci, cc);
        CHECK(ci < 12.0, "%s steal click %.1f dB", kShort[m], ci);
        CHECK(cc > 20.0, "%s click detector control %.1f dB", kShort[m], cc);
    }
    // 2. release with dampers, 3. pedal down / up while notes ring, 4. parameter jumps
    struct Case { const char* name; std::function<void(Rig&)> setup; };
    const std::vector<Case> cases = {
        {"release C4", [](Rig& r) { r.note(0.05, 0.6, 60.f, 0.9f); }},
        {"release A0", [](Rig& r) { r.note(0.05, 0.6, 21.f, 0.9f); }},
        {"release chord", [](Rig& r) { for (float n : {36.f, 43.f, 52.f, 60.f, 64.f}) r.note(0.05, 0.7, n, 0.8f); }},
        {"pedal up/down", [](Rig& r) {
             r.param(0.0, "pedalnoise", 0.f);  // the pedal's own thump is a wanted transient
             r.param(0.0, "pedal", 100.f);
             for (float n : {48.f, 55.f, 64.f}) r.note(0.05, 0.3, n, 0.8f);
             r.param(0.9, "pedal", 0.f);
             r.param(1.1, "pedal", 100.f);
             r.on(1.15, 60.f, 0.7f);
             r.param(1.6, "pedal", 50.f);
         }},
        {"param jumps", [](Rig& r) {
             for (float n : {45.f, 57.f, 64.f}) r.on(0.05, n, 0.8f);
             r.param(0.5, "sustain", 100.f); r.param(0.6, "brightness", 0.f); r.param(0.7, "distance", 100.f);
             r.param(0.8, "width", 0.f); r.param(0.9, "soundboard", 100.f); r.param(1.0, "lid", 0.f);
             r.param(1.1, "sympathy", 100.f); r.param(1.2, "moderator", 100.f); r.param(1.3, "model", 2.f);
             r.param(1.45, "model", 0.f); r.param(1.5, "damper", 0.f); r.param(1.55, "stiffness", 200.f);
         }},
    };
    for (const auto& c : cases) {
        for (int m : {(int)kConcertGrand, (int)kUpright}) {
            Rig rig(1);
            rig.set("model", (float)m);
            rig.set("life", 0.f);
            rig.set("mechanics", 0.f);  // the action noises are short transients by nature
            c.setup(rig);
            std::vector<float> L, R;
            rig.render(2.2, L, R);
            const double ci = std::max(clickIndexDb(L, 0.15), clickIndexDb(R, 0.15));
            std::printf("  %-14s %-8s click index %.1f dB\n", c.name, kShort[m], ci);
            CHECK(ci < 12.0, "%s (%s): click index %.1f dB", c.name, kShort[m], ci);
        }
    }
}

// ---------------------------------------------------------------------------
void testFuzz() {
    std::printf("\n== Fuzz: random parameters, notes, pedals, harmony at 44.1 / 48 / 96 / 192 kHz\n");
    Rng rng(0xC0FFEEu);
    ParamLayout lay;
    auto defs = pnbtest::defaultParams(PI::addParams, lay, "t1.piano.");
    const int trials = gQuick ? 24 : (std::getenv("PIANO_FUZZ") ? std::atoi(std::getenv("PIANO_FUZZ")) : 120);
    int bad = 0;
    float worstPeak = 0.f, worstDc = 0.f;
    const double rates[] = {44100.0, 48000.0, 96000.0, 192000.0};
    for (int tr = 0; tr < trials; ++tr) {
        const double sr = rates[tr % 4];
        PI e;
        e.setInstanceSeed(rng.next());
        e.oversampling(tr % 3 == 0 ? 0 : 1);
        const int blk = (int)(sr / 48000.0 * 32.0);
        e.prepare(sr, blk);
        std::vector<float> P = defs;
        auto randomize = [&]() {
            for (int i = 0; i < lay.size(); ++i) {
                const ParamDef& d = lay.def(i);
                float v = d.min + (d.max - d.min) * rng.uni();
                if (rng.chance(0.25f)) v = rng.chance(0.5f) ? d.min : d.max;
                if (d.type != ParamType::Float) v = std::round(v);
                P[(size_t)i] = v;
            }
        };
        randomize();
        e.setParams(P.data());
        const int n = (int)(1.0 * sr);
        std::vector<float> L((size_t)n, 0.f), R((size_t)n, 0.f);
        bool finite = true;
        const float chord[3] = {60.f, 63.86f, 67.02f}, scale[7] = {60.f, 62.04f, 63.86f, 65.f, 67.02f, 68.84f, 70.88f};
        for (int off = 0, b = 0; off + blk <= n; off += blk, ++b) {
            if (rng.chance(0.06f)) e.noteOn(9.f + 118.f * rng.uni(), rng.uni());
            if (rng.chance(0.04f)) e.noteOff(9.f + 118.f * rng.uni());
            if (rng.chance(0.004f)) randomize();
            if (rng.chance(0.003f)) e.allNotesOff(rng.chance(0.5f));
            if (rng.chance(0.004f)) e.setHarmonyPitches(chord, 3, scale, 7, rng.chance(0.5f) ? 12.f : 19.02f);
            if (b == 0) for (int k = 0; k < 6; ++k) e.noteOn(20.f + 90.f * rng.uni(), rng.uni());
            e.setParams(P.data());
            e.process(&L[(size_t)off], &R[(size_t)off], blk);
        }
        double dc = 0;
        float pk = 0.f;
        for (int i = 0; i < n; ++i) {
            if (!std::isfinite(L[(size_t)i]) || !std::isfinite(R[(size_t)i])) finite = false;
            pk = std::max(pk, std::max(std::fabs(L[(size_t)i]), std::fabs(R[(size_t)i])));
            dc += L[(size_t)i] + R[(size_t)i];
        }
        dc /= 2.0 * n;
        worstPeak = std::max(worstPeak, pk);
        worstDc = std::max(worstDc, (float)std::fabs(dc));
        // all notes off: the instrument must fall silent (long tails: up to about 2 minutes)
        e.allNotesOff(false);
        P[PI::kPedal] = 0.f;
        P[PI::kAutoPedal] = 0.f;
        e.setParams(P.data());
        std::vector<float> zL((size_t)blk), zR((size_t)blk);
        int blocks = 0;
        while (!e.isSilent() && blocks < (int)(150.0 * sr / blk)) {
            std::fill(zL.begin(), zL.end(), 0.f);
            std::fill(zR.begin(), zR.end(), 0.f);
            e.process(zL.data(), zR.data(), blk);
            for (int i = 0; i < blk; ++i) if (!std::isfinite(zL[(size_t)i])) finite = false;
            ++blocks;
        }
        const bool silent = e.isSilent();
        if (!finite || pk > 0.95f || std::fabs(dc) > 0.01 || !silent) {
            ++bad;
            std::printf("  trial %d (sr %.0f): finite %d peak %.2f dc %.4f silent %d voices %d model %.0f (strings awake %d, mech %d, "
                        "body %d)\n", tr, sr, finite, pk, dc, silent, e.activeVoices(), P[PI::kModel], e.sympathetic().awake(),
                        (int)e.mechanics().silent(), (int)e.body().silent());
            std::printf("     params:");
            for (int i = 0; i < PI::kNumParams; ++i) std::printf(" %s=%g", lay.def(i).id.c_str() + 9, P[(size_t)i]);
            std::printf("\n");
            for (int i = 0; i < PI::kPool; ++i)
                if (e.poolVoice(i).active())
                    std::printf("     voice %d: note %.2f level %.3g damper %.2f hammer %d fading %d t60mul %.2f (sustain %.0f, damper %.0f, "
                                "stiffness %.0f, moderator %.0f, prep %.0f)\n", i, e.poolVoice(i).note(), e.poolVoice(i).level(),
                                e.poolVoice(i).damperState(), (int)e.poolVoice(i).hammerActive(), (int)e.poolVoice(i).fading(),
                                e.poolVoice(i).t60Multiplier(), P[PI::kSustain], P[PI::kDamper], P[PI::kStiffness], P[PI::kModerator],
                                P[PI::kPrep]);
            for (int i = 0; i < Sympathetic::kStrings; ++i)
                if (!e.sympathetic().asleep(i))
                    std::printf("     string %d: pitch %.2f energy %.3g damper %.3f loop gain %.6f\n", i, e.sympathetic().pitch(i),
                                e.sympathetic().energy(i), e.sympathetic().damper(i), e.sympathetic().loopGain(i));
        }
    }
    std::printf("  %d trials, %d failures, worst peak %.2f (%.1f dBFS), worst |DC| %.5f\n", trials, bad, worstPeak, db(worstPeak), worstDc);
    CHECK(bad == 0, "fuzz failures: %d", bad);
}

// ---------------------------------------------------------------------------
/// Real time: no allocation in setParams / noteOn / noteOff / process / setHarmonyPitches.
void testAllocations() {
    std::printf("\n== Real time: allocations on the audio thread\n");
    Rig rig(1);
    std::vector<float> L(32), R(32);
    gAllocs = 0;
    gCountAlloc = true;
    Rng rng(7);
    const float chord[3] = {60.f, 64.f, 67.f}, scale[7] = {60.f, 62.f, 64.f, 65.f, 67.f, 69.f, 71.f};
    for (int b = 0; b < 48000 * 6 / 32; ++b) {
        if (b % 40 == 0) rig.eng.noteOn(24.f + 80.f * rng.uni(), 0.3f + 0.7f * rng.uni());
        if (b % 55 == 0) rig.eng.noteOff(24.f + 80.f * rng.uni());
        if (b % 500 == 0) {
            rig.P[PI::kModel] = (float)((b / 500) % kNumModels);
            rig.P[PI::kPedal] = (b / 500) % 2 ? 100.f : 0.f;
            rig.eng.setHarmonyPitches(chord, 3, scale, 7, 12.f);
        }
        rig.eng.setParams(rig.P.data());
        std::fill(L.begin(), L.end(), 0.f);
        std::fill(R.begin(), R.end(), 0.f);
        rig.eng.process(L.data(), R.data(), 32);
    }
    gCountAlloc = false;
    std::printf("  6 s of notes, model / pedal / harmony changes: %ld allocations\n", gAllocs.load());
    CHECK(gAllocs.load() == 0, "%ld allocations on the audio thread", gAllocs.load());
}

// ---------------------------------------------------------------------------
void testCpu() {
    std::printf("\n== CPU at 48 kHz: 8 held notes (21 strings) + soundboard + sustain pedal (all strings free), best run\n");
    FILE* f = csv("cpu.csv", "cas,qualite,pourcent_coeur");
    struct Case { const char* name; int model, quality; float pedal; int notes; };
    const Case cases[] = {
        {"Concert Grand - pedal", kConcertGrand, 1, 100.f, 8}, {"Concert Grand - pedal", kConcertGrand, 0, 100.f, 8},
        {"Concert Grand - no pedal", kConcertGrand, 1, 0.f, 8}, {"Felt Upright - pedal", kFeltUpright, 1, 100.f, 8},
        {"Prepared - pedal", kPrepared, 1, 100.f, 8}, {"32 notes - pedal", kConcertGrand, 1, 100.f, 32},
        {"32 notes - pedal", kConcertGrand, 0, 100.f, 32},
    };
    const float chord8[8] = {36.f, 40.f, 43.f, 48.f, 52.f, 55.f, 60.f, 64.f};
    for (const Case& c : cases) {
        int active = 0;
        const double limit = c.notes == 8 && c.quality == 1 && c.model == kConcertGrand && c.pedal > 0.f ? 5.0 : 1e9;
        const double pct = pnbtest::bestCost(gQuick ? 1e9 : limit, [&] {
            Rig rig(c.quality);
            rig.set("model", (float)c.model);
            rig.set("pedal", c.pedal);
            const double secs = gQuick ? 2.0 : 4.0;
            if (c.notes == 8)
                for (double t = 0.0; t < secs; t += 1.0)
                    for (int v = 0; v < 8; ++v) rig.on(t + 0.003 * v, chord8[v], 0.7f);
            else
                for (int v = 0; v < 32; ++v) rig.on(0.01 * v, 28.f + 2.f * (float)v, 0.6f);
            std::vector<float> L, R;
            pnbtest::Timer tm;
            rig.render(secs, L, R);
            const double cost = 100.0 * tm.seconds() / secs;
            active = rig.eng.activeVoices();
            return cost;
        });
        std::printf("  %-26s %s: %5.2f %% of a core (active voices %d)\n", c.name, c.quality ? "High" : "Eco ", pct, active);
        if (f) std::fprintf(f, "%s,%s,%.3f\n", c.name, c.quality ? "haute" : "eco", pct);
        CHECK(pct <= limit, "%s: %.2f %%", c.name, pct);
    }
    if (f) std::fclose(f);
}

// ---------------------------------------------------------------------------
/// Chords must not clip: dense chords at high velocity, pedal down.
void testChords() {
    std::printf("\n== Chords: peaks of dense chords (pedal down)\n");
    const float chords[3][8] = {{36.f, 43.f, 48.f, 52.f, 55.f, 60.f, 64.f, 67.f},
                                {24.f, 36.f, 43.f, 48.f, 55.f, 60.f, 67.f, 72.f},
                                {60.f, 62.f, 64.f, 65.f, 67.f, 69.f, 71.f, 72.f}};
    for (int m : {(int)kConcertGrand, (int)kUpright, (int)kFeltUpright, (int)kOldUpright}) {
        for (float vel : {0.8f, 1.0f}) {
            float worst = 0.f;
            for (const auto& ch : chords) {
                Rig rig(1);
                rig.set("model", (float)m);
                rig.set("pedal", 100.f);
                for (int i = 0; i < 8; ++i) rig.on(0.02, ch[i], vel);
                std::vector<float> L, R;
                rig.render(1.5, L, R);
                worst = std::max(worst, peakOf(L, R));
            }
            std::printf("  %-8s 8-note chords at velocity %.1f: peak %.1f dBFS\n", kShort[m], vel, db(worst));
            CHECK(worst < 0.95f, "%s chord clips (%.2f)", kShort[m], worst);
        }
    }
}

// ---------------------------------------------------------------------------
void testPresets() {
    std::printf("\n== Presets\n");
    const auto& pr = PI::presets();
    ParamLayout lay;
    auto P = pnbtest::defaultParams(PI::addParams, lay, "t1.piano.");
    const char* vfx[] = {"chorus", "chrate", "chdepth", "chmix", "color", "coloramt", "colorrate", "reverb", "rvsize", "rvdecay",
                         "rvpredelay", "rvdamp", "rvlow", "rvmod", "rvwidth", "rvmix"};
    const float vmin[] = {0, 0.05f, 0, 0, 0, 0, 0, 0, 0, 0.2f, 0, 0, 0, 0, 0, 0};
    const float vmax[] = {5, 8, 100, 100, 6, 100, 100, 7, 100, 30, 250, 100, 100, 100, 100, 100};
    CHECK(pr.size() >= 12 && pr.size() <= 16, "%zu presets", pr.size());
    for (size_t i = 0; i < pr.size(); ++i) {
        for (size_t j = 0; j < i; ++j) CHECK(std::strcmp(pr[i].name, pr[j].name), "duplicate preset name %s", pr[i].name);
        for (const auto& v : pr[i].values) {
            if (!std::strncmp(v.id, "vfx.", 4)) {
                int k = -1;
                for (int q = 0; q < 16; ++q) if (!std::strcmp(v.id + 4, vfx[q])) k = q;
                CHECK(k >= 0, "%s: unknown voice effect %s", pr[i].name, v.id);
                if (k >= 0) CHECK(v.value >= vmin[k] && v.value <= vmax[k], "%s: %s = %g out of range", pr[i].name, v.id, v.value);
                continue;
            }
            const int idx = lay.indexOf(std::string("t1.piano.") + v.id);
            CHECK(idx >= 0, "%s: unknown parameter %s", pr[i].name, v.id);
            if (idx >= 0) CHECK(v.value >= lay.def(idx).min && v.value <= lay.def(idx).max, "%s: %s = %g out of range", pr[i].name, v.id, v.value);
        }
        std::printf("  %-16s %-9s %s\n", pr[i].name, pr[i].category, pr[i].description);
    }
}

// ---------------------------------------------------------------------------
/// Balance: level of the action noises and of the sympathetic resonance relative to the notes.
void testBalance() {
    std::printf("\n== Balance: action noises and sympathetic resonance\n");
    FILE* f = csv("equilibre.csv", "mesure,modele,valeur_db");
    const auto& pr = PI::presets();
    // noises: the same note with and without the mechanics; the difference is the noise (peak and RMS, re the note)
    for (int pi : {0, 4, 10, 11}) {
        auto render = [&](bool mech, std::vector<float>& L, std::vector<float>& R) {
            Rig rig(1);
            rig.preset(pr[(size_t)pi]);
            rig.set("life", 0.f);
            rig.set("autopedal", 0.f);
            rig.set("pedal", 0.f);
            if (!mech) { rig.set("mechanics", 0.f); rig.set("relnoise", 0.f); }
            rig.note(0.1, 0.8, 60.f, 0.6f);
            rig.render(1.6, L, R);
        };
        std::vector<float> L1, R1, L0, R0;
        render(true, L1, R1);
        render(false, L0, R0);
        std::vector<float> d(L1.size());
        for (size_t i = 0; i < d.size(); ++i) d[i] = 0.5f * (L1[i] + R1[i] - L0[i] - R0[i]);
        const auto mo = mono(L0, R0);
        float pn = 0.f, pm = 0.f;
        double rn = 0.0, rm = 0.0;
        for (size_t i = 0; i < d.size(); ++i) { pn = std::max(pn, std::fabs(d[i])); pm = std::max(pm, std::fabs(mo[i])); rn += d[i] * d[i]; rm += mo[i] * mo[i]; }
        std::printf("  %-14s action noises: peak %5.1f dB, RMS %5.1f dB re the note (C4, velocity 0.6)\n", pr[(size_t)pi].name,
                    db(pn / pm), 10.0 * std::log10(rn / rm));
        if (f) std::fprintf(f, "bruits_mecaniques,%s,%.2f\n", pr[(size_t)pi].name, db(pn / pm));
    }
    // sympathetic resonance: a staccato chord with the pedal, energy after the release with and without sympathy
    for (int m : {(int)kConcertGrand, (int)kUpright}) {
        double e[2];
        for (int sym = 0; sym < 2; ++sym) {
            Rig rig(1);
            cleanRig(rig, m);
            rig.set("pedal", 100.f);
            rig.set("sympathy", sym ? 50.f : 0.f);
            for (float n : {36.f, 48.f, 55.f, 64.f}) rig.note(0.05, 0.3, n, 0.8f);
            std::vector<float> L, R;
            rig.render(4.0, L, R);
            double acc = 0.0;
            for (size_t i = (size_t)(1.0 * 48000); i < L.size(); ++i) acc += 0.5 * (L[i] * L[i] + R[i] * R[i]);
            e[sym] = acc;
        }
        std::printf("  %-14s pedal resonance (1-4 s after a staccato chord, pedal down): %+.1f dB with the sympathetic strings\n",
                    kShort[m], 10.0 * std::log10(e[1] / e[0]));
        if (f) std::fprintf(f, "resonance_pedale,%s,%.2f\n", kShort[m], 10.0 * std::log10(e[1] / e[0]));
    }
    if (f) std::fclose(f);
}

// ---------------------------------------------------------------------------
// Renders: every preset on a short original phrase, and demonstrations (WAV in gWav, MP3 in renders/piano_mp3/).
struct Score {
    struct N { double t, d; float n, v; };
    std::vector<N> notes;
    struct H { double t; std::vector<float> chord; };
    std::vector<H> harm;  // chord changes (for the automatic pedal)
    double len = 20.0;
    void note(double t, double d, float n, float v) { notes.push_back({t, d, n, v}); }
};

Score phrase(int kind) {
    Score s;
    switch (kind) {
        case 0: {  // lullaby: broken chords, a simple melody, slow (B minor - G - D - A)
            const float ch[4][4] = {{35.f, 42.f, 47.f, 50.f}, {31.f, 38.f, 43.f, 47.f}, {38.f, 45.f, 50.f, 54.f}, {33.f, 40.f, 45.f, 49.f}};
            const float mel[4][3] = {{66.f, 64.f, 62.f}, {62.f, 64.f, 66.f}, {69.f, 66.f, 64.f}, {64.f, 61.f, 62.f}};
            const double bar = 4.2;
            for (int c = 0; c < 4; ++c) {
                const double t0 = 0.2 + bar * c;
                s.harm.push_back({t0 - 0.05, {ch[c][0] + 12.f, ch[c][1] + 12.f, ch[c][2] + 12.f}});
                s.note(t0, bar * 0.95, ch[c][0], 0.42f);
                for (int k = 1; k < 4; ++k) s.note(t0 + 0.45 * k, bar * 0.9 - 0.45 * k, ch[c][k] + 12.f, 0.30f + 0.04f * (float)k);
                for (int k = 0; k < 3; ++k) s.note(t0 + 0.9 + 1.05 * k, 1.1, mel[c][k], 0.50f - 0.05f * (float)(k == 2));
            }
            s.len = 0.2 + 4 * bar + 3.5;
        } break;
        case 1: {  // tintinnabuli: a stepwise melody voice and a triad voice (A minor), a held bass
            const float m[12] = {69.f, 71.f, 72.f, 71.f, 69.f, 67.f, 69.f, 72.f, 74.f, 72.f, 71.f, 69.f};
            const float triad[3] = {57.f, 60.f, 64.f};
            s.harm.push_back({0.0, {57.f, 60.f, 64.f}});
            s.note(0.1, 18.0, 33.f, 0.5f);
            s.note(0.12, 18.0, 45.f, 0.38f);
            for (int i = 0; i < 12; ++i) {
                const double t = 0.3 + 1.45 * i;
                s.note(t, 1.4, m[i], 0.48f + 0.06f * (float)(i % 4 == 0));
                // the T-voice: the triad note just below the melody
                float tv = triad[0];
                for (float c : triad) for (int o = -12; o <= 12; o += 12) if (c + (float)o < m[i] && c + (float)o > tv) tv = c + (float)o;
                s.note(t + 0.02, 1.4, tv, 0.36f);
            }
            s.len = 0.3 + 1.45 * 12 + 4.0;
        } break;
        case 2: {  // arpeggios (C - Am - F - G), even eighths at about 100 bpm
            const float ch[4][3] = {{60.f, 64.f, 67.f}, {57.f, 60.f, 64.f}, {53.f, 57.f, 60.f}, {55.f, 59.f, 62.f}};
            const float bass[4] = {36.f, 33.f, 29.f, 31.f};
            const double e = 0.3;
            for (int c = 0; c < 4; ++c) {
                const double t0 = 0.1 + 16 * e * c;
                s.harm.push_back({t0 - 0.03, {ch[c][0], ch[c][1], ch[c][2]}});
                s.note(t0, 16 * e * 0.95, bass[c], 0.62f);
                s.note(t0, 16 * e * 0.95, bass[c] + 12.f, 0.5f);
                const int pat[8] = {0, 1, 2, 1, 0, 1, 2, 1};
                for (int r = 0; r < 2; ++r)
                    for (int k = 0; k < 8; ++k) s.note(t0 + e * (8 * r + k), e * 0.9, ch[c][pat[k]] + (k == 2 ? 12.f : 0.f), 0.52f + 0.1f * (float)(k == 0));
            }
            s.len = 0.1 + 64 * e + 3.0;
        } break;
        case 3: {  // loop: a repeated figure in E minor over two bass notes, slowly growing
            const float fig[6] = {64.f, 67.f, 71.f, 69.f, 67.f, 66.f};
            const double e = 0.36;
            for (int r = 0; r < 4; ++r) {
                const double t0 = 0.1 + 6 * e * 2 * r;
                const float b = r % 2 ? 36.f : 40.f;
                s.harm.push_back({t0 - 0.03, {b + 24.f, b + 27.f + (r % 2 ? 1.f : 0.f), b + 31.f}});
                s.note(t0, 12 * e * 0.95, b, 0.45f + 0.04f * (float)r);
                for (int rep = 0; rep < 2; ++rep)
                    for (int k = 0; k < 6; ++k) s.note(t0 + e * (6 * rep + k), e * 1.6, fig[k] - (float)(r % 2) * 2.f, 0.36f + 0.05f * (float)r + 0.08f * (float)(k == 0));
            }
            s.len = 0.1 + 48 * e + 3.5;
        } break;
        case 4: {  // waltz: bass - chord - chord and a melody (F - C7 - F - Bb)
            const float bass[4] = {41.f, 36.f, 41.f, 46.f};
            const float ch[4][3] = {{57.f, 60.f, 65.f}, {55.f, 58.f, 64.f}, {57.f, 60.f, 65.f}, {58.f, 62.f, 65.f}};
            const float mel[4][3] = {{72.f, 76.f, 77.f}, {76.f, 74.f, 72.f}, {69.f, 72.f, 77.f}, {74.f, 72.f, 70.f}};
            const double beat = 0.5;
            for (int b = 0; b < 8; ++b) {
                const int c = b % 4;
                const double t0 = 0.1 + 3 * beat * b;
                s.harm.push_back({t0 - 0.03, {ch[c][0], ch[c][1], ch[c][2]}});
                s.note(t0, beat * 0.9, bass[c], 0.6f);
                for (int k = 1; k < 3; ++k)
                    for (int q = 0; q < 3; ++q) s.note(t0 + beat * k, beat * 0.5, ch[c][q], 0.4f);
                if (b < 4 || b > 5)
                    for (int k = 0; k < 3; ++k) s.note(t0 + beat * k, beat * 0.95, mel[c][k], 0.6f);
            }
            s.len = 0.1 + 24 * beat + 3.0;
        } break;
        case 5:
        default: {  // gamelan-like interlocking figures (pentatonic), a slow gong tone
            const float pen[10] = {50.f, 53.f, 55.f, 57.f, 60.f, 62.f, 65.f, 67.f, 69.f, 72.f};
            const int a[8] = {0, 2, 4, 2, 5, 4, 2, 4};
            const double e = 0.22;
            for (int r = 0; r < 4; ++r) {
                const double t0 = 0.1 + 8 * e * 2 * r;
                s.note(t0, 4.0, 38.f + (r % 2 ? -5.f : 0.f), 0.7f);
                for (int rep = 0; rep < 2; ++rep)
                    for (int i = 0; i < 8; ++i) {
                        s.note(t0 + e * (8 * rep + i), e * 1.5, pen[(a[i] + 2 * (r % 2)) % 10] + 12.f, i % 2 ? 0.5f : 0.66f);
                        if (i % 2) s.note(t0 + e * (8 * rep + i) + e * 0.5, e, pen[(a[i] + 3) % 10] + 12.f, 0.45f);
                    }
            }
            s.len = 0.1 + 64 * e + 3.5;
        } break;
    }
    return s;
}

void renderScore(Rig& rig, const Score& sc, std::vector<float>& L, std::vector<float>& R) {
    for (const auto& n : sc.notes) rig.note(n.t, n.d, n.n, n.v);
    size_t hi = 0;
    rig.hook = [&](double t, PI& e) {
        while (hi < sc.harm.size() && sc.harm[hi].t <= t) {
            const auto& c = sc.harm[hi].chord;
            e.setHarmonyPitches(c.data(), (int)c.size(), c.data(), (int)c.size(), 12.f);
            ++hi;
        }
    };
    rig.render(sc.len, L, R);
    rig.hook = nullptr;
}

std::string slug(const char* name) {
    std::string s;
    for (const char* p = name; *p; ++p) {
        const char c = *p;
        if (c >= 'A' && c <= 'Z') s += (char)(c - 'A' + 'a');
        else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) s += c;
        else if (!s.empty() && s.back() != '_') s += '_';
    }
    return s;
}

void toMp3(const std::string& wavName, const std::string& mp3Name) {
    const std::string cmd = "ffmpeg -loglevel error -y -i '" + gWav + wavName + "' -b:a 192k '" + kMp3 + mp3Name + "'";
    if (std::system(cmd.c_str()) != 0) std::printf("  ffmpeg failed for %s\n", wavName.c_str());
}

void finish(const std::string& name, const std::vector<float>& L, const std::vector<float>& R) {
    saveWav(name + ".wav", L, R);
    toMp3(name + ".wav", name + ".mp3");
    const auto a = pnbtest::stats(L), b = pnbtest::stats(R);
    std::printf("  %-34s %5.1f s  peak %6.1f dBFS  rms %6.1f dBFS\n", name.c_str(), (double)L.size() / 48000.0,
                db(std::max(a.peak, b.peak)), db(0.5 * (a.rms + b.rms)));
    CHECK(a.finite && b.finite && std::max(a.peak, b.peak) < 0.95f, "%s: peak %.2f", name.c_str(), std::max(a.peak, b.peak));
}

void testRenders() {
    std::printf("\n== Renders (engine only, without the voice effects): %s\n", kMp3.c_str());
    const auto& pr = PI::presets();
    const int kinds[16] = {0, 3, 1, 0, 0, 1, 0, 1, 2, 0, 3, 4, 4, 5, 5, 3};
    for (size_t i = 0; i < pr.size(); ++i) {
        Rig rig(1, 48000.0, 0xA11CEu + 31u * (uint32_t)i);
        rig.preset(pr[i]);
        std::vector<float> L, R;
        renderScore(rig, phrase(kinds[i % 16]), L, R);
        finish("piano_" + slug(pr[i].name), L, R);
    }
    // ---- demonstrations
    {  // velocity ladder
        for (int m : {(int)kConcertGrand, (int)kFeltUpright}) {
            Rig rig(1);
            rig.set("model", (float)m);
            const float v[8] = {0.12f, 0.22f, 0.32f, 0.44f, 0.56f, 0.68f, 0.82f, 1.0f};
            for (int i = 0; i < 8; ++i) rig.note(0.1 + 1.3 * i, 1.1, 60.f, v[i]);
            for (int i = 0; i < 8; ++i) rig.note(11.0 + 1.3 * i, 1.1, 36.f, v[i]);
            std::vector<float> L, R;
            rig.render(22.0, L, R);
            finish(std::string("demo_velocity_") + kShort[m], L, R);
        }
    }
    {  // the same note 8 times: Life 0, then Life 60
        for (float life : {0.f, 60.f}) {
            Rig rig(1);
            rig.set("model", (float)kConcertGrand);
            rig.set("life", life);
            for (int i = 0; i < 8; ++i) rig.note(0.1 + 0.9 * i, 0.7, 64.f, 0.6f);
            for (int i = 0; i < 8; ++i) rig.note(8.0 + 0.9 * i, 0.7, 40.f, 0.6f);
            std::vector<float> L, R;
            rig.render(16.0, L, R);
            finish(std::string("demo_repeated_life") + std::to_string((int)life), L, R);
        }
    }
    {  // sustain pedal: staccato chord dry, then with pedal; silently held keys ringing in sympathy; half pedal
        Rig rig(1);
        rig.set("model", (float)kConcertGrand);
        for (float n : {36.f, 48.f, 55.f, 64.f}) rig.note(0.1, 0.25, n, 0.75f);
        rig.param(2.5, "pedal", 100.f);
        for (float n : {36.f, 48.f, 55.f, 64.f}) rig.note(2.7, 0.25, n, 0.75f);
        rig.param(9.0, "pedal", 0.f);
        // silently held C major chord, staccato low C: the held strings answer
        for (float n : {60.f, 64.f, 67.f, 72.f}) rig.note(10.0, 6.0, n, 0.001f);
        rig.note(11.0, 0.2, 36.f, 0.9f);
        rig.note(13.0, 0.2, 43.f, 0.9f);
        // half pedal: a loud chord trimmed by the dampers, then ringing softly
        rig.param(16.5, "pedal", 50.f);
        for (float n : {41.f, 53.f, 57.f, 60.f, 65.f}) rig.note(17.0, 0.3, n, 0.95f);
        rig.param(22.0, "pedal", 0.f);
        std::vector<float> L, R;
        rig.render(24.0, L, R);
        finish("demo_pedal", L, R);
    }
    {  // una corda: the same phrase without, then with the soft pedal
        Score sc = phrase(0);
        std::vector<float> L1, R1, L2, R2;
        Rig a(1), b(1);
        a.set("model", 0.f);
        a.set("autopedal", 1.f);
        b.set("model", 0.f);
        b.set("autopedal", 1.f);
        b.set("unacorda", 100.f);
        renderScore(a, sc, L1, R1);
        renderScore(b, sc, L2, R2);
        L1.insert(L1.end(), L2.begin(), L2.end());
        R1.insert(R1.end(), R2.begin(), R2.end());
        finish("demo_una_corda", L1, R1);
    }
    {  // prepared: a chromatic walk through the Cage table, then the four objects on the same notes
        Rig rig(1);
        rig.preset(pr[14]);
        for (int i = 0; i < 24; ++i) rig.note(0.1 + 0.35 * i, 0.5, 48.f + (float)i, 0.7f);
        std::vector<float> L, R;
        rig.render(10.0, L, R);
        for (int p = 0; p < 4; ++p) {
            Rig r2(1);
            r2.preset(pr[14]);
            r2.set("prep", (float)p);
            for (int i = 0; i < 6; ++i) r2.note(0.1 + 0.5 * i, 0.45, 50.f + 7.f * (float)(i % 3) + 12.f * (float)(i / 3), 0.75f);
            std::vector<float> l2, rr2;
            r2.render(4.5, l2, rr2);
            L.insert(L.end(), l2.begin(), l2.end());
            R.insert(R.end(), rr2.begin(), rr2.end());
        }
        finish("demo_prepared", L, R);
    }
    {  // the six models on the same lullaby
        std::vector<float> L, R;
        for (int m = 0; m < kNumModels; ++m) {
            Rig rig(1);
            rig.set("model", (float)m);
            rig.set("autopedal", 1.f);
            std::vector<float> l, r;
            Score sc = phrase(0);
            sc.len = 13.0;
            renderScore(rig, sc, l, r);
            L.insert(L.end(), l.begin(), l.end());
            R.insert(R.end(), r.begin(), r.end());
        }
        finish("demo_models", L, R);
    }
    {  // wear: the Old Upright from 0 % to 100 %
        std::vector<float> L, R;
        for (float w : {0.f, 50.f, 100.f}) {
            Rig rig(1);
            rig.set("model", (float)kOldUpright);
            rig.set("wear", w);
            rig.set("autopedal", 1.f);
            std::vector<float> l, r;
            Score sc = phrase(4);
            sc.len = 8.0;
            renderScore(rig, sc, l, r);
            L.insert(L.end(), l.begin(), l.end());
            R.insert(R.end(), r.begin(), r.end());
        }
        finish("demo_wear", L, R);
    }
}
}  // namespace

int main(int argc, char** argv) {
    if (const char* d = std::getenv("PIANO_WAV_DIR")) gWav = std::string(d) + "/";
    std::string mkdir = "mkdir -p " + gWav + " " + kDoc + " " + kMp3;
    if (std::system(mkdir.c_str()) != 0) std::printf("mkdir failed\n");
    std::vector<std::string> only;
    bool probe = false, calib = false, renders = false;
    for (int a = 1; a < argc; ++a) {
        const std::string s = argv[a];
        if (s == "quick") gQuick = true;
        else if (s == "probe") probe = true;
        else if (s == "calib") calib = true;
        else if (s == "renders") renders = true;
        else if (s == "only") { for (++a; a < argc; ++a) only.push_back(argv[a]); }
    }
    auto run = [&](const char* name, void (*fn)()) {
        if (!only.empty() && std::find(only.begin(), only.end(), name) == only.end()) return;
        fn();
    };
    if (probe) {  // diagnostics used while building the model (not part of the test run)
        run("probe", testProbe);
        run("probe2", testProbe2);
        run("probe3", testProbe3);
        run("probe4", testProbe4);
        run("probeRender", testProbeRender);
        run("probeForce", testProbeForce);
        run("probePartials", testProbePartials);
        run("probeSlope", testProbeSlope);
        run("probeTop", testProbeTop);
        run("probeStuck", testProbeStuck);
        return 0;
    }
    if (calib) { testLevels(true); return 0; }
    if (renders) { testRenders(); std::printf("\n%s (%d failures)\n", gFail ? "FAILED" : "ALL PASSED", gFail); return gFail ? 1 : 0; }
    run("params", testParams);
    run("presets", testPresets);
    run("inharm", testInharmonicity);
    run("pitch", testPitch);
    run("glide", testGlide);
    run("decay", testDecay);
    run("velocity", testVelocity);
    run("hammer", testHammer);
    run("levels", [] { testLevels(false); });
    run("organic", testOrganic);
    run("balance", testBalance);
    run("chords", testChords);
    run("clicks", testClicks);
    run("alloc", testAllocations);
    run("fuzz", testFuzz);
    run("cpu", testCpu);
    std::printf("\n%s (%d failures)\n", gFail ? "FAILED" : "ALL PASSED", gFail);
    return gFail ? 1 : 0;
}
