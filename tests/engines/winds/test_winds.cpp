// Penombre — tests, measurements and renders of the "Winds" engine (docs/winds/README.md).
//   build/tools/penombre_test_winds [quick] [only <test> ...]      (run from the repository root)
// Tests: survey pitch loudness spectra organic clicks fuzz cpu alloc renders (calibrate: register tables)
// Writes the measurement tables docs/winds/*.csv and the renders build/winds_wav/*.wav (MP3: make_mp3.sh).
#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <new>
#include <set>

#include "WindsRig.h"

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

using namespace wrig;
using namespace pnb::winds;

const std::string kWav = "build/winds_wav/";  // large: kept out of the repository (MP3s: make_mp3.sh)
const std::string kDoc = "docs/winds/";
int gFail = 0;
bool gQuick = false;
std::set<std::string> gOnly;
const uint32_t kSeed = 0x50454E4Fu + 977u + 131u * 2u;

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
    std::printf("  %-36s peak %6.1f dBFS\n", name.c_str(), db(pk));
    CHECK(pnbtest::stats(L).finite && pnbtest::stats(R).finite, "%s not finite", name.c_str());
    CHECK(pk < 0.95f, "%s clips (%.2f)", name.c_str(), pk);
}
const char* modelName(int m) { return modelSpec(m).name; }

/// A clean single note: Life 0, new instrument, no vibrato.
void plain(Rig& r, int model) {
    r.set("model", (float)model);
    r.set("life", 0);
    r.set("wear", 0);
    r.set("vibrato", 0);
    r.set("air", 0);
}

/// The instrument's deliberate key error (Wear) for a note, to remove from a pitch measurement.
float keyCentsOf(int model, float note, float wear = 0.f) {
    pnb::Organic o;
    o.setInstrument(kSeed);
    o.setParams(0.f, wear);
    const ModelSpec& s = modelSpec(model);
    float n = note;
    while (n < s.lo - 12.f) n += 12.f;
    while (n > s.hi + (s.family == kReed ? 0.f : 12.f)) n -= 12.f;
    return o.keyCents(n);
}

/// The note as played by the model (folded into its range; the organ's open 8' breaks back above G#6).
float folded(int model, float note) {
    const ModelSpec& s = modelSpec(model);
    while (note < s.lo - 12.f) note += 12.f;
    while (note > s.hi + (s.family == kReed ? 0.f : 12.f)) note -= 12.f;
    if (model == kOrgan) while (note > 92.f) note -= 12.f;
    return note;
}

struct NoteMeasure {
    double cents = 0, peakDb = -200, attackMs = -1, h1 = 0, rmsDb = -200, centroid = 0;
    bool speaks = false;
    double ratioF0 = 0;  // fundamental amplitude / rms (octave-up regimes give ~0)
    double sub = -99;    // strongest subharmonic (f/2, f/3) relative to the fundamental, dB
};

/// Plays one note and measures its steady part (from a to a + n samples).
NoteMeasure measureNote(Rig& r, float note, float vel, double dur = 1.6, double a0 = 0.9, int n = 16384) {
    r.note(0.05, dur, note, vel);
    std::vector<float> L, R;
    r.render(dur + 0.4, L, R);
    const auto mo = mono(L, R);
    NoteMeasure m;
    const int model = (int)r.get("model");
    const double f0 = midiToHz(folded(model, note) + keyCentsOf(model, note) * 0.01f);
    const size_t a = (size_t)(a0 * 48000);
    m.peakDb = db(peakOf(L, R));
    const double rm = rms(mo, a, a + (size_t)n);
    m.rmsDb = db(rm);
    if (rm < 1e-5) return m;
    const double fm = pitchOf(mo, a, (size_t)n, f0, 48000, 70, 4);
    m.cents = 1200.0 * std::log2(fm / f0);
    m.h1 = dftMag(mo, a, (size_t)n, fm, 48000);
    m.ratioF0 = m.h1 / (rm * std::sqrt(2.0));
    const double s2 = dftMag(mo, a, (size_t)n, fm * 0.5, 48000), s3 = dftMag(mo, a, (size_t)n, fm / 3.0, 48000);
    m.sub = db(std::max(s2, s3) / std::max(m.h1, 1e-12));
    m.speaks = m.ratioF0 > 0.12 && std::fabs(m.cents) < 60.0 && m.sub < -18.0 && m.rmsDb > -55.0;
    // attack: time for the 5 ms RMS to reach 90 % of the steady RMS
    const size_t w = 240;
    for (size_t i = (size_t)(0.05 * 48000); i + w < mo.size(); i += 48) {
        if (rms(mo, i, i + w) >= 0.9 * rm) { m.attackMs = 1000.0 * ((double)i / 48000.0 - 0.05); break; }
    }
    m.centroid = centroid(mo, a, 16384, 48000);
    return m;
}

// ===========================================================================
// survey: every model across its range and dynamics: does every note speak, in tune, at a sensible level?
void testSurvey() {
    std::printf("[survey] every model x range x velocity (Life 0, no vibrato): cents / peak dBFS / attack ms\n");
    FILE* f = csv("survey.csv", "model,note,velocity,speaks,cents,peak_db,rms_db,attack_ms,f0_ratio,sub_db,centroid_hz");
    int total = 0, bad = 0;
    for (int m = 0; m < kNumModels; ++m) {
        const ModelSpec& s = modelSpec(m);
        if (!gOnly.empty() && getenv("MODEL") && std::atoi(getenv("MODEL")) != m) continue;
        std::printf("  %s\n", s.name);
        const float step = gQuick ? 7.f : 3.5f;
        for (float note = s.lo + 0.37f; note <= s.hi; note += step) {
            std::printf("   %5.1f:", note);
            for (float vel : {0.25f, 0.6f, 0.8f, 1.0f}) {
                Rig r(1, 48000.0, kSeed);
                plain(r, m);
                const NoteMeasure x = measureNote(r, note, vel);
                ++total;
                if (!x.speaks) ++bad;
                std::printf("  %s%+5.1f/%5.1f/%4.0f", x.speaks ? " " : "X", x.cents, x.peakDb, x.attackMs);
                if (f) std::fprintf(f, "%s,%.2f,%.2f,%d,%.2f,%.2f,%.2f,%.1f,%.3f,%.1f,%.0f\n", s.name, note, vel, x.speaks ? 1 : 0,
                                    x.cents, x.peakDb, x.rmsDb, x.attackMs, x.ratioF0, x.sub, x.centroid);
            }
            std::printf("\n");
        }
    }
    if (f) std::fclose(f);
    std::printf("  %d / %d notes speak\n", total - bad, total);
    CHECK(bad == 0, "%d notes do not speak (at the right pitch)", bad);
}

