// Penombre — tests, measurements and renders of the "Resonators" engine (docs/resonators/README.md).
//   build/tools/penombre_test_resonators [quick] [only <test> ...]      (run from the repository root)
// Writes the measurement tables docs/resonators/*.csv and the demonstration WAVs build/resonators_wav/*.wav
// (MP3s: tests/engines/resonators/make_mp3.sh).
#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <new>
#include <set>

#include "ResonatorsRig.h"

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

using namespace rrig;
using namespace pnb::resonators;

const std::string kWav = "build/resonators_wav/";
const std::string kDoc = "docs/resonators/";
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
    std::printf("  %-36s peak %6.1f dBFS\n", name.c_str(), db(pk));
    CHECK(pnbtest::stats(L).finite && pnbtest::stats(R).finite, "%s not finite", name.c_str());
    CHECK(pk < 0.97f, "%s clips (%.2f)", name.c_str(), pk);
}
const char* kShort[kNumModels] = {"bell", "handbell", "bowl", "glass", "tamtam", "operagong", "plate", "framedrum",
                                  "timpani", "slitdrum", "lithophone"};
/// A typical note and the playable range of each model
const float kTypical[kNumModels] = {55, 72, 62, 76, 31, 65, 55, 45, 45, 60, 69};
const float kLo[kNumModels] = {36, 60, 45, 55, 19, 53, 36, 36, 36, 48, 48};
const float kHi[kNumModels] = {88, 100, 86, 98, 52, 86, 86, 64, 59, 86, 98};

/// A clean single object: Life 0, new instrument, no sympathy, nothing on the release.
void plain(Rig& r, int model) {
    r.set("model", (float)model);
    r.set("life", 0);
    r.set("wear", 0);
    r.set("sympathy", 0);
}

// ===========================================================================
// calibrate: peak of a velocity-0.8 note across the range -> trim tables (dB) for ResonatorModels.cpp
void testCalibrate() {
    std::printf("[calibrate] peak at velocity 0.8 (dBFS) and trims to paste into levelTrim()\n");
    for (int pass = 0; pass < 2; ++pass) {
        const bool rub = pass == 1;
        std::printf("  %s\n", rub ? "kRub" : "kTrim");
        for (int m = 0; m < kNumModels; ++m) {
            std::printf("        {");
            for (int k = 0; k < 8; ++k) {
                // the mean over a few neighbouring keys (each object of the set is a little different)
                double acc = 0.0;
                int cnt = 0;
                for (int d = -2; d <= 2; d += rub ? 2 : 1) {
                    const float note = std::clamp(24.f + 12.f * (float)k + (float)d, kLo[m], kHi[m]);
                    Rig r;
                    plain(r, m);
                    r.set("excite", rub ? 2.f : 1.f);
                    const double dur = rub ? 6.0 : 0.5;
                    r.note(0.02, dur, note, 0.8f);
                    std::vector<float> L, R;
                    r.render(rub ? 6.0 : 1.0, L, R);
                    const size_t a = rub ? (size_t)(4.0 * 48000) : 0, b = L.size();
                    const double pk = db(peakOf(L, R, a, b));
                    acc += db(levelTrim(m, note, rub)) + (-15.0 - pk);
                    ++cnt;
                }
                std::printf("%s%.1ff", k ? ", " : "", std::clamp(acc / cnt, -40.0, 40.0));
            }
            std::printf("},  // %s\n", modelName(m));
        }
    }
}

