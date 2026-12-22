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

/// The note as played by the model (folded into its range).
float folded(int model, float note) {
    const ModelSpec& s = modelSpec(model);
    while (note < s.lo - 12.f) note += 12.f;
    while (note > s.hi + (s.family == kReed ? 0.f : 12.f)) note -= 12.f;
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
    m.speaks = m.ratioF0 > 0.12 && std::fabs(m.cents) < 60.0 && m.sub < -18.0;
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
            std::printf("%s%.1f", k ? ", " : "", -15.0 - db(peakOf(L, R)));
        }
        std::printf("},  // %s\n", s.name);
    }
    auto pitchRow = [&](int m, const char* on, float octave, bool organ) {
        std::printf("    {");
        float last = 0.f;
        std::vector<float> row;
        for (int k = 0; k < 7; ++k) {
            const float pp = 24.f + 14.f * (float)k;
            const float key = pp - octave;
            const ModelSpec& s = modelSpec(m);
            bool ok = key >= s.lo - 12.f && key <= s.hi + 12.f && (!organ || pp <= 92.f);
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
    std::vector<float> L, R;
    r.render(dur + 0.6, L, R);
    const auto mo = mono(L, R);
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
    if (want("spectra")) testSpectra();
    std::printf("%s (%d failure%s)\n", gFail ? "FAILED" : "OK", gFail, gFail == 1 ? "" : "s");
    return gFail ? 1 : 0;
}