// ===========================================================================
// pitch: steady-state pitch of fractional notes (microtonal tunings) across every model, the key error removed
void testPitch() {
    std::printf("[pitch] steady-state intonation (cents from the target, key error removed), fractional notes, Life 0\n");
    FILE* f = csv("pitch.csv", "model,note,target_hz,measured_hz,cents");
    double worst = 0, sumAbs = 0;
    int n = 0;
    for (int m = 0; m < kNumModels; ++m) {
        const ModelSpec& s = modelSpec(m);
        double wm = 0;
        for (float note = s.lo + 0.37f; note <= s.hi; note += gQuick ? 9.f : 4.5f) {
            Rig r(1, 48000.0, kSeed);
            plain(r, m);
            r.note(0.05, 2.0, note, 0.7f);
            std::vector<float> L, R;
            r.render(2.1, L, R);
            const auto mo = mono(L, R);
            float target = folded(m, note);
            if (s.family == kJet || s.family == kReed || s.family == kVessel) target += keyCentsOf(m, note) * 0.01f;
            const double ft = midiToHz(target);
            const double fm = pitchOf(mo, (size_t)(1.2 * 48000), 32768, ft, 48000, 40, 4);
            const double c = 1200.0 * std::log2(fm / ft);
            if (f) std::fprintf(f, "%s,%.2f,%.3f,%.3f,%.3f\n", s.name, note, ft, fm, c);
            wm = std::max(wm, std::fabs(c));
            sumAbs += std::fabs(c);
            ++n;
        }
        std::printf("  %-14s worst %.2f ct\n", s.name, wm);
        worst = std::max(worst, wm);
    }
    if (f) std::fclose(f);
    std::printf("  worst %.2f ct, mean |error| %.2f ct over %d notes\n", worst, sumAbs / std::max(1, n), n);
    CHECK(worst < 2.0, "intonation %.2f ct", worst);
}

// ===========================================================================
// organic: 8 identical notes at Life 50 % / 0 % / 100 %: centroid and pitch spread (default vibrato off, then on)
void testOrganic() {
    std::printf("[organic] 8 identical notes (velocity 0.7, 1.8 s, analysis 0.7 .. 1.38 s): spread of centroid / pitch\n");
    FILE* f = csv("organic.csv", "model,life,vibrato,note_index,centroid_hz,pitch_cents,rms_db");
    struct C { int m; float note; } cs[] = {{kFlute, 67}, {kClarinet, 55}, {kOboe, 65}, {kShakuhachi, 64}, {kPanFlute, 69},
                                            {kHarmonium, 57}, {kOrgan, 57}};
    for (const C& c : cs) {
        for (float vib : {0.f, 40.f}) {
            for (float life : {50.f, 0.f, 100.f}) {
                if (vib > 0.f && life != 50.f) continue;
                Rig r(1, 48000.0, kSeed);
                r.set("model", (float)c.m);
                r.set("life", life);
                r.set("vibrato", vib);
                const double gap = 2.6;
                for (int k = 0; k < 8; ++k) r.note(0.1 + gap * k, 1.8, c.note, 0.7f);
                std::vector<float> L, R;
                r.render(0.1 + gap * 8, L, R);
                const auto mo = mono(L, R);
                std::vector<double> cs2, ps, rs;
                const double f0 = midiToHz(folded(c.m, c.note));
                for (int k = 0; k < 8; ++k) {
                    const size_t a = (size_t)((0.1 + gap * k + 0.7) * 48000);
                    cs2.push_back(centroid(mo, a, 32768, 48000));
                    ps.push_back(1200.0 * std::log2(pitchOf(mo, a, 32768, f0, 48000, 40) / f0));
                    rs.push_back(db(rms(mo, a, a + 32768)));
                    if (f) std::fprintf(f, "%s,%.0f,%.0f,%d,%.1f,%.3f,%.2f\n", modelName(c.m), life, vib, k, cs2.back(), ps.back(), rs.back());
                }
                auto sd = [](const std::vector<double>& x) {
                    double m0 = 0; for (double v : x) m0 += v; m0 /= x.size();
                    double q = 0; for (double v : x) q += (v - m0) * (v - m0);
                    return std::make_pair(m0, std::sqrt(q / x.size()));
                };
                const auto ce = sd(cs2), p = sd(ps), q = sd(rs);
                std::printf("  %-11s vib %2.0f Life %3.0f %%: centroid %6.0f Hz std %.2f %%, pitch std %.2f ct, level std %.2f dB\n",
                            modelName(c.m), vib, life, ce.first, 100.0 * ce.second / ce.first, p.second, q.second);
                if (life == 50.f && vib == 0.f) {
                    CHECK(ce.second / ce.first > 0.008 && ce.second / ce.first < 0.035, "%s: centroid spread %.2f %%", modelName(c.m), 100.0 * ce.second / ce.first);
                    CHECK(p.second < 2.0, "%s: pitch spread %.2f ct", modelName(c.m), p.second);
                }
                if (life == 0.f) CHECK(ce.second / ce.first < 0.003 && p.second < 0.1, "%s: Life 0 notes differ (%.3f %%, %.3f ct)",
                                       modelName(c.m), 100.0 * ce.second / ce.first, p.second);
            }
        }
    }
    if (f) std::fclose(f);
}