// ===========================================================================
// level: a velocity-0.8 strike of each model at its typical note, and the velocity response
void testLevel() {
    std::printf("[level] peak (dBFS) of a velocity-0.8 strike, typical note; velocity 0.2 / 0.5 / 1.0\n");
    FILE* f = csv("level.csv", "model,note,v02_db,v05_db,v08_db,v10_db,centroid02,centroid08,centroid10");
    for (int m = 0; m < kNumModels; ++m) {
        double pk[4], cen[4];
        const float vels[4] = {0.2f, 0.5f, 0.8f, 1.0f};
        for (int k = 0; k < 4; ++k) {
            Rig r;
            plain(r, m);
            r.set("excite", 1);
            r.note(0.02, 0.6, kTypical[m], vels[k]);
            std::vector<float> L, R;
            r.render(1.2, L, R);
            pk[k] = db(peakOf(L, R));
            cen[k] = centroid(mono(L, R), 960, 4096, 48000);
        }
        std::printf("  %-16s %5.1f %5.1f %5.1f %5.1f dBFS   centroid %6.0f / %6.0f / %6.0f Hz\n", modelName(m), pk[0], pk[1],
                    pk[2], pk[3], cen[0], cen[2], cen[3]);
        if (f) std::fprintf(f, "%s,%.0f,%.2f,%.2f,%.2f,%.2f,%.0f,%.0f,%.0f\n", kShort[m], kTypical[m], pk[0], pk[1], pk[2], pk[3],
                            cen[0], cen[2], cen[3]);
        CHECK(std::fabs(pk[2] + 15.0) < 3.0, "%s: level %.1f dBFS at velocity 0.8", modelName(m), pk[2]);
        CHECK(pk[0] < pk[1] && pk[1] < pk[2] && pk[2] < pk[3], "%s: level not increasing with velocity", modelName(m));
        CHECK(cen[3] > cen[0], "%s: not brighter when played harder", modelName(m));
    }
    if (f) std::fclose(f);
}

// ===========================================================================
// pitch: frequency of the partial that carries the pitch vs the target, across the range, fractional notes
void testPitch() {
    std::printf("[pitch] the pitch partial (cents from the target), Life 0, Wear 0, Beating 0\n");
    FILE* f = csv("pitch.csv", "model,note,target_hz,measured_hz,cents");
    double worst = 0;
    for (int m = 0; m < kNumModels; ++m) {
        double mw = 0;
        const float step = gQuick ? 11.3f : 5.37f;
        for (float note = kLo[m] + 0.31f; note <= kHi[m]; note += step) {
            Rig r;
            plain(r, m);
            r.set("excite", 1);
            r.set("beating", 0);
            r.set("bloom", 0);
            r.set("glide", 0);
            r.note(0.02, 3.0, note, 0.5f);
            std::vector<float> L, R;
            r.render(1.6, L, R);
            const auto mo = mono(L, R);
            if (m == kGlassHarmonica) r.set("rubspeed", 0);   // the glass turns slowly: no rotating-pattern sidebands
            const double tgt = midiToHz(note + r.eng.organic().keyCents(note) * 0.01f) * pitchPartial(m);
            const size_t n = (size_t)std::min(48000.0, std::max(8192.0, 48000.0 * 60.0 / tgt));
            const double fm = peakFreq(mo, 4800, std::min(n, mo.size() - 4800), tgt, 48000);
            const double c = 1200.0 * std::log2(fm / tgt);
            if (f) std::fprintf(f, "%s,%.2f,%.3f,%.3f,%.3f\n", kShort[m], note, tgt, fm, c);
            mw = std::max(mw, std::fabs(c));
        }
        std::printf("  %-16s worst %.2f ct\n", modelName(m), mw);
        worst = std::max(worst, mw);
    }
    if (f) std::fclose(f);
    CHECK(worst < 1.0, "pitch error %.2f ct", worst);
}

}  // namespace

int main(int argc, char** argv) {
    for (int a = 1; a < argc; ++a) {
        if (!std::strcmp(argv[a], "quick")) gQuick = true;
        else if (!std::strcmp(argv[a], "only")) {
            for (++a; a < argc; ++a) gOnly.insert(argv[a]);
        }
    }
    if (std::system(("mkdir -p " + kWav + " " + kDoc).c_str()) != 0) return 2;
    if (gOnly.count("calibrate")) testCalibrate();
    if (want("level")) testLevel();
    if (want("pitch")) testPitch();
    std::printf("%s (%d)\n", gFail ? "FAILED" : "ALL PASSED", gFail);
    return gFail ? 1 : 0;
}
