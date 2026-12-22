// Penombre — tests, measurements and renders of the "Resonators" engine (docs/resonators/README.md).
//   build/tools/penombre_test_resonators [quick] [only <test> ...]      (run from the repository root)
// Tests: calibrate (on demand) level pitch partials contact organic bloom glide rub sympathy clicks fuzz alloc cpu renders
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

/// Pitch of a partial as the power-weighted mean frequency within +-20 cents of f (the perceived pitch of a beating
/// doublet), on the louder channel.
double pitchMean(const std::vector<float>& L, const std::vector<float>& R, size_t a, size_t n, double f) {
    const std::vector<float>& X = dftMag(L, a, n, f, 48000) >= dftMag(R, a, n, f, 48000) ? L : R;
    double s = 0, w = 0;
    for (double c = -20.0; c <= 20.0; c += 0.5) {
        const double fc = f * std::pow(2.0, c / 1200.0);
        const double m = dftMag(X, a, n, fc, 48000);
        s += m * m * fc;
        w += m * m;
    }
    return w > 0 ? s / w : f;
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
            if (m == kGlassHarmonica) r.set("rubspeed", 0);   // the glass turns slowly: no rotating-pattern sidebands
            r.note(0.02, 3.0, note, 0.5f);
            std::vector<float> L, R;
            r.render(1.6, L, R);
            const double tgt = midiToHz(note + r.eng.organic().keyCents(note) * 0.01f) * pitchPartial(m);
            const size_t n = (size_t)std::min(72000.0, std::max(24000.0, 48000.0 * 60.0 / tgt));
            const double fm = pitchMean(L, R, 4800, std::min(n, L.size() - 4800), tgt);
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


// ===========================================================================
// partials: frequencies, levels and T60 of the partials vs the published / computed series
/// T60 (s) of a partial from its windowed-DFT envelope: least-squares slope of dB vs time, from t0 while within 35 dB
/// of its start.
double partialT60(const std::vector<float>& x, double f, double t0, double t1, double& startDb) {
    const bool shortSound = t1 < 3.0;
    const size_t n = shortSound ? 4096 : 8192, hop = shortSound ? 512 : 4096;
    std::vector<double> tt, vv;
    for (size_t a = (size_t)(t0 * 48000); a + n < std::min(x.size(), (size_t)(t1 * 48000)); a += hop) {
        const double v = db(dftMag(x, a, n, f, 48000));
        if (tt.empty()) startDb = v;
        if (v < startDb - 35.0 || v < -140.0) break;
        tt.push_back((double)a / 48000.0);
        vv.push_back(v);
    }
    if (tt.size() < 3) return 0.0;
    const double mt = meanOf(tt), mv = meanOf(vv);
    double sxy = 0, sxx = 0;
    for (size_t i = 0; i < tt.size(); ++i) { sxy += (tt[i] - mt) * (vv[i] - mv); sxx += (tt[i] - mt) * (tt[i] - mt); }
    const double slope = sxy / std::max(sxx, 1e-12);
    return slope < -1e-6 ? -60.0 / slope : 999.0;
}

/// published: the ratio given in the literature (0: none); approx: where the model's mode is expected
struct PartialRef { const char* name; double approx; double published; };

void measurePartials(FILE* f, int model, float note, int profile, const char* label, const std::vector<PartialRef>& refs,
                     double secs) {
    Rig r;
    plain(r, model);
    r.set("excite", 1);
    r.set("beating", 0);
    r.set("bloom", 0);
    r.set("profile", (float)profile);
    r.note(0.02, secs, note, 0.8f);
    std::vector<float> modeF, modeT;
    r.hook = [&](double, Resonators& e) {
        if (!modeF.empty()) return;
        const int vi = e.voiceIndexOf(note);
        if (vi >= 0)
            for (int i = 0; i < e.voice(vi).numModes(); ++i) {
                modeF.push_back(e.voice(vi).modeFreq(i));
                modeT.push_back(e.voice(vi).modeT60(i));
            }
    };
    std::vector<float> L, R;
    r.render(secs, L, R);
    const double f0 = midiToHz(note + r.eng.organic().keyCents(note) * 0.01f);
    const double base = pitchPartial(model) / 1.0;
    (void)base;
    std::printf("  %s (note %.0f, %.1f Hz, %zu modes)\n", label, note, f0, modeF.size());
    std::printf("    %-12s %8s %8s %8s %7s %7s %7s\n", "partial", "publ.", "model", "meas.", "cents", "dB", "T60 s");
    for (size_t k = 0; k < refs.size(); ++k) {
        // the designed mode nearest to the expected ratio (the key's own casting moves it a few cents)
        const double fa = f0 * refs[k].approx;
        double fd = fa, bc = 1e9, td = 0.0;
        for (size_t i = 0; i < modeF.size(); ++i) {
            const double c = std::fabs(1200.0 * std::log2(modeF[i] / fa));
            if (c < bc) { bc = c; fd = modeF[i]; td = modeT[i]; }
        }
        // each channel: the two microphones can sit on opposite lobes of a high-order mode
        const size_t n = (size_t)std::min(96000.0, std::max(16384.0, 48000.0 * 40.0 / fd));
        const size_t len = std::min(n, L.size() - 2400);
        const double aL = dftMag(L, 2400, len, fd, 48000), aR = dftMag(R, 2400, len, fd, 48000);
        const std::vector<float>& X = aL >= aR ? L : R;
        const double fm = peakFreq(X, 2400, len, fd, 48000, 6);
        const double c = 1200.0 * std::log2(fm / fd);
        const double lv = db(std::sqrt(0.5 * (std::pow(dftMag(L, 960, 8192, fm, 48000), 2) + std::pow(dftMag(R, 960, 8192, fm, 48000), 2))));
        double sdb = 0;
        const double t60 = partialT60(X, fm, 0.06, secs, sdb);
        std::printf("    %-12s %8.3f %8.3f %8.3f %7.2f %7.1f %7.2f\n", refs[k].name, refs[k].published, fd / f0, fm / f0, c, lv,
                    t60);
        if (f) std::fprintf(f, "%s,%s,%.4f,%.4f,%.4f,%.3f,%.2f,%.3f\n", label, refs[k].name, refs[k].published, fd / f0, fm / f0,
                            c, lv, t60);
        CHECK(bc < 60.0, "%s %s: no mode near %.3f", label, refs[k].name, refs[k].approx);
        // (a weak or very short-lived mode is too wide to read to a cent: e.g. the timpani (0,1), T60 0.22 s = 10 Hz wide)
        if (lv > -60.0 && td > 0.5) CHECK(std::fabs(c) < 1.0, "%s %s: partial off its design by %.2f cents", label, refs[k].name, c);
    }
}

void testPartials() {
    std::printf("[partials] partial series (Beating 0, Life 0, Wear 0, velocity 0.8): frequency, level at the attack, T60\n");
    FILE* f = csv("partials.csv", "object,partial,published_ratio,model_ratio,measured_ratio,cents,level_db,t60_s");
    // church bell, minor third: ratios to the strike note (Fletcher & Rossing 1998, tab. 21.1)
    measurePartials(f, kChurchBell, 55.f, kMinorThird, "bell_minor",
                    {{"hum", 0.5, 0.5}, {"prime", 1.0, 1.0}, {"tierce", 1.183, 1.183}, {"quint", 1.506, 1.506},
                     {"nominal", 2.0, 2.0}, {"deciem", 2.514, 2.514}, {"undeciem", 2.662, 2.662}, {"duodecime", 3.011, 3.011},
                     {"upper oct.", 4.166, 4.166}, {"(7,1)", 5.433, 5.433}, {"(8,1)", 6.796, 6.796}},
                    gQuick ? 8.0 : 20.0);
    measurePartials(f, kChurchBell, 55.f, kMajorThird, "bell_major",
                    {{"hum", 0.5, 0.5}, {"prime", 1.0, 1.0}, {"tierce", 1.25, 1.25}, {"quint", 1.495, 1.5}, {"nominal", 2.0, 2.0}},
                    8.0);
    measurePartials(f, kHandbell, 72.f, 0, "handbell",
                    {{"(2,0)", 1.0, 1.0}, {"(3,0)", 3.0, 3.0}, {"(4,0)", 5.42, 0}, {"(5,0)", 8.45, 0}}, 8.0);
    measurePartials(f, kSingingBowl, 57.f, 0, "bowl",
                    {{"(2,0)", 1.0, 1.0}, {"(3,0)", 2.74, 0}, {"(4,0)", 5.13, 0}, {"(5,0)", 8.16, 0}}, gQuick ? 8.0 : 20.0);
    // timpani: (1,1) principal, then (2,1) .. (5,1): Rossing's measured 1.50, 1.98, 2.44, 2.89 (model: air loading)
    measurePartials(f, kTimpani, 45.f, 0, "timpani",
                    {{"(1,1)", 1.0, 1.0}, {"(2,1)", 1.4983, 1.50}, {"(3,1)", 1.9764, 1.98}, {"(4,1)", 2.4393, 2.44},
                     {"(5,1)", 2.8916, 2.89}, {"(0,1)", 0.88, 0}},
                    4.0);
    // frame drum (light air loading) next to the ideal membrane 1 : 1.593 : 2.136 : 2.295 (Bessel zeros)
    measurePartials(f, kFrameDrum, 45.f, 0, "framedrum",
                    {{"(0,1)", 1.0, 1.0}, {"(1,1)", 1.70, 1.593}, {"(2,1)", 2.33, 2.136}, {"(0,2)", 2.53, 2.295}}, 1.5);
    // tam-tam: free circular plate (Leissa, nu = 0.33): 1 : 1.723 : 2.327 : 3.898 : 4.091
    measurePartials(f, kTamTam, 31.f, 0, "tamtam",
                    {{"(2,0)", 1.0, 1.0}, {"(0,1)", 1.7235, 1.73}, {"(3,0)", 2.3269, 2.33}, {"(1,1)", 3.898, 3.91}},
                    gQuick ? 6.0 : 12.0);
    if (f) std::fclose(f);
}

// ===========================================================================
// contact: contact time and peak force vs velocity and hardness
void testContact() {
    std::printf("[contact] contact time (ms) at velocity 0.2 / 0.5 / 0.8 / 1.0 (hardness 50 %%), and at hardness 0 / 100 (v 0.8)\n");
    FILE* f = csv("contact.csv", "model,v02_ms,v05_ms,v08_ms,v10_ms,hard0_ms,hard100_ms");
    for (int m = 0; m < kNumModels; ++m) {
        double ct[6];
        const float vel[6] = {0.2f, 0.5f, 0.8f, 1.0f, 0.8f, 0.8f};
        const float hard[6] = {50, 50, 50, 50, 0, 100};
        for (int k = 0; k < 6; ++k) {
            Rig r;
            plain(r, m);
            r.set("excite", 1);
            r.set("hardness", hard[k]);
            r.on(0.02, kTypical[m], vel[k]);
            float c = 0;
            int vi = -1;
            r.hook = [&](double, Resonators& e) {
                if (vi < 0) vi = e.voiceIndexOf(kTypical[m]);
                if (vi >= 0) c = e.voice(vi).contactTime();
            };
            std::vector<float> L, R;
            r.render(0.15, L, R);
            ct[k] = 1000.0 * c;
        }
        std::printf("  %-16s %6.2f %6.2f %6.2f %6.2f   %6.2f %6.2f\n", modelName(m), ct[0], ct[1], ct[2], ct[3], ct[4], ct[5]);
        if (f) std::fprintf(f, "%s,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f\n", kShort[m], ct[0], ct[1], ct[2], ct[3], ct[4], ct[5]);
        CHECK(ct[3] <= ct[0] + 1e-3, "%s: contact does not shorten with velocity", modelName(m));
        CHECK(ct[5] < ct[4], "%s: harder beater is not shorter", modelName(m));
    }
    if (f) std::fclose(f);
}

/// Spectral centroid of a stereo signal (power of both channels).
double centroid2(const std::vector<float>& L, const std::vector<float>& R, size_t a, int n) {
    const auto ml = spectrum(L, a, n), mr = spectrum(R, a, n);
    double s = 0, w = 0;
    for (size_t i = 1; i < ml.size(); ++i) {
        const double f = (double)i * 48000.0 / n;
        if (f < 40.0 || f > 16000.0) continue;
        const double p = ml[i] * ml[i] + mr[i] * mr[i];
        s += f * p;
        w += p;
    }
    return w > 0 ? s / w : 0.0;
}

// ===========================================================================
// organic: 8 identical notes (Life 50, 0, 100): spectral centroid, pitch, level
void testOrganic() {
    std::printf("[organic] 8 identical strikes (velocity 0.7, damped between notes): spread of centroid, pitch, level\n");
    FILE* f = csv("organic.csv", "model,life,note_index,centroid_hz,pitch_cents,peak_db");
    const int models[] = {kChurchBell, kSingingBowl, kHandbell, kTimpani, kGlassHarmonica, kSlitDrum, kLithophone, kTamTam};
    for (int m : models) {
        for (float life : {50.f, 0.f, 100.f}) {
            if (gQuick && life == 100.f) continue;
            Rig r;
            const bool rub = m == kGlassHarmonica;   // the glass harmonica is measured as it is played: rubbed
            r.set("model", (float)m);
            r.set("excite", rub ? 2.f : 1.f);
            r.set("life", life);
            r.set("sympathy", 0);
            r.set("damper", 100);
            const double gap = rub ? 3.0 : 1.6;
            const float note = kTypical[m];
            for (int k = 0; k < 8; ++k) r.note(0.05 + gap * k, rub ? 2.0 : 1.0, note, 0.7f);
            std::vector<float> L, R;
            r.render(0.05 + gap * 8, L, R);
            std::vector<double> cs, ps, ls;
            const double ft = midiToHz(note + r.eng.organic().keyCents(note) * 0.01f) * pitchPartial(m);
            for (int k = 0; k < 8; ++k) {
                const size_t a = (size_t)((0.05 + gap * k + (rub ? 1.2 : 0.0)) * 48000);
                cs.push_back(centroid2(L, R, a, 8192));
                ps.push_back(1200.0 * std::log2(pitchMean(L, R, a + 2400, rub ? 24000 : 36000, ft) / ft));
                ls.push_back(db(peakOf(L, R, a, a + 24000)));
                if (f) std::fprintf(f, "%s,%.0f,%d,%.1f,%.3f,%.2f\n", kShort[m], life, k, cs.back(), ps.back(), ls.back());
            }
            const double cm = meanOf(cs), csd = stdOf(cs) / cm, psd = stdOf(ps), lsd = stdOf(ls);
            double pr = *std::max_element(ps.begin(), ps.end()) - *std::min_element(ps.begin(), ps.end());
            std::printf("  %-16s Life %3.0f %%: centroid %6.0f Hz std %.2f %%, pitch std %.2f ct (range %.2f), level std %.2f dB\n",
                        modelName(m), life, cm, 100.0 * csd, psd, pr, lsd);
            if (life == 50.f) {
                // a rubbed glass sings its (2,0) mode alone: its notes differ in level and onset, not in centroid
                if (m == kGlassHarmonica) CHECK(lsd > 0.2, "%s: rubbed notes all alike (level std %.2f dB)", modelName(m), lsd);
                else CHECK(csd > 0.008 && csd < 0.031, "%s: centroid spread %.2f %% at Life 50", modelName(m), 100 * csd);
                CHECK(psd < 2.0 && pr < 3.0, "%s: pitch spread %.2f ct (range %.2f) at Life 50", modelName(m), psd, pr);
            }
            if (life == 0.f) CHECK(csd < 1e-4 && pr < 0.02, "%s: Life 0 notes differ (%.4f %%, %.3f ct)", modelName(m), 100 * csd, pr);
        }
    }
    if (f) std::fclose(f);
}

// ===========================================================================
// bloom: tam-tam struck softly and hard: the high band blooms after a hard strike (nonlinear cascade); energy balance
void testBloom() {
    std::printf("[bloom] tam-tam G1, pp and ff: high band (2-8 kHz) against the whole sound over time; energy balance\n");
    FILE* f = csv("bloom.csv", "velocity,time_s,high_db,total_db,high_minus_total_db,nl_share");
    double bright[2] = {0, 0}, rise[2] = {0, 0}, tPeak[2] = {0, 0};
    const float vels[2] = {0.25f, 1.0f};
    for (int k = 0; k < 2; ++k) {
        Rig r;
        plain(r, kTamTam);
        r.set("excite", 1);
        r.on(0.02, 31.f, vels[k]);
        int vi = -1;
        double eMaxRise = 0.0, ePrev = -1.0, nlMax = 0.0;
        r.hook = [&](double t, Resonators& e) {
            if (vi < 0) vi = e.voiceIndexOf(31.f);
            if (vi < 0) return;
            const auto& v = e.voice(vi);
            const double E = v.totalEnergy() + v.nlEnergy();
            if (t > 0.1 && ePrev > 0.0) eMaxRise = std::max(eMaxRise, (E - ePrev) / ePrev);
            ePrev = E;
            nlMax = std::max(nlMax, (double)v.nlEnergy() / std::max(1e-30, (double)v.totalEnergy()));
        };
        std::vector<float> L, R;
        r.render(4.0, L, R);
        const auto mo = mono(L, R);
        const auto hb = bandEnvelope(mo, 2000, 8000, 48000, 2400);   // 50-ms windows
        const auto tb = bandEnvelope(mo, 20, 20000, 48000, 2400);
        const double h0 = hb[2], d0 = hb[2] - tb[2];   // 0.1 s
        double best = -1e9;
        for (size_t i = 2; i < hb.size(); ++i) {
            if (hb[i] > best) { best = hb[i]; tPeak[k] = 0.05 * (double)i; }
            if (f) std::fprintf(f, "%.2f,%.2f,%.2f,%.2f,%.2f,0\n", vels[k], 0.05 * (double)i, hb[i] - h0, tb[i] - tb[2], hb[i] - tb[i] - d0);
        }
        rise[k] = best - h0;
        bright[k] = (hb[30] - tb[30]) - d0;   // at 1.5 s
        std::printf("  velocity %.2f: high band peaks %+.1f dB at %.2f s; brightness (high - whole) at 1.5 s %+.1f dB; "
                    "stretching energy up to %.1f %%; largest energy rise %.1e\n", vels[k], rise[k], tPeak[k], bright[k],
                    100 * nlMax, eMaxRise);
        CHECK(eMaxRise < 5e-3, "energy rises without input (%.2e)", eMaxRise);
    }
    if (f) std::fclose(f);
    // linear plates darken as they ring (high modes die first); a fortissimo stroke keeps blooming into the highs
    CHECK(bright[1] > bright[0] + 6.0, "no nonlinear bloom (brightness %+.1f dB ff vs %+.1f dB pp)", bright[1], bright[0]);
    CHECK(rise[1] > rise[0], "the high band does not rise more after a hard stroke");
}

// ===========================================================================
// glide: opera gong struck hard: pitch of the main mode against time (Pitch glide +50 % and -50 %)
void testGlide() {
    std::printf("[glide] opera gong F4, pitch of the main mode (cents from its small-amplitude pitch) after a strike\n");
    FILE* f = csv("glide.csv", "glide,velocity,time_s,cents");
    for (float g : {50.f, -50.f}) {
        for (float vel : {1.0f, 0.3f}) {
            Rig r;
            plain(r, kOperaGong);
            r.set("excite", 1);
            r.set("glide", g);
            r.set("beating", 0);
            r.on(0.02, 65.f, vel);
            std::vector<float> L, R;
            r.render(2.5, L, R);
            const auto mo = mono(L, R);
            const double f0 = midiToHz(65.f + r.eng.organic().keyCents(65.f) * 0.01f);
            double c0 = 0, cEnd = 0;
            for (double t = 0.04; t < 2.3; t += 0.1) {
                const double c = 1200.0 * std::log2(peakFreq(mo, (size_t)(t * 48000), 4096, f0, 48000, 400) / f0);
                if (t < 0.05) c0 = c;
                cEnd = c;
                if (f) std::fprintf(f, "%.0f,%.1f,%.2f,%.2f\n", g, vel, t, c);
            }
            std::printf("  glide %+4.0f %%, velocity %.1f: %+6.1f ct at 40 ms -> %+5.1f ct at 2.2 s\n", g, vel, c0, cEnd);
            if (vel == 1.0f) CHECK(g > 0 ? c0 < -30.0 : c0 > 30.0, "no pitch glide (%.1f ct)", c0);
            CHECK(std::fabs(cEnd) < 6.0, "the glide does not settle (%.1f ct)", cEnd);
        }
    }
    if (f) std::fclose(f);
}

// ===========================================================================
// rub: singing bowl and glass harmonica rubbed: build-up, steady level, rotating beat, chatter
double buildUp(const std::vector<float>& L, const std::vector<float>& R, double t0, double steadyFrom, double steadyTo, double& steadyDb) {
    const size_t a = (size_t)(steadyFrom * 48000), b = (size_t)(steadyTo * 48000);
    steadyDb = db(rms(mono(L, R), a, b));
    const auto mo = mono(L, R);
    for (size_t i = (size_t)(t0 * 48000); i + 2400 < mo.size(); i += 480)
        if (db(rms(mo, i, i + 2400)) > steadyDb - 6.0) return (double)i / 48000.0 - t0;
    return -1;
}

void testRub() {
    std::printf("[rub] rubbed objects: time to -6 dB of the steady level, steady peak, rotating beat, chatter\n");
    FILE* f = csv("rub.csv", "case,buildup_s,steady_peak_db,beat_hz,expected_beat_hz,chatter");
    struct C { const char* name; int model; float note; int excite; float speed, press; } cs[] = {
        {"bowl, defaults", kSingingBowl, 57.f, 2, 45.f, 45.f},
        {"bowl, light fast rub", kSingingBowl, 57.f, 2, 95.f, 10.f},
        {"bowl, fast rub", kSingingBowl, 57.f, 2, 75.f, 45.f},
        {"bowl, struck then rubbed", kSingingBowl, 57.f, 3, 45.f, 45.f},
        {"glass harmonica", kGlassHarmonica, 76.f, 2, 45.f, 45.f},
        {"bowed tam-tam", kTamTam, 31.f, 2, 45.f, 45.f},
        {"bowed bell plate", kBellPlate, 55.f, 2, 45.f, 45.f},
        {"rubbed frame drum (moan)", kFrameDrum, 45.f, 2, 45.f, 45.f},
        {"bowed handbell", kHandbell, 72.f, 2, 45.f, 45.f},
    };
    for (const C& c : cs) {
        Rig r;
        plain(r, c.model);
        r.set("excite", (float)c.excite);
        r.set("rubspeed", c.speed);
        r.set("pressure", c.press);
        r.on(0.05, c.note, 0.8f);
        int vi = -1, chatter = 0;
        r.hook = [&](double, Resonators& e) {
            if (vi < 0) vi = e.voiceIndexOf(c.note);
            if (vi >= 0) chatter = e.voice(vi).chatterCount();
        };
        std::vector<float> L, R;
        r.render(10.0, L, R);
        double steady;
        const double tb = buildUp(L, R, 0.05, 7.0, 10.0, steady);
        const double pk = db(peakOf(L, R, (size_t)(7.0 * 48000), L.size()));
        // the beat: spectrum of the 10-ms RMS envelope over the steady part
        const auto mo = mono(L, R);
        std::vector<float> env;
        for (size_t i = (size_t)(7.0 * 48000); i + 480 <= mo.size(); i += 480) env.push_back((float)rms(mo, i, i + 480));
        double mean = 0; for (float x : env) mean += x; mean /= std::max<size_t>(1, env.size());
        for (float& x : env) x -= (float)mean;
        double bestA = 0, beat = 0;
        for (double hz = 0.4; hz < 20.0; hz += 0.02) {
            const double a = dftMag(env, 0, env.size(), hz, 100.0);
            if (a > bestA) { bestA = a; beat = hz; }
        }
        double expect = 0.0;
        if (c.model == kSingingBowl) {
            const double f0 = midiToHz(c.note), R0 = std::min(0.3, std::max(0.03, 25.0 / f0));
            expect = 2.0 * 2.0 * (0.06 * std::pow(20.0, c.speed / 100.0) * 0.7 * (0.85 + 0.25 * 0.8)) / (2.0 * kPiD * R0);
        }
        std::printf("  %-28s build-up %5.2f s, steady peak %6.1f dBFS, envelope beat %5.2f Hz (rotation: %4.2f), chatter %d\n",
                    c.name, tb, pk, beat, expect, chatter);
        if (f) std::fprintf(f, "\"%s\",%.3f,%.2f,%.3f,%.3f,%d\n", c.name, tb, pk, beat, expect, chatter);
        if (c.press < 20.f) {
            // too light for that speed: the bowl hardly catches (as with a real stick)
            CHECK(tb < 0 || tb > 5.0, "%s: catches too easily (%.2f s)", c.name, tb);
            continue;
        }
        CHECK(tb >= 0 && tb < 8.0, "%s: does not sing", c.name);
        if (c.speed == 45.f) CHECK(pk < -6.0 && pk > -26.0, "%s: steady level %.1f dBFS", c.name, pk);
        else CHECK(pk < -1.0, "%s: too loud (%.1f dBFS)", c.name, pk);
        // the stick meeting a bowl that already rings in another orientation bounces (rattles) before it locks on
        if (c.excite == 3) CHECK(chatter > 0, "%s: the stick should rattle on the ringing bowl", c.name);
    }
    if (f) std::fclose(f);
}

// ===========================================================================
// sympathy: neighbours tuned to the chord ring after a chord tone, hardly after a foreign note
void testSympathy() {
    std::printf("[sympathy] bowls tuned to C-E-G (Sympathy 100 %%): residual after the struck bowl is damped\n");
    FILE* f = csv("sympathy.csv", "note,in_chord,residual_db");
    double res[2];
    const float notes[2] = {60.f, 61.f};
    for (int k = 0; k < 2; ++k) {
        Rig r;
        plain(r, kSingingBowl);
        r.set("excite", 1);
        r.set("sympathy", 100);
        r.set("damper", 100);
        r.harmony(0.0, {60.f, 64.f, 67.f});
        r.note(0.05, 0.8, notes[k], 0.8f);
        std::vector<float> L, R;
        r.render(2.5, L, R);
        res[k] = db(rms(mono(L, R), (size_t)(1.4 * 48000), (size_t)(2.4 * 48000)));
        std::printf("  note %.0f (%s): residual %.1f dBFS rms\n", notes[k], k ? "foreign" : "chord tone", res[k]);
        if (f) std::fprintf(f, "%.0f,%d,%.2f\n", notes[k], k == 0, res[k]);
    }
    if (f) std::fclose(f);
    CHECK(res[0] > res[1] + 6.0, "sympathetic ring not selective (%.1f vs %.1f dB)", res[0], res[1]);
    CHECK(res[0] > -70.0, "no sympathetic ring (%.1f dB)", res[0]);
}

// ===========================================================================
// clicks: largest jump of the second difference, relative to its local median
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
        if (w[k] > 1e-4) worst = std::max(worst, w[k] / med);
    }
    return worst;
}

