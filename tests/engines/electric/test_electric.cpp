// Penombre — tests, measurements and renders of the "Electric" engine (tine piano, reed piano, tonewheel organ, Ondes,
// bell tines).
//   ninja -C build penombre_test_electric && build/tools/penombre_test_electric [quick] [only <test> ...]
// Run from the repository root: writes renders/electric/*.wav (48 kHz) and the measurement tables docs/electric/*.csv.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <new>
#include <string>
#include <vector>

#include "../../../core/src/dsp/Oversampler.h"
#include "../../../core/src/engines/electric/Electric.h"
#include "../../TestUtil.h"

// ---- allocation counter (the audio thread must not allocate)
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif
static std::atomic<long> gAllocs{0};
static std::atomic<bool> gCountAllocs{false};
void* operator new(std::size_t n) {
    if (gCountAllocs.load(std::memory_order_relaxed)) gAllocs.fetch_add(1, std::memory_order_relaxed);
    void* p = std::malloc(n ? n : 1);
    if (!p) throw std::bad_alloc();
    return p;
}
void* operator new[](std::size_t n) {
    if (gCountAllocs.load(std::memory_order_relaxed)) gAllocs.fetch_add(1, std::memory_order_relaxed);
    void* p = std::malloc(n ? n : 1);
    if (!p) throw std::bad_alloc();
    return p;
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace {

using namespace pnb;
using EL = Electric;
using electric::TineSetup;

const std::string kOut = "renders/electric/";
const std::string kDoc = "docs/electric/";
int gFail = 0;
bool gQuick = false, gVerbose = false;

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

const uint32_t kSeed = 0x50454E4Fu + 977u + 131u * 6u;  // track 2, Electric slot (as in Engine.cpp)

// ---------------------------------------------------------------------------
/// Host simulation: 32-sample host blocks, events, oversampled engine + decimation to the host rate.
struct Rig {
    ParamLayout layout;
    std::vector<float> P;
    std::unique_ptr<EL> eng;
    int os = 1;
    double host = 48000.0;
    Oversampler dL, dR;
    std::vector<float> iL, iR;
    struct Ev { double t; int type; float a, b, c, d; };
    std::vector<Ev> ev;
    std::function<void(double, EL&)> hook;

    explicit Rig(int quality = 1, double hostRate = 48000.0, uint32_t seed = kSeed)
        : eng(new EL()), host(hostRate) {
        P = pnbtest::defaultParams(EL::addParams, layout, "t1.electric.");
        eng->setInstanceSeed(seed);
        os = eng->oversampling(quality);
        eng->prepare(host * os, 32 * os);
        eng->setParams(P.data());
        dL.prepare(os, 32);
        dR.prepare(os, 32);
        iL.resize((size_t)(32 * os));
        iR.resize((size_t)(32 * os));
    }
    int idx(const char* id) const { return layout.indexOf(std::string("t1.electric.") + id); }
    void set(const char* id, float v) {
        const int i = idx(id);
        if (i < 0) { std::printf("  unknown param %s\n", id); ++gFail; return; }
        P[(size_t)i] = v;
        eng->setParams(P.data());
    }
    /// Defaults, then the preset's engine values (vfx.* / mix.* are the track's, not the engine's).
    void preset(const Preset& pr) {
        ParamLayout l2;
        P = pnbtest::defaultParams(EL::addParams, l2, "t1.electric.");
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
            dL.downsample(iL.data(), &L[(size_t)b * 32], 32);
            dR.downsample(iR.data(), &R[(size_t)b * 32], 32);
        }
        ev.clear();
    }
};

void save(const std::string& name, const std::vector<float>& L, const std::vector<float>& R, int sr = 48000) {
    pnbtest::writeWav(kOut + name, L, R, sr);
    pnbtest::printStats(name.c_str(), L, R);
    const auto a = pnbtest::stats(L), b = pnbtest::stats(R);
    CHECK(a.finite && b.finite, "%s not finite", name.c_str());
    CHECK(std::max(a.peak, b.peak) < 0.95f, "%s peak too high (%.2f)", name.c_str(), std::max(a.peak, b.peak));
    CHECK(std::fabs(a.dc) < 2e-3f && std::fabs(b.dc) < 2e-3f, "%s DC", name.c_str());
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
/// Frequency of the strongest spectral peak within +-range cents of f0 (Hann window, golden-section refinement).
double peakFreq(const std::vector<float>& x, size_t a, size_t n, double f0, double sr, double range = 60.0) {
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
/// Level (dB re fundamental) of harmonic h, each taken as the strongest bin within +-30 cents.
double harmDb(const std::vector<float>& x, size_t a, size_t n, double f0, int h, double sr) {
    auto pk = [&](double f) {
        double m = 0.0;
        for (double c = -30.0; c <= 30.0; c += 3.0) m = std::max(m, dftMag(x, a, n, f * std::pow(2.0, c / 1200.0), sr));
        return m;
    };
    return db(pk(f0 * h) / std::max(pk(f0), 1e-12));
}
/// Spectral centroid (Hz) of a segment: magnitude-weighted mean frequency (the usual definition), Hann window.
double centroid(const std::vector<float>& x, size_t a, size_t n, double sr, double fmax = 12000.0) {
    std::vector<std::complex<double>> X(n);
    for (size_t i = 0; i < n; ++i) {
        const double h = 0.5 - 0.5 * std::cos(2.0 * kPiD * (double)i / (double)(n - 1));
        X[i] = a + i < x.size() ? h * (double)x[a + i] : 0.0;
    }
    // radix-2 FFT (n power of two)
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
/// T60 from the decay of a partial's envelope (DFT magnitude in successive windows, fit of dB vs time).
double partialT60(const std::vector<float>& x, double f, double sr, double t0, double t1, double win = 0.1) {
    std::vector<double> ts, ds;
    for (double t = t0; t + win < t1; t += win * 0.5) {
        const double m = dftMag(x, (size_t)(t * sr), (size_t)(win * sr), f, sr);
        if (m < 1e-7) break;
        ts.push_back(t + win * 0.5);
        ds.push_back(db(m));
    }
    if (ts.size() < 3) return 0.0;
    double mt = 0, md = 0;
    for (size_t i = 0; i < ts.size(); ++i) { mt += ts[i]; md += ds[i]; }
    mt /= (double)ts.size(); md /= (double)ts.size();
    double num = 0, den = 0;
    for (size_t i = 0; i < ts.size(); ++i) { num += (ts[i] - mt) * (ds[i] - md); den += (ts[i] - mt) * (ts[i] - mt); }
    const double slope = num / std::max(den, 1e-12);
    return slope < 0.0 ? -60.0 / slope : 1e9;
}

/// Click detector: the largest burst of energy above 8 kHz (1 ms frames) in the 2 ms before .. 15 ms after each event,
/// in dB above the steady level before (20-60 ms before) or after (30-80 ms after: a parameter that makes the sound
/// brighter is not a click) the event. High-frequency content more than 70 dB below the sound's own level around
/// the event is masked (counted as that floor), as the ear would.
double clickAt(const std::vector<float>& x, const std::vector<double>& at, double sr = 48000.0);
/// The same measure at the events, minus its value half-way between them (the sound's own fluctuation: a beating,
/// distorted chord has bursts of high frequencies of its own).
double clickExcess(const std::vector<float>& x, const std::vector<double>& at, double halfGap) {
    std::vector<double> mid;
    for (double t : at) mid.push_back(t + halfGap);
    return clickAt(x, at) - std::max(0.0, clickAt(x, mid));
}
double clickAt(const std::vector<float>& x, const std::vector<double>& at, double sr) {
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
        int nr = 0, nr2 = 0, nl = 0;
        for (long k = c - 60; k < c + 80; ++k) {
            if (k < 0 || k >= (long)e.size()) continue;
            if (k < c - 20) { ref += e[(size_t)k]; ++nr; }
            if (k >= c + 30) { ref2 += e[(size_t)k]; ++nr2; }
            if (k < c + 20) { lev += ea[(size_t)k]; ++nl; }
        }
        ref = std::max(nr ? ref / nr : 0.0, nr2 ? ref2 / nr2 : 0.0);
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

const char* kModelName[EL::kNumModels] = {"tine", "reed", "organ", "ondes", "bell"};

// ===========================================================================
void testParams() {
    std::printf("\n== Parameters and presets\n");
    ParamLayout lay;
    auto P = pnbtest::defaultParams(EL::addParams, lay, "t1.electric.");
    const char* ids[EL::kNumParams] = {
        "model", "hardness", "strike", "dynamics", "mech", "decay", "bell", "bar", "damper", "pickup", "voicing", "coil",
        "drive", "tone", "speaker", "level", "db16", "db513", "db8", "db4", "db223", "db2", "db135", "db113", "db1",
        "click", "leakage", "tuning", "perc", "percharm", "percdecay", "percvol", "scanner", "wave", "bright", "breath",
        "touch", "release", "hands", "play", "glide", "vibdepth", "vibrate", "vibdelay", "principal", "palme", "metal",
        "palmetuning", "palmering", "gong", "voices", "life", "wear"};
    CHECK(lay.size() >= EL::kNumParams, "param count %d < enum %d", lay.size(), EL::kNumParams);
    for (int i = 0; i < EL::kNumParams && i < lay.size(); ++i) {
        const std::string want = std::string("t1.electric.") + ids[i];
        CHECK(lay.def(i).id == want, "param %d is %s, enum expects %s", i, lay.def(i).id.c_str(), want.c_str());
        size_t chars = 0;
        for (unsigned char ch : lay.def(i).name) chars += (ch & 0xC0) != 0x80;
        CHECK(chars <= 14, "display name too long: %s", lay.def(i).name.c_str());
    }
    int primaries = 0;
    for (int i = 0; i < lay.size(); ++i) primaries += lay.def(i).primary >= 0 ? 1 : 0;
    CHECK(primaries == 8, "first layer: %d primary controls", primaries);
    CHECK(lay.def(0).primary == 0, "model is not the first primary control");
    std::printf("  %d parameters (%d engine + %d macros), %d macro routes, %d primary controls\n", lay.size(),
                EL::kNumParams, lay.size() - EL::kNumParams, (int)lay.macroRoutes.size(), primaries);
    const auto& pr = EL::presets();
    CHECK(pr.size() >= 12 && pr.size() <= 16, "%zu presets", pr.size());
    for (size_t i = 0; i < pr.size(); ++i) {
        for (size_t j = 0; j < i; ++j) CHECK(std::strcmp(pr[i].name, pr[j].name) != 0, "duplicate preset %s", pr[i].name);
        for (const auto& v : pr[i].values) {
            if (!std::strncmp(v.id, "vfx.", 4) || !std::strncmp(v.id, "mix.", 4)) continue;
            const int k = lay.indexOf(std::string("t1.electric.") + v.id);
            CHECK(k >= 0, "preset %s: unknown id %s", pr[i].name, v.id);
            if (k >= 0) CHECK(v.value >= lay.def(k).min && v.value <= lay.def(k).max, "preset %s: %s out of range", pr[i].name, v.id);
        }
    }
    std::printf("  %zu presets\n", pr.size());
}

// ---------------------------------------------------------------------------
/// One note, defaults of a model, returns mono at 48 kHz.
std::vector<float> oneNote(int model, float note, float vel, double dur, double secs, int quality = 1,
                           std::function<void(Rig&)> setup = nullptr, float* peak = nullptr) {
    Rig r(quality);
    r.set("model", (float)model);
    if (setup) setup(r);
    r.note(0.01, dur, note, vel);
    std::vector<float> L, R;
    r.render(secs, L, R);
    if (peak) *peak = peakOf(L, R);
    return mono(L, R);
}

void testCalib() {
    std::printf("\n== Level calibration (velocity 0.8, defaults): peak dBFS across the range\n");
    FILE* f = csv("level.csv", "model,note,peak_dbfs");
    const int models[4] = {EL::kTinePiano, EL::kReedPiano, EL::kBellTines, EL::kOndes};
    for (int m : models) {
        std::printf("  %-6s", kModelName[m]);
        double worst = 0.0;
        for (int note = 28; note <= 100; note += 6) {
            float pk = 0.f;
            oneNote(m, (float)note, 0.8f, 0.8, 1.2, 1, nullptr, &pk);
            const double d = db(pk);
            std::printf(" %5.1f", d);
            if (f) std::fprintf(f, "%s,%d,%.2f\n", kModelName[m], note, d);
            if (note >= 36 && note <= 96) worst = std::max(worst, std::fabs(d + 15.0));
        }
        std::printf("   (worst |dev| C2-C7 %.1f dB)\n", worst);
        CHECK(worst < 4.0, "%s level off by %.1f dB", kModelName[m], worst);
    }
    // organ: one note at the default registration, and a full-drawbar 4-note chord
    {
        Rig r;
        r.set("model", EL::kOrgan);
        r.note(0.01, 1.0, 60, 0.8f);
        std::vector<float> L, R;
        r.render(1.3, L, R);
        const double one = db(peakOf(L, R));
        Rig r2;
        r2.set("model", EL::kOrgan);
        for (const char* id : {"db16", "db513", "db8", "db4", "db223", "db2", "db135", "db113", "db1"}) r2.set(id, 8);
        for (float n : {48.f, 55.f, 60.f, 64.f}) r2.note(0.01, 1.5, n, 0.8f);
        r2.render(1.8, L, R);
        const double chord = db(peakOf(L, R));
        std::printf("  organ   one note (888000000) %.1f dBFS, full drawbars 4-note chord %.1f dBFS\n", one, chord);
        if (f) std::fprintf(f, "organ,60,%.2f\norgan_chord_full,60,%.2f\n", one, chord);
        CHECK(std::fabs(one + 15.0) < 4.0, "organ level %.1f", one);
        CHECK(chord < -0.5, "organ chord clips (%.1f dBFS)", chord);
    }
    if (f) std::fclose(f);
}


// ---------------------------------------------------------------------------
/// Diagnostics: the strike as designed and as played (contact time, peak force, tip swing / pickup distance, harmonics).
void testDiag() {
    std::printf("\n== Strike diagnostics (contact, tip swing, harmonics of the sustained sound)\n");
    const int models[3] = {EL::kTinePiano, EL::kReedPiano, EL::kBellTines};
    for (int m : models) {
        for (float note : {40.f, 52.f, 64.f, 76.f, 88.f}) {
            for (float vel : {0.3f, 0.8f, 1.0f}) {
                Rig r;
                r.set("model", (float)m);
                r.set("life", 0.f);
                r.note(0.01, 2.0, note, vel);
                float tc = 0.f, fpk = 0.f, tip = 0.f, dd = 0.f;
                TineSetup S;
                NoteVariation nv;
                r.eng->designStrike(S, m, note, vel, nv);
                r.hook = [&](double, EL& e) {
                    const int pi = e.poolIndexOf(note);
                    if (pi >= 0) {
                        const auto& v = e.poolVoice(pi);
                        if (v.contactTime() > 0.f) tc = v.contactTime();
                        fpk = std::max(fpk, v.peakForce());
                        tip = std::max(tip, v.tipAmplitude());
                    }
                };
                std::vector<float> L, R;
                r.render(1.0, L, R);
                dd = S.d;
                const auto x = mono(L, R);
                const double f0 = 440.0 * std::pow(2.0, (note - 69.0) / 12.0);
                const size_t a = (size_t)(0.25 * 48000), n = 16384;
                std::printf("  %-5s %3.0f v%.1f  contact %5.2f ms  F %6.1f N  speed %.2f m/s  tip %5.2f mm  d %5.2f mm  tip/d %4.2f  "
                            "H2 %6.1f H3 %6.1f H4 %6.1f dB  peak %6.1f dBFS\n",
                            kModelName[m], note, vel, tc * 1e3, fpk, S.speed, tip * 1e3, dd * 1e3, tip / dd,
                            harmDb(x, a, n, f0, 2, 48000.0), harmDb(x, a, n, f0, 3, 48000.0), harmDb(x, a, n, f0, 4, 48000.0),
                            db(peakOf(L, R)));
            }
        }
        std::printf("  modes of %s at C4:", kModelName[m]);
        TineSetup S;
        NoteVariation nv;
        Rig r;
        r.eng->designStrike(S, m, 60.f, 0.8f, nv);
        for (int i = 0; i < S.n; ++i) std::printf(" %.0f(%.2fs)", S.f[i], 6.9078f / S.sigma[i]);
        std::printf("\n");
    }
}


// ---------------------------------------------------------------------------
/// Level across the range with an even, new instrument (Life 0, Wear 0): suggests the octave table of tineTrim().
void testTrim() {
    std::printf("\n== Trim tables (Life 0, Wear 0, velocity 0.8): suggested tineTrim() values, dB at C1..C8\n");
    const int models[3] = {EL::kTinePiano, EL::kReedPiano, EL::kBellTines};
    for (int m : models) {
        std::vector<double> dev;
        std::vector<int> notes;
        for (int note = 21; note <= 108; note += 2) {
            float pk = 0.f;
            oneNote(m, (float)note, 0.8f, 0.8, 1.2, 1, [](Rig& r) { r.set("life", 0.f); r.set("wear", 0.f); }, &pk);
            dev.push_back(db(pk) + 15.0);
            notes.push_back(note);
        }
        std::printf("  %-5s {", kModelName[m]);
        for (int k = 0; k < 8; ++k) {
            const double c = 24.0 + 12.0 * k;
            double sw = 0.0, sd = 0.0;
            for (size_t i = 0; i < notes.size(); ++i) {
                const double w = std::max(0.0, 1.0 - std::fabs(notes[i] - c) / 9.0);
                sw += w; sd += w * dev[i];
            }
            const double cur = db(EL::tineTrim(m, (float)c));
            std::printf("%s%.1ff", k ? ", " : "", cur - (sw > 0 ? sd / sw : 0.0));
        }
        std::printf("}\n");
    }
}


// ---------------------------------------------------------------------------
/// Velocity ladder: the same note from pianissimo to fortissimo (the bark / bite appears).
void renderLadder(int model, const char* name, float note, std::function<void(Rig&)> setup = nullptr) {
    Rig r;
    r.set("model", (float)model);
    if (setup) setup(r);
    const float vels[6] = {0.15f, 0.3f, 0.5f, 0.7f, 0.85f, 1.0f};
    for (int i = 0; i < 6; ++i) r.note(0.05 + 1.6 * i, 1.3, note, vels[i]);
    std::vector<float> L, R;
    r.render(1.6 * 6 + 0.8, L, R);
    save(name, L, R);
}

void testRenderBasics() {
    std::printf("\n== Basic renders\n");
    renderLadder(EL::kTinePiano, "ladder_tine_c3.wav", 48.f);
    renderLadder(EL::kTinePiano, "ladder_tine_e4.wav", 64.f);
    renderLadder(EL::kReedPiano, "ladder_reed_c4.wav", 60.f);
    renderLadder(EL::kBellTines, "ladder_bell_c5.wav", 72.f);
    {
        Rig r;
        r.set("model", EL::kOrgan);
        r.set("perc", 1);
        r.set("scanner", 6);
        for (float n : {48.f, 55.f, 60.f, 64.f}) r.note(0.1, 2.0, n, 0.8f);
        for (float n : {50.f, 57.f, 62.f, 65.f}) r.note(2.4, 2.0, n, 0.8f);
        std::vector<float> L, R;
        r.render(5.0, L, R);
        save("organ_basic.wav", L, R);
    }
    {
        Rig r;
        r.set("model", EL::kOndes);
        r.set("palme", 60);
        const float mel[8] = {69, 72, 76, 74, 72, 71, 69, 64};
        for (int i = 0; i < 8; ++i) r.note(0.1 + 0.9 * i, 0.95, mel[i], 0.75f);
        std::vector<float> L, R;
        r.render(9.5, L, R);
        save("ondes_basic.wav", L, R);
    }
}


// ---------------------------------------------------------------------------
void testPitch() {
    std::printf("\n== Pitch (Life 0, Wear 0): measured fundamental minus (requested + the key's own tuning error), cents\n");
    FILE* f = csv("pitch.csv", "model,note,cents_vs_key,key_error_cents");
    double worst = 0.0, keyWorst = 0.0;
    Organic org;
    org.setInstrument(kSeed);
    org.setParams(0.f, 0.f);
    const int models[4] = {EL::kTinePiano, EL::kReedPiano, EL::kBellTines, EL::kOndes};
    const float notes[7] = {36.f, 48.f, 57.f, 60.37f, 72.f, 84.5f, 96.f};
    for (int m : models) {
        std::printf("  %-6s", kModelName[m]);
        for (float n : notes) {
            const auto x = oneNote(m, n, 0.6f, 2.0, 1.6, 1, [](Rig& r) {
                r.set("life", 0.f); r.set("wear", 0.f); r.set("vibdepth", 0.f);
            });
            const double key = m == EL::kOndes ? 0.0 : org.keyCents(n);
            const double f0 = 440.0 * std::pow(2.0, (n - 69.0 + key * 0.01) / 12.0);
            const double c = cents(peakFreq(x, (size_t)(0.35 * 48000), 48000, f0, 48000.0), f0);
            std::printf(" %6.2f@%g", c, n);
            if (f) std::fprintf(f, "%s,%.2f,%.3f,%.3f\n", kModelName[m], n, c, key);
            worst = std::max(worst, std::fabs(c));
            keyWorst = std::max(keyWorst, std::fabs(key));
        }
        std::printf("\n");
    }
    std::printf("  (the instrument's own key tuning errors at Wear 0, Organic::keyCents: up to %.2f cents on these keys)\n", keyWorst);
    CHECK(worst < 1.0, "pitch off by %.2f cents", worst);
    // organ: the generator's gear ratios against equal temperament, and what the engine plays
    std::printf("  tonewheel gear ratios (motor 20 rev/s), deviation from equal temperament (cents):\n   ");
    const char* pcs[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    if (f) std::fprintf(f, "wheel,gear_hz,et_hz,cents\n");
    for (int w = 37; w <= 48; ++w) {
        const double g = electric::TonewheelOrgan::gearHz(w), e = electric::TonewheelOrgan::etHz(w);
        std::printf(" %s %+.2f", pcs[(w - 1) % 12], cents(g, e));
    }
    std::printf("\n   192-tooth wheels 85-91:");
    for (int w = 1; w <= 91; ++w) {
        const double g = electric::TonewheelOrgan::gearHz(w), e = electric::TonewheelOrgan::etHz(w);
        if (f) std::fprintf(f, "%d,%.4f,%.4f,%.3f\n", w, g, e, cents(g, e));
        if (w >= 85) std::printf(" %+.2f", cents(g, e));
    }
    std::printf("\n");
    double worstGear = 0.0, worstExact = 0.0;
    for (float n : {36.f, 45.f, 60.f, 61.f, 66.f, 72.f, 60.5f}) {
        for (int exact = 0; exact < 2; ++exact) {
            const auto x = oneNote(EL::kOrgan, n, 0.8f, 2.0, 1.6, 1, [&](Rig& r) {
                r.set("db16", 0); r.set("db513", 0); r.set("db8", 8); r.set("leakage", 0); r.set("tuning", (float)exact);
            });
            const int key = (int)std::lround(n);
            const double frac = n - key;
            const int w = electric::TonewheelOrgan::wheelFor(key, 2);
            const double want = (exact ? electric::TonewheelOrgan::etHz(w) : electric::TonewheelOrgan::gearHz(w)) * std::pow(2.0, frac / 12.0);
            const double got = peakFreq(x, (size_t)(0.3 * 48000), 48000, want, 48000.0);
            const double et = 440.0 * std::pow(2.0, (n - 69.0) / 12.0);
            if (exact) worstExact = std::max(worstExact, std::fabs(cents(got, et)));
            else worstGear = std::max(worstGear, std::fabs(cents(got, want)));
            if (!exact) std::printf("   organ %5.1f: gear %+.2f ct from ET, engine %+.3f ct from the gear value\n", n, cents(want, et), cents(got, want));
        }
    }
    std::printf("  organ: engine vs gear values worst %.3f ct; 'Exact' tuning vs equal temperament worst %.3f ct\n", worstGear, worstExact);
    CHECK(worstGear < 0.2 && worstExact < 0.2, "organ pitch");
    if (f) std::fclose(f);
}

// ---------------------------------------------------------------------------
void testHarmonics() {
    std::printf("\n== Pickup harmonics vs velocity (sustain 0.25-0.6 s, dB re fundamental), contact time, decay\n");
    FILE* f = csv("harmonics.csv", "model,note,velocity,contact_ms,H2_db,H3_db,H4_db,centroid_hz");
    const int models[3] = {EL::kTinePiano, EL::kReedPiano, EL::kBellTines};
    for (int m : models) {
        for (float note : {48.f, 60.f, 72.f}) {
            std::printf("  %-5s %2.0f:", kModelName[m], note);
            for (float vel : {0.3f, 0.6f, 0.8f, 1.0f}) {
                Rig r;
                r.set("model", (float)m);
                r.set("life", 0.f);
                r.note(0.01, 2.0, note, vel);
                float tc = 0.f;
                r.hook = [&](double, EL& e) {
                    const int pi = e.poolIndexOf(note);
                    if (pi >= 0 && e.poolVoice(pi).contactTime() > 0.f) tc = e.poolVoice(pi).contactTime();
                };
                std::vector<float> L, R;
                r.render(0.7, L, R);
                const auto x = mono(L, R);
                const double f0 = 440.0 * std::pow(2.0, (note - 69.0) / 12.0);
                const size_t a = (size_t)(0.25 * 48000), n = 16384;
                const double h2 = harmDb(x, a, n, f0, 2, 48000.0), h3 = harmDb(x, a, n, f0, 3, 48000.0), h4 = harmDb(x, a, n, f0, 4, 48000.0);
                const double cen = centroid(x, (size_t)(0.02 * 48000), 8192, 48000.0);
                std::printf("  v%.1f %4.2fms H2%6.1f H3%6.1f c%5.0f |", vel, tc * 1e3, h2, h3, cen);
                if (f) std::fprintf(f, "%s,%.0f,%.1f,%.3f,%.2f,%.2f,%.2f,%.1f\n", kModelName[m], note, vel, tc * 1e3, h2, h3, h4, cen);
            }
            std::printf("\n");
        }
    }
    if (f) std::fclose(f);
    // decay of the fundamental (T60 from the first 30 dB) against the design values
    std::printf("  fundamental T60 (s), measured / designed:\n");
    FILE* g = csv("decay.csv", "model,note,t60_measured_s,t60_design_s");
    for (int m : models) {
        std::printf("   %-5s", kModelName[m]);
        for (float note : {36.f, 48.f, 60.f, 72.f, 84.f}) {
            const auto x = oneNote(m, note, 0.5f, 30.0, 8.0, 1, [](Rig& r) { r.set("life", 0.f); r.set("wear", 0.f); });
            const double f0 = 440.0 * std::pow(2.0, (note - 69.0) / 12.0);
            const double t60 = partialT60(x, f0, 48000.0, 0.3, 7.5, 0.2);
            electric::TineSetup S;
            NoteVariation nv;
            Rig r;
            r.set("life", 0.f); r.set("wear", 0.f);
            r.eng->designStrike(S, m, note, 0.5f, nv);
            const double design = 6.9078 / S.sigma[0];
            std::printf("  %2.0f: %5.2f / %5.2f", note, t60, design);
            if (g) std::fprintf(g, "%s,%.0f,%.3f,%.3f\n", kModelName[m], note, t60, design);
        }
        std::printf("\n");
    }
    if (g) std::fclose(g);
}

// ---------------------------------------------------------------------------
/// 8 identical notes: different notes of the same instrument (Life 50 %), identical at Life 0.
void testOrganic() {
    std::printf("\n== Organic: 8 identical notes (C4, velocity 0.7)\n");
    FILE* f = csv("organic.csv", "model,life,centroid_std_pct,pitch_std_cents,max_diff_db");
    for (int m = 0; m < EL::kNumModels; ++m) {
        for (float life : {50.f, 0.f}) {
            Rig r;
            r.set("model", (float)m);
            r.set("life", life);
            r.set("vibdepth", 0.f);
            r.set("wave", 3);  // Ondes: Creux (a sine has no timbre to vary)
            if (life == 0.f) { r.set("palme", 0); r.set("metal", 0); }  // (the Palme's strings would still ring)
            const double gap = 3.0;
            for (int i = 0; i < 8; ++i) r.note(0.2 + gap * i, 1.2, 60.f, 0.7f);
            std::vector<float> L, R;
            r.render(0.2 + gap * 8 + 0.5, L, R);
            const auto x = mono(L, R);
            std::vector<double> cen, pit;
            std::vector<std::vector<float>> seg;
            const double f0 = 261.6256;
            for (int i = 0; i < 8; ++i) {
                const size_t a = (size_t)std::llround((0.2 + gap * i) * 48000.0);
                // the organ's sustained sound (its click is the wheels' phase at the contact: see the clicks test)
                cen.push_back(centroid(x, a + (m == EL::kOrgan ? 4800 : 0), 16384, 48000.0));
                pit.push_back(cents(peakFreq(x, a + (size_t)(0.25 * 48000), 24000, f0, 48000.0, 40.0), f0));
                seg.emplace_back(x.begin() + (long)a, x.begin() + (long)(a + (size_t)(0.6 * 48000)));
            }
            auto stdev = [](const std::vector<double>& v) {
                double m = 0, s2 = 0;
                for (double a : v) m += a;
                m /= (double)v.size();
                for (double a : v) s2 += (a - m) * (a - m);
                return std::make_pair(m, std::sqrt(s2 / (double)(v.size() - 1)));
            };
            const auto c = stdev(cen), p = stdev(pit);
            double maxDiff = 0.0, ref = 0.0;
            for (float v : seg[0]) ref = std::max(ref, (double)std::fabs(v));
            for (int i = 1; i < 8; ++i)
                for (size_t k = 0; k < seg[0].size(); ++k) maxDiff = std::max(maxDiff, (double)std::fabs(seg[(size_t)i][k] - seg[0][k]));
            const double cpct = 100.0 * c.second / c.first;
            std::printf("  %-5s Life %3.0f%%: centroid %6.0f Hz, std %5.2f %%, pitch std %5.2f ct, max sample difference %6.1f dB re peak\n",
                        kModelName[m], life, c.first, cpct, p.second, db(maxDiff / std::max(ref, 1e-9)));
            if (f) std::fprintf(f, "%s,%.0f,%.3f,%.3f,%.1f\n", kModelName[m], life, cpct, p.second, db(maxDiff / std::max(ref, 1e-9)));
            if (life > 0.f) {
                CHECK(p.second < 2.0, "%s pitch std %.2f ct", kModelName[m], p.second);
                CHECK(cpct >= 0.9 && cpct <= 3.2, "%s centroid std %.2f %%", kModelName[m], cpct);
            } else if (m != EL::kOrgan && m != EL::kOndes) {
                CHECK(maxDiff / std::max(ref, 1e-9) < 1e-3, "%s: Life 0 notes differ (%.1f dB)", kModelName[m], db(maxDiff / ref));
            } else {
                // free-running oscillators (tonewheels, the Ondes' beat-frequency oscillator): every note starts at another
                // phase, so the waveforms differ by nature; the spectra must not
                CHECK(cpct < (m == EL::kOrgan ? 0.6 : 0.1), "%s Life 0 centroid std %.2f %%", kModelName[m], cpct);
            }
        }
    }
    if (f) std::fclose(f);
}

// ---------------------------------------------------------------------------
void testClicks() {
    std::printf("\n== Clicks: burst above 8 kHz at events, dB above the steady level before / after (masked below -70 dB)\n");
    FILE* f = csv("clicks.csv", "case,db");
    auto report = [&](const char* name, double d, double limit) {
        std::printf("  %-44s %6.1f dB %s\n", name, d, d < limit ? "" : "  <-- click");
        if (f) std::fprintf(f, "%s,%.2f\n", name, d);
        CHECK(d < limit, "%s: %.1f dB", name, d);
    };
    const int keys[3] = {EL::kTinePiano, EL::kReedPiano, EL::kBellTines};
    for (int m : keys) {
        // release (damper) while ringing
        {
            Rig r;
            r.set("model", (float)m);
            std::vector<double> at;
            for (int i = 0; i < 4; ++i) { r.note(0.1 + 1.2 * i, 0.8, 55.f + 5.f * i, 0.9f); at.push_back(0.9 + 1.2 * i); }
            std::vector<float> L, R;
            r.render(5.2, L, R);
            report((std::string(kModelName[m]) + ": release (damper)").c_str(), clickAt(mono(L, R), at), 6.0);
        }
        // voice stealing: polyphony 2, a held chord gets a third note; compared with the same notes without stealing
        // (the new note's own attack is not the steal's click)
        {
            double d[2];
            for (int k = 0; k < 2; ++k) {
                Rig r;
                r.set("model", (float)m);
                r.set("voices", k ? 2 : 16);
                r.note(0.1, 3.0, 48.f, 0.9f);
                r.note(0.1, 3.0, 55.f, 0.9f);
                r.note(1.5, 1.5, 64.f, 0.3f);
                std::vector<float> L, R;
                r.render(3.5, L, R);
                d[k] = clickAt(mono(L, R), {1.5});
            }
            report((std::string(kModelName[m]) + ": voice stealing (excess)").c_str(), d[1] - d[0], 3.0);
        }
        // parameter jumps while a chord rings
        {
            Rig r;
            r.set("model", (float)m);
            for (float n : {48.f, 55.f, 60.f, 64.f}) r.note(0.1, 6.0, n, 0.9f);
            const char* ids[8] = {"pickup", "voicing", "coil", "drive", "tone", "speaker", "level", "decay"};
            const float hi[8] = {95, 95, 95, 90, 80, 100, 6, 100};
            std::vector<double> at;
            for (int i = 0; i < 8; ++i) { r.param(0.6 + 0.6 * i, ids[i], hi[i]); at.push_back(0.6 + 0.6 * i); }
            std::vector<float> L, R;
            r.render(6.0, L, R);
            if (gVerbose) pnbtest::writeWav(kOut + "click_params_" + kModelName[m] + ".wav", L, R, 48000);
            report((std::string(kModelName[m]) + ": parameter jumps").c_str(), clickAt(mono(L, R), at), 6.0);
        }
    }
    // organ: clicks are the instrument's at Click > 0; at 0 the contacts are silent
    for (float click : {0.f, 100.f}) {
        Rig r;
        r.set("model", EL::kOrgan);
        r.set("click", click);
        r.set("db16", 0); r.set("db513", 0); r.set("db8", 8); r.set("db4", 6);
        std::vector<double> at;
        for (int i = 0; i < 5; ++i) { r.note(0.2 + 0.8 * i, 0.5, 60.f + 2.f * i, 0.8f); at.push_back(0.2 + 0.8 * i); at.push_back(0.7 + 0.8 * i); }
        std::vector<float> L, R;
        r.render(4.6, L, R);
        const double d = clickAt(mono(L, R), at);
        if (click == 0.f) report("organ, Key click 0: key down / up", d, 6.0);
        else {
            std::printf("  %-44s %6.1f dB (intended)\n", "organ, Key click 100: key down / up", d);
            if (f) std::fprintf(f, "organ click 100,%.2f\n", d);
        }
    }
    {
        Rig r;
        r.set("model", EL::kOrgan);
        for (float n : {48.f, 55.f, 60.f, 64.f}) r.note(0.1, 6.0, n, 0.8f);
        std::vector<double> at;
        const char* ids[6] = {"db4", "db2", "drive", "tone", "scanner", "speaker"};
        const float hi[6] = {8, 8, 40, 80, 6, 100};
        for (int i = 0; i < 6; ++i) { r.param(0.8 + 0.7 * i, ids[i], hi[i]); at.push_back(0.8 + 0.7 * i); }
        std::vector<float> L, R;
        r.render(6.0, L, R);
        if (gVerbose) pnbtest::writeWav(kOut + "click_params_organ.wav", L, R, 48000);
        report("organ: drawbar / parameter jumps (excess)", clickExcess(mono(L, R), at, 0.35), 6.0);
    }
    // ondes: legato glides, releases, switching the speakers
    {
        Rig r;
        r.set("model", EL::kOndes);
        r.set("palme", 50);
        r.set("metal", 30);
        std::vector<double> at;
        for (int i = 0; i < 4; ++i) { r.note(0.2 + 0.7 * i, 0.75, 62.f + 3.f * i, 0.8f); at.push_back(0.2 + 0.7 * (i + 1)); }
        r.param(3.4, "wave", 2);
        r.param(3.8, "principal", 20);
        r.param(4.2, "palme", 100);
        at.push_back(3.4); at.push_back(3.8); at.push_back(4.2);
        r.note(3.0, 2.0, 64.f, 0.8f);
        std::vector<float> L, R;
        r.render(5.5, L, R);
        report("ondes: glides, release, parameter jumps", clickAt(mono(L, R), at), 6.0);
    }
    // model change while sounding
    {
        Rig r;
        for (float n : {48.f, 60.f, 64.f}) r.note(0.1, 3.0, n, 0.9f);
        r.param(1.0, "model", EL::kOrgan);
        r.param(2.0, "model", EL::kOndes);
        std::vector<float> L, R;
        r.render(3.0, L, R);
        report("model change while sounding", clickAt(mono(L, R), {1.0, 2.0}), 8.0);
    }
    if (f) std::fclose(f);
}

// ---------------------------------------------------------------------------
void testFuzz() {
    std::printf("\n== Fuzz: random parameters, notes, expression, models (44.1 .. 192 kHz, Eco / High)\n");
    const double rates[4] = {44100.0, 48000.0, 96000.0, 192000.0};
    Rng rng(0xF022u);
    int runs = 0;
    for (double sr : rates) {
        for (int q = 0; q < 2; ++q) {
            Rig r(q, sr);
            const int np = (int)r.P.size();
            const double secs = gQuick ? 2.0 : 6.0;
            bool finite = true;
            float peak = 0.f;
            const int nBlk = gQuick ? 12 : 40;
            for (int blk = 0; blk < nBlk; ++blk) {
                for (int i = 0; i < np; ++i) {
                    if (rng.uni() < 0.35f) {
                        const auto& d = r.layout.def(i);
                        float v = d.min + (d.max - d.min) * rng.uni();
                        if (d.type != ParamType::Float) v = std::round(v);
                        r.P[(size_t)i] = v;
                    }
                }
                if (rng.uni() < 0.2f) r.P[0] = (float)rng.range(EL::kNumModels);
                r.eng->setParams(r.P.data());
                for (int k = 0; k < 10; ++k) {
                    const double t = rng.uni() * secs / nBlk;
                    const float n = 12.f + rng.uni() * 110.f;
                    r.note(t, rng.uni() * 0.5, n, rng.uni() * 1.1f);
                    if (rng.uni() < 0.4f) r.expr(t + 0.05, n, rng.uni(), rng.uni(), (rng.uni() - 0.5f) * 30.f);
                }
                std::vector<float> L, R;
                r.render(secs / nBlk, L, R);
                const auto a = pnbtest::stats(L), b = pnbtest::stats(R);
                if (finite && !(a.finite && b.finite)) {
                    int badV = 0;
                    for (int v = 0; v < EL::kPool; ++v) badV += r.eng->poolVoice(v).active() && !r.eng->poolVoice(v).finite();
                    std::printf("    non-finite voices %d, organ silent %d, ondes silent %d\n", badV, r.eng->organ().silent(), r.eng->ondes().silent());
                    std::printf("    first non-finite segment %d: model %d;", blk, r.eng->model());
                    for (int i = 0; i < EL::kNumParams; ++i) std::printf(" %s=%g", r.layout.def(i).id.c_str() + 12, r.P[(size_t)i]);
                    std::printf("\n");
                }
                finite = finite && a.finite && b.finite;
                peak = std::max(peak, std::max(a.peak, b.peak));
                ++runs;
            }
            std::printf("  %6.0f Hz %s: %s, peak %.2f\n", sr, q ? "High" : "Eco ", finite ? "finite" : "NAN/INF", peak);
            CHECK(finite, "fuzz not finite at %.0f Hz", sr);
            CHECK(peak <= 1.12f, "fuzz peak %.2f (engine <= 1 by its soft limit; the host decimator may ring a little)", peak);
        }
    }
    std::printf("  %d random segments\n", runs);
}

// ---------------------------------------------------------------------------
void testAllocations() {
    std::printf("\n== Real time: no allocation in setParams / noteOn / noteOff / noteExpression / process\n");
    long total = 0;
    for (int m = 0; m < EL::kNumModels; ++m) {
        Rig r;
        r.set("model", (float)m);
        std::vector<float> L(64), R(64);
        gAllocs = 0;
        gCountAllocs = true;
        for (int b = 0; b < 3000; ++b) {
            if (b % 97 == 0) r.eng->noteOn(40.f + (float)(b % 41), 0.8f);
            if (b % 97 == 50) r.eng->noteOff(40.f + (float)((b - 50) % 41));
            if (b % 31 == 0) r.eng->noteExpression(40.f, 0.5f, 0.7f, 0.3f);
            if (b % 500 == 0) { r.P[1] = (float)(b % 100); r.eng->setParams(r.P.data()); }
            std::fill(L.begin(), L.end(), 0.f);
            std::fill(R.begin(), R.end(), 0.f);
            r.eng->process(L.data(), R.data(), 64);
        }
        const float ch[3] = {60.f, 64.f, 67.f}, sc[7] = {60, 62, 64, 65, 67, 69, 71};
        r.eng->setHarmonyPitches(ch, 3, sc, 7, 12.f);
        r.eng->process(L.data(), R.data(), 64);
        gCountAllocs = false;
        std::printf("  %-5s %ld allocations\n", kModelName[m], gAllocs.load());
        total += gAllocs.load();
    }
    CHECK(total == 0, "%ld allocations on the audio thread", total);
}

// ---------------------------------------------------------------------------
double cpuPercent(int model, int quality, std::function<void(Rig&)> setup, const std::vector<float>& notes, double secs = 6.0) {
    Rig r(quality);
    r.set("model", (float)model);
    if (setup) setup(r);
    for (float n : notes) r.eng->noteOn(n, 0.8f);
    const int bs = 32 * r.os;
    std::vector<float> L((size_t)bs), R((size_t)bs);
    const int nb = (int)(secs * 48000.0 / 32.0);
    pnbtest::Timer t;
    for (int b = 0; b < nb; ++b) {
        r.eng->setParams(r.P.data());
        std::fill(L.begin(), L.end(), 0.f);
        std::fill(R.begin(), R.end(), 0.f);
        r.eng->process(L.data(), R.data(), bs);
    }
    return 100.0 * t.seconds() / secs;
}

void testCpu() {
    std::printf("\n== CPU (one core, 48 kHz host): %% of real time\n");
    FILE* f = csv("cpu.csv", "case,quality,percent");
    const std::vector<float> eight = {48, 52, 55, 59, 62, 64, 67, 71}, four = {48, 55, 60, 64};
    struct Case { const char* name; int model; std::function<void(Rig&)> setup; std::vector<float> notes; };
    const Case cases[] = {
        {"tine piano, 8 held notes", EL::kTinePiano, nullptr, eight},
        {"reed piano, 8 held notes", EL::kReedPiano, nullptr, eight},
        {"bell tines, 8 held notes", EL::kBellTines, nullptr, eight},
        {"organ, 4-note chord, full drawbars, perc, C3", EL::kOrgan,
         [](Rig& r) { for (const char* id : {"db4", "db223", "db2", "db135", "db113", "db1"}) r.set(id, 8); r.set("perc", 1); r.set("scanner", 6); },
         four},
        {"organ, 8-note chord, 888000000, C3", EL::kOrgan, [](Rig& r) { r.set("scanner", 6); }, eight},
        {"ondes, solo, Principal + Palme + Metallique", EL::kOndes, [](Rig& r) { r.set("palme", 60); r.set("metal", 60); }, {60}},
    };
    for (const auto& c : cases) {
        for (int q = 1; q >= 0; --q) {
            const double p = cpuPercent(c.model, q, c.setup, c.notes);
            std::printf("  %-46s %-4s %5.2f %%\n", c.name, q ? "High" : "Eco", p);
            if (f) std::fprintf(f, "%s,%s,%.3f\n", c.name, q ? "High" : "Eco", p);
            if (q == 1 && c.model != EL::kOrgan) CHECK(p <= 5.0, "%s: %.2f %% of a core", c.name, p);
        }
    }
    if (f) std::fclose(f);
}

}  // namespace

int main(int argc, char** argv) {
    std::vector<std::string> only;
    for (int a = 1; a < argc; ++a) {
        if (!std::strcmp(argv[a], "quick")) gQuick = true;
        else if (!std::strcmp(argv[a], "verbose")) gVerbose = true;
        else if (!std::strcmp(argv[a], "only")) continue;
        else only.push_back(argv[a]);
    }
    auto want = [&](const char* n) { return only.empty() || std::find(only.begin(), only.end(), n) != only.end(); };
    if (std::system(("mkdir -p " + kOut + " " + kDoc).c_str()) != 0) std::printf("cannot create %s\n", kOut.c_str());
    if (want("params")) testParams();
    if (want("calib")) testCalib();
    if (want("diag")) testDiag();
    if (want("trim")) testTrim();
    if (want("pitch")) testPitch();
    if (want("harmonics")) testHarmonics();
    if (want("organic")) testOrganic();
    if (want("clicks")) testClicks();
    if (want("fuzz")) testFuzz();
    if (want("alloc")) testAllocations();
    if (want("cpu")) testCpu();
    if (want("basics")) testRenderBasics();
    std::printf("\n%s (%d failures)\n", gFail ? "FAILED" : "OK", gFail);
    return gFail ? 1 : 0;
}