// ===========================================================================
// clicks: largest jump of the high-passed output relative to its local level, in situations prone to clicks
double gWorstAt = 0, gWorstMed = 0, gWorstW = 0;
double clickScore(const std::vector<float>& L, size_t a, size_t b) {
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
        if (w[k] > 1e-4 && w[k] / med > worst) { worst = w[k] / med; gWorstAt = (double)(a + 2 + k * win) / 48000.0; gWorstMed = med; gWorstW = w[k]; }
    }
    return worst;
}

void testClicks() {
    std::printf("[clicks] largest local jump of the second difference (x median of its +-60 ms), lower is smoother\n");
    FILE* f = csv("clicks.csv", "situation,score");
    auto report = [&](const std::string& name, const std::vector<float>& L, const std::vector<float>& R, double limit) {
        const double s = std::max(clickScore(L, 0, L.size()), clickScore(R, 0, R.size()));
        std::printf("  %-40s %6.1f   (worst at %.3f s: %.2e over median %.2e)\n", name.c_str(), s, gWorstAt, gWorstW, gWorstMed);
        if (f) std::fprintf(f, "%s,%.2f\n", name.c_str(), s);
        CHECK(s < limit, "%s: click score %.1f", name.c_str(), s);
    };
    for (int m : {kFlute, kClarinet, kOboe, kPanFlute, kShakuhachi, kHarmonium, kAccordion, kOrgan}) {
        {   // voice stealing: more notes than voices
            Rig r;
            r.set("model", (float)m);
            r.set("voices", 4);
            for (int k = 0; k < 24; ++k) r.note(0.05 + 0.18 * k, 1.2, 60.f + (float)((k * 5) % 19), 0.7f);
            std::vector<float> L, R;
            r.render(6.0, L, R);
            report(std::string("voice stealing ") + modelName(m), L, R, 40.0);
        }
        {   // releases and re-attacks of the same note
            Rig r;
            r.set("model", (float)m);
            for (int k = 0; k < 6; ++k) r.note(0.05 + 0.5 * k, k % 2 ? 0.48 : 0.3, 62.f + 2.f * (k / 2), 0.8f);
            std::vector<float> L, R;
            r.render(4.0, L, R);
            report(std::string("releases / repeats ") + modelName(m), L, R, 40.0);
        }
    }
    {   // parameter jumps on held notes
        for (int m : {kFlute, kOboe, kHarmonium, kOrgan}) {
            Rig r;
            r.set("model", (float)m);
            for (float n : {55.f, 62.f, 67.f}) r.note(0.05, 6.0, n, 0.7f);
            const char* ids[] = {"breath", "air", "tone", "edge", "holes", "vibrato", "level", "wind", "tremolo", "detune",
                                 "width", "overblow", "r4", "r16"};
            double t = 1.0;
            OrganicRng g;
            g.seed(7);
            for (int k = 0; k < 40; ++k) {
                const char* id = ids[k % 14];
                const int i = r.index(id);
                const auto& d = r.layout.def(r.first + i);
                r.param(t, id, d.min + (d.max - d.min) * g.uniform());
                t += 0.11;
            }
            std::vector<float> L, R;
            r.render(6.5, L, R);
            report(std::string("parameter jumps ") + modelName(m), L, R, 40.0);
        }
    }
    {   // model change while notes sound
        Rig r;
        for (int k = 0; k < 8; ++k) {
            r.param(0.6 * k, "model", (float)((k * 5) % kNumModels));
            r.note(0.6 * k + 0.05, 0.9, 60.f + (float)(k % 3) * 4.f, 0.7f);
        }
        std::vector<float> L, R;
        r.render(6.0, L, R);
        report("model changes", L, R, 40.0);
    }
    if (f) std::fclose(f);
}

// ===========================================================================
// fuzz: random parameters, notes and expression at 44.1 .. 192 kHz, Eco and High: finite, bounded output
void testFuzz() {
    std::printf("[fuzz] random parameters / notes / expression, 44.1 .. 192 kHz, Eco and High\n");
    Winds::debugNan = getenv("DEBUGNAN") != nullptr;
    int runs = 0, bad = 0;
    float worst = 0.f;
    for (double rate : {44100.0, 48000.0, 96000.0, 192000.0}) {
        for (int q = 0; q < 2; ++q) {
            for (int seed = 0; seed < (gQuick ? 2 : 4); ++seed) {
                Rig r(q, rate, 0x1000u + (uint32_t)seed);
                OrganicRng g;
                g.seed((uint64_t)seed * 977u + (uint64_t)rate + (uint64_t)q);
                const double secs = 3.0;
                for (double t = 0.0; t < secs; t += 0.05) {
                    const int i = (int)(g.uniform() * (float)Winds::kNumParams);
                    const auto& d = r.layout.def(r.first + i);
                    if (g.uniform() < 0.6f) r.param(t, d.id.substr(std::string("t2.winds.").size()), d.min + (d.max - d.min) * g.uniform());
                    if (g.uniform() < 0.35f) r.note(t, 0.05 + 1.5 * g.uniform(), 10.f + 110.f * g.uniform(), g.uniform());
                    if (g.uniform() < 0.1f) r.expr(t, 60.f, g.uniform(), g.uniform(), 4.f * (g.uniform() - 0.5f));
                }
                std::vector<float> L, R;
                r.render(secs + 1.0, L, R);
                const auto a = pnbtest::stats(L), b = pnbtest::stats(R);
                ++runs;
                worst = std::max(worst, std::max(a.peak, b.peak));
                if (!a.finite || !b.finite || a.peak > 1.0f || b.peak > 1.0f) {
                    ++bad;
                    // first bad sample: time and the model then
                    size_t at = 0;
                    for (size_t i = 0; i < L.size(); ++i) if (!std::isfinite(L[i]) || std::fabs(L[i]) > 1.f) { at = i; break; }
                    std::printf("    bad: %.0f Hz q%d seed %d finite %d/%d peak %.2f at %.3f s\n", rate, q, seed, a.finite, b.finite,
                                std::max(a.peak, b.peak), (double)at / 48000.0 * 48000.0 / rate);
                }
            }
        }
    }
    std::printf("  %d runs, %d bad, worst peak %.2f\n", runs, bad, worst);
    CHECK(bad == 0, "fuzz produced non-finite or unbounded output");
}