void testClicks() {
    std::printf("[clicks] largest local jump of the second difference (x median of its +-60 ms), lower is smoother\n");
    FILE* f = csv("clicks.csv", "situation,score");
    auto report = [&](const char* name, const std::vector<float>& L, const std::vector<float>& R, double limit) {
        const double sc = std::max(clickScore(L, 0, L.size()), clickScore(R, 0, R.size()));
        std::printf("  %-36s %6.1f\n", name, sc);
        if (f) std::fprintf(f, "%s,%.2f\n", name, sc);
        CHECK(sc < limit, "%s: click score %.1f", name, sc);
    };
    {   // voice stealing: 4 voices, 20 bells
        Rig r;
        r.set("model", kChurchBell);
        r.set("voices", 4);
        for (int k = 0; k < 20; ++k) r.note(0.05 + 0.3 * k, 0.25, 55.f + (float)((k * 5) % 17), 0.75f);
        std::vector<float> L, R;
        r.render(8.0, L, R);
        report("voice stealing (bells, 4 voices)", L, R, 40.0);
        save("click_stealing.wav", L, R);
    }
    for (int m : {kHandbell, kFrameDrum, kTimpani, kSlitDrum, kSingingBowl}) {   // releases damped by the hand
        // (measured around the note-offs only: a strike after silence is a real transient, not a click)
        Rig r;
        r.set("model", (float)m);
        r.set("damper", 80);
        const double dur = (m == kHandbell || m == kSingingBowl) ? 0.3 : 0.06;
        for (int k = 0; k < 6; ++k) r.note(0.05 + 0.6 * k, dur, kTypical[m] + 2.f * (float)k, 0.8f);
        std::vector<float> L, R;
        r.render(4.5, L, R);
        double sc = 0;
        for (int k = 0; k < 6; ++k) {
            const size_t off = (size_t)((0.05 + dur + 0.6 * k) * 48000);
            sc = std::max(sc, std::max(clickScore(L, off - 1200, off + 2880), clickScore(R, off - 1200, off + 2880)));
        }
        const std::string nm = std::string("damped releases ") + kShort[m];
        std::printf("  %-36s %6.1f\n", nm.c_str(), sc);
        if (f) std::fprintf(f, "%s,%.2f\n", nm.c_str(), sc);
        CHECK(sc < 40.0, "%s: click score %.1f", nm.c_str(), sc);
    }
    {   // model change while objects ring
        Rig r;
        r.set("model", kSingingBowl);
        for (float n : {55.f, 62.f, 67.f}) r.note(0.05, 2.0, n, 0.8f);
        r.param(1.0, "model", kTamTam);
        r.note(1.5, 1.0, 36.f, 0.6f);
        r.param(2.5, "model", kGlassHarmonica);
        r.note(3.0, 1.5, 72.f, 0.7f);
        std::vector<float> L, R;
        r.render(5.0, L, R);
        report("model changes while ringing", L, R, 40.0);
    }
    {   // parameter jumps on ringing bowls and a rubbed bowl
        Rig r;
        r.set("model", kSingingBowl);
        r.set("excite", 3);
        for (float n : {57.f, 64.f}) r.note(0.05, 6.0, n, 0.7f);
        const char* ids[] = {"decay", "width", "distance", "level", "damping", "sympathy", "rubspeed", "pressure", "grip",
                             "beating", "hardness", "position"};
        double t = 1.0;
        OrganicRng g;
        g.seed(11);
        r.harmony(0.0, {57.f, 64.f, 69.f});
        for (int k = 0; k < 40; ++k) {
            const char* id = ids[k % 12];
            const auto& d = r.layout.def(r.first + r.index(id));
            r.param(t, id, d.min + (d.max - d.min) * g.uniform());
            t += 0.12;
        }
        std::vector<float> L, R;
        r.render(6.5, L, R);
        report("parameter jumps (bowls, rubbed)", L, R, 40.0);
    }
    {   // MPE: pressure, slide, bend on a rubbed bowl and a struck gong; the pad's gesture on and off
        Rig r;
        r.set("model", kSingingBowl);
        r.set("excite", 2);
        r.note(0.05, 5.0, 60.f, 0.7f);
        for (int k = 0; k < 40; ++k) r.expr(1.0 + 0.08 * k, 60.f, 0.3f + 0.6f * (float)((k * 7) % 10) / 10.f, 0.5f, 0.3f * std::sin(0.4f * k));
        r.gesture(4.0, true, 0.6f, 0.5f, 0.7f);
        r.gesture(5.0, false, 0.f, 0.5f, 0.f);
        std::vector<float> L, R;
        r.render(6.0, L, R);
        report("MPE expression and pad gesture", L, R, 40.0);
    }
    if (f) std::fclose(f);
}

