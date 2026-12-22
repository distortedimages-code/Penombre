// Penombre — tests, measurements and renders of the "Strings" engine (docs/strings/README.md).
//   build/tools/penombre_test_strings [quick] [only <test> ...]      (run from the repository root)
// Tests: calibrate pitch helmholtz schelleng bowchange body loudness organic section clicks fuzz cpu alloc renders
// Writes the measurement tables docs/strings/*.csv and the renders build/strings_wav/*.wav (the MP3s are made by
// tests/engines/strings/make_mp3.py, the figures by tests/engines/strings/plot_strings.py).
#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <new>
#include <set>

#include "StringsRig.h"

// ---- allocation counter (the audio thread must not allocate)
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif
static std::atomic<long> gAllocs{0};
static std::atomic<bool> gCount{false};
void* operator new(std::size_t n) {
    if (gCount.load(std::memory_order_relaxed)) gAllocs.fetch_add(1, std::memory_order_relaxed);
    void* p = std::malloc(n ? n : 1);
    if (!p) throw std::bad_alloc();
    return p;
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

namespace {

using namespace srig;
using namespace pnb::strings;

const std::string kWav = "build/strings_wav/";  // large: kept out of the repository (MP3s: make_mp3.py)
const std::string kDoc = "docs/strings/";
int gFail = 0;
bool gQuick = false;
std::set<std::string> gOnly;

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
bool want(const char* t) { return gOnly.empty() || gOnly.count(t); }
void save(const std::string& name, const std::vector<float>& L, const std::vector<float>& R) {
    pnbtest::writeWav(kWav + name, L, R, 48000);
    const float pk = peakOf(L, R);
    std::printf("  %-34s peak %6.1f dBFS\n", name.c_str(), db(pk));
    CHECK(pnbtest::stats(L).finite && pnbtest::stats(R).finite, "%s not finite", name.c_str());
    CHECK(pk < 0.95f, "%s clips (%.2f)", name.c_str(), pk);
}
const char* kModelNames[kNumModels] = {"violin", "viola", "cello", "bass", "viol", "harp", "nylon", "steel"};

/// A clean single note on a fresh engine: Life 0, new instrument (wear 0), no vibrato, no sympathetic strings.
void plain(Rig& r, int model, int art = 0) {
    r.set("model", (float)model);
    r.set("articulation", (float)art);
    r.set("life", 0);
    r.set("wear", 0);
    r.set("vibdepth", 0);
    r.set("sympathy", 0);
}

// ===========================================================================
// calibrate: peak of a single note at velocity 0.8 across the range -> correction table (dB) for Models.cpp
void testCalibrate() {
    std::printf("[calibrate] register tables (add to kCalBow / kCalPluck in Models.cpp)\n");
    for (int pass = 0; pass < 2; ++pass) {
        const bool pl = pass == 1;
        std::printf("  %s\n", pl ? "kCalPluck" : "kCalBow");
        for (int m = 0; m < kNumModels; ++m) {
            const ModelData& md = modelData(m);
            if (!pl && md.plucked) { std::printf("    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},  // %s\n", md.name); continue; }
            std::printf("    {");
            for (int k = 0; k < kCalPoints; ++k) {
                float note = md.lo + 6.f * (float)k;
                note = std::min(note, md.hi);
                Rig r;
                plain(r, m, pl && !md.plucked ? 2 : 0);
                r.set("ring", 100);
                r.note(0.05, 1.6, note, 0.8f);
                std::vector<float> L, R;
                r.render(2.0, L, R);
                const double pk = db(peakOf(L, R));
                const double cur = registerGainDb(m, note, pl || md.plucked);
                std::printf("%s%.1f", k ? ", " : "", cur + (-15.0 - pk));
            }
            std::printf("},  // %s\n", md.name);
        }
    }
}

// ===========================================================================
// pitch: steady-state pitch vs the engine's target across the range, and fractional (microtonal) notes
void testPitch() {
    std::printf("[pitch] steady-state intonation (cents from the target), Life 0\n");
    FILE* f = csv("pitch.csv", "model,note,target_hz,measured_hz,cents,plucked");
    double worstBow = 0, worstPl = 0, sumAbs = 0;
    int n = 0;
    for (int m = 0; m < kNumModels; ++m) {
        const ModelData& md = modelData(m);
        for (int pass = 0; pass < 2; ++pass) {
            const bool pizz = pass == 1;
            if (md.plucked && pizz) continue;
            const bool plucked = md.plucked || pizz;
            const float step = gQuick ? 9.f : 4.5f;
            for (float note = md.lo + 0.37f; note <= md.hi; note += step) {
                Rig r;
                plain(r, m, pizz ? 2 : 0);
                r.set("ring", 100);
                r.note(0.05, 2.0, note, 0.8f);
                float tgt = 0;
                r.hook = [&](double, Strings& e) { if (e.slotOn(0)) tgt = e.slotTargetHz(0); };
                std::vector<float> L, R;
                r.render(plucked ? 1.2 : 2.0, L, R);
                const auto mo = mono(L, R);
                const size_t a = (size_t)((plucked ? 0.25 : 1.0) * 48000);
                const double fm = pitchOf(mo, a, plucked ? 32768 : 40000, tgt, 48000, 40, plucked ? 3 : 6);
                const double c = 1200.0 * std::log2(fm / tgt);
                if (f) std::fprintf(f, "%s,%.2f,%.3f,%.3f,%.3f,%d\n", kModelNames[m], note, tgt, fm, c, plucked ? 1 : 0);
                if (plucked) worstPl = std::max(worstPl, std::fabs(c));
                else worstBow = std::max(worstBow, std::fabs(c));
                sumAbs += std::fabs(c);
                ++n;
            }
        }
    }
    if (f) std::fclose(f);
    std::printf("  bowed: worst %.2f ct; plucked: worst %.2f ct; mean |error| %.2f ct over %d notes\n", worstBow, worstPl,
                sumAbs / std::max(1, n), n);
    CHECK(worstBow < 2.5, "bowed intonation %.2f ct", worstBow);
    CHECK(worstPl < 2.5, "plucked intonation %.2f ct", worstPl);
}

// ===========================================================================
// helmholtz: regime (slips per period) and time to Helmholtz motion, every bowed model x range x velocity
void testHelmholtz() {
    std::printf("[helmholtz] Helmholtz motion at default settings (1 slip per period), time to establish it\n");
    FILE* f = csv("helmholtz.csv", "model,note,velocity,slips_per_period,attack_ms,cents");
    int total = 0, ok = 0;
    double sumT = 0;
    int nT = 0;
    for (int m = 0; m <= kViol; ++m) {
        const ModelData& md = modelData(m);
        int mOk = 0, mN = 0;
        double mT = 0;
        for (float vel : {0.2f, 0.5f, 0.8f, 1.0f}) {
            if (gQuick && (vel == 0.2f || vel == 1.0f)) continue;
            for (float note = md.lo + (md.lo < 28.f ? 2.f : 0.f); note <= md.hi; note += 5.f) {
                Rig r;
                plain(r, m);
                r.note(0.05, 1.6, note, vel);
                unsigned s0 = 0, s1 = 0;
                float tgt = 0;
                double tH = -1;
                r.hook = [&](double t, Strings& e) {
                    if (!e.slotOn(0)) return;
                    tgt = e.slotTargetHz(0);
                    if (tH < 0 && e.slotBow(0).slipPeriod(8, 48000.f / tgt) > 0.f) tH = t - 0.05 - 7.0 / tgt;
                    if (std::fabs(t - 1.0) < 0.5 / 1500.0) s0 = e.slotBow(0).slips();
                    if (std::fabs(t - 1.5) < 0.5 / 1500.0) s1 = e.slotBow(0).slips();
                };
                std::vector<float> L, R;
                r.render(1.6, L, R);
                const double spp = (s1 - s0) / (0.5 * tgt);
                const auto mo = mono(L, R);
                const double fm = pitchOf(mo, 48000, 24000, tgt, 48000, 40);
                const double c = 1200.0 * std::log2(fm / tgt);
                const bool good = spp > 0.9 && spp < 1.12;
                if (f) std::fprintf(f, "%s,%.0f,%.1f,%.3f,%.0f,%.2f\n", kModelNames[m], note, vel, spp, 1000 * tH, c);
                ++total; ++mN;
                if (good) { ++ok; ++mOk; }
                if (tH > 0) { sumT += tH; mT += tH; ++nT; }
            }
        }
        std::printf("  %-12s Helmholtz %d / %d   mean attack %.0f ms\n", md.name, mOk, mN, 1000 * mT / std::max(1, mOk));
    }
    if (f) std::fclose(f);
    std::printf("  all: %d / %d notes in Helmholtz motion (%.0f %%), mean time to Helmholtz %.0f ms\n", ok, total,
                100.0 * ok / std::max(1, total), 1000 * sumT / std::max(1, nT));
    CHECK(ok >= (int)(0.93 * total), "too many notes out of Helmholtz motion (%d / %d)", ok, total);
}

// ===========================================================================
// schelleng: Pressure x Bow position -> regime and brightness (cello D3, violin A4)
void testSchelleng() {
    std::printf("[schelleng] regimes vs Pressure (force) and Bow position (contact point)\n");
    FILE* f = csv("schelleng.csv", "model,note,position,pressure,beta,phi,slips_per_period,centroid_hz");
    const float pr[] = {0, 15, 30, 50, 70, 85, 100};
    for (int m : {2, 0}) {
        const float note = m == 2 ? 50.f : 69.f;
        std::printf("  %s %.0f: cols Pressure 0..100 %%, cell = slips per period / centroid Hz\n", modelData(m).name, note);
        for (float pos : {0.f, 25.f, 50.f, 75.f, 100.f}) {
            std::printf("   pos %3.0f:", pos);
            for (float p : pr) {
                if (gQuick && (p == 15 || p == 85)) continue;
                Rig r;
                plain(r, m);
                r.set("position", pos);
                r.set("pressure", p);
                r.note(0.02, 2.6, note, 0.7f);
                unsigned s0 = 0, s1 = 0;
                float tgt = 0, beta = 0, phi = 0;
                r.hook = [&](double t, Strings& e) {
                    if (!e.slotOn(0)) return;
                    tgt = e.slotTargetHz(0);
                    beta = e.slotBeta(0);
                    if (std::fabs(t - 2.0) < 0.5 / 1500.0) { s0 = e.slotBow(0).slips(); phi = e.slotPhi(0); }
                    if (std::fabs(t - 2.5) < 0.5 / 1500.0) s1 = e.slotBow(0).slips();
                };
                std::vector<float> L, R;
                r.render(2.6, L, R);
                const double spp = (s1 - s0) / (0.5 * tgt);
                const double c = centroid(mono(L, R), 2 * 48000, 16384, 48000);
                if (f) std::fprintf(f, "%s,%.0f,%.0f,%.0f,%.4f,%.3f,%.3f,%.0f\n", kModelNames[m], note, pos, p, beta, phi, spp, c);
                std::printf(" %4.2f/%4.0f", spp, c);
            }
            std::printf("\n");
        }
    }
    if (f) std::fclose(f);
}

// ===========================================================================
// bowchange: time for the Helmholtz motion to come back after each automatic bow change on long notes
void testBowChange() {
    std::printf("[bowchange] recovery of the Helmholtz motion after the bow changes of long notes\n");
    FILE* f = csv("bowchange.csv", "model,changes,mean_ms,max_ms");
    for (int m = 0; m <= kViol; ++m) {
        double total = 0, worst = 0;
        int count = 0;
        const ModelData& md = modelData(m);
        for (float note : {md.lo + 2.f, md.lo + 9.f, md.lo + 16.f, md.lo + 24.f}) {
            for (float vel : {0.4f, 0.8f}) {
                Rig r;
                plain(r, m);
                r.set("bowspeed", 85);
                r.note(0.05, gQuick ? 5.0 : 9.0, note, vel);
                unsigned last = 0;
                double lt = 0, tChange = -1;
                int lastDir = 0, good = 0;
                r.hook = [&](double t, Strings& e) {
                    if (!e.slotOn(0)) return;
                    const double win = std::max(0.01, 4.0 / e.slotTargetHz(0));
                    if (t - lt < win) return;
                    const unsigned s = e.slotBow(0).slips();
                    const double spp = (s - last) / ((t - lt) * e.slotTargetHz(0));
                    last = s;
                    lt = t;
                    const int dir = e.slotBow(0).vb() > 0 ? 1 : -1;
                    if (lastDir != 0 && dir != lastDir && t > 0.5) { tChange = t; good = 0; }
                    lastDir = dir;
                    if (tChange > 0) {
                        if (spp > 0.8 && spp < 1.25) ++good; else good = 0;
                        if (good >= 2) {
                            const double d = t - 2.0 * win - tChange;
                            total += d; worst = std::max(worst, d); ++count; tChange = -1;
                        }
                    }
                };
                std::vector<float> L, R;
                r.render(gQuick ? 5.0 : 9.0, L, R);
            }
        }
        std::printf("  %-12s %2d bow changes, recovery mean %3.0f ms, worst %3.0f ms\n", md.name, count,
                    1000 * total / std::max(1, count), 1000 * worst);
        if (f) std::fprintf(f, "%s,%d,%.1f,%.1f\n", kModelNames[m], count, 1000 * total / std::max(1, count), 1000 * worst);
        CHECK(count > 0 && total / std::max(1, count) < 0.25, "%s bow changes slow to recover", md.name);
    }
    if (f) std::fclose(f);
}

// ===========================================================================
// body: signature modes vs published values, and the response of each body (impulse -> spectrum, both sides)
void testBody() {
    std::printf("[body] signature modes (this instrument's seed) vs published, responses -> docs/strings/body_*.csv\n");
    struct Ref { int model; const char* mode; int index; float published; const char* source; };
    const Ref refs[] = {
        {0, "A0", 2, 274.f, "Bissinger 2008"}, {0, "CBR", 4, 405.f, "Bissinger 2008"}, {0, "B1-", 1, 472.f, "Bissinger 2008"},
        {0, "B1+", 0, 541.f, "Bissinger 2008"}, {0, "A1", 5, 460.f, "Bissinger 2008"},
        {1, "A0", 2, 230.f, "Woodhouse 2014 (scaled)"}, {1, "B1+", 0, 455.f, "Woodhouse 2014 (scaled)"},
        {2, "A0", 2, 102.f, "Bynum & Rossing 1997"}, {2, "B1-", 1, 172.f, "Bynum & Rossing 1997"},
        {2, "B1+", 0, 208.f, "Bynum & Rossing 1997"},
        {3, "A0", 2, 58.f, "Askenfelt 1982"}, {3, "main wood", 1, 98.f, "Askenfelt 1982"},
        {6, "(1,1)1", 1, 97.f, "Torres / flamenco mobility"}, {6, "(1,1)2", 0, 199.f, "Torres / flamenco mobility"},
        {6, "(1,1)3", 2, 407.f, "flamenco mobility"},
        {7, "A0", 1, 105.f, "Rossing"}, {7, "T(1,1)", 0, 190.f, "Rossing"},
    };
    FILE* f = csv("body_modes.csv", "model,mode,published_hz,model_hz,cents,source");
    for (const Ref& x : refs) {
        Rig r;
        r.set("model", (float)x.model);
        const float hz = r.eng.playerBody(0).modeFreq(x.index);
        const double c = 1200.0 * std::log2(hz / x.published);
        std::printf("  %-12s %-9s published %6.0f Hz  model %6.1f Hz  (%+5.0f ct, %s)\n", modelData(x.model).name, x.mode,
                    x.published, hz, c, x.source);
        if (f) std::fprintf(f, "%s,\"%s\",%.1f,%.2f,%.1f,\"%s\"\n", kModelNames[x.model], x.mode, x.published, hz, c, x.source);
        CHECK(std::fabs(c) < 120.0, "%s %s too far from the published value", modelData(x.model).name, x.mode);
    }
    if (f) std::fclose(f);
    // responses: an impulse through each soloist body, 48 kHz
    for (int m = 0; m < kNumModels; ++m) {
        Body b;
        b.prepare(48000.f, 32);
        b.design(bodySpec(m), 0x1234u + (uint32_t)m, 1.f, 0.8f, 0.3f, false);
        const int N = 1 << 14;
        std::vector<float> L((size_t)N), R((size_t)N), in(32, 0.f);
        for (int i = 0; i < N; i += 32) {
            std::fill(in.begin(), in.end(), 0.f);
            if (i == 0) in[0] = 1.f;
            b.process(in.data(), &L[(size_t)i], &R[(size_t)i], 32);
        }
        const auto SL = spectrum(L, 0, N, false), SR = spectrum(R, 0, N, false);
        FILE* g = csv((std::string("body_") + kModelNames[m] + ".csv").c_str(), "hz,left_db,right_db");
        for (size_t k = 1; k < SL.size(); k += 2) {
            const double hz = (double)k * 48000.0 / N;
            if (hz > 12000) break;
            if (g) std::fprintf(g, "%.2f,%.2f,%.2f\n", hz, db(SL[k]), db(SR[k]));
        }
        if (g) std::fclose(g);
    }
}

// ===========================================================================
// loudness: single notes at velocity 0.8 across the range (-15 dBFS target), section chords (no clipping)
void testLoudness() {
    std::printf("[loudness] single note, velocity 0.8 (target about -15 dBFS peak)\n");
    FILE* f = csv("loudness.csv", "model,articulation,note,peak_dbfs");
    for (int m = 0; m < kNumModels; ++m) {
        const ModelData& md = modelData(m);
        for (int pass = 0; pass < 2; ++pass) {
            const int art = pass == 0 ? 0 : 2;
            if (md.plucked && pass == 1) continue;
            double lo = 0, hi = -200;
            for (float note = md.lo + 3.f; note <= md.hi; note += gQuick ? 12.f : 6.f) {
                Rig r;
                r.set("model", (float)m);
                r.set("articulation", (float)art);
                r.note(0.05, 1.6, note, 0.8f);
                std::vector<float> L, R;
                r.render(2.0, L, R);
                const double pk = db(peakOf(L, R));
                lo = std::min(lo, pk);
                hi = std::max(hi, pk);
                if (f) std::fprintf(f, "%s,%d,%.0f,%.2f\n", kModelNames[m], art, note, pk);
            }
            std::printf("  %-12s %-9s peaks %6.1f .. %6.1f dBFS\n", md.name, art == 0 ? (md.plucked ? "pluck" : "arco") : "pizz", lo, hi);
            CHECK(lo > -22.0 && hi < -9.0, "%s level out of range", md.name);
        }
    }
    if (f) std::fclose(f);
    // full section chords, loud
    for (int m : {0, 2, 3}) {
        Rig r;
        r.set("model", (float)m);
        r.set("players", 16);
        const float base = m == 0 ? 67.f : (m == 2 ? 43.f : 31.f);
        for (float iv : {0.f, 7.f, 12.f, 16.f}) r.note(0.05, 3.0, base + iv, 1.0f);
        std::vector<float> L, R;
        r.render(3.5, L, R);
        const double pk = db(peakOf(L, R));
        std::printf("  16 %ss, 4-note chord ff: peak %.1f dBFS\n", modelData(m).name, pk);
        CHECK(pk < -0.5, "section chord clips");
    }
}

// ===========================================================================
// organic: 8 identical notes = 8 different notes of the same player (Life 50 %); Life 0 = identical
void testOrganic() {
    std::printf("[organic] 8 identical notes (cello D3 and violin A4, velocity 0.7, 1.9 s; analysis 0.6 .. 1.28 s)\n");
    FILE* f = csv("organic.csv", "model,life,note_index,centroid_hz,pitch_cents,rms_db");
    for (int m : {2, 0}) {
        const float note = m == 2 ? 50.f : 69.f;
        for (float life : {50.f, 0.f, 100.f}) {
            Rig r;
            r.set("model", (float)m);
            r.set("life", life);
            r.set("sympathy", life == 0.f ? 0.f : 35.f);
            if (getenv("NOVIB")) r.set("vibdepth", 0);
            const double gap = 4.2;  // the previous note has rung out (a stopped string rings ~2.5 s after release)
            for (int k = 0; k < 8; ++k) r.note(0.1 + gap * k, 1.9, note, 0.7f);
            std::vector<float> L, R;
            r.render(0.1 + gap * 8, L, R);
            const auto mo = mono(L, R);
            std::vector<double> cs, ps, rs;
            const double f0 = midiToHz(note);
            for (int k = 0; k < 8; ++k) {
                const size_t a = (size_t)((0.1 + gap * k + 0.6) * 48000);
                cs.push_back(centroid(mo, a, 32768, 48000));
                ps.push_back(1200.0 * std::log2(pitchOf(mo, a, 32768, f0, 48000, 40) / f0));
                rs.push_back(db(rms(mo, a, a + 32768)));
                if (f) std::fprintf(f, "%s,%.0f,%d,%.1f,%.3f,%.2f\n", kModelNames[m], life, k, cs.back(), ps.back(), rs.back());
            }
            auto sd = [](const std::vector<double>& x) {
                double m0 = 0; for (double v : x) m0 += v; m0 /= x.size();
                double s = 0; for (double v : x) s += (v - m0) * (v - m0);
                return std::make_pair(m0, std::sqrt(s / x.size()));
            };
            const auto c = sd(cs), p = sd(ps), q = sd(rs);
            std::printf("  %-7s Life %3.0f %%: centroid %6.0f Hz std %.2f %%, pitch std %.2f ct, level std %.2f dB\n",
                        modelData(m).name, life, c.first, 100.0 * c.second / c.first, p.second, q.second);
            if (life == 50.f) {
                // with vibrato the partials sweep through the body's peaks: that flutter dominates the spread
                CHECK(c.second / c.first > 0.005 && c.second / c.first < (getenv("NOVIB") ? 0.03 : 0.05), "centroid variation out of range");
                CHECK(p.second < 3.0, "pitch variation too large");
            }
            if (life == 0.f) CHECK(c.second / c.first < 0.002 && p.second < 0.1, "Life 0 notes differ");
        }
    }
    if (f) std::fclose(f);
}

// ===========================================================================
// section: width and richness vs number of players
void testSection() {
    std::printf("[section] violin chord (G4 D5 G5 B5), sustain: stereo correlation and level vs players\n");
    FILE* f = csv("section.csv", "players,correlation,rms_db,centroid_hz");
    for (int P : {1, 2, 4, 8, 12, 16}) {
        Rig r;
        r.set("model", 0);
        r.set("players", (float)P);
        for (float n : {67.f, 74.f, 79.f, 83.f}) r.note(0.05, 4.0, n, 0.7f);
        std::vector<float> L, R;
        r.render(4.2, L, R);
        const size_t a = 2 * 48000, b = 4 * 48000;
        const double c = correlation(L, R, a, b);
        const double lv = db(0.5 * (rms(L, a, b) + rms(R, a, b)));
        const double ce = centroid(mono(L, R), a, 65536, 48000);
        std::printf("  %2d players: L/R correlation %.2f, rms %6.1f dBFS, centroid %5.0f Hz\n", P, c, lv, ce);
        if (f) std::fprintf(f, "%d,%.3f,%.2f,%.0f\n", P, c, lv, ce);
    }
    if (f) std::fclose(f);
}

// ===========================================================================
// clicks: largest jump of the high-passed output relative to its local level, in situations prone to clicks
double clickScore(const std::vector<float>& L, size_t a, size_t b) {
    // second difference (removes the smooth part), in 1-ms windows; score = max window / median of its +-60 ms
    std::vector<double> w;
    const size_t win = 48;
    b = std::min(b, L.size());
    for (size_t i = a + 2; i + win < b; i += win) {
        double m = 0;
        for (size_t j = i; j < i + win; ++j) m = std::max(m, (double)std::fabs(L[j] - 2.f * L[j - 1] + L[j - 2]));
        w.push_back(m);
    }
    double worst = 0;
    for (size_t k = 0; k < w.size(); ++k) {
        const size_t lo = k > 60 ? k - 60 : 0, hi = std::min(w.size(), k + 60);
        std::vector<double> nb(w.begin() + (long)lo, w.begin() + (long)hi);
        std::nth_element(nb.begin(), nb.begin() + (long)nb.size() / 2, nb.end());
        const double med = std::max(nb[nb.size() / 2], 1e-5);
        if (w[k] > 1e-4) worst = std::max(worst, w[k] / med);
    }
    return worst;
}

void testClicks() {
    std::printf("[clicks] largest local jump of the second difference (x median of its +-60 ms), lower is smoother\n");
    FILE* f = csv("clicks.csv", "situation,score");
    auto report = [&](const char* name, const std::vector<float>& L, const std::vector<float>& R, double limit) {
        const double s = std::max(clickScore(L, 0, L.size()), clickScore(R, 0, R.size()));
        std::printf("  %-34s %6.1f\n", name, s);
        if (f) std::fprintf(f, "%s,%.2f\n", name, s);
        CHECK(s < limit, "%s: click score %.1f", name, s);
    };
    {   // voice stealing: more notes than voices
        Rig r;
        r.set("model", 0);
        r.set("players", 8);  // 8 voices
        for (int k = 0; k < 24; ++k) r.note(0.05 + 0.18 * k, 1.5, 62.f + (float)((k * 5) % 19), 0.7f);
        std::vector<float> L, R;
        r.render(6.0, L, R);
        report("voice stealing (section)", L, R, 40.0);
        save("click_stealing.wav", L, R);
    }
    {   // releases of every model
        for (int m : {0, 2, 5, 6}) {
            Rig r;
            r.set("model", (float)m);
            r.set("ring", 20);
            for (int k = 0; k < 6; ++k) r.note(0.05 + 0.7 * k, 0.45, 55.f + 2.f * k, 0.8f);
            std::vector<float> L, R;
            r.render(5.0, L, R);
            report((std::string("releases ") + kModelNames[m]).c_str(), L, R, 40.0);
        }
    }
    {   // bow changes on a long cello note
        Rig r;
        r.set("model", 2);
        r.set("bowspeed", 90);
        r.note(0.05, 8.0, 45, 0.8f);
        std::vector<float> L, R;
        r.render(8.5, L, R);
        report("bow changes (cello)", L, R, 40.0);
        save("click_bowchanges.wav", L, R);
    }
    {   // parameter jumps on a held chord
        Rig r;
        r.set("model", 1);
        r.set("players", 4);
        for (float n : {55.f, 62.f, 67.f}) r.note(0.05, 6.0, n, 0.7f);
        const char* ids[] = {"pressure", "bowspeed", "position", "body", "distance", "width", "vibdepth", "sympathy", "level",
                             "bodysize", "rosin", "bright"};
        double t = 1.0;
        OrganicRng g;
        g.seed(7);
        for (int k = 0; k < 40; ++k) {
            const char* id = ids[k % 12];
            const int i = r.index(id);
            const auto& d = r.layout.def(r.first + i);
            r.param(t, id, d.min + (d.max - d.min) * g.uniform());
            t += 0.11;
        }
        std::vector<float> L, R;
        r.render(6.5, L, R);
        report("parameter jumps (viola section)", L, R, 40.0);
    }
    if (f) std::fclose(f);
}

// ===========================================================================
// fuzz: random parameters, notes, expression and gestures at 44.1 .. 192 kHz: finite, bounded output
void testFuzz() {
    std::printf("[fuzz] random parameters / notes / expression / gestures, 44.1 .. 192 kHz\n");
    int runs = 0, bad = 0;
    float worst = 0.f;
    for (double rate : {44100.0, 48000.0, 96000.0, 192000.0}) {
        for (int q = 0; q < 3; ++q) {
            for (int seed = 0; seed < (gQuick ? 2 : 5); ++seed) {
                Rig r(q, rate, 0x1000u + (uint32_t)seed);
                OrganicRng g;
                g.seed((uint64_t)seed * 977u + (uint64_t)rate + (uint64_t)q);
                const double secs = 3.0;
                for (double t = 0.0; t < secs; t += 0.05) {
                    const int i = (int)(g.uniform() * (float)Strings::kNumParams);
                    const auto& d = r.layout.def(r.first + i);
                    if (g.uniform() < 0.6f) r.param(t, d.id.substr(std::string("t2.strings.").size()), d.min + (d.max - d.min) * g.uniform());
                    if (g.uniform() < 0.35f) r.note(t, 0.05 + 1.5 * g.uniform(), 10.f + 110.f * g.uniform(), g.uniform());
                    if (g.uniform() < 0.1f) r.expr(t, 60.f, g.uniform(), g.uniform(), 4.f * (g.uniform() - 0.5f));
                    if (g.uniform() < 0.05f) r.gesture(t, g.uniform() < 0.7f, g.uniform(), g.uniform(), g.uniform());
                }
                std::vector<float> L, R;
                r.render(secs + 1.0, L, R);
                const auto a = pnbtest::stats(L), b = pnbtest::stats(R);
                ++runs;
                worst = std::max(worst, std::max(a.peak, b.peak));
                if (!a.finite || !b.finite || a.peak > 1.0f || b.peak > 1.0f) ++bad;
            }
        }
    }
    std::printf("  %d runs, %d bad, worst peak %.2f\n", runs, bad, worst);
    CHECK(bad == 0, "fuzz produced non-finite or unbounded output");
}

// ===========================================================================
// cpu: real-time cost (one core), native
double cpuOf(int model, int players, int notes, int quality, int art = 0) {
    Rig r(quality);
    r.set("model", (float)model);
    r.set("players", (float)players);
    r.set("articulation", (float)art);
    const float chord[8] = {48, 55, 60, 64, 67, 71, 74, 79};
    for (int i = 0; i < notes; ++i) r.on(0.0, chord[i] - (model == 2 ? 12.f : 0.f), 0.7f);
    std::vector<float> L, R;
    r.render(1.0, L, R);
    // process CPU time (not wall clock: the machine may be shared)
    const std::clock_t c0 = std::clock();
    r.render(5.0, L, R);
    return 100.0 * (double)(std::clock() - c0) / CLOCKS_PER_SEC / 5.0;
}

void testCpu() {
    std::printf("[cpu] one core, 48 kHz host, process CPU time (best run)\n");
    FILE* f = csv("cpu.csv", "case,quality,percent");
    struct C { const char* name; int model, players, notes, art; } cs[] = {
        {"8 soloist notes (cello)", 2, 1, 8, 0}, {"8 soloist notes (violin)", 0, 1, 8, 0},
        {"12-player section, 4-note chord", 0, 12, 4, 0}, {"16-player section, 4-note chord", 0, 16, 4, 0},
        {"harp, 8 ringing notes", 5, 1, 8, 0}};
    for (const C& c : cs) {
        for (int q = 0; q < 3; ++q) {
            const double limit = q == 1 && c.players == 1 && c.model != 5 ? 5.0 : (q == 1 && c.players == 12 ? 9.0 : 1e9);  // (48 bowed strings: 7.2 to 8 % measured)
            const double pct = pnbtest::bestCost(limit, [&] { return cpuOf(c.model, c.players, c.notes, q, c.art); });
            const char* qn = q == 0 ? "Eco" : (q == 1 ? "High" : "Ultra");
            std::printf("  %-34s %-5s %5.2f %%\n", c.name, qn, pct);
            if (f) std::fprintf(f, "\"%s\",%s,%.3f\n", c.name, qn, pct);
            CHECK(pct < limit, "%s too expensive", c.name);
        }
    }
    if (f) std::fclose(f);
}

// ===========================================================================
// alloc: no allocation in setParams / noteOn / noteOff / process / expression / gesture / harmony
void testAlloc() {
    std::printf("[alloc] allocations on the audio thread\n");
    Rig r;
    r.set("players", 8);
    std::vector<float> L(64), R(64);
    std::vector<float> P = r.P;
    const float chord[3] = {60.f, 64.f, 67.f}, scale[7] = {60, 62, 64, 65, 67, 69, 71};
    gAllocs = 0;
    gCount = true;
    for (int b = 0; b < 3000; ++b) {
        if (b % 97 == 0) { P[(size_t)Strings::kModel] = (float)((b / 97) % kNumModels); P[(size_t)Strings::kArticulation] = (float)((b / 194) % 6); }
        if (b % 53 == 0) P[(size_t)Strings::kPlayers] = (float)(1 + (b / 53) % 16);
        r.eng.setParams(P.data());
        if (b % 11 == 0) r.eng.noteOn(48.f + (float)(b % 31), 0.7f);
        if (b % 17 == 0) r.eng.noteOff(48.f + (float)((b - 33) % 31));
        if (b % 29 == 0) r.eng.noteExpression(48.f + (float)(b % 31), 0.6f, 0.3f, 0.5f);
        if (b % 300 == 0) r.eng.setHarmonyPitches(chord, 3, scale, 7, 12.f);
        if (b % 400 == 0) { Instrument::LiveGesture g; g.active = (b / 400) % 2; g.speed = 0.5f; r.eng.setLiveGesture(g); }
        std::fill(L.begin(), L.end(), 0.f);
        std::fill(R.begin(), R.end(), 0.f);
        r.eng.process(L.data(), R.data(), 64);
    }
    gCount = false;
    std::printf("  %ld allocations in 3000 blocks\n", gAllocs.load());
    CHECK(gAllocs.load() == 0, "the audio thread allocates");
}

// ===========================================================================
// renders: every preset on a short phrase, and demonstrations
// (time, duration, note, velocity)
void melody(Rig& r, float base, double t0 = 0.3) {
    const float m[][4] = {{0, 2.0f, 0, 0.55f}, {2.0f, 1.0f, 2, 0.62f}, {3.0f, 1.0f, 3, 0.68f}, {4.0f, 2.6f, 7, 0.8f},
                          {6.6f, 0.9f, 5, 0.65f}, {7.5f, 0.9f, 3, 0.6f}, {8.4f, 3.0f, 2, 0.58f}, {11.6f, 1.0f, 0, 0.5f},
                          {12.6f, 1.2f, -2, 0.55f}, {13.8f, 3.6f, 0, 0.6f}};
    for (const auto& x : m) r.note(t0 + x[0], x[1] - 0.03, base + x[2], x[3]);
}
void chords(Rig& r, float base, double dur = 4.5, double t0 = 0.3) {
    const float c[][4] = {{0, 7, 12, 15}, {-2, 5, 10, 14}, {-4, 3, 8, 12}, {-5, 2, 7, 11}};
    for (int k = 0; k < 4; ++k)
        for (int j = 0; j < 4; ++j) r.note(t0 + dur * k + 0.03 * j, dur - 0.15, base + c[k][j], 0.55f + 0.05f * (float)j);
}
void arpeggios(Rig& r, float base, double step = 0.22, double t0 = 0.3) {
    const float c[][4] = {{0, 7, 12, 15}, {-4, 3, 8, 12}, {-2, 5, 10, 14}, {-5, 2, 7, 11}};
    double t = t0;
    for (int k = 0; k < 4; ++k)
        for (int rep = 0; rep < 2; ++rep)
            for (int j : {0, 1, 2, 3, 2, 1, 2, 3}) {
                r.note(t, 0.5, base + c[k][j], 0.45f + 0.1f * (j == 0) + 0.05f * (float)(rep));
                t += step;
            }
}
void ostinato(Rig& r, float base, double step = 0.25, double t0 = 0.3, int bars = 8) {
    const float p[8] = {0, 7, 12, 7, 3, 7, 12, 7};
    double t = t0;
    const float shift[4] = {0, -2, -4, -5};
    for (int b = 0; b < bars; ++b)
        for (int k = 0; k < 8; ++k) {
            r.note(t, step * 0.6, base + p[k] + shift[(b / 2) % 4], k == 0 ? 0.75f : 0.55f);
            t += step;
        }
}

void testRenders() {
    std::printf("[renders] presets and demonstrations -> %s\n", kWav.c_str());
    const auto& ps = Strings::presets();
    std::printf("  %zu presets\n", ps.size());
    CHECK(ps.size() >= 12 && ps.size() <= 16, "12-16 presets expected");
    FILE* list = csv("presets.csv", "file,name,category,description");
    for (size_t i = 0; i < ps.size(); ++i) {
        const Preset& p = ps[i];
        Rig r;
        r.preset(p);
        const int m = (int)r.get("model"), art = (int)r.get("articulation"), P = (int)r.get("players");
        const float base[kNumModels] = {67, 60, 48, 36, 45, 55, 52, 52};
        double secs = 18.0;
        const std::vector<float> harm = {48, 55, 63, 67}, sc = {48, 50, 51, 53, 55, 56, 58};
        r.harmony(0.0, harm, sc);
        if (m >= kHarp) arpeggios(r, base[m], m == kHarp ? 0.24 : 0.27);
        else if (art == kSpiccato || art == kPizzicato || art == kColLegno) ostinato(r, base[m], 0.24);
        else if (P > 1 || art == kTremolo || art == kHarmonics) chords(r, base[m] - (m == kBass ? 0.f : 5.f), 4.4);
        else melody(r, base[m]);
        std::vector<float> L, R;
        r.render(secs + 3.0, L, R);
        char file[64];
        std::snprintf(file, sizeof file, "preset_%02zu.wav", i + 1);
        save(file, L, R);
        if (list) std::fprintf(list, "%s,%s,%s,\"%s\"\n", file, p.name, p.category, p.description);
        // the preset's voice effects, for the MP3 mix (make_mp3.py approximates the reverb with a measured room)
        FILE* fx = std::fopen((kWav + file + std::string(".fx")).c_str(), "w");
        if (fx) {
            for (const auto& v : r.vfx) std::fprintf(fx, "%s=%g\n", v.first.c_str(), v.second);
            std::fclose(fx);
        }
    }
    if (list) std::fclose(list);
    // demonstrations
    {   // soloist vs section: the same chords by 1, 4 and 12 violins
        for (int P : {1, 4, 12}) {
            Rig r;
            r.set("model", 0);
            r.set("players", (float)P);
            r.set("attack", 350);
            r.set("release", 1000);
            chords(r, 62, 4.0);
            std::vector<float> L, R;
            r.render(17.5, L, R);
            save("demo_section_" + std::to_string(P) + ".wav", L, R);
        }
    }
    {   // vibrato through the body: a long violin note, without then with vibrato
        Rig r;
        r.set("model", 0);
        r.set("vibdepth", 0);
        r.note(0.2, 4.0, 76, 0.75f);
        r.param(4.6, "vibdepth", 130);
        r.param(4.6, "vibonset", 400);
        r.note(4.6, 5.0, 76, 0.75f);
        std::vector<float> L, R;
        r.render(10.5, L, R);
        save("demo_vibrato_body.wav", L, R);
    }
    {   // Schelleng: one cello note, pressure and contact point moving (flautando .. normal .. ponticello .. crunch)
        Rig r;
        r.set("model", 2);
        r.set("vibdepth", 60);
        r.note(0.2, 12.0, 50, 0.7f);
        const float seq[][3] = {{0.2f, 90, 20}, {2.5f, 50, 50}, {5.0f, 8, 55}, {7.5f, 50, 85}, {9.8f, 50, 100}};
        for (const auto& s : seq) { r.param(s[0], "position", s[1]); r.param(s[0], "pressure", s[2]); }
        std::vector<float> L, R;
        r.render(13.0, L, R);
        save("demo_schelleng.wav", L, R);
    }
    {   // pizzicato: a cello walking line
        Rig r;
        r.set("model", 2);
        r.set("articulation", 2);
        r.set("ring", 50);
        const float line[] = {36, 43, 48, 50, 51, 50, 48, 43, 41, 48, 53, 55, 56, 55, 53, 48};
        for (int k = 0; k < 16; ++k) r.note(0.2 + 0.5 * k, 0.4, line[k], 0.7f + 0.1f * (k % 4 == 0));
        std::vector<float> L, R;
        r.render(9.5, L, R);
        save("demo_pizzicato.wav", L, R);
    }
    {   // harmonics: a solo violin line of natural and artificial harmonics
        Rig r;
        r.set("model", 0);
        r.set("articulation", 4);
        r.set("attack", 300);
        const float line[] = {81, 86, 88, 93, 91, 88};
        for (int k = 0; k < 6; ++k) r.note(0.2 + 1.6 * k, 1.5, line[k], 0.6f);
        std::vector<float> L, R;
        r.render(11.0, L, R);
        save("demo_harmonics.wav", L, R);
    }
    {   // the same note eight times: Life 50 % (eight notes of one player), then Life 0 % (a machine)
        for (float life : {50.f, 0.f}) {
            Rig r;
            r.set("model", 2);
            r.set("life", life);
            for (int k = 0; k < 8; ++k) r.note(0.2 + 1.4 * k, 1.1, 55, 0.7f);
            std::vector<float> L, R;
            r.render(12.0, L, R);
            save(std::string("demo_repeated_life") + (life > 0 ? "50" : "0") + ".wav", L, R);
        }
    }
    {   // legato: a slurred cello line with portamento
        Rig r;
        r.set("model", 2);
        r.set("portamento", 70);
        const float line[] = {50, 55, 57, 58, 62, 60, 58, 57, 55};
        for (int k = 0; k < 9; ++k) r.note(0.2 + 0.9 * k, 0.95, line[k], 0.65f);
        std::vector<float> L, R;
        r.render(10.0, L, R);
        save("demo_legato.wav", L, R);
    }
    {   // live gesture: a hand bowing a held viola chord (speed, contact point, force move)
        Rig r;
        r.set("model", 1);
        for (float n : {48.f, 55.f}) r.note(0.1, 8.0, n, 0.6f);
        for (int k = 0; k <= 80; ++k) {
            const double t = 0.5 + 0.09 * k;
            const float sp = 0.5f + 0.45f * std::sin(0.9f * (float)k * 0.09f * 6.2831853f * 0.25f);
            r.gesture(t, true, std::fabs(sp), 0.5f + 0.4f * std::sin((float)k * 0.05f), 0.5f + 0.3f * std::cos((float)k * 0.07f));
        }
        r.gesture(8.0, false, 0, 0.5f, 0.5f);
        std::vector<float> L, R;
        r.render(9.0, L, R);
        save("demo_gesture.wav", L, R);
    }
}

}  // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "quick")) gQuick = true;
        else if (!std::strcmp(argv[i], "only")) { for (++i; i < argc; ++i) gOnly.insert(argv[i]); }
    }
    if (std::system(("mkdir -p " + kWav + " " + kDoc).c_str()) != 0) std::printf("cannot create the output folders\n");
    const bool cal = gOnly.count("calibrate") > 0;
    if (cal) testCalibrate();
    if (want("pitch")) testPitch();
    if (want("helmholtz")) testHelmholtz();
    if (want("schelleng")) testSchelleng();
    if (want("bowchange")) testBowChange();
    if (want("body")) testBody();
    if (want("loudness")) testLoudness();
    if (want("organic")) testOrganic();
    if (want("section")) testSection();
    if (want("clicks")) testClicks();
    if (want("fuzz")) testFuzz();
    if (want("alloc")) testAlloc();
    if (want("cpu")) testCpu();
    if (want("renders")) testRenders();
    std::printf("%s (%d failure%s)\n", gFail ? "FAILED" : "OK", gFail, gFail == 1 ? "" : "s");
    return gFail ? 1 : 0;
}