// ===========================================================================
// cpu: real-time cost (one core), native
double cpuOf(int model, int notes, int quality, const char* extra = nullptr, float extraV = 0.f) {
    Rig r(quality);
    r.set("model", (float)model);
    r.set("voices", 12);
    if (extra) {  // "id=value,id=value" or a single id with extraV
        std::string all = extra;
        if (all.find('=') == std::string::npos) r.set(all, extraV);
        else {
            size_t at = 0;
            while (at < all.size()) {
                size_t e = all.find(',', at);
                if (e == std::string::npos) e = all.size();
                const std::string kv = all.substr(at, e - at);
                const size_t q = kv.find('=');
                r.set(kv.substr(0, q), (float)std::atof(kv.c_str() + q + 1));
                at = e + 1;
            }
        }
    }
    const float chord[8] = {48, 55, 60, 64, 67, 71, 74, 79};
    for (int i = 0; i < notes; ++i) r.on(0.0, chord[i] + (modelSpec(model).lo > 55 ? 12.f : 0.f), 0.7f);
    std::vector<float> L, R;
    r.render(1.0, L, R);
    const std::clock_t c0 = std::clock();
    r.render(5.0, L, R);
    return 100.0 * (double)(std::clock() - c0) / CLOCKS_PER_SEC / 5.0;
}

void testCpu() {
    std::printf("[cpu] one core, 48 kHz host, process CPU time (best run)\n");
    FILE* f = csv("cpu.csv", "case,quality,percent");
    struct C { const char* name; int model; const char* extra; float v; } cs[] = {
        {"8 notes, flute", kFlute, nullptr, 0}, {"8 notes, clarinet", kClarinet, nullptr, 0},
        {"8 notes, oboe", kOboe, nullptr, 0}, {"8 notes, ocarina", kOcarina, nullptr, 0},
        {"8 notes, harmonium 8'", kHarmonium, nullptr, 0}, {"8 notes, accordion musette (3 reeds)", kAccordion, "r8b=100,r8c=100", 0},
        {"8 notes, organ 8' (1 rank)", kOrgan, nullptr, 0}, {"8 notes, organ 16'+8'+8'+4' (4 ranks)", kOrgan, "r16=100,r8b=100,r4=100", 0}};
    for (const C& c : cs) {
        for (int q = 0; q < 2; ++q) {
            const double limit = q == 1 && std::strstr(c.name, "4 ranks") == nullptr ? 5.0 : 1e9;
            const double pct = pnbtest::bestCost(limit, [&] { return cpuOf(c.model, 8, q, c.extra, c.v); });
            const char* qn = q == 0 ? "Eco" : "High";
            std::printf("  %-40s %-5s %5.2f %%\n", c.name, qn, pct);
            if (f) std::fprintf(f, "\"%s\",%s,%.3f\n", c.name, qn, pct);
            CHECK(pct < limit, "%s too expensive", c.name);
        }
    }
    if (f) std::fclose(f);
}

// ===========================================================================
// alloc: no allocation in setParams / noteOn / noteOff / process / expression
void testAlloc() {
    std::printf("[alloc] allocations on the audio thread\n");
    Rig r;
    std::vector<float> L(64), R(64);
    std::vector<float> P = r.P;
    gAllocs = 0;
    gCount = true;
    for (int b = 0; b < 4000; ++b) {
        if (b % 97 == 0) P[(size_t)Winds::kModel] = (float)((b / 97) % kNumModels);
        if (b % 53 == 0) { P[(size_t)Winds::kR16] = (float)((b / 53) % 2) * 100.f; P[(size_t)Winds::kR4] = (float)((b / 106) % 2) * 100.f; }
        if (b % 61 == 0) P[(size_t)Winds::kMode] = (float)((b / 61) % 2);
        r.eng.setParams(P.data());
        if (b % 11 == 0) r.eng.noteOn(48.f + (float)(b % 31), 0.7f);
        if (b % 17 == 0) r.eng.noteOff(48.f + (float)((b - 33) % 31));
        if (b % 29 == 0) r.eng.noteExpression(48.f + (float)(b % 31), 0.6f, 0.3f, 0.5f);
        std::fill(L.begin(), L.end(), 0.f);
        std::fill(R.begin(), R.end(), 0.f);
        r.eng.process(L.data(), R.data(), 64);
    }
    gCount = false;
    std::printf("  %ld allocations in 4000 blocks\n", gAllocs.load());
    CHECK(gAllocs.load() == 0, "the audio thread allocates");
}