// ===========================================================================
// fuzz: random parameters, notes, expression and gestures at 44.1 .. 192 kHz, every quality: finite and bounded
void testFuzz() {
    std::printf("[fuzz] random parameters / notes / expression / gestures, 44.1 .. 192 kHz, Eco / High / Ultra\n");
    int runs = 0, bad = 0;
    float worst = 0.f;
    for (double rate : {44100.0, 48000.0, 96000.0, 192000.0}) {
        for (int q = 0; q < 3; ++q) {
            for (int seed = 0; seed < (gQuick ? 1 : 3); ++seed) {
                Rig r(q, rate, 0x2000u + (uint32_t)seed);
                OrganicRng g;
                g.seed((uint64_t)seed * 977u + (uint64_t)rate + (uint64_t)q);
                const double secs = 3.0;
                for (double t = 0.0; t < secs; t += 0.05) {
                    const int i = (int)(g.uniform() * (float)Resonators::kNumParams);
                    const auto& d = r.layout.def(r.first + i);
                    if (g.uniform() < 0.6f) r.param(t, d.id.substr(std::string("t1.resonators.").size()), d.min + (d.max - d.min) * g.uniform());
                    if (g.uniform() < 0.35f) r.note(t, 0.05 + 1.5 * g.uniform(), 12.f + 108.f * g.uniform(), g.uniform());
                    if (g.uniform() < 0.1f) r.expr(t, 60.f, g.uniform(), g.uniform(), 4.f * (g.uniform() - 0.5f));
                    if (g.uniform() < 0.05f) r.gesture(t, g.uniform() < 0.7f, g.uniform(), g.uniform(), g.uniform());
                    if (g.uniform() < 0.03f) r.harmony(t, {48.f + 12.f * g.uniform(), 55.f + 10.f * g.uniform(), 64.f});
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
// cpu: real-time cost (one core), 48 kHz, 32-sample blocks
double cpuOf(int model, int notes, int quality, int excite, float vel = 0.7f) {
    Rig r(quality);
    r.set("model", (float)model);
    r.set("excite", (float)excite);
    r.set("voices", 16);
    r.set("damper", 0);
    const float chord[8] = {0, 4, 7, 11, 14, 16, 19, 23};
    const float base = std::max(kLo[model], kTypical[model] - 7.f);
    for (int i = 0; i < notes; ++i) r.on(0.0, base + chord[i], vel);
    std::vector<float> L, R;
    r.render(0.5, L, R);
    const std::clock_t c0 = std::clock();
    r.render(4.0, L, R);
    return 100.0 * (double)(std::clock() - c0) / CLOCKS_PER_SEC / 4.0;
}

void testCpu() {
    std::printf("[cpu] one core, 48 kHz, process CPU time, 8 notes held (best of 3: the machine may be shared)\n");
    FILE* f = csv("cpu.csv", "case,quality,percent");
    const char* qn[3] = {"Eco", "High", "Ultra"};
    for (int m = 0; m < kNumModels + 2; ++m) {
        const int model = m < kNumModels ? m : (m == kNumModels ? kSingingBowl : kTamTam);
        const int ex = m == kNumModels ? 2 : 1;
        const float vel = m == kNumModels + 1 ? 1.0f : 0.7f;
        std::string name = m < kNumModels ? modelName(m) : (m == kNumModels ? "Singing Bowl, rubbed" : "Tam-tam, fortissimo");
        double v3[3];
        for (int q = 0; q < 3; ++q) {
            double v[3];
            for (double& x : v) x = cpuOf(model, 8, q, ex, vel);
            std::sort(v, v + 3);
            v3[q] = v[0];
            if (f) std::fprintf(f, "\"%s\",%s,%.3f\n", name.c_str(), qn[q], v[0]);
        }
        std::printf("  %-24s Eco %5.2f %%  High %5.2f %%  Ultra %5.2f %%\n", name.c_str(), v3[0], v3[1], v3[2]);
        CHECK(v3[1] < 5.0, "%s: 8 notes cost %.2f %% in High", name.c_str(), v3[1]);
        CHECK(v3[0] <= v3[1] * 1.15 + 0.05, "%s: Eco not cheaper", name.c_str());
    }
    if (f) std::fclose(f);
}

// ===========================================================================
// alloc: no allocation in setParams / noteOn / noteOff / process / expression / gesture / harmony
void testAlloc() {
    std::printf("[alloc] allocations on the audio thread\n");
    Rig r;
    std::vector<float> L(64), R(64);
    std::vector<float> P = r.P;
    const float chord[3] = {60.f, 64.f, 67.f}, scale[7] = {60, 62, 64, 65, 67, 69, 71};
    gAllocs = 0;
    gCount = true;
    for (int b = 0; b < 4000; ++b) {
        if (b % 97 == 0) { P[(size_t)Resonators::kModel] = (float)((b / 97) % kNumModels); P[(size_t)Resonators::kExcite] = (float)((b / 194) % 4); }
        if (b % 53 == 0) P[(size_t)Resonators::kVoices] = (float)(1 + (b / 53) % 16);
        r.eng.setParams(P.data());
        if (b % 11 == 0) r.eng.noteOn(40.f + (float)(b % 41), 0.7f);
        if (b % 17 == 0) r.eng.noteOff(40.f + (float)((b - 33) % 41));
        if (b % 29 == 0) r.eng.noteExpression(40.f + (float)(b % 41), 0.6f, 0.3f, 0.5f);
        if (b % 300 == 0) r.eng.setHarmonyPitches(chord, 3, scale, 7, 12.f);
        if (b % 400 == 0) { Instrument::LiveGesture g; g.active = (b / 400) % 2; g.speed = 0.5f; g.pressure = 0.6f; r.eng.setLiveGesture(g); }
        std::fill(L.begin(), L.end(), 0.f);
        std::fill(R.begin(), R.end(), 0.f);
        r.eng.process(L.data(), R.data(), 64);
    }
    gCount = false;
    std::printf("  %ld allocations in 4000 blocks\n", gAllocs.load());
    CHECK(gAllocs.load() == 0, "the audio thread allocates");
}

// ===========================================================================
// renders: demonstrations (WAV in build/resonators_wav; MP3: make_mp3.sh)
void testRenders() {
    std::printf("[renders] demonstrations -> %s\n", kWav.c_str());
    {   // the same note 8 times, Life 50 then Life 0 (bowl, then bell)
        for (int m : {kSingingBowl, kChurchBell}) {
            Rig r;
            r.set("model", (float)m);
            r.set("excite", 1);
            r.set("damper", 100);
            r.set("sympathy", 0);
            const float n = m == kSingingBowl ? 62.f : 60.f;
            for (int k = 0; k < 8; ++k) r.note(0.1 + 0.9 * k, 0.75, n, 0.7f);
            r.param(7.6, "life", 0);
            for (int k = 0; k < 8; ++k) r.note(8.1 + 0.9 * k, 0.75, n, 0.7f);
            std::vector<float> L, R;
            r.render(16.0, L, R);
            save(std::string("demo_same_note_life50_then_0_") + kShort[m] + ".wav", L, R);
        }
    }
    {   // tam-tam: pp, mp, f, ff (the bloom grows with the strike)
        Rig r;
        r.set("model", kTamTam);
        r.set("sympathy", 0);
        const float v[4] = {0.25f, 0.5f, 0.8f, 1.0f};
        for (int k = 0; k < 4; ++k) r.note(0.1 + 7.0 * k, 6.5, 31.f, v[k]);
        std::vector<float> L, R;
        r.render(29.0, L, R);
        save("demo_tamtam_soft_to_hard.wav", L, R);
    }
    {   // singing bowl: struck, left to ring, then rubbed (the stick goes round), then struck and rubbed
        Rig r;
        r.set("model", kSingingBowl);
        r.set("excite", 1);
        r.note(0.1, 0.5, 57.f, 0.75f);
        r.param(7.0, "excite", 2);
        r.note(7.2, 9.0, 57.f, 0.8f);
        r.param(18.0, "excite", 3);
        r.note(18.2, 9.0, 57.f, 0.8f);
        std::vector<float> L, R;
        r.render(33.0, L, R);
        save("demo_bowl_struck_then_rubbed.wav", L, R);
    }
    {   // bell: the partials one by one (pure tones at the measured ratios), then the bell; three tunings
        std::vector<float> L, R;
        const double sr = 48000;
        const double f0 = midiToHz(57.f);
        const double ratios[5] = {0.5, 1.0, 1.183, 1.506, 2.0};
        for (int k = 0; k < 5; ++k) {
            for (int i = 0; i < (int)(1.6 * sr); ++i) {
                const double t = i / sr, e = std::min(1.0, t / 0.02) * std::exp(-t * 1.5) * 0.12;
                const float x = (float)(e * std::sin(2 * kPiD * f0 * ratios[k] * t));
                L.push_back(x); R.push_back(x);
            }
        }
        for (int prof = 0; prof < 3; ++prof) {
            Rig r;
            r.set("model", kChurchBell);
            r.set("profile", (float)prof);
            r.set("sympathy", 0);
            r.note(0.05, 0.5, 57.f, 0.8f);
            std::vector<float> a, b;
            r.render(9.0, a, b);
            L.insert(L.end(), a.begin(), a.end());
            R.insert(R.end(), b.begin(), b.end());
        }
        save("demo_bell_partials_and_tunings.wav", L, R);
    }
    {   // membrane: air loading from 0 (ideal, inharmonic) to 100 % (timpani: near-harmonic), then a frame drum
        std::vector<float> L, R;
        for (float air : {0.f, 50.f, 100.f}) {
            Rig r;
            r.set("model", kTimpani);
            r.set("air", air);
            r.set("sympathy", 0);
            r.note(0.05, 2.5, 43.f, 0.8f);
            std::vector<float> a, b;
            r.render(3.0, a, b);
            L.insert(L.end(), a.begin(), a.end());
            R.insert(R.end(), b.begin(), b.end());
        }
        Rig r;
        r.set("model", kFrameDrum);
        r.set("sympathy", 0);
        const float pos[8] = {50, 50, 95, 50, 50, 95, 20, 95};
        for (int k = 0; k < 8; ++k) {
            r.param(0.05 + 0.4 * k - 0.01, "position", pos[k]);
            r.note(0.05 + 0.4 * k, 0.2, 45.f, k % 3 == 0 ? 0.85f : 0.6f);
        }
        std::vector<float> a, b;
        r.render(4.0, a, b);
        L.insert(L.end(), a.begin(), a.end());
        R.insert(R.end(), b.begin(), b.end());
        save("demo_membrane_air_loading.wav", L, R);
    }
    {   // glass harmonica: a slow melody, rubbed with a wet finger
        Rig r;
        r.set("model", kGlassHarmonica);
        r.set("sympathy", 0);
        const float m[][3] = {{0, 2.2f, 76}, {2.0f, 1.6f, 74}, {3.5f, 1.6f, 72}, {5.0f, 3.0f, 71}, {5.0f, 3.0f, 64},
                              {8.2f, 1.6f, 72}, {9.7f, 1.6f, 74}, {11.2f, 3.6f, 76}, {11.2f, 3.6f, 69}};
        for (const auto& x : m) r.note(0.1 + x[0], x[1], x[2], 0.7f);
        std::vector<float> L, R;
        r.render(17.0, L, R);
        save("demo_glass_harmonica.wav", L, R);
    }
    {   // opera gong: glide up (+60 %), then down (-60 %)
        Rig r;
        r.set("model", kOperaGong);
        r.set("sympathy", 0);
        r.set("glide", 60);
        r.note(0.1, 2.0, 65.f, 1.0f);
        r.note(2.5, 2.0, 62.f, 0.9f);
        r.param(5.0, "glide", -60);
        r.note(5.2, 2.0, 60.f, 1.0f);
        r.note(7.6, 2.0, 57.f, 0.9f);
        std::vector<float> L, R;
        r.render(11.0, L, R);
        save("demo_opera_gong_glide.wav", L, R);
    }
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
    if (want("partials")) testPartials();
    if (want("contact")) testContact();
    if (want("organic")) testOrganic();
    if (want("bloom")) testBloom();
    if (want("glide")) testGlide();
    if (want("rub")) testRub();
    if (want("sympathy")) testSympathy();
    if (want("clicks")) testClicks();
    if (want("fuzz")) testFuzz();
    if (want("alloc")) testAlloc();
    if (want("cpu")) testCpu();
    if (want("renders")) testRenders();
    std::printf("%s (%d)\n", gFail ? "FAILED" : "ALL PASSED", gFail);
    return gFail ? 1 : 0;
}
