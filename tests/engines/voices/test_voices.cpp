// Penombre — tests, measurements and renders of the "Voices" engine (physical singing voice and choir).
//   build: ninja -C build penombre_test_voices        (tools/CMakeLists.txt)
//   run from the repository root: build/tools/penombre_test_voices [quick | only <test>...]
// Writes the measurement tables docs/voices/*.csv and the renders renders/voices_*.wav (48 kHz float; the MP3s in
// renders/voices_mp3/ are made from them by tests/engines/voices/make_mp3.sh). Figures: tests/engines/voices/plot_voices.py.
#include <atomic>
#include <cstdlib>
#include <ctime>
#include <new>

#include "../../../core/src/fx/CloudsReverb.h"
#include "VoicesRig.h"

// ---- allocation counter: every operator new while the engine is called counts
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif
namespace {
std::atomic<long> gAllocs{0};
bool gCountAllocs = false;
}  // namespace
void* operator new(std::size_t n) {
    if (gCountAllocs) ++gAllocs;
    void* p = std::malloc(n ? n : 1);
    if (!p) throw std::bad_alloc();
    return p;
}
void* operator new[](std::size_t n) {
    if (gCountAllocs) ++gAllocs;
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
using namespace pnb::voices;
using namespace vt;
using V = Voices;

const std::string kOut = "renders/";
const std::string kDoc = "docs/voices/";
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

FILE* csv(const char* name, const char* header) {
    FILE* f = std::fopen((kDoc + name).c_str(), "w");
    if (f) std::fprintf(f, "%s\n", header);
    return f;
}
/// CPU time of the process (the test is single-threaded): robust when other jobs share the cores.
double cpuSeconds() { return (double)std::clock() / (double)CLOCKS_PER_SEC; }
void save(const std::string& name, const std::vector<float>& L, const std::vector<float>& R) {
    pnbtest::writeWav(kOut + name, L, R, 48000);
    pnbtest::printStats(name.c_str(), L, R);
    const auto a = pnbtest::stats(L), b = pnbtest::stats(R);
    CHECK(a.finite && b.finite, "%s not finite", name.c_str());
    CHECK(std::max(a.peak, b.peak) < 0.95f, "%s peak too high (%.2f)", name.c_str(), std::max(a.peak, b.peak));
}

const char* kTypeName[kNumModels] = {"Auto", "Soprano", "Alto", "Tenor", "Bass", "Child"};
const char* kVowelName[6] = {"A", "O", "Ou", "U", "I", "E"};  // engine positions 0..5
// table vowel of each engine position, and published targets (F1 F2 F3) per class, in table order A E I O Ou U
const int kTableOf[6] = {kTA, kTO, kTOu, kTU, kTI, kTE};
const float kTarget[3][6][3] = {
    {{768, 1333, 2522}, {476, 2089, 2691}, {342, 2322, 3000}, {497, 910, 2459}, {300, 870, 2240}, {300, 1800, 2150}},
    {{936, 1551, 2815}, {536, 2530, 3047}, {437, 2761, 3372}, {555, 1035, 2828}, {370, 950, 2670}, {380, 2100, 2450}},
    {{1002, 1688, 2950}, {564, 2656, 3323}, {452, 3081, 3702}, {597, 1137, 2987}, {430, 1170, 3260}, {420, 2350, 2800}},
};
const char* kClassName[3] = {"hommes", "femmes", "enfants"};
int classOf(int type) { return type == kSoprano || type == kAlto ? kWomen : (type == kChild ? kChildren : kMen); }
float lowNote(int type) {
    switch (type) {
        case kBass: return 43.f;
        case kTenor: return 48.f;
        case kAlto: return 53.f;
        default: return 57.f;
    }
}
void plain(Rig& r) {  // a machine singer: no randomness, no vibrato, no scoop
    r.set("life", 0.f);
    r.set("wear", 0.f);
    r.set("vibrato", 0.f);
    r.set("scoop", 0.f);
}

// ===============================================================================================================
void testParams() {
    std::printf("\n== Parameters\n");
    ParamLayout lay;
    auto P = pnbtest::defaultParams(V::addParams, lay, "t1.voices.");
    const char* ids[V::kNumParams] = {"model", "style", "effort", "breath", "dynamics", "vowel", "vdrift", "hum", "humtype",
                                      "nasal", "size", "ring", "onset", "attack", "release", "scoop", "glide", "mode",
                                      "voices", "vibrato", "vibrate", "vibdelay", "singers", "ensemble", "width",
                                      "overtone", "otmotion", "otfollow", "otfocus", "distance", "level", "life", "wear"};
    CHECK((int)P.size() == V::kNumParams + 6, "param count %zu (expected %d + 6 macros)", P.size(), V::kNumParams);
    int primaries = 0;
    for (int i = 0; i < lay.size(); ++i) {
        if (i < V::kNumParams) {
            const std::string want = std::string("t1.voices.") + ids[i];
            CHECK(lay.def(i).id == want, "param %d is %s, enum expects %s", i, lay.def(i).id.c_str(), want.c_str());
        }
        size_t chars = 0;
        for (unsigned char ch : lay.def(i).name) chars += (ch & 0xC0) != 0x80;
        CHECK(chars <= 12, "display name too long: %s", lay.def(i).name.c_str());
        if (lay.def(i).primary >= 0) ++primaries;
    }
    CHECK(primaries == 8, "first layer has %d controls", primaries);
    CHECK(lay.def(V::kModel).primary == 0, "the model is not the first control");
    CHECK(lay.macroRoutes.size() >= 12, "macro routes %zu", lay.macroRoutes.size());
    std::printf("  %d engine parameters + %d macros, %zu macro routes, %zu presets\n", V::kNumParams,
                (int)P.size() - V::kNumParams, lay.macroRoutes.size(), V::presets().size());
    // presets: ids exist, values in range, names unique
    const auto& pr = V::presets();
    CHECK(pr.size() >= 12 && pr.size() <= 16, "%zu presets", pr.size());
    static const char* kVfx[] = {"chorus", "chrate", "chdepth", "chmix", "color", "coloramt", "colorrate", "reverb", "rvsize",
                                 "rvdecay", "rvpredelay", "rvdamp", "rvlow", "rvmod", "rvwidth", "rvmix"};
    for (size_t i = 0; i < pr.size(); ++i) {
        for (size_t j = 0; j < i; ++j) CHECK(std::strcmp(pr[i].name, pr[j].name) != 0, "duplicate preset %s", pr[i].name);
        for (const auto& v : pr[i].values) {
            if (!std::strncmp(v.id, "vfx.", 4)) {
                bool ok = false;
                for (const char* k : kVfx) ok = ok || !std::strcmp(v.id + 4, k);
                CHECK(ok, "preset %s: unknown voice effect %s", pr[i].name, v.id);
                continue;
            }
            if (!std::strncmp(v.id, "mix.", 4)) continue;
            const int k = lay.indexOf(std::string("t1.voices.") + v.id);
            CHECK(k >= 0, "preset %s: unknown parameter %s", pr[i].name, v.id);
            if (k >= 0) CHECK(v.value >= lay.def(k).min && v.value <= lay.def(k).max, "preset %s: %s = %g out of range",
                              pr[i].name, v.id, v.value);
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------
/// LF model: zero net flow, open quotient and H1-H2 against Rd (Fant 1995; Gobl & Ní Chasaide 2003: H1-H2 rises from
/// about 0 dB for pressed to more than 10 dB for breathy phonation).
void testGlottis() {
    std::printf("\n== Glottis: LF pulses for Rd 0.3 .. 2.7\n");
    FILE* f = csv("lf.csv", "Rd,tp,te,ta,Oq,flux_net,H1_H2_dB");
    double prevH = -100.0;
    for (float rd : {0.3f, 0.5f, 0.7f, 1.0f, 1.3f, 1.6f, 2.0f, 2.4f, 2.7f}) {
        Glottis g;
        const float T = 480.f;  // 100 Hz at 48 kHz
        g.startPeriod(T, rd, 1.f, 0.f);
        g.voiced = true;
        std::vector<float> e;
        double net = 0.0, peak = 0.0;
        for (int p = 0; p < 40; ++p) {
            for (;;) {
                const float x = g.tick();
                e.push_back(x);
                if (p == 10) net += x;
                peak = std::max(peak, (double)std::fabs(x));
                if (g.t >= g.T) break;
            }
            g.startPeriod(T, rd, 1.f, g.t - g.T);
        }
        const LfShape s = lfShape(rd);
        const double h1 = dftMag(e, 4800, 9600, 100.0, 48000.0), h2 = dftMag(e, 4800, 9600, 200.0, 48000.0);
        const double h12 = db(h1) - db(h2);
        const double oq = s.te + s.ta * 2.0;  // effective open quotient (main excitation + most of the return phase)
        std::printf("  Rd %.1f  tp %.3f te %.3f ta %.4f  Oq %.2f  net flow / peak %+.1e  H1-H2 %+5.1f dB\n", rd, s.tp,
                    s.te, s.ta, oq, net / (peak * T), h12);
        if (f) std::fprintf(f, "%.2f,%.4f,%.4f,%.4f,%.3f,%.2e,%.2f\n", rd, s.tp, s.te, s.ta, oq, net / (peak * T), h12);
        CHECK(std::fabs(net / (peak * T)) < 2e-3, "Rd %.1f: net flow %.2e", rd, net / (peak * T));
        CHECK(h12 > prevH - 0.5, "H1-H2 not increasing with Rd (%.1f after %.1f)", h12, prevH);
        prevH = h12;
    }
    if (f) std::fclose(f);
    const double lo = [] {
        Glottis g;
        std::vector<float> e;
        g.startPeriod(480.f, 0.3f, 1.f, 0.f);
        g.voiced = true;
        for (int p = 0; p < 30; ++p) { while (true) { e.push_back(g.tick()); if (g.t >= g.T) break; } g.startPeriod(480.f, 0.3f, 1.f, g.t - g.T); }
        return db(dftMag(e, 4800, 9600, 100.0, 48000.0)) - db(dftMag(e, 4800, 9600, 200.0, 48000.0));
    }();
    CHECK(lo < 4.0 && prevH > 9.0, "H1-H2 range %.1f .. %.1f dB (expected ~0 .. >10)", lo, prevH);
}

// ---------------------------------------------------------------------------------------------------------------
/// The time-domain Kelly-Lochbaum tube against its exact frequency-domain model (chain matrices).
void testTract() {
    std::printf("\n== Tract: time-domain Kelly-Lochbaum vs chain-matrix model\n");
    double worst = 0.0;
    for (int cls = 0; cls < 3; ++cls)
        for (int p = 0; p < 6; ++p) {
            const float fs = 96000.f;
            const int N = (int)std::lround(classLength(cls) * fs / kSoundSpeed);
            float A[kMaxN];
            Articulation a;
            a.vowel = (float)p;
            a.ring = p == 0 ? 0.8f : 0.f;
            buildAreas(cls, a, N, A);
            static Tract t;
            t.init(fs, N, 30, cls);
            t.setAreas(A, 0.f, 1.f, 1);
            const int L = 1 << 15;
            std::vector<float> src((size_t)L, 0.f), out((size_t)L, 0.f);
            src[0] = 1.f;
            t.render(src.data(), nullptr, 1.f, out.data(), L);
            for (float fr : {200.f, 500.f, 1000.f, 1700.f, 2600.f, 3500.f}) {
                std::complex<double> acc = 0.0;
                for (int i = 0; i < L; ++i) acc += (double)out[(size_t)i] * std::polar(1.0, -2.0 * kPiD * fr * i / fs);
                worst = std::max(worst, std::fabs(db(std::abs(acc)) - db(tubeGain(A, N, fs, fr))));
            }
        }
    std::printf("  largest difference of |H| over 3 classes x 6 vowels x 6 frequencies: %.4f dB\n", worst);
    CHECK(worst < 0.05, "time-domain tube differs from its model by %.3f dB", worst);
    // a uniform tube closed at the glottis: odd quarter-wave resonances c (2k-1) / 4L
    float A[kMaxN];
    for (float& a : A) a = 3.f;
    float F[4];
    const int n = tubeFormants(A, 48, 96000.f, F, 3);
    std::printf("  uniform 17.5 cm tube: %.0f %.0f %.0f Hz (quarter-wave 500 1500 2500, minus the lip end correction)\n", F[0],
                F[1], F[2]);
    CHECK(n == 3 && std::fabs(F[0] / 500.f - 1.f) < 0.04f && std::fabs(F[2] / 2500.f - 1.f) < 0.04f, "uniform tube");
}

// ---------------------------------------------------------------------------------------------------------------
/// Formants of every vowel and voice type: (1) exact resonances of the area function the engine actually sings,
/// (2) LPC of the engine's output excited by turbulence only (whisper), (3) LPC of the sung output at a low pitch.
void testFormants() {
    std::printf("\n== Formants F1-F3 per voice type and vowel vs published targets (Hillenbrand 1995; Peterson & Barney 1952)\n");
    FILE* f = csv("formants.csv",
                  "type,classe,voyelle,qualite,F1_tube,F2_tube,F3_tube,F1_lpc_souffle,F2_lpc_souffle,F3_lpc_souffle,"
                  "F1_lpc_chant,F2_lpc_chant,F3_lpc_chant,cible_F1,cible_F2,cible_F3");
    double worstTube = 0.0, worstLpc = 0.0, worstSung = 0.0, worstEco = 0.0;
    for (int type = kSoprano; type <= kChild; ++type) {
        const int cls = classOf(type);
        for (int p = 0; p < 6; ++p) {
            const float* tgt = kTarget[cls][kTableOf[p]];
            for (int q = 1; q >= 0; --q) {
                if (q == 0 && gQuick) continue;
                float Ft[3] = {0, 0, 0}, Fw[3] = {0, 0, 0}, Fs[3] = {0, 0, 0};
                // (1) + (2): whisper
                {
                    Rig r(q);
                    plain(r);
                    r.set("model", (float)type);
                    r.set("vowel", (float)p);
                    const float n = lowNote(type);
                    bool got = false;
                    r.hook = [&](double t, V& e) {
                        if (got || t < 0.8) return;
                        const int i = e.poolIndexOf(n);
                        if (i < 0) return;
                        const Group& g = e.poolVoice(i).g[0];
                        float F[6];
                        const int k = tubeFormants(g.tract.areas(), g.tract.sections(), g.tract.rate(), F, 3);
                        for (int j = 0; j < 3 && j < k; ++j) Ft[j] = F[j];
                        got = true;
                    };
                    V::measureWhisper = true;
                    r.note(0.02, 3.5, n, 0.8f);
                    std::vector<float> L, R;
                    r.render(3.6, L, R);
                    V::measureWhisper = false;
                    const auto m = mono(L, R);
                    const auto F = lpcFormants(m, 24000, 168000, 48000.0, 4, 14, 150.0, 4800.0, nullptr, 0.0);
                    for (int j = 0; j < 3 && j < (int)F.size(); ++j) Fw[j] = (float)F[(size_t)j];
                }
                // (3) sung, low pitch
                if (q == 1) {
                    Rig r(q);
                    plain(r);
                    r.set("model", (float)type);
                    r.set("vowel", (float)p);
                    r.note(0.02, 2.0, lowNote(type), 0.8f);
                    std::vector<float> L, R;
                    r.render(2.1, L, R);
                    const auto F = lpcFormants(mono(L, R), 36000, 96000, 48000.0, 4, 14);
                    for (int j = 0; j < 3 && j < (int)F.size(); ++j) Fs[j] = (float)F[(size_t)j];
                }
                double et = 0.0, ew = 0.0, es = 0.0;
                for (int j = 0; j < 3; ++j) {
                    et = std::max(et, std::fabs(Ft[j] / tgt[j] - 1.0));
                    ew = std::max(ew, std::fabs(Fw[j] / tgt[j] - 1.0));
                    if (q == 1) es = std::max(es, std::fabs(Fs[j] / tgt[j] - 1.0));
                }
                if (q == 1) {
                    worstTube = std::max(worstTube, et);
                    worstLpc = std::max(worstLpc, ew);
                    worstSung = std::max(worstSung, es);
                    std::printf("  %-7s %-2s tube %5.0f %5.0f %5.0f | whisper LPC %5.0f %5.0f %5.0f | sung LPC %5.0f %5.0f %5.0f"
                                " | target %4.0f %4.0f %4.0f  (max err tube %4.1f %%, LPC %4.1f %%)\n",
                                kTypeName[type], kVowelName[p], Ft[0], Ft[1], Ft[2], Fw[0], Fw[1], Fw[2], Fs[0], Fs[1], Fs[2],
                                tgt[0], tgt[1], tgt[2], 100.0 * et, 100.0 * ew);
                    CHECK(et < 0.10, "%s %s: tube formants off by %.1f %%", kTypeName[type], kVowelName[p], 100.0 * et);
                    CHECK(ew < 0.10, "%s %s: output (whisper LPC) formants off by %.1f %%", kTypeName[type], kVowelName[p],
                          100.0 * ew);
                } else {
                    worstEco = std::max(worstEco, std::max(et, ew));
                    CHECK(et < 0.10, "%s %s Eco: tube formants off by %.1f %%", kTypeName[type], kVowelName[p], 100.0 * et);
                }
                if (f)
                    std::fprintf(f, "%s,%s,%s,%s,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f\n", kTypeName[type],
                                 kClassName[cls], kVowelName[p], q ? "haute" : "eco", Ft[0], Ft[1], Ft[2], Fw[0], Fw[1], Fw[2],
                                 Fs[0], Fs[1], Fs[2], tgt[0], tgt[1], tgt[2]);
            }
        }
    }
    if (f) std::fclose(f);
    std::printf("  worst error over F1-F3: tube %.1f %%, whisper LPC %.1f %%, sung LPC %.1f %% (report only), Eco %.1f %%\n",
                100.0 * worstTube, 100.0 * worstLpc, 100.0 * worstSung, 100.0 * worstEco);
    // choir tracts (coarse rate) and other host rates: the area tables are fitted for both
    double worstRate = 0.0;
    for (double host : {44100.0, 96000.0, 192000.0}) {
        for (int type : {(int)kTenor, (int)kSoprano, (int)kChild})
            for (int p = 0; p < 6; ++p) {
                Rig r(1, host);
                plain(r);
                r.set("model", (float)type);
                r.set("vowel", (float)p);
                r.set("singers", 6.f);
                r.set("ensemble", 0.f);
                const float n = lowNote(type);
                float Ft[3] = {0, 0, 0};
                r.hook = [&](double t, V& e) {
                    if (t < 0.3 || Ft[0] > 0.f) return;
                    const int i = e.poolIndexOf(n);
                    if (i < 0) return;
                    const Group& g = e.poolVoice(i).g[0];
                    tubeFormants(g.tract.areas(), g.tract.sections(), g.tract.rate(), Ft, 3);
                };
                r.note(0.02, 0.5, n, 0.8f);
                std::vector<float> L, R;
                r.render(0.4, L, R);
                const float* tgt = kTarget[classOf(type)][kTableOf[p]];
                double e = 0.0;
                for (int j = 0; j < 3; ++j) e = std::max(e, std::fabs((double)Ft[j] / tgt[j] - 1.0));
                if (e > 0.08) std::printf("    host %.0f %s %s coarse: %.0f %.0f %.0f (%.1f %%)\n", host, kTypeName[type], kVowelName[p], Ft[0], Ft[1], Ft[2], 100.0 * e);
                worstRate = std::max(worstRate, e);
            }
    }
    std::printf("  choir tracts (coarse rate) at hosts 44.1 / 96 / 192 kHz: worst F1-F3 error %.1f %%\n", 100.0 * worstRate);
    CHECK(worstRate < 0.10, "coarse tract formants off by %.1f %%", 100.0 * worstRate);
}

// ---------------------------------------------------------------------------------------------------------------
void testPitch() {
    std::printf("\n== Pitch: steady state, Life 0, vibrato off (fractional notes = microtonal tunings)\n");
    FILE* f = csv("justesse.csv", "type,note,hote_Hz,qualite,ecart_cents");
    double worst = 0.0;
    struct C { int type; float note; double host; int q; };
    std::vector<C> cs;
    for (float n : {40.f, 43.37f, 47.5f}) cs.push_back({kBass, n, 48000.0, 1});
    for (float n : {50.f, 55.25f, 58.81f}) cs.push_back({kTenor, n, 48000.0, 1});
    for (float n : {57.f, 61.13f, 66.66f}) cs.push_back({kAlto, n, 48000.0, 1});
    for (float n : {64.f, 69.5f, 76.02f}) cs.push_back({kSoprano, n, 48000.0, 1});
    for (float n : {67.f, 72.37f}) cs.push_back({kChild, n, 48000.0, 1});
    cs.push_back({kTenor, 55.25f, 44100.0, 1});
    cs.push_back({kTenor, 55.25f, 96000.0, 1});
    cs.push_back({kAlto, 61.13f, 48000.0, 0});
    cs.push_back({kSoprano, 69.5f, 192000.0, 1});
    for (const C& c : cs) {
        Rig r(c.q, c.host);
        plain(r);
        r.set("model", (float)c.type);
        r.set("scoop", 40.f);  // the onset scoop must settle
        r.note(0.02, 2.0, c.note, 0.8f);
        std::vector<float> L, R;
        r.render(2.0, L, R);
        // resample-free: analyse at the host rate
        const auto m = mono(L, R);
        const double hs = c.host;
        const double f0 = midiToHz(c.note);
        const double p = pitchOf(m, (size_t)(0.9 * hs), (size_t)(1.0 * hs), f0, hs);
        const double e = cents(p, f0);
        worst = std::max(worst, std::fabs(e));
        std::printf("  %-7s note %6.2f host %6.0f q%d: %+.3f cents\n", kTypeName[c.type], c.note, c.host, c.q, e);
        if (f) std::fprintf(f, "%s,%.2f,%.0f,%d,%.4f\n", kTypeName[c.type], c.note, c.host, c.q, e);
    }
    if (f) std::fclose(f);
    std::printf("  worst steady-state error %.3f cents\n", worst);
    CHECK(worst < 1.0, "pitch error %.3f cents", worst);
    // pitch bend (MPE): exact transposition
    {
        Rig r(1);
        plain(r);
        r.set("model", (float)kAlto);
        r.on(0.02, 57.f, 0.8f);
        r.expr(0.03, 57.f, 0.5f, 0.5f, 2.f);
        std::vector<float> L, R;
        r.render(1.6, L, R);
        const double p = pitchOf(mono(L, R), 48000, 24000, midiToHz(59.f), 48000.0);
        std::printf("  bend +2 semitones: %+.3f cents from note 59\n", cents(p, midiToHz(59.f)));
        CHECK(std::fabs(cents(p, midiToHz(59.f))) < 1.0, "bend");
    }
}

// ---------------------------------------------------------------------------------------------------------------
/// Jitter (local, %) and shimmer (local, dB) of the glottal source (exact, from its periods) and of the output
/// (shimmer of the per-period peaks); physiological norms: jitter < 1.04 %, shimmer < 0.35 dB (MDVP), sung
/// sustained vowels 0.2 .. 1 % and 0.1 .. 0.6 dB.
void testJitter() {
    std::printf("\n== Jitter and shimmer (vibrato off)\n");
    FILE* f = csv("jitter.csv", "type,life,jitter_pct,shimmer_dB,shimmer_sortie_dB");
    for (int type : {(int)kBass, (int)kTenor, (int)kAlto, (int)kSoprano}) {
        for (float life : {0.f, 50.f, 100.f}) {
            Rig r(1);
            r.set("model", (float)type);
            r.set("vibrato", 0.f);
            r.set("life", life);
            r.set("vowel", 0.f);
            std::vector<V::PeriodLog> log;
            log.reserve(8000);
            r.eng.periodLog = &log;
            const float n = lowNote(type) + 7.f;
            r.note(0.02, 3.0, n, 0.8f);
            std::vector<float> L, R;
            r.render(3.0, L, R);
            r.eng.periodLog = nullptr;
            const float fsT = r.eng.fineRate();
            // steady part: 0.8 .. 2.8 s
            double t = 0.02 * fsT;
            std::vector<double> T, E, P;
            const auto m = mono(L, R);
            for (const auto& pl : log) {
                const double t0 = t;
                t += pl.T;
                if (t0 < 0.8 * fsT || t > 2.8 * fsT) continue;
                T.push_back(pl.T);
                E.push_back(pl.ee);
                // output peak in that period (delayed by the tract: about 1 ms)
                // output amplitude of that period: RMS over exactly one period (fractional edges weighted), ~1 ms later
                const double a = t0 / fsT * 48000.0 + 48.0, b = t / fsT * 48000.0 + 48.0;
                double acc = 0.0;
                for (size_t i = (size_t)a; i <= (size_t)b && i < m.size(); ++i) {
                    const double w = std::min(1.0, std::min((double)i + 1.0 - a, b - (double)i));
                    if (w > 0.0) acc += w * (double)m[i] * m[i];
                }
                P.push_back(std::sqrt(acc / (b - a)));
            }
            double jt = 0.0, mt = 0.0, sh = 0.0, so = 0.0;
            for (size_t i = 1; i < T.size(); ++i) {
                jt += std::fabs(T[i] - T[i - 1]);
                sh += std::fabs(db(E[i]) - db(E[i - 1]));
                so += std::fabs(db(P[i]) - db(P[i - 1]));
            }
            for (double x : T) mt += x;
            const size_t k = std::max<size_t>(1, T.size() - 1);
            const double jit = 100.0 * (jt / k) / (mt / std::max<size_t>(1, T.size()));
            const double shim = sh / k, shimOut = so / k;
            std::printf("  %-7s Life %3.0f %%: jitter %.3f %%, shimmer %.3f dB (source), output shimmer %.3f dB, %zu periods\n",
                        kTypeName[type], life, jit, shim, shimOut, T.size());
            if (f) std::fprintf(f, "%s,%.0f,%.4f,%.4f,%.4f\n", kTypeName[type], life, jit, shim, shimOut);
            if (life == 0.f) CHECK(jit < 0.02 && shim < 0.01, "Life 0 must remove jitter / shimmer (%.3f %%, %.3f dB)", jit, shim);
            if (life == 50.f) {
                CHECK(jit > 0.4 && jit < 1.04, "%s jitter %.3f %% at Life 50", kTypeName[type], jit);
                CHECK(shim > 0.25 && shim < 0.65, "%s shimmer %.3f dB at Life 50", kTypeName[type], shim);
            }
        }
    }
    if (f) std::fclose(f);
}

// ---------------------------------------------------------------------------------------------------------------
void testLoudness() {
    std::printf("\n== Loudness\n");
    FILE* f = csv("niveaux.csv", "cas,velocite,crete_dBFS,rms_dBFS");
    std::vector<double> peaks;
    for (int type = kSoprano; type <= kChild; ++type)
        for (float vow : {0.f, 1.f, 2.f, 4.f}) {
            const float base = lowNote(type) + 9.f;
            for (float dn : {0.f, 5.f}) {
                Rig r(1);
                r.set("model", (float)type);
                r.set("vowel", vow);
                r.set("life", 0.f);
                r.note(0.02, 1.5, base + dn, 0.8f);
                std::vector<float> L, R;
                r.render(1.6, L, R);
                peaks.push_back(db(peakOf(L, R)));
            }
        }
    std::vector<double> s = peaks;
    std::sort(s.begin(), s.end());
    std::printf("  solo voice, velocity 0.8, 5 types x 4 vowels x 2 notes: peak median %.1f dBFS (range %.1f .. %.1f)\n",
                s[s.size() / 2], s.front(), s.back());
    CHECK(s[s.size() / 2] > -18.0 && s[s.size() / 2] < -12.0, "median peak %.1f dBFS", s[s.size() / 2]);
    if (f) std::fprintf(f, "solo_mediane,0.8,%.2f,\n", s[s.size() / 2]);
    // velocity response
    for (float vel : {0.2f, 0.4f, 0.6f, 0.8f, 1.f}) {
        Rig r(1);
        r.set("model", (float)kAlto);
        r.set("life", 0.f);
        r.note(0.02, 1.5, 62.f, vel);
        std::vector<float> L, R;
        r.render(1.6, L, R);
        const auto m = mono(L, R);
        const double pk = db(peakOf(L, R)), rm = db(rmsOf(m, 30000, 70000)), c = centroid(m, 30000, 70000, 48000.0);
        std::printf("  alto, velocity %.1f: peak %6.1f dBFS, rms %6.1f dBFS, centroid %5.0f Hz\n", vel, pk, rm, c);
        if (f) std::fprintf(f, "alto_velocite,%.1f,%.2f,%.2f\n", vel, pk, rm);
    }
    // 16 singers on a 4-note chord: at the reference velocity (0.8, default effort) without the safety limiter, and
    // at full velocity and 80 % effort, where the limiter (-1.9 dBFS) holds the peaks
    double worst = -100.0, worstHot = -100.0, worstHotLim = -100.0;
    for (int hot = 0; hot < 2; ++hot)
        for (int model : {(int)kAuto, (int)kSoprano, (int)kBass})
            for (float vow : {0.f, 4.f}) {
                for (int lim = 0; lim < (hot ? 2 : 1); ++lim) {
                    V::bypassLimiter = lim == 0;
                    Rig r(1);
                    r.set("model", (float)model);
                    r.set("singers", 16.f);
                    r.set("vowel", vow);
                    if (hot) r.set("effort", 80.f);
                    const float ch[4] = {model == kBass ? 38.f : 48.f, 55.f, 60.f, 64.f};
                    for (int k = 0; k < 4; ++k) r.note(0.02, 2.5, ch[k] + (model == kSoprano ? 12.f : 0.f), hot ? 1.f : 0.8f);
                    std::vector<float> L, R;
                    r.render(2.8, L, R);
                    const double pk = db(peakOf(L, R));
                    if (!hot) worst = std::max(worst, pk);
                    else if (lim == 0) worstHot = std::max(worstHot, pk);
                    else worstHotLim = std::max(worstHotLim, pk);
                    std::printf("  16 singers x 4 notes, %-7s vowel %-2s velocity %.1f effort %2.0f %%: peak %5.1f dBFS (%s)\n",
                                kTypeName[model], kVowelName[(int)vow], hot ? 1.0 : 0.8, hot ? 80.0 : 45.0, pk,
                                lim ? "with limiter" : "no limiter");
                }
            }
    V::bypassLimiter = false;
    if (f) std::fprintf(f, "choeur16_accord4,0.8,%.2f,\n", worst);
    if (f) std::fprintf(f, "choeur16_accord4_effort80_sans_limiteur,1.0,%.2f,\n", worstHot);
    if (f) std::fprintf(f, "choeur16_accord4_effort80_limiteur,1.0,%.2f,\n", worstHotLim);
    if (f) std::fclose(f);
    std::printf("  16-singer 4-note chord: %.1f dBFS at velocity 0.8 (no limiter); %.1f dBFS at velocity 1 / effort 80 %% "
                "(%.1f dBFS through the limiter)\n", worst, worstHot, worstHotLim);
    CHECK(worst < -3.0, "16-singer chord peaks at %.1f dBFS at velocity 0.8", worst);
    CHECK(worstHotLim < -1.5, "limiter lets %.1f dBFS through", worstHotLim);
}

// ---------------------------------------------------------------------------------------------------------------
/// Eight identical notes (same pitch, same velocity): eight different notes of the same singer.
void testOrganic() {
    std::printf("\n== Organic: identical notes (16, same pitch and velocity; the standard deviation of 8 is +-27 %% uncertain)\n");
    FILE* f = csv("organique.csv", "type,life,centroide_moy_Hz,centroide_ecart_pct,hauteur_ecart_cents,niveau_ecart_dB");
    for (int type : {(int)kAlto, (int)kTenor}) {
        for (float life : {0.f, 50.f, 100.f}) {
            Rig r(1);
            r.set("model", (float)type);
            r.set("life", life);
            r.set("vibrato", 0.f);
            const float n = type == kAlto ? 62.f : 52.f;
            const int K = 16;
            for (int k = 0; k < K; ++k) r.note(0.5 + 3.5 * k, 1.1, n, 0.8f);  // in silence, exact block onsets
            std::vector<float> L, R;
            r.render(0.6 + 3.5 * K, L, R);
            const auto m = mono(L, R);
            std::vector<double> C, Pc, Lv;
            for (int k = 0; k < K; ++k) {
                const size_t a = (size_t)((0.5 + 3.5 * k + 0.45) * 48000), b = a + (size_t)(0.6 * 48000);
                C.push_back(centroid(m, a, b, 48000.0));
                Pc.push_back(cents(pitchOf(m, a, b - a, midiToHz(n), 48000.0), midiToHz(n)));
                Lv.push_back(db(rmsOf(m, a, b)));
            }
            auto stdev = [](const std::vector<double>& x) {
                double mu = 0.0, s = 0.0;
                for (double v : x) mu += v;
                mu /= (double)x.size();
                for (double v : x) s += (v - mu) * (v - mu);
                return std::make_pair(mu, std::sqrt(s / (double)(x.size() - 1)));
            };
            const auto c = stdev(C), p = stdev(Pc), l = stdev(Lv);
            std::printf("  %-6s Life %3.0f %%: centroid %5.0f Hz std %.2f %%, pitch std %.2f cents, level std %.2f dB\n",
                        kTypeName[type], life, c.first, 100.0 * c.second / c.first, p.second, l.second);
            if (f) std::fprintf(f, "%s,%.0f,%.1f,%.3f,%.3f,%.3f\n", kTypeName[type], life, c.first, 100.0 * c.second / c.first,
                                p.second, l.second);
            if (life == 0.f) CHECK(100.0 * c.second / c.first < 0.1, "Life 0: notes differ (centroid std %.2f %%)", 100.0 * c.second / c.first);
            if (life == 50.f) {
                CHECK(100.0 * c.second / c.first >= 1.0 && 100.0 * c.second / c.first <= 3.0, "%s centroid std %.2f %%",
                      kTypeName[type], 100.0 * c.second / c.first);
                CHECK(p.second < 2.0, "%s pitch std %.2f cents", kTypeName[type], p.second);
            }
        }
    }
    if (f) std::fclose(f);
}

// ---------------------------------------------------------------------------------------------------------------
/// The choir grows wider and richer with the number of singers.
void testChoir() {
    std::printf("\n== Choir: stereo correlation and richness vs singers\n");
    FILE* f = csv("choeur.csv", "chanteurs,correlation_LR,fluctuation_enveloppe_pct,largeur_harmoniques_cents,crete_dBFS");
    double prevCorr = 2.0;
    for (int S : {1, 2, 4, 8, 12, 16}) {
        Rig r(1);
        r.set("model", (float)kAlto);
        r.set("singers", (float)S);
        r.set("vowel", 0.f);
        r.note(0.02, 4.0, 62.f, 0.8f);
        std::vector<float> L, R;
        r.render(4.0, L, R);
        const size_t a = 72000, b = 180000;
        const double corr = correlation(L, R, a, b);
        const auto m = mono(L, R);
        // envelope fluctuation (beating of the singers): std / mean of the 20 ms RMS
        std::vector<double> env;
        for (size_t s = a; s + 960 <= b; s += 960) env.push_back(rmsOf(m, s, s + 960));
        double mu = 0.0, sd = 0.0;
        for (double e : env) mu += e;
        mu /= (double)env.size();
        for (double e : env) sd += (e - mu) * (e - mu);
        sd = std::sqrt(sd / (double)env.size());
        // spectral width of the 4th harmonic: power-weighted std of the frequency within +-60 cents
        const double h = 4.0 * midiToHz(62.f);
        double sw = 0.0, s1 = 0.0, s2 = 0.0;
        for (double c = -60.0; c <= 60.0; c += 2.0) {
            const double mg = dftMag(m, a, b - a, h * std::pow(2.0, c / 1200.0), 48000.0);
            sw += mg * mg;
            s1 += mg * mg * c;
            s2 += mg * mg * c * c;
        }
        const double width = std::sqrt(std::max(0.0, s2 / sw - (s1 / sw) * (s1 / sw)));
        std::printf("  %2d singers: L/R correlation %.3f, envelope fluctuation %.1f %%, H4 width %.1f cents, peak %.1f dBFS\n",
                    S, corr, 100.0 * sd / mu, width, db(peakOf(L, R)));
        if (f) std::fprintf(f, "%d,%.4f,%.2f,%.2f,%.2f\n", S, corr, 100.0 * sd / mu, width, db(peakOf(L, R)));
        if (S > 1) CHECK(corr < prevCorr + 0.08, "correlation does not fall with singers (%.3f after %.3f)", corr, prevCorr);
        prevCorr = corr;
        if (S == 1) CHECK(corr > 0.95, "solo voice is not centred (%.3f)", corr);
        if (S == 16) CHECK(corr < 0.6, "16 singers still narrow (%.3f)", corr);
    }
    if (f) std::fclose(f);
}

// ---------------------------------------------------------------------------------------------------------------
/// Overtone singing: the selected harmonic stands out of its neighbours.
void testOvertone() {
    std::printf("\n== Overtone singing (khöömei): prominence of the selected harmonic\n");
    FILE* f = csv("diphonique.csv", "harmonique,frequence_Hz,niveau_h_dB,voisins_dB,emergence_dB");
    int good = 0, total = 0;
    for (int h = 6; h <= 12; ++h) {
        Rig r(1);
        r.set("model", (float)kBass);
        r.set("style", (float)kOvertoneStyle);
        r.set("vibrato", 0.f);
        r.set("otmotion", 0.f);
        r.set("overtone", (float)h);
        r.set("life", 30.f);
        const float n = 45.f;
        r.note(0.02, 3.0, n, 0.8f);
        std::vector<float> L, R;
        r.render(3.0, L, R);
        const auto m = mono(L, R);
        const double f0 = midiToHz(n);
        auto lev = [&](int k) { return db(dftMag(m, 72000, 48000, f0 * k, 48000.0)); };
        const double lh = lev(h), ln = std::max(lev(h - 1), lev(h + 1));
        std::printf("  harmonic %2d (%5.0f Hz): %6.1f dB, neighbours %6.1f dB, emergence %+5.1f dB\n", h, f0 * h, lh, ln, lh - ln);
        if (f) std::fprintf(f, "%d,%.1f,%.2f,%.2f,%.2f\n", h, f0 * h, lh, ln, lh - ln);
        ++total;
        good += lh - ln > 10.0 ? 1 : 0;
    }
    if (f) std::fclose(f);
    std::printf("  %d / %d harmonics emerge by more than 10 dB\n", good, total);
    CHECK(good >= total - 1, "overtone focus too weak (%d / %d)", good, total);
    // following the harmony: a drone on C3, chord C E G: the whistled harmonic must be a chord tone
    {
        Rig r(1);
        r.set("model", (float)kTenor);
        r.set("style", (float)kOvertoneStyle);
        r.set("vibrato", 0.f);
        r.set("otmotion", 0.f);
        r.set("overtone", 7.f);  // the 7th harmonic (B flat) is not in the chord: 6 (G) or 8 (C) expected
        r.set("otfollow", 1.f);
        const float chord[3] = {60.f, 64.f, 67.f}, scale[7] = {60, 62, 64, 65, 67, 69, 71};
        r.eng.setHarmonyPitches(chord, 3, scale, 7, 12.f);
        r.note(0.02, 3.0, 48.f, 0.8f);
        std::vector<float> L, R;
        r.render(3.0, L, R);
        const auto m = mono(L, R);
        int best = 0;
        double bl = -1e9;
        for (int k = 5; k <= 13; ++k) {
            const double l = db(dftMag(m, 72000, 48000, midiToHz(48.f) * k, 48000.0));
            if (l > bl) { bl = l; best = k; }
        }
        std::printf("  OT follow (chord C E G, drone C3, Overtone 7): strongest harmonic %d\n", best);
        CHECK(best == 5 || best == 6 || best == 8 || best == 10 || best == 12, "OT follow sings harmonic %d", best);
    }
}

// ---------------------------------------------------------------------------------------------------------------
/// Singer's formant (Sundberg 1974): energy near 3 kHz of a trained voice vs a soft intimate one.
void testRing() {
    std::printf("\n== Singer's formant: level 2-4 kHz relative to 0-2 kHz\n");
    FILE* f = csv("formant_chanteur.csv", "style,ring,niveau_2_4k_moins_0_2k_dB");
    double lv[3] = {0, 0, 0};
    const int styles[3] = {kClassical, kChoral, kIntimate};
    for (int k = 0; k < 3; ++k) {
        Rig r(1);
        r.set("model", (float)kTenor);
        r.set("style", (float)styles[k]);
        r.set("vibrato", 0.f);
        r.set("effort", 70.f);
        r.note(0.02, 2.0, 55.f, 0.9f);
        std::vector<float> L, R;
        r.render(2.0, L, R);
        const auto ps = welch(mono(L, R), 48000, 90000, 4096);
        double lo = 0.0, hi = 0.0;
        for (size_t i = 1; i < ps.size(); ++i) {
            const double fr = i * 48000.0 / 4096.0;
            if (fr < 2000.0) lo += ps[i];
            else if (fr < 4000.0) hi += ps[i];
        }
        lv[k] = 10.0 * std::log10(hi / lo);
        const char* nm[3] = {"Classical", "Choral", "Intimate"};
        std::printf("  tenor %-9s: %+.1f dB\n", nm[k], lv[k]);
        if (f) std::fprintf(f, "%s,,%.2f\n", nm[k], lv[k]);
    }
    if (f) std::fclose(f);
    // like for like (same breath): the trained voice against the choral one; the intimate voice adds breath noise
    std::printf("  Classical - Choral: %+.1f dB, Classical - Intimate: %+.1f dB\n", lv[0] - lv[1], lv[0] - lv[2]);
    CHECK(lv[0] - lv[1] > 6.0, "singer's formant: Classical only %.1f dB above Choral", lv[0] - lv[1]);
}

// ---------------------------------------------------------------------------------------------------------------
/// Breathiness (harmonics-to-noise ratio, 0-5 kHz; healthy voices about 15-25 dB) and the F1 tuning of high sopranos
/// (F1 kept near or above f0 up to about C6: Joliveau, Smith & Wolfe 2004).
void testTimbre() {
    std::printf("\n== Harmonics-to-noise ratio and F1 tuning\n");
    FILE* f = csv("souffle_hnr.csv", "style,souffle_pct,HNR_dB");
    const char* nm[5] = {"Choral", "Classical", "Intimate", "Overtone", "Breath"};
    double hnrDefault = 0.0;
    for (int style : {(int)kChoral, (int)kClassical, (int)kIntimate, (int)kBreathStyle})
        for (float br : {0.f, 25.f, 60.f}) {
            Rig r(1);
            r.set("model", (float)kAlto);
            r.set("style", (float)style);
            r.set("breath", br);
            r.set("vibrato", 0.f);
            r.set("life", 0.f);
            r.note(0.02, 2.0, 57.f, 0.8f);
            std::vector<float> L, R;
            r.render(2.0, L, R);
            const int nfft = 32768;
            const auto ps = welch(mono(L, R), 24000, 24000 + nfft, nfft);
            const double f0 = midiToHz(57.f);
            double h = 0.0, n = 0.0;
            for (size_t k = 1; k < ps.size(); ++k) {
                const double fr = k * 48000.0 / nfft;
                if (fr > 5000.0) break;
                const double ph = std::fmod(fr / f0, 1.0);
                (ph < 0.15 || ph > 0.85 ? h : n) += ps[k];
            }
            const double hnr = 10.0 * std::log10(h / n);
            if (style == kChoral && br == 25.f) hnrDefault = hnr;
            std::printf("  alto %-9s breath %3.0f %%: HNR %5.1f dB\n", nm[style], br, hnr);
            if (f) std::fprintf(f, "%s,%.0f,%.2f\n", nm[style], br, hnr);
        }
    if (f) std::fclose(f);
    CHECK(hnrDefault > 15.0 && hnrDefault < 25.0, "default HNR %.1f dB", hnrDefault);
    FILE* g = csv("accord_F1.csv", "note,f0_Hz,ouverture_machoire,F1_Hz,F1_sur_f0");
    for (float note : {64.f, 69.f, 72.f, 76.f, 81.f, 84.f}) {
        Rig r(1);
        plain(r);
        r.set("model", (float)kSoprano);
        r.set("vowel", 4.f);
        float F[4] = {0, 0, 0, 0}, jaw = 0.f;
        r.hook = [&](double t, V& e) {
            if (t < 0.8 || F[0] > 0.f) return;
            const int i = e.poolIndexOf(note);
            if (i < 0) return;
            const Group& gg = e.poolVoice(i).g[0];
            jaw = e.poolVoice(i).jaw;
            tubeFormants(gg.tract.areas(), gg.tract.sections(), gg.tract.rate(), F, 2);
        };
        r.note(0.02, 1.0, note, 0.8f);
        std::vector<float> L, R;
        r.render(1.0, L, R);
        const float f0 = midiToHz(note);
        std::printf("  soprano \"i\" at %5.0f Hz: jaw %.2f, F1 %4.0f Hz (F1 / f0 %.2f)\n", f0, jaw, F[0], F[0] / f0);
        if (g) std::fprintf(g, "%.0f,%.1f,%.3f,%.0f,%.3f\n", note, f0, jaw, F[0], F[0] / f0);
        if (note <= 81.f) CHECK(F[0] / f0 > 1.0f, "F1 below f0 at %.0f Hz", f0);
    }
    if (g) std::fclose(g);
}

// ---------------------------------------------------------------------------------------------------------------
/// Humming: nasal murmur and the antiresonance of the closed mouth (Fujimura 1962: /m/ 750-1250 Hz, /n/ 1450-2200 Hz,
/// /ng/ above 3000 Hz in men).
void testHum() {
    std::printf("\n== Humming (tenor, whisper excitation): murmur and antiresonance\n");
    FILE* f = csv("bouche_fermee.csv", "type,murmure_Hz,antiresonance_Hz,niveau_rel_voyelle_dB");
    const char* nm[3] = {"Mm", "N", "Ng"};
    double anti[3] = {0, 0, 0};
    double open = 0.0;
    {
        Rig r(1);
        plain(r);
        r.set("model", (float)kTenor);
        r.set("vowel", 0.f);
        r.note(0.02, 2.0, 48.f, 0.8f);
        std::vector<float> L, R;
        r.render(2.0, L, R);
        open = db(rmsOf(mono(L, R), 48000, 90000));
    }
    for (int k = 0; k < 3; ++k) {
        Rig r(1);
        plain(r);
        r.set("model", (float)kTenor);
        r.set("vowel", 0.f);  // relaxed, open tongue posture behind the closure
        r.set("hum", 100.f);
        r.set("humtype", (float)k);
        V::measureWhisper = true;
        float Z[4] = {0, 0, 0, 0};
        r.hook = [&](double t, V& e) {
            if (t < 1.0 || Z[0] > 0.f) return;
            const int i = e.poolIndexOf(48.f);
            if (i < 0) return;
            const Group& g = e.poolVoice(i).g[0];
            branchZeros(g.tract.areas(), g.tract.sections(), g.tract.rate(), Z, 2);
        };
        r.note(0.02, 3.5, 48.f, 0.8f);
        std::vector<float> L, R;
        r.render(3.6, L, R);
        V::measureWhisper = false;
        const auto ps = welch(mono(L, R), 24000, 168000, 2048);
        // smoothed log spectrum (+-1/6 octave)
        std::vector<double> sm(ps.size(), 0.0);
        const double bin = 48000.0 / 2048.0;
        for (size_t i = 2; i < ps.size(); ++i) {
            const double fr = i * bin;
            double acc = 0.0;
            int c = 0;
            for (size_t j = 1; j < ps.size(); ++j) {
                const double fj = j * bin;
                if (fj > fr * 0.89 && fj < fr * 1.12) { acc += ps[j]; ++c; }
            }
            sm[i] = 10.0 * std::log10(acc / std::max(1, c) + 1e-30);
        }
        // murmur: strongest peak 150-500 Hz; antiresonance: the deepest notch (depth below the higher of the two
        // maxima within +-1/2 octave) between 400 and 4800 Hz, on the raw (unsmoothed) spectrum
        std::vector<double> raw(ps.size());
        for (size_t i = 0; i < ps.size(); ++i) raw[i] = 10.0 * std::log10(ps[i] + 1e-30);
        double mur = 0.0, ml = -1e9, an = 0.0, depth = 0.0;
        for (size_t i = 4; i + 1 < sm.size(); ++i) {
            const double fr = i * bin;
            if (fr > 150.0 && fr < 700.0 && sm[i] > ml) { ml = sm[i]; mur = fr; }
            // the lowest antiresonance: first local minimum at least 6 dB below the lower of the maxima within
            // +-1/3 octave on each side
            if (an == 0.0 && fr > 500.0 && fr < 4800.0 && raw[i] <= raw[i - 1] && raw[i] <= raw[i + 1]) {
                double lmax = -1e9, rmax = -1e9;
                for (size_t j = 1; j < raw.size(); ++j) {
                    const double fj = j * bin;
                    if (fj >= fr / 1.26 && fj < fr) lmax = std::max(lmax, raw[j]);
                    if (fj > fr && fj <= fr * 1.26) rmax = std::max(rmax, raw[j]);
                }
                const double dpt = std::min(lmax, rmax) - raw[i];
                if (dpt >= 6.0) { depth = dpt; an = fr; }
            }
        }
        anti[k] = Z[0];
        (void)an;
        // level of the sung hum relative to the open vowel
        Rig r2(1);
        plain(r2);
        r2.set("model", (float)kTenor);
        r2.set("vowel", 0.f);
        r2.set("hum", 100.f);
        r2.set("humtype", (float)k);
        r2.note(0.02, 2.0, 48.f, 0.8f);
        std::vector<float> L2, R2;
        r2.render(2.0, L2, R2);
        const double lvl = db(rmsOf(mono(L2, R2), 48000, 90000)) - open;
        std::printf("  %-2s murmur peak %4.0f Hz (output); antiresonance of the closed oral branch %4.0f Hz (first notch "
                    "seen in the output %4.0f Hz, %.0f dB); level %+.1f dB re open \"a\"\n",
                    nm[k], mur, Z[0], an, depth, lvl);
        if (f) std::fprintf(f, "%s,%.0f,%.0f,%.2f\n", nm[k], mur, Z[0], lvl);
        CHECK(mur > 180.0 && mur < 500.0, "%s murmur at %.0f Hz", nm[k], mur);
    }
    if (f) std::fclose(f);
    CHECK(anti[0] < anti[1] && anti[1] < anti[2], "antiresonances not ordered m < n < ng (%.0f %.0f %.0f)", anti[0], anti[1],
          anti[2]);
}

// ---------------------------------------------------------------------------------------------------------------
/// Legato: second-order pitch transitions with a small overshoot (Saitou et al. 2005).
void testLegato() {
    std::printf("\n== Legato and onset dynamics (pitch of the source, period by period)\n");
    FILE* f = csv("legato.csv", "cas,depassement_cents,temps_90_ms");
    for (int c = 0; c < 2; ++c) {
        Rig r(1);
        plain(r);
        r.set("model", (float)kAlto);
        r.set("mode", 1.f);
        if (c == 1) r.set("scoop", 60.f);
        std::vector<V::PeriodLog> log;
        log.reserve(4000);
        r.eng.periodLog = &log;
        if (c == 0) {
            r.on(0.02, 60.f, 0.8f);
            r.on(1.0, 64.f, 0.8f);  // legato: the first note is still held
            r.off(2.0, 60.f);
            r.off(2.0, 64.f);
        } else {
            r.note(0.02, 1.0, 60.f, 0.8f);
        }
        std::vector<float> L, R;
        r.render(2.0, L, R);
        r.eng.periodLog = nullptr;
        const double fsT = r.eng.fineRate();
        double t = 0.02;
        const double target = c == 0 ? 64.0 : 60.0, from = c == 0 ? 1.0 : 0.02;
        double over = -1e9, t90 = -1.0;
        const double startC = c == 0 ? -400.0 : -60.0 * 0.55;
        for (const auto& pl : log) {
            t += pl.T / fsT;
            if (t < from) continue;
            const double cc = 1200.0 * std::log2(fsT / pl.T / midiToHz((float)target));
            over = std::max(over, cc);
            if (t90 < 0.0 && cc > 0.1 * startC) t90 = t - from;
        }
        std::printf("  %s: overshoot %+.1f cents, 90 %% of the way after %.0f ms\n", c == 0 ? "legato +4 semitones (glide 0.15 s)" :
                    "onset scoop (60 %)", over, 1000.0 * t90);
        if (f) std::fprintf(f, "%s,%.2f,%.1f\n", c == 0 ? "legato_4st" : "attaque", over, 1000.0 * t90);
        CHECK(over > 1.0 && over < 60.0, "overshoot %.1f cents", over);
        CHECK(t90 > 0.02 && t90 < 0.4, "transition time %.0f ms", 1000.0 * t90);
    }
    if (f) std::fclose(f);
}

// ---------------------------------------------------------------------------------------------------------------
void testExpression() {
    std::printf("\n== MPE expression: pressure -> effort, timbre -> vowel\n");
    double lv[2], c2[2];
    for (int k = 0; k < 2; ++k) {
        Rig r(1);
        plain(r);
        r.set("model", (float)kAlto);
        r.set("vowel", 1.f);
        r.on(0.02, 57.f, 0.8f);
        r.expr(0.03, 57.f, k ? 0.9f : 0.2f, k ? 0.9f : 0.1f, 0.f);
        std::vector<float> L, R;
        r.render(1.5, L, R);
        const auto m = mono(L, R);
        lv[k] = db(rmsOf(m, 36000, 72000));
        c2[k] = centroid(m, 36000, 72000, 48000.0);
    }
    std::printf("  pressure 0.2 -> 0.9: %+.1f dB; timbre 0.1 -> 0.9: centroid %.0f -> %.0f Hz\n", lv[1] - lv[0], c2[0], c2[1]);
    CHECK(lv[1] - lv[0] > 4.0, "pressure does not raise the voice (%.1f dB)", lv[1] - lv[0]);
    CHECK(std::fabs(c2[1] - c2[0]) > 100.0, "timbre does not move the vowel");
}

// ---------------------------------------------------------------------------------------------------------------
/// Stability: every voice type, vowel sweep, hums, at 44.1 .. 192 kHz, Eco and High.
void testStability() {
    std::printf("\n== Stability: types x vowel sweeps x hums x host rates x qualities\n");
    int runs = 0;
    float worstPk = 0.f;
    for (double host : {44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0}) {
        for (int q = 0; q <= 1; ++q) {
            for (int type = kSoprano; type <= kChild; ++type) {
                if (gQuick && type != kTenor) continue;
                Rig r(q, host);
                r.set("model", (float)type);
                r.set("singers", type == kAlto ? 6.f : 1.f);
                r.set("style", (float)((type + q) % kNumStyles));
                bool bad = false;
                r.hook = [&](double t, V& e) {
                    const float ph = (float)t;
                    e.setParams(r.P.data());
                    for (int i = 0; i < kPool; ++i) {
                        const NoteVoice& v = e.poolVoice(i);
                        if (!v.active) continue;
                        for (int g = 0; g < v.nGroups; ++g) bad = bad || !v.g[g].tract.finite();
                    }
                    (void)ph;
                };
                for (int k = 0; k <= 24; ++k) r.param(0.1 * k, "vowel", 0.25f * (float)k);
                r.param(1.0, "hum", 60.f);
                r.param(1.4, "hum", 100.f);
                r.param(1.7, "humtype", 1.f);
                r.param(2.0, "humtype", 2.f);
                r.param(2.3, "nasal", 100.f);
                r.param(2.3, "hum", 0.f);
                r.param(2.5, "ring", 100.f);
                const float n = lowNote(type) + 5.f;
                r.note(0.02, 2.6, n, 1.f);
                r.note(0.3, 2.0, n + 7.37f, 0.7f);
                std::vector<float> L, R;
                r.render(3.0, L, R);
                const auto a = pnbtest::stats(L), b = pnbtest::stats(R);
                CHECK(a.finite && b.finite && !bad, "%s q%d %.0f Hz: not finite", kTypeName[type], q, host);
                worstPk = std::max(worstPk, std::max(a.peak, b.peak));
                ++runs;
            }
        }
    }
    std::printf("  %d runs, all finite, largest peak %.2f\n", runs, worstPk);
    CHECK(worstPk < 0.85f, "peak %.2f", worstPk);
}

void testFuzz() {
    std::printf("\n== Fuzz: random parameters, notes, expression, rates\n");
    Rng rng(0xF0221u);
    ParamLayout lay;
    pnbtest::defaultParams(V::addParams, lay, "t1.voices.");
    int runs = gQuick ? 8 : 30;
    float worst = 0.f;
    for (int run = 0; run < runs; ++run) {
        const double hosts[4] = {44100.0, 48000.0, 96000.0, 192000.0};
        Rig r(rng.range(2), hosts[rng.range(4)], rng.next());
        auto randomise = [&](double t) {
            for (int i = 0; i < V::kNumParams; ++i) {
                const ParamDef& d = lay.def(i);
                float v = d.min + (d.max - d.min) * rng.uni();
                if (rng.chance(0.15f)) v = rng.chance(0.5f) ? d.min : d.max;  // extremes
                if (d.type != ParamType::Float) v = std::round(v);
                r.ev.push_back({t, 2, (float)i, v, 0, 0});
            }
        };
        randomise(0.0);
        for (double t = 0.0; t < 3.0; t += 0.05 + 0.3 * rng.uni()) {
            const float n = 24.f + 72.f * rng.uni();
            r.note(t, 0.05 + 1.5 * rng.uni(), rng.chance(0.5f) ? std::round(n) : n, rng.uni());
            if (rng.chance(0.3f)) r.expr(t + 0.01, n, rng.uni(), rng.uni(), 24.f * rng.bi());
            if (rng.chance(0.25f)) randomise(t);
        }
        std::vector<float> L, R;
        r.render(3.5, L, R);
        const auto a = pnbtest::stats(L), b = pnbtest::stats(R);
        CHECK(a.finite && b.finite, "fuzz run %d not finite", run);
        worst = std::max(worst, std::max(a.peak, b.peak));
    }
    std::printf("  %d runs, finite, largest peak %.2f\n", runs, worst);
    CHECK(worst <= 0.81f, "fuzz peak %.2f", worst);
}

// ---------------------------------------------------------------------------------------------------------------
void testClicks() {
    std::printf("\n== Clicks: voice stealing, release, vowel / parameter jumps (energy > 18 kHz per ms re the 90th percentile "
                "of the surrounding 20 ms)\n");
    // 1. stealing: render with and without the stolen note; the difference is the stolen voice's tail
    {
        auto render = [&](bool withOld, std::vector<float>& out) {
            Rig r(1);
            r.set("model", (float)kAlto);
            r.set("voices", 1.f);
            r.set("life", 0.f);
            r.set("breath", 0.f);  // no aspiration noise: the click detector is most sensitive
            if (withOld) r.on(0.02, 60.f, 1.f);
            r.on(0.6, 65.f, 0.8f);
            std::vector<float> L, R;
            r.render(1.2, L, R);
            out = mono(L, R);
        };
        std::vector<float> a, b;
        render(true, a);
        render(false, b);
        std::vector<float> d(a.size());
        for (size_t i = 0; i < a.size(); ++i) d[i] = a[i] - b[i];
        const double ci = clickIndexDb(d, 0.5, 0.9, 18000.f);
        std::vector<float> cut = d;
        for (size_t i = (size_t)(0.6 * 48000) + 7; i < cut.size(); ++i) cut[i] = 0.f;
        const double cc = clickIndexDb(cut, 0.5, 0.9, 18000.f);
        std::printf("  stolen voice tail: click index %.1f dB (the same tail cut dead: %.1f dB)\n", ci, cc);
        CHECK(ci < 5.0, "steal click %.1f dB", ci);
        CHECK(cc > 7.0, "click detector control %.1f dB", cc);
    }
    struct C { const char* name; std::function<void(Rig&)> f; };
    const std::vector<C> cases = {
        {"release", [](Rig& r) { r.set("release", 0.05f); r.note(0.02, 0.8, 57.f, 1.f); }},
        {"vowel jumps", [](Rig& r) { r.on(0.02, 57.f, 1.f); for (int k = 1; k < 8; ++k) r.param(0.25 * k, "vowel", (float)((k * 7) % 6)); }},
        {"hum on / off", [](Rig& r) { r.on(0.02, 50.f, 1.f); r.param(0.5, "hum", 100.f); r.param(1.0, "hum", 0.f); r.param(1.4, "humtype", 2.f); r.param(1.5, "hum", 100.f); }},
        {"style / model", [](Rig& r) { r.on(0.02, 57.f, 1.f); r.param(0.5, "style", 1.f); r.param(0.8, "style", 3.f); r.param(1.1, "model", 4.f); r.param(1.4, "style", 4.f); }},
        {"singers 1 -> 12", [](Rig& r) { r.on(0.02, 57.f, 1.f); r.param(0.5, "singers", 12.f); r.on(0.8, 60.f, 0.9f); r.param(1.2, "singers", 1.f); }},
        {"size / ring / nasal", [](Rig& r) { r.on(0.02, 52.f, 1.f); r.param(0.5, "ring", 100.f); r.param(0.8, "nasal", 100.f); r.param(1.1, "size", 115.f); r.param(1.3, "effort", 100.f); r.param(1.5, "breath", 100.f); }},
        {"legato glides", [](Rig& r) { r.set("mode", 1.f); r.on(0.02, 57.f, 1.f); r.on(0.5, 64.f, 1.f); r.off(0.9, 64.f); r.on(1.2, 52.f, 1.f); }},
        {"poly -> legato held", [](Rig& r) { r.on(0.02, 57.f, 1.f); r.on(0.03, 60.f, 1.f); r.on(0.04, 64.f, 1.f); r.param(0.5, "mode", 1.f); r.on(0.7, 67.f, 1.f); r.off(1.0, 57.f); r.off(1.0, 60.f); r.off(1.0, 64.f); r.off(1.0, 67.f); }},
        {"onsets M N L H", [](Rig& r) { for (int k = 0; k < 4; ++k) { r.param(0.4 * k, "onset", (float)(k + 1)); r.note(0.4 * k + 0.01, 0.3, 57.f, 1.f); } }},
        {"overtone motion", [](Rig& r) { r.set("model", 4.f); r.set("style", 3.f); r.set("otmotion", 100.f); r.note(0.02, 1.8, 43.f, 1.f); }},
    };
    for (const C& c : cases) {
        Rig r(1);
        r.set("model", (float)kAlto);
        r.set("breath", 0.f);
        c.f(r);
        std::vector<float> L, R;
        r.render(2.0, L, R);
        const double ci = clickIndexDb(mono(L, R), 0.1, 0.9, 18000.f);
        std::printf("  %-22s click index %.1f dB\n", c.name, ci);
        if (!std::strcmp(c.name, "poly -> legato held")) {
            std::vector<float> L2, R2;
            r.render(3.0, L2, R2);  // 3 s later every voice has been released and has died away
            CHECK(r.eng.activeVoices() == 0, "%d voices stuck after switching to legato", r.eng.activeVoices());
        }
        CHECK(ci < 5.0, "%s: click %.1f dB", c.name, ci);
    }
}

// ---------------------------------------------------------------------------------------------------------------
void testAllocations() {
    std::printf("\n== Real time: no allocation in setParams / noteOn / noteOff / process\n");
    Rig r(1);
    r.set("singers", 12.f);
    r.set("style", (float)kOvertoneStyle);
    r.set("hum", 50.f);
    for (int k = 0; k < 20; ++k) r.note(0.05 * k, 0.4, 45.f + (float)((k * 5) % 24) + 0.3f, 0.8f);
    r.param(0.5, "style", 0.f);
    r.param(0.6, "mode", 1.f);
    for (int k = 0; k < 6; ++k) r.note(1.0 + 0.1 * k, 0.3, 55.f + k, 0.8f);
    r.expr(1.05, 55.f, 0.8f, 0.2f, 1.f);
    // count only while the engine runs: the rig's own buffers are allocated before
    std::vector<float> L, R;
    L.reserve(48000 * 3);
    R.reserve(48000 * 3);
    r.hook = [&](double, V&) { gCountAllocs = true; };
    gAllocs = 0;
    r.render(2.0, L, R);
    gCountAllocs = false;
    std::printf("  %ld allocations during 2 s of choir, overtone, hum, legato, stealing, expression\n", gAllocs.load());
    CHECK(gAllocs.load() == 0, "%ld allocations on the audio thread", gAllocs.load());
}

// ---------------------------------------------------------------------------------------------------------------
void testCpu() {
    std::printf("\n== CPU at 48 kHz host (thread CPU time, best of 3)\n");
    FILE* f = csv("cpu.csv", "cas,qualite,pourcent_coeur");
    struct Case { const char* name; int quality, singers, notes; int model; float hum; int style; };
    const std::vector<Case> cases = {
        {"8 solo voices", 1, 1, 8, kAuto, 0.f, kChoral},
        {"8 solo voices, hum (nasal tract)", 1, 1, 8, kAuto, 100.f, kChoral},
        {"12 singers x 4-note chord", 1, 12, 4, kAuto, 0.f, kChoral},
        {"16 singers x 4-note chord", 1, 16, 4, kAuto, 0.f, kChoral},
        {"8 solo voices", 0, 1, 8, kAuto, 0.f, kChoral},
        {"12 singers x 4-note chord", 0, 12, 4, kAuto, 0.f, kChoral},
        {"16 singers x 8 notes (worst case)", 1, 16, 8, kAuto, 0.f, kChoral},
        {"overtone drone", 1, 1, 1, kBass, 0.f, kOvertoneStyle},
    };
    for (const Case& c : cases) {
        double pct = 1e9;
        for (int run = 0; run < (gQuick ? 1 : 3); ++run) {
            Rig r(c.quality);
            r.set("singers", (float)c.singers);
            r.set("model", (float)c.model);
            r.set("hum", c.hum);
            r.set("style", (float)c.style);
            r.set("voices", 8.f);
            const float notes[8] = {45.f, 52.f, 57.f, 60.f, 64.f, 67.f, 69.f, 72.f};
            const double secs = gQuick ? 2.0 : 4.0;
            for (int k = 0; k < c.notes; ++k) r.note(0.01 * k, secs, c.notes == 4 ? notes[2 * k] : notes[k], 0.8f);
            std::vector<float> L, R;
            const double t0 = cpuSeconds();
            r.render(secs, L, R);
            pct = std::min(pct, 100.0 * (cpuSeconds() - t0) / secs);
        }
        std::printf("  %-36s %s: %5.2f %% of a core\n", c.name, c.quality ? "High" : "Eco ", pct);
        if (f) std::fprintf(f, "\"%s\",%s,%.3f\n", c.name, c.quality ? "haute" : "eco", pct);
        if (c.quality == 1 && c.singers == 1 && c.notes == 8 && c.hum == 0.f) CHECK(pct <= 5.0, "8 solo voices: %.2f %%", pct);
        if (c.quality == 1 && c.singers == 12) CHECK(pct <= 10.0, "12-singer chord: %.2f %%", pct);
    }
    if (f) std::fclose(f);
}

// ===============================================================================================================
// Renders
struct Phrase {
    std::vector<std::vector<float>> chords;  // notes per step
    std::vector<double> dur;
};
/// Adds a reverb send (the global Clouds reverb as a stand-in for the voice reverb vfx.*, built in parallel).
void addRoom(std::vector<float>& L, std::vector<float>& R, float mix, float time, float predelayMs) {
    if (mix <= 0.f) return;
    CloudsReverb rv;
    ParamLayout lay;
    ParamBuilder b(lay, "fx.rev.", "FX", "R");
    CloudsReverb::addParams(b);
    std::vector<float> p;
    for (int i = 0; i < lay.size(); ++i) p.push_back(lay.def(i).def);
    p[CloudsReverb::kTime] = time;
    p[CloudsReverb::kPreDelay] = predelayMs;
    p[CloudsReverb::kDamping] = 55.f;
    rv.prepare(48000.0, 256);
    rv.setParams(p.data());
    std::vector<float> wl(L), wr(R);
    for (size_t s = 0; s < L.size(); s += 256) {
        const int n = (int)std::min<size_t>(256, L.size() - s);
        rv.process(&wl[s], &wr[s], n);
    }
    for (size_t i = 0; i < L.size(); ++i) {
        L[i] = L[i] * (1.f - 0.5f * mix) + wl[i] * mix;
        R[i] = R[i] * (1.f - 0.5f * mix) + wr[i] * mix;
    }
}
float presetValue(const Preset& p, const char* id, float def) {
    for (const auto& v : p.values)
        if (!std::strcmp(v.id, id)) return v.value;
    return def;
}

void renders() {
    std::printf("\n== Renders (renders/voices_*.wav)\n");
    // phrases in D minor / modal, Pärt-like: slow chords, and a melody
    const std::vector<std::vector<float>> chordsLow = {{50, 57, 62, 65}, {48, 55, 60, 64}, {46, 53, 62, 65}, {45, 52, 61, 64},
                                                       {50, 57, 62, 65}};
    const std::vector<std::vector<float>> melody = {{62}, {64}, {65}, {64}, {62}, {60}, {62}, {57}, {62}};
    const std::vector<double> mdur = {1.4, 0.7, 1.4, 0.7, 2.1, 1.4, 1.4, 1.4, 3.5};
    const auto& pr = V::presets();
    for (size_t i = 0; i < pr.size(); ++i) {
        const Preset& p = pr[i];
        Rig r(1, 48000.0, 0x50454E4Fu + 977u * 5u + 131u * 3u);
        r.preset(p);
        const bool mono1 = presetValue(p, "mode", 0.f) > 0.5f;
        const bool solo = presetValue(p, "singers", 1.f) <= 1.f;
        const int model = (int)presetValue(p, "model", 0.f);
        const int style = (int)presetValue(p, "style", 0.f);
        const float shift = model == kBass ? -12.f : (model == kChild || model == kSoprano ? 12.f : (model == kTenor ? -5.f : 0.f));
        double t = 0.3, total;
        if (style == kOvertoneStyle) {
            const float root = model == kBass ? 45.f : 50.f;  // khöömei drones: about 110 .. 150 Hz
            r.note(t, 8.0, root, 0.8f);
            r.note(9.0, 8.0, root + 5.f, 0.8f);
            total = 19.0;
        } else if (mono1 || (solo && model != kAuto)) {
            for (size_t s = 0; s < melody.size(); ++s) {
                const double d = mdur[s] * 1.15;
                r.note(t, d * (mono1 ? 1.02 : 0.92), melody[s][0] + shift, 0.68f + 0.06f * (float)(s % 3));
                t += d;
            }
            total = t + 3.0;
        } else {
            for (const auto& c : chordsLow) {
                for (size_t j = 0; j < c.size(); ++j) r.note(t + 0.02 * (double)j, 3.6, c[j] + (model == kAuto ? 0.f : shift), 0.7f);
                t += 3.8;
            }
            total = t + 3.5;
        }
        std::vector<float> L, R;
        r.render(total, L, R);
        const float mix = presetValue(p, "vfx.rvmix", 0.f) * 0.01f;
        const float decay = presetValue(p, "vfx.rvdecay", 2.5f);
        addRoom(L, R, presetValue(p, "vfx.reverb", 0.f) > 0.f ? std::min(0.6f, mix * 1.3f) : 0.f,
                clampf(40.f + 10.f * decay, 40.f, 95.f), presetValue(p, "vfx.rvpredelay", 12.f));
        // ASCII file name: spaces -> '_', lower case, UTF-8 accented letters -> their base letter
        std::string nm;
        for (size_t c = 0; p.name[c]; ++c) {
            const unsigned char ch = (unsigned char)p.name[c];
            if (ch == 0xC3 && p.name[c + 1]) {
                const unsigned char nx = (unsigned char)p.name[++c];
                nm += nx >= 0xA0 && nx <= 0xA6 ? 'a' : (nx >= 0xA8 && nx <= 0xAB ? 'e' : (nx >= 0xB2 && nx <= 0xB6 ? 'o' : (nx >= 0xB9 && nx <= 0xBC ? 'u' : 'x')));
            } else {
                nm += ch == ' ' ? '_' : (char)std::tolower(ch);
            }
        }
        char buf[64];
        std::snprintf(buf, sizeof buf, "voices_%02zu_%s.wav", i + 1, nm.c_str());
        save(buf, L, R);
    }
    // ---- demonstrations (dry)
    {  // vowels A E I O U Ou per voice type
        for (int type = kSoprano; type <= kChild; ++type) {
            Rig r(1);
            r.set("model", (float)type);
            r.set("vibrato", 20.f);
            const float n = lowNote(type) + 7.f;
            const float order[6] = {0.f, 5.f, 4.f, 1.f, 3.f, 2.f};  // a e i o u ou
            for (int k = 0; k < 6; ++k) r.note(0.2 + 1.6 * k, 1.4, n, 0.75f), r.param(0.15 + 1.6 * k, "vowel", order[k]);
            std::vector<float> L, R;
            r.render(10.0, L, R);
            save(std::string("voices_demo_voyelles_") + kTypeName[type] + ".wav", L, R);
        }
    }
    {  // the same melody: solo, 4, 16 singers
        for (int S : {1, 4, 16}) {
            Rig r(1);
            r.set("model", (float)kAlto);
            r.set("singers", (float)S);
            r.set("vowel", 1.6f);
            double t = 0.2;
            for (size_t s = 0; s < melody.size(); ++s) {
                r.note(t, mdur[s] * 0.95, melody[s][0], 0.75f);
                t += mdur[s];
            }
            std::vector<float> L, R;
            r.render(t + 2.0, L, R);
            addRoom(L, R, 0.3f, 70.f, 20.f);
            char buf[64];
            std::snprintf(buf, sizeof buf, "voices_demo_solo_choeur_%02d.wav", S);
            save(buf, L, R);
        }
    }
    {  // the same note eight times (Life 50 %): eight different notes of one singer
        Rig r(1);
        r.set("model", (float)kAlto);
        r.set("vowel", 0.5f);
        for (int k = 0; k < 8; ++k) r.note(0.2 + 1.2 * k, 1.0, 62.f, 0.78f);
        std::vector<float> L, R;
        r.render(10.5, L, R);
        save("voices_demo_note_repetee.wav", L, R);
    }
    {  // overtone singing: harmonic sweep then a wandering melody
        Rig r(1);
        r.set("model", (float)kBass);
        r.set("style", (float)kOvertoneStyle);
        r.set("vibrato", 0.f);
        r.set("otmotion", 0.f);
        for (int k = 0; k <= 10; ++k) r.param(0.5 + 0.7 * k, "overtone", (float)(6 + (k < 6 ? k : 10 - k + 1)));
        r.param(8.5, "otmotion", 70.f);
        r.note(0.2, 16.0, 43.f, 0.85f);
        std::vector<float> L, R;
        r.render(17.0, L, R);
        addRoom(L, R, 0.25f, 75.f, 15.f);
        save("voices_demo_diphonique.wav", L, R);
    }
    {  // hum: mm, n, ng then opening to "a"
        Rig r(1);
        r.set("model", (float)kBass);
        r.set("singers", 6.f);
        r.set("hum", 100.f);
        r.set("vowel", 2.f);
        r.param(3.0, "humtype", 1.f);
        r.param(6.0, "humtype", 2.f);
        r.param(9.0, "hum", 0.f);
        r.param(9.0, "vowel", 0.f);
        r.note(0.2, 11.5, 43.f, 0.8f);
        r.note(0.25, 11.5, 50.f, 0.75f);
        std::vector<float> L, R;
        r.render(13.0, L, R);
        save("voices_demo_bouche_fermee.wav", L, R);
    }
    {  // singing styles on the same phrase: Choral, Classical, Intimate, Breath
        for (int st : {(int)kChoral, (int)kClassical, (int)kIntimate, (int)kBreathStyle}) {
            Rig r(1);
            r.set("model", (float)kTenor);
            r.set("style", (float)st);
            r.set("vibrato", st == kClassical ? 55.f : 20.f);
            double t = 0.2;
            for (size_t s = 0; s < melody.size(); ++s) {
                r.note(t, mdur[s] * 0.95, melody[s][0] - 12.f, 0.75f);
                t += mdur[s];
            }
            std::vector<float> L, R;
            r.render(t + 2.0, L, R);
            const char* nm[5] = {"choral", "classique", "intime", "", "souffle"};
            save(std::string("voices_demo_style_") + nm[st] + ".wav", L, R);
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    pnb::ScopedNoDenormals nd;
    const struct { const char* n; void (*f)(); } tests[] = {
        {"params", testParams}, {"glottis", testGlottis}, {"tract", testTract}, {"formants", testFormants},
        {"pitch", testPitch}, {"jitter", testJitter}, {"loudness", testLoudness}, {"organic", testOrganic},
        {"choir", testChoir}, {"overtone", testOvertone}, {"ring", testRing}, {"timbre", testTimbre}, {"hum", testHum}, {"legato", testLegato},
        {"expression", testExpression}, {"stability", testStability}, {"fuzz", testFuzz}, {"clicks", testClicks},
        {"alloc", testAllocations}, {"cpu", testCpu}, {"renders", renders}};
    if (argc > 2 && std::strcmp(argv[1], "only") == 0) {
        for (int a = 2; a < argc; ++a)
            for (const auto& t : tests)
                if (!std::strcmp(argv[a], t.n)) t.f();
        std::printf("\n%s (%d failure%s)\n", gFail ? "FAILED" : "ALL PASSED", gFail, gFail == 1 ? "" : "s");
        return gFail ? 1 : 0;
    }
    if (argc > 1 && std::strcmp(argv[1], "quick") == 0) gQuick = true;
    for (const auto& t : tests) {
        if (gQuick && !std::strcmp(t.n, "renders")) continue;
        t.f();
    }
    std::printf("\n%s (%d failure%s)\n", gFail ? "FAILED" : "ALL PASSED", gFail, gFail == 1 ? "" : "s");
    return gFail ? 1 : 0;
}