// ===========================================================================
// wind: the shared wind supply (organ sag and sway, harmonium pedals, accordion bellows)
void testWind() {
    std::printf("[wind] shared wind: pressure sag when a chord enters, pitch of a held note, bellows reversals\n");
    FILE* f = csv("wind.csv", "case,wind_pct,min_pressure,held_pitch_shift_cents,reversals");
    for (float wp : {0.f, 30.f, 60.f, 95.f}) {
        Rig r;
        r.set("model", kOrgan);
        r.set("r8", 100);
        r.set("r8b", 100);
        r.set("r4", 100);
        r.set("wind", wp);
        r.set("life", 0);
        r.note(0.1, 4.0, 69, 0.7f);  // the held note
        for (float n : {45.f, 52.f, 57.f, 60.f, 64.f, 67.f, 72.f}) r.note(2.0, 2.0, n, 0.7f);
        float pmin = 2.f;
        r.hook = [&](double t, Winds& e) { if (t > 1.5) pmin = std::min(pmin, e.wind().p); };
        std::vector<float> L, R;
        r.render(4.2, L, R);
        // pitch of the held A4 before and during the chord (its own partials dominate at 440 Hz)
        const auto mo = mono(L, R);
        const double before = pitchOf(mo, (size_t)(1.2 * 48000), 16384, 440.0, 48000, 30, 1);
        const double during = pitchOf(mo, (size_t)(2.15 * 48000), 8192, 440.0, 48000, 30, 1);
        const double dc = 1200.0 * std::log2(during / before);
        std::printf("  organ, wind %3.0f %%: chord of 7 notes x 3 ranks -> pressure min %.3f, held A4 shifts %+.1f ct\n", wp, pmin, dc);
        if (f) std::fprintf(f, "organ,%.0f,%.4f,%.2f,0\n", wp, pmin, dc);
    }
    {
        Rig r;
        r.set("model", kAccordion);
        r.set("wind", 100);
        r.set("r8b", 90);
        r.set("r8c", 90);
        for (float n : {55.f, 62.f, 67.f, 71.f}) r.note(0.1, 12.0, n, 0.7f);
        int rev = 0;
        float last = 1.f;
        r.hook = [&](double, Winds& e) { if (e.wind().dir != last) { ++rev; last = e.wind().dir; } };
        std::vector<float> L, R;
        r.render(12.2, L, R);
        std::printf("  accordion, wind 100 %%: %d bellows reversals in a 12 s chord\n", rev);
        if (f) std::fprintf(f, "accordion,100,0,0,%d\n", rev);
        CHECK(rev >= 1, "the bellows never turn");
    }
    if (f) std::fclose(f);
}

// ===========================================================================
// renders: demonstrations (dry: the voice effects of the presets are heard in renders/winds_mp3/winds_NN_*.mp3)
void testRenders() {
    std::printf("[renders] demonstrations -> %s\n", kWav.c_str());
    {   // the same note eight times: Life 50 % (eight notes of one player), then Life 0 % (a machine)
        for (int m : {kFlute, kOboe}) {
            for (float life : {50.f, 0.f}) {
                Rig r;
                r.set("model", (float)m);
                r.set("life", life);
                for (int k = 0; k < 8; ++k) r.note(0.2 + 1.3 * k, 1.0, m == kFlute ? 69 : 67, 0.7f);
                std::vector<float> L, R;
                r.render(11.0, L, R);
                save(std::string("demo_repeated_") + (m == kFlute ? "flute" : "oboe") + "_life" + (life > 0 ? "50" : "0") + ".wav", L, R);
            }
        }
    }
    {   // breath crescendo (MPE pressure 0 -> 1 -> 0) on a flute, a clarinet and an oboe: timbre and loudness
        for (int m : {kFlute, kClarinet, kOboe}) {
            Rig r;
            r.set("model", (float)m);
            const float note = m == kClarinet ? 57.f : 67.f;
            r.note(0.2, 7.5, note, 0.5f);
            for (int k = 0; k <= 140; ++k) {
                const double t = 0.25 + 0.05 * k;
                const float x = (float)k / 140.f;
                r.expr(t, note, std::sin(3.14159f * x), 0.5f, 0.f);
            }
            std::vector<float> L, R;
            r.render(8.5, L, R);
            save(std::string("demo_crescendo_") + (m == kFlute ? "flute" : (m == kClarinet ? "clarinet" : "oboe")) + ".wav", L, R);
        }
    }
    {   // overblowing: a low flute note, the jet pushed faster (Overblow) -> octave, twelfth, double octave
        Rig r;
        r.set("model", kFlute);
        r.set("vibrato", 20);
        r.set("level", -9);
        r.note(0.2, 9.0, 62, 0.7f);
        const float ob[] = {0, 30, 55, 70, 85, 100, 60, 0};
        for (int k = 0; k < 8; ++k) r.param(0.2 + 1.1 * k, "overblow", ob[k]);
        std::vector<float> L, R;
        r.render(10.0, L, R);
        save("demo_overblow_flute.wav", L, R);
    }
    {   // the clarinet's register break: chalumeau, the register vent opens (clarion), and back
        Rig r;
        r.set("model", kClarinet);
        const float line[] = {60, 62, 64, 65, 67, 69, 71, 72, 74, 76, 77, 76, 74, 72, 71, 69, 67, 65, 64, 62, 60};
        for (int k = 0; k < 21; ++k) r.note(0.2 + 0.42 * k, 0.4, line[k], 0.65f);
        std::vector<float> L, R;
        r.render(9.8, L, R);
        save("demo_clarinet_registers.wav", L, R);
    }
    {   // shakuhachi: muraiki attacks, nayashi (notes rising from below), meri / kari bends (MPE bend), yuri
        Rig r;
        r.set("model", kShakuhachi);
        r.set("air", 65);
        r.set("chiff", 80);
        r.set("bendin", 55);
        r.set("vibrato", 45);
        r.set("wander", 70);
        const float line[] = {62, 65, 67, 69, 67};
        double t = 0.2;
        for (int k = 0; k < 5; ++k) {
            r.note(t, 2.0, line[k], 0.6f + 0.08f * (float)(k % 2));
            t += 2.2;
        }
        // a long note with meri (down) and kari (up)
        r.note(t, 4.5, 69, 0.7f);
        for (int k = 0; k <= 90; ++k) {
            const float x = (float)k / 90.f;
            const float bend = x < 0.4f ? -0.9f * std::sin(3.14159f * x / 0.4f) : (x < 0.8f ? 0.35f * std::sin(3.14159f * (x - 0.4f) / 0.4f) : 0.f);
            r.expr(t + 0.3 + 0.045 * k, 69, 0.55f, 0.5f, bend);
        }
        std::vector<float> L, R;
        r.render(t + 5.5, L, R);
        save("demo_shakuhachi.wav", L, R);
    }
    {   // organ: stops added one by one on a held chord (8' principal, + 8' flute, + 4', + 2', + 16'), then the wind
        Rig r;
        r.set("model", kOrgan);
        r.set("r8", 100);
        r.set("level", -12);
        const char* stops[] = {"r8b", "r4", "r2", "r16"};
        for (int k = 0; k < 4; ++k) r.param(2.2 + 2.2 * k, stops[k], 100);
        for (int k = 0; k < 5; ++k) for (float n : {57.f, 64.f, 69.f, 72.f}) r.note(0.2 + 2.2 * k, 2.0, n, 0.7f);
        std::vector<float> L, R;
        r.render(11.8, L, R);
        save("demo_organ_stops.wav", L, R);
    }
    {   // organ wind: a melody over a held pedal, then a big chord on a flexible wind (sag and sway), the tremulant
        Rig r;
        r.set("model", kOrgan);
        r.set("r8", 100);
        r.set("r8b", 80);
        r.set("r4", 70);
        r.set("wind", 95);
        r.set("level", -12);
        r.note(0.2, 8.0, 45, 0.7f);
        const float mel[] = {69, 72, 71, 69, 67, 69};
        for (int k = 0; k < 6; ++k) r.note(0.4 + 0.6 * k, 0.55, mel[k], 0.7f);
        for (float n : {57.f, 60.f, 64.f, 67.f, 72.f, 76.f}) r.note(4.2, 3.6, n, 0.7f);  // sudden chord: the wind sags
        r.param(8.4, "tremolo", 55);
        for (float n : {57.f, 64.f, 69.f}) r.note(8.6, 3.5, n, 0.7f);
        std::vector<float> L, R;
        r.render(13.0, L, R);
        save("demo_organ_wind.wav", L, R);
    }
    {   // accordion: dry -> swing -> wet musette on the same chord, then bellows shake, then the bellows turning
        Rig r;
        r.set("model", kAccordion);
        r.set("r8", 100);
        r.set("r8b", 90);
        r.set("r8c", 90);
        r.set("level", -11);
        const float det[] = {0, 8, 22};
        for (int k = 0; k < 3; ++k) {
            r.param(0.15 + 2.6 * k, "detune", det[k]);
            for (float n : {57.f, 64.f, 69.f}) r.note(0.2 + 2.6 * k, 2.4, n, 0.7f);
        }
        r.param(7.9, "tremolo", 45);
        r.param(7.9, "tremrate", 6.f);
        for (float n : {57.f, 64.f, 69.f}) r.note(8.0, 2.4, n, 0.7f);
        r.param(10.5, "tremolo", 0);
        r.param(10.5, "wind", 100);  // a short bellows: it turns during the long chord
        for (float n : {55.f, 62.f, 67.f, 71.f}) r.note(10.6, 9.0, n, 0.7f);
        std::vector<float> L, R;
        r.render(20.5, L, R);
        save("demo_accordion_musette.wav", L, R);
    }
    {   // harmonium: 8' alone, + celeste, + 16' and 4'; a chord on the pedals' breathing wind
        Rig r;
        r.set("model", kHarmonium);
        r.set("wind", 70);
        r.set("level", -10);
        const char* add[] = {"r8c", "r16", "r4"};
        for (int k = 0; k < 3; ++k) r.param(2.75 + 2.75 * k, add[k], 80);
        for (int k = 0; k < 4; ++k) for (float n : {53.f, 60.f, 65.f, 69.f}) r.note(0.2 + 2.75 * k, 2.6, n, 0.7f);
        std::vector<float> L, R;
        r.render(11.5, L, R);
        save("demo_harmonium_stops.wav", L, R);
    }
    {   // legato (mode Legato): slurred lines on a flute and a clarinet, across the clarinet's break
        for (int m : {kFlute, kClarinet}) {
            Rig r;
            r.set("model", (float)m);
            r.set("mode", 1);
            r.set("glide", 0.04f);
            const float base = m == kFlute ? 69.f : 62.f;
            const float line[] = {0, 2, 3, 5, 7, 8, 7, 5, 3, 7, 12, 10, 8, 7};
            for (int k = 0; k < 14; ++k) r.note(0.2 + 0.45 * k, 0.5, base + line[k], 0.65f);  // overlapping: slurs
            std::vector<float> L, R;
            r.render(7.6, L, R);
            save(std::string("demo_legato_") + (m == kFlute ? "flute" : "clarinet") + ".wav", L, R);
        }
    }
    {   // tour: every model plays the same short figure in its own register
        Rig r;
        double t = 0.2;
        for (int m = 0; m < kNumModels; ++m) {
            const ModelSpec& sp = modelSpec(m);
            r.param(t - 0.1, "model", (float)m);
            const float base = std::round(sp.lo + 0.3f * (sp.hi - sp.lo));
            const float fig[4][2] = {{0, 0.55f}, {3, 0.5f}, {7, 0.6f}, {5, 1.3f}};
            double tt = t;
            for (const auto& x : fig) { r.note(tt, x[1] - 0.05, base + x[0], 0.65f); tt += x[1]; }
            t = tt + 0.9;
        }
        std::vector<float> L, R;
        r.render(t + 1.0, L, R);
        save("demo_tour_of_models.wav", L, R);
    }
}

// ===========================================================================
// spectra: each model at a low and a middle note, p and f, default breath noise: harmonics, centroid, noise ratio
double noiseRatioDb(const std::vector<float>& x, size_t a, double f0) {
    const int n = 32768;
    const auto m = spectrum(x, a, n);
    double h = 0, z = 0;
    for (size_t i = 1; i < m.size(); ++i) {
        const double f = (double)i * 48000.0 / n;
        if (f < 60.0 || f > 12000.0) continue;
        const double k = f / f0, d = std::fabs(k - std::round(k)) * f0;
        if (d < std::max(12.0, 0.04 * f0)) h += m[i] * m[i];
        else z += m[i] * m[i];
    }
    return 10.0 * std::log10(z / std::max(h, 1e-30));
}

void testSpectra() {
    std::printf("[spectra] harmonics (dB re h1), centroid, noise / harmonics ratio (NHR), attack (Life 0, defaults)\n");
    FILE* f = csv("spectra.csv", "model,note,velocity,h1,h2,h3,h4,h5,h6,h7,h8,centroid_hz,nhr_db,attack_ms");
    for (int m = 0; m < kNumModels; ++m) {
        const ModelSpec& s = modelSpec(m);
        if (getenv("MODEL") && std::atoi(getenv("MODEL")) != m) continue;
        for (float note : {std::round(s.lo + 2.f), std::round(0.5f * (s.lo + s.hi))}) {
            for (float vel : {0.4f, 0.9f}) {
                Rig r(1, 48000.0, kSeed);
                r.set("model", (float)m);
                r.set("life", 0);
                r.set("vibrato", 0);
                if (getenv("AIR")) r.set("air", (float)std::atof(getenv("AIR")));
                if (getenv("CHIFF")) r.set("chiff", (float)std::atof(getenv("CHIFF")));
                r.note(0.05, 1.6, note, vel);
                std::vector<float> L, R;
                r.render(1.8, L, R);
                const auto mo = mono(L, R);
                const size_t a = (size_t)(0.9 * 48000);
                const double f0 = midiToHz(folded(m, note));
                const double fm = pitchOf(mo, a, 16384, f0, 48000, 60, 4);
                const double h1 = dftMag(mo, a, 16384, fm, 48000);
                std::printf("  %-13s %3.0f v%.1f:", s.name, note, vel);
                if (f) std::fprintf(f, "%s,%.0f,%.1f", s.name, note, vel);
                for (int k = 1; k <= 8; ++k) {
                    const double hk = db(dftMag(mo, a, 16384, k * fm, 48000) / h1);
                    std::printf(" %5.1f", hk);
                    if (f) std::fprintf(f, ",%.1f", hk);
                }
                const double ce = centroid(mo, a, 16384, 48000), nhr = noiseRatioDb(mo, a, fm);
                const double rm = rms(mo, a, a + 16384);
                double att = -1;
                for (size_t i = (size_t)(0.05 * 48000); i + 240 < mo.size(); i += 48)
                    if (rms(mo, i, i + 240) >= 0.9 * rm) { att = 1000.0 * ((double)i / 48000.0 - 0.05); break; }
                std::printf("  c %5.0f Hz  NHR %5.1f dB  att %4.0f ms\n", ce, nhr, att);
                if (f) std::fprintf(f, ",%.0f,%.1f,%.0f\n", ce, nhr, att);
            }
        }
    }
    if (f) std::fclose(f);
}

// ===========================================================================
// calibrate: output level per model (velocity 0.8 -> -15 dBFS peak) and the pitch residue of organ pipes and free
// reeds -> tables kCalDb, kOrganCal, kFreeCal of Winds.cpp (printed: add them to the current ones)
void testCalibrate() {
    std::printf("[calibrate] corrections to ADD to the tables of Winds.cpp\n  kCalDb (dB):\n");
    const char* rankIds[6] = {"r16", "r8", "r8b", "r8c", "r4", "r2"};
    for (int m = 0; m < kNumModels; ++m) {
        const ModelSpec& s = modelSpec(m);
        std::printf("    {");
        for (int k = 0; k < 7; ++k) {
            const float note = std::round(s.lo + (s.hi - s.lo) * (float)k / 6.f);
            Rig r(1, 48000.0, kSeed);
            plain(r, m);
            r.set("air", 35);
            r.note(0.05, 1.5, note, 0.8f);
            std::vector<float> L, R;
            r.render(1.8, L, R);
            // the sustained part (an attack overshoot of a slow-speaking pipe is not the note's level)
            std::printf("%s%.1f", k ? ", " : "", -15.0 - db(peakOf(L, R, (size_t)(0.6 * 48000), (size_t)(1.5 * 48000))));
        }
        std::printf("},  // %s\n", s.name);
    }
    auto pitchRow = [&](int m, const char* on, float octave, bool organ) {
        std::printf("    {");
        float last = 0.f;
        std::vector<float> row;
        for (int k = 0; k < 7; ++k) {
            const float pp = organ ? 24.f + 11.f * (float)k : 24.f + 14.f * (float)k;
            const float key = pp - octave;
            const ModelSpec& s = modelSpec(m);
            bool ok = key >= s.lo - 12.f && key <= s.hi + 12.f && (!organ || pp <= 96.01f);
            float c = NAN;
            if (ok) {
                Rig r(1, 48000.0, kSeed);
                plain(r, m);
                for (const char* id : rankIds) r.set(id, 0);
                r.set(on, 100);
                r.set("detune", 0);
                r.set("wind", 0);
                r.note(0.05, 1.6, key, 0.8f);
                std::vector<float> L, R;
                r.render(1.7, L, R);
                const auto mo = mono(L, R);
                const double f0 = midiToHz(pp);
                const double fm = pitchOf(mo, (size_t)(0.9 * 48000), 16384, f0, 48000, 70, 4);
                c = (float)(1200.0 * std::log2(fm / f0));
            }
            row.push_back(c);
        }
        for (int k = 0; k < 7; ++k) if (!std::isnan(row[(size_t)k])) { last = row[(size_t)k]; break; }
        for (int k = 0; k < 7; ++k) { if (std::isnan(row[(size_t)k])) row[(size_t)k] = last; else last = row[(size_t)k]; }
        for (int k = 0; k < 7; ++k) std::printf("%s%.1f", k ? ", " : "", row[(size_t)k]);
        std::printf("},  // %s %s\n", modelSpec(m).name, on);
    };
    std::printf("  kOrganCal (cents):\n");
    const float oct[6] = {-12, 0, 0, 0, 12, 24};
    for (int r = 0; r < 6; ++r) pitchRow(kOrgan, rankIds[r], oct[r], true);
    std::printf("  kFreeCal (cents):\n");
    pitchRow(kHarmonium, "r8", 0, false);
    pitchRow(kAccordion, "r8", 0, false);
}

// ===========================================================================
// probe: one note (MODEL, NOTE, VEL, DUR env), its envelope, harmonics, saved to build/winds_wav/probe.wav
void testProbe() {
    const int m = getenv("MODEL") ? std::atoi(getenv("MODEL")) : 0;
    const float note = getenv("NOTE") ? (float)std::atof(getenv("NOTE")) : 60.f;
    const float vel = getenv("VEL") ? (float)std::atof(getenv("VEL")) : 0.8f;
    const double dur = getenv("DUR") ? std::atof(getenv("DUR")) : 1.6;
    Winds::measureNoEar = getenv("NOEAR") != nullptr;
    Rig r(1, 48000.0, kSeed);
    plain(r, m);
    if (getenv("SET")) {  // SET="id=value,id=value"
        std::string all = getenv("SET");
        size_t at = 0;
        while (at < all.size()) {
            size_t e = all.find(',', at);
            if (e == std::string::npos) e = all.size();
            const std::string kv = all.substr(at, e - at);
            const size_t q = kv.find('=');
            if (q != std::string::npos) r.set(kv.substr(0, q), (float)std::atof(kv.c_str() + q + 1));
            at = e + 1;
        }
    }
    r.note(0.05, dur, note, vel);
    if (getenv("BEND")) r.expr(0.3, note, 0.5f, 0.5f, (float)std::atof(getenv("BEND")));
    std::vector<float> L, R;
    r.render(dur + 0.6, L, R);
    const auto mo = mono(L, R);
    if (getenv("FIRST")) {
        std::printf("[probe] first 30 ms, 1 ms peak (dBFS) and max |2nd difference|:\n");
        for (size_t i = (size_t)(0.05 * 48000); i < (size_t)(0.08 * 48000); i += 48) {
            float pk = 0.f, d2 = 0.f;
            for (size_t j = i; j < i + 48; ++j) { pk = std::max(pk, std::fabs(mo[j])); d2 = std::max(d2, std::fabs(mo[j] - 2.f * mo[j - 1] + mo[j - 2])); }
            std::printf("  %4.1f ms: %6.1f  %.2e\n", (double)(i - (size_t)(0.05 * 48000)) / 48.0, db(pk), d2);
        }
    }
    std::printf("[probe] %s note %.2f vel %.2f: 20 ms RMS (dBFS):\n ", modelName(m), note, vel);
    for (size_t i = 0; i + 960 < mo.size(); i += 960) std::printf(" %.0f", db(rms(mo, i, i + 960)));
    const double f0 = midiToHz(folded(m, note));
    const size_t a = (size_t)(std::min(0.9, dur * 0.6) * 48000);
    const double fm = pitchOf(mo, a, 16384, f0, 48000, 70, 4);
    std::printf("\n  pitch %.2f Hz (%+.2f c), harmonics (dB re h1):", fm, 1200 * std::log2(fm / f0));
    const double h1 = dftMag(mo, a, 16384, fm, 48000);
    for (int k = 1; k <= 12; ++k) std::printf(" %.1f", db(dftMag(mo, a, 16384, k * fm, 48000) / h1));
    std::printf("\n  sub f/2 %.1f dB, f/3 %.1f dB, centroid %.0f Hz, peak %.1f dBFS\n", db(dftMag(mo, a, 16384, fm / 2, 48000) / h1),
                db(dftMag(mo, a, 16384, fm / 3, 48000) / h1), centroid(mo, a, 16384, 48000), db(peakOf(L, R)));
    save("probe.wav", L, R);
}

}  // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "quick")) gQuick = true;
        else if (!std::strcmp(argv[i], "only")) { for (++i; i < argc; ++i) gOnly.insert(argv[i]); }
    }
    if (std::system(("mkdir -p " + kWav + " " + kDoc).c_str()) != 0) std::printf("cannot create the output folders\n");
    if (gOnly.count("probe")) testProbe();
    if (gOnly.count("calibrate")) testCalibrate();
    if (want("survey")) testSurvey();
    if (want("pitch")) testPitch();
    if (want("spectra")) testSpectra();
    if (want("organic")) testOrganic();
    if (want("clicks")) testClicks();
    if (want("fuzz")) testFuzz();
    if (want("alloc")) testAlloc();
    if (want("cpu")) testCpu();
    if (want("wind")) testWind();
    if (want("renders")) testRenders();
    std::printf("%s (%d failure%s)\n", gFail ? "FAILED" : "OK", gFail, gFail == 1 ? "" : "s");
    return gFail ? 1 : 0;
}
