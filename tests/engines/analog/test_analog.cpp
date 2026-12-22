// Penombre — tests, measurements and renders of the "Analog" engine (poly 4-pole, poly 2-pole, mono, string machine).
//   ninja -C build penombre_test_analog && build/tools/penombre_test_analog [quick] [mp3] [verbose] [only <test> ...]
// Run from the repository root: writes build/analog_wav/*.wav (48 kHz), renders/analog_mp3/*.mp3 (with "mp3") and
// the measurement tables docs/analog/*.csv.
#include <atomic>
#include <cctype>
#include <ctime>
#include <cstdlib>
#include <new>

#include "AnalogRig.h"
#include "../../../core/src/fx/voice/VoiceFx.h"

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

namespace atest {
int gFail = 0;
bool gVerbose = false;
}  // namespace atest

namespace {

using namespace atest;

const std::string kOut = "build/analog_wav/";  // (ignored by git)
const std::string kMp3 = "renders/analog_mp3/";
const std::string kDoc = "docs/analog/";
bool gQuick = false, gMp3 = false;
const char* kModelName[AN::kNumModels] = {"poly4", "poly2", "mono", "strings"};

FILE* csv(const char* name, const char* header) {
    FILE* f = std::fopen((kDoc + name).c_str(), "w");
    if (f) std::fprintf(f, "%s\n", header);
    return f;
}
void save(const std::string& name, const std::vector<float>& L, const std::vector<float>& R) {
    pnbtest::writeWav(kOut + name, L, R, 48000);
    pnbtest::printStats(name.c_str(), L, R);
    const auto a = pnbtest::stats(L), b = pnbtest::stats(R);
    CHECK(a.finite && b.finite, "%s not finite", name.c_str());
    CHECK(std::max(a.peak, b.peak) < 0.95f, "%s peak too high (%.2f)", name.c_str(), std::max(a.peak, b.peak));
}
void mp3(const std::string& wavName, const std::string& mp3Name) {
    if (!gMp3) return;
    const std::string cmd = "ffmpeg -loglevel error -y -i " + kOut + wavName + " -codec:a libmp3lame -b:a 192k " + kMp3 + mp3Name + " < /dev/null";
    if (std::system(cmd.c_str()) != 0) std::printf("  ffmpeg failed for %s\n", wavName.c_str());
}

/// A clean measuring patch: one saw, no VCO 2, open filter, no variation.
void cleanPatch(Rig& r) {
    r.set("vco2", 0.f);
    r.set("cutoff", 20000.f);
    r.set("res", 0.f);
    r.set("envamt", 0.f);
    r.set("keytrack", 0.f);
    r.set("velcut", 0.f);
    r.set("drive", 0.f);
    r.set("sustain", 100.f);
    r.set("life", 0.f);
    r.set("wear", 0.f);
}

// ===========================================================================
void testParams() {
    std::printf("\n== Parameters and presets\n");
    ParamLayout lay;
    auto P = pnbtest::defaultParams(AN::addParams, lay, "t1.analog.");
    const char* ids[AN::kNumParams] = {
        "model", "filter", "range", "saw", "pulse", "tri", "sub", "pw", "pwm", "vco2", "wave2", "interval", "detune",
        "sync", "noise", "cutoff", "res", "envamt", "keytrack", "velcut", "drive", "mode2p", "lowcut", "fattack",
        "fdecay", "fsustain", "frelease", "attack", "decay", "sustain", "release", "velamp", "lforate", "lfowave",
        "lfodelay", "vibrato", "lfocut", "glide", "glidemode", "trigger", "accent", "violin", "viola", "cello", "horn",
        "voices", "spread", "level", "life", "wear"};
    CHECK(lay.size() >= AN::kNumParams, "param count %d < enum %d", lay.size(), AN::kNumParams);
    for (int i = 0; i < AN::kNumParams && i < lay.size(); ++i) {
        const std::string want = std::string("t1.analog.") + ids[i];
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
                AN::kNumParams, lay.size() - AN::kNumParams, (int)lay.macroRoutes.size(), primaries);
    // no brand names anywhere in the interface
    const char* brands[] = {"juno", "moog", "prophet", "solina", "oberheim", "sem", "arp", "roland", "korg", "sequential",
                            "minimoog", "jupiter", "polymoog", "yamaha", "cs-80", "tb-303", "303", "string ensemble",
                            "mostek", "curtis", "cem", "ssm", "elka", "logan", "crumar", "eminent"};
    auto lower = [](std::string s) { for (auto& ch : s) ch = (char)std::tolower((unsigned char)ch); return s; };
    auto hasBrand = [&](const std::string& s0) {
        const std::string s = " " + lower(s0) + " ";
        for (const char* b : brands) {
            const std::string w = b;
            size_t p = s.find(w);
            while (p != std::string::npos) {
                const bool l = !std::isalnum((unsigned char)s[p - 1]), r = !std::isalnum((unsigned char)s[p + w.size()]);
                if (l && r) return b;
                p = s.find(w, p + 1);
            }
        }
        return (const char*)nullptr;
    };
    for (int i = 0; i < lay.size(); ++i) {
        const auto& d = lay.def(i);
        const char* b = hasBrand(d.name);
        CHECK(!b, "brand '%s' in parameter name %s", b, d.name.c_str());
        for (const auto& c : d.choices) { b = hasBrand(c); CHECK(!b, "brand '%s' in choice %s", b, c.c_str()); }
    }
    const auto& pr = AN::presets();
    CHECK(pr.size() >= 12 && pr.size() <= 16, "%zu presets", pr.size());
    int bass = 0;
    for (size_t i = 0; i < pr.size(); ++i) {
        for (size_t j = 0; j < i; ++j) CHECK(std::strcmp(pr[i].name, pr[j].name) != 0, "duplicate preset %s", pr[i].name);
        bass += std::strcmp(pr[i].category, "Bass") == 0 ? 1 : 0;
        const char* b = hasBrand(pr[i].name);
        CHECK(!b, "brand '%s' in preset %s", b, pr[i].name);
        b = hasBrand(pr[i].description);
        CHECK(!b, "brand '%s' in the description of %s", b, pr[i].name);
        for (const auto& v : pr[i].values) {
            if (!std::strncmp(v.id, "vfx.", 4) || !std::strncmp(v.id, "mix.", 4)) continue;
            const int k = lay.indexOf(std::string("t1.analog.") + v.id);
            CHECK(k >= 0, "preset %s: unknown id %s", pr[i].name, v.id);
            if (k >= 0) CHECK(v.value >= lay.def(k).min && v.value <= lay.def(k).max, "preset %s: %s out of range", pr[i].name, v.id);
        }
    }
    CHECK(bass >= 3, "%d presets of category Bass", bass);
    // the bass extraction applies the first preset whose category or name matches /bass/i: it must be a Bass
    for (size_t i = 0; i < pr.size(); ++i) {
        const std::string c = lower(pr[i].category), n = lower(pr[i].name);
        if (c.find("bass") != std::string::npos || n.find("bass") != std::string::npos) {
            CHECK(!std::strcmp(pr[i].category, "Bass"), "first /bass/ preset %s is not of category Bass", pr[i].name);
            std::printf("  bass extraction preset: %s\n", pr[i].name);
            break;
        }
    }
    std::printf("  %zu presets, %d of category Bass\n", pr.size(), bass);
}

// ---------------------------------------------------------------------------
/// One note with a model's defaults; returns the host-rate stereo pair.
void oneNote(int model, float note, float vel, double dur, double secs, std::vector<float>& L, std::vector<float>& R,
             std::function<void(Rig&)> setup = nullptr, int quality = 1) {
    Rig r(quality);
    r.set("model", (float)model);
    if (setup) setup(r);
    r.note(0.01, dur, note, vel);
    r.render(secs, L, R);
}

void testLevel() {
    std::printf("\n== Level (velocity 0.8, defaults of each model): peak dBFS across the range\n");
    FILE* f = csv("level.csv", "model,note,peak_dbfs");
    for (int m = 0; m < AN::kNumModels; ++m) {
        std::printf("  %-8s", kModelName[m]);
        double worst = 0.0;
        const int lo = m == AN::kMono ? 24 : 36, hi = m == AN::kMono ? 72 : 96;
        for (int note = lo; note <= hi; note += 6) {
            std::vector<float> L, R;
            oneNote(m, (float)note, 0.8f, 1.0, 1.6, L, R);
            const double d = db(peakOf(L, R));
            std::printf(" %5.1f", d);
            if (f) std::fprintf(f, "%s,%d,%.2f\n", kModelName[m], note, d);
            worst = std::max(worst, std::fabs(d + 15.0));
        }
        std::printf("   (worst |dev| %.1f dB)\n", worst);
        CHECK(worst < 4.0, "%s level off by %.1f dB", kModelName[m], worst);
    }
    // velocity response (poly 4-pole and mono, C3/C2)
    for (int m : {AN::kPoly4, AN::kMono, AN::kStrings}) {
        std::printf("  %-8s velocity:", kModelName[m]);
        for (float v : {0.2f, 0.4f, 0.6f, 0.8f, 1.0f}) {
            std::vector<float> L, R;
            oneNote(m, m == AN::kMono ? 36.f : 60.f, v, 0.6, 1.0, L, R);
            const double d = db(peakOf(L, R));
            std::printf("  v%.1f %5.1f", v, d);
            if (f) std::fprintf(f, "%s_vel,%.1f,%.2f\n", kModelName[m], v, d);
        }
        std::printf("\n");
    }
    if (f) std::fclose(f);
}

// ---------------------------------------------------------------------------
/// Pitch: fundamental against the note (fractional notes included), the card's deliberate tolerances removed.
void testPitch() {
    std::printf("\n== Pitch (Life 0, Wear 0 and 100; the deliberate card tolerances removed)\n");
    FILE* f = csv("pitch.csv", "model,wear,note,measured_hz,error_cents,deliberate_cents");
    const float notes[] = {24.f, 33.f, 45.f, 57.f, 60.37f, 61.5f, 69.f, 81.f, 93.f, 100.f, 105.f};
    for (int m = 0; m < AN::kNumModels; ++m) {
        for (float wear : {0.f, 100.f}) {
            double worst = 0.0;
            std::printf("  %-8s wear %3.0f:", kModelName[m], wear);
            for (float note : notes) {
                Rig r;
                r.set("model", (float)m);
                cleanPatch(r);
                r.set("wear", wear);
                r.set("glide", 0.f);
                r.set("cutoff", m == AN::kStrings ? 4000.f : 20000.f);
                r.on(0.01, note, 0.8f);
                int card = -1;
                r.hook = [&](double, AN& e) { if (card < 0) card = e.cardOf(note); };
                std::vector<float> L, R;
                r.render(1.2, L, R);
                const auto x = mono(L, R);
                const double f0 = 440.0 * std::pow(2.0, (note - 69.0) / 12.0);
                const double meas = peakFreq(x, (size_t)(0.3 * 48000), 36000, f0, 48000.0, 40.0);
                const double deliberate = (m == AN::kStrings || card < 0) ? 0.0 : r.eng->cardCents(card, note);
                const double err = cents(meas, f0) - deliberate;
                std::printf(" %+5.2f", err);
                if (f) std::fprintf(f, "%s,%.0f,%.2f,%.4f,%.3f,%.3f\n", kModelName[m], wear, note, meas, err, deliberate);
                worst = std::max(worst, std::fabs(err));
            }
            std::printf("   worst %.2f ct\n", worst);
            CHECK(worst <= 2.0, "%s wear %.0f: pitch error %.2f cents", kModelName[m], wear, worst);
        }
    }
    if (f) std::fclose(f);
}

// ---------------------------------------------------------------------------
/// Self-oscillating filter: no oscillator, resonance 100 %, key tracking 100 %: the filter's own sine must follow
/// the keyboard (cutoff at the note).
void testSelfOsc() {
    std::printf("\n== Self-oscillating filters: key tracking (resonance 100 %%, Key track 100 %%, cutoff = note)\n");
    FILE* f = csv("selfosc.csv", "filter,note,expected_hz,measured_hz,error_cents,level_dbfs");
    const char* names[3] = {"OTA cascade", "ladder", "2-pole"};
    for (int ft = 0; ft < 3; ++ft) {
        std::printf("  %-12s", names[ft]);
        double worst = 0.0;
        for (int note = 36; note <= 96; note += 12) {
            Rig r;
            r.set("model", AN::kPoly4);
            cleanPatch(r);
            r.set("filter", (float)(ft + 1));
            r.set("saw", 0.f);
            r.set("res", 100.f);
            r.set("keytrack", 100.f);
            r.set("cutoff", 261.6256f);
            r.on(0.01, (float)note, 0.8f);
            std::vector<float> L, R;
            r.render(1.5, L, R);
            const auto x = mono(L, R);
            const double fe = 440.0 * std::pow(2.0, (note - 69.0) / 12.0);
            const double meas = peakFreq(x, (size_t)(0.8 * 48000), 24000, fe, 48000.0, 300.0);
            const double err = cents(meas, fe);
            const double lev = db(peakOf(L, R, (size_t)(0.8 * 48000)));
            std::printf(" %+6.1f ct (%5.1f dB)", err, lev);
            if (f) std::fprintf(f, "%s,%d,%.3f,%.3f,%.2f,%.1f\n", names[ft], note, fe, meas, err, lev);
            worst = std::max(worst, std::fabs(err));
        }
        std::printf("   worst %.1f ct\n", worst);
    }
    if (f) std::fclose(f);
}

// ---------------------------------------------------------------------------
/// Aliasing of a C7 saw (2093 Hz) through an open filter: energy away from the harmonics, against the total.
double aliasRatio(int quality, float note, std::function<void(Rig&)> setup, double* f0out = nullptr) {
    Rig r(quality);
    r.set("model", AN::kPoly4);
    cleanPatch(r);
    if (setup) setup(r);
    r.on(0.01, note, 0.8f);
    std::vector<float> L, R;
    r.render(2.0, L, R);
    const auto x = mono(L, R);
    const double fn = 440.0 * std::pow(2.0, (note - 69.0) / 12.0);
    const double f0 = peakFreq(x, (size_t)(0.5 * 48000), 48000, fn, 48000.0, 20.0);
    if (f0out) *f0out = f0;
    const size_t N = 65536;
    const auto p = powerSpectrum(x, (size_t)(0.4 * 48000), N);
    const double bin = 48000.0 / (double)N;
    double harm = 0.0, alias = 0.0;
    for (size_t k = (size_t)(20.0 / bin); k < p.size() && (double)k * bin < 20000.0; ++k) {
        const double fk = (double)k * bin;
        const double h = fk / f0;
        const double near = std::fabs(h - std::round(h)) * f0;
        if (std::round(h) >= 1.0 && near < 8.0 * bin) harm += p[k];
        else alias += p[k];
    }
    return 10.0 * std::log10(std::max(alias, 1e-30) / std::max(harm, 1e-30));
}

void testAlias() {
    std::printf("\n== Aliasing: energy between the harmonics (20 Hz - 20 kHz) re harmonic energy, C7 saw, open filter\n");
    FILE* f = csv("alias.csv", "case,quality,alias_db");
    struct C { const char* name; float note; std::function<void(Rig&)> s; };
    const C cases[] = {
        {"C7 saw", 96.f, nullptr},
        {"C7 pulse 25 %", 96.f, [](Rig& r) { r.set("saw", 0.f); r.set("pulse", 100.f); r.set("pw", 55.f); }},
        {"C7 saw + sync VCO 2 (+7 st)", 96.f, [](Rig& r) { r.set("vco2", 100.f); r.set("interval", 7.f); r.set("sync", 1.f); r.set("saw", 0.f); }},
        {"C7 saw, drive 100 %, cutoff 8 kHz", 96.f, [](Rig& r) { r.set("drive", 100.f); r.set("cutoff", 8000.f); }},
        {"C6 saw, ladder, res 60 %", 84.f, [](Rig& r) { r.set("filter", 2.f); r.set("res", 60.f); r.set("cutoff", 6000.f); }},
    };
    for (const auto& c : cases) {
        for (int q : {2, 1, 0}) {
            const double a = aliasRatio(q, c.note, c.s);
            const char* qn = q == 2 ? "Ultra" : (q ? "High" : "Eco");
            std::printf("  %-36s %-5s %6.1f dB\n", c.name, qn, a);
            if (f) std::fprintf(f, "%s,%s,%.2f\n", c.name, qn, a);
            if (q == 1 && !std::strcmp(c.name, "C7 saw")) CHECK(a < -60.0, "C7 saw alias %.1f dB in High", a);
        }
    }
    if (f) std::fclose(f);
}

// ---------------------------------------------------------------------------
/// 8 identical notes: different notes of the same instrument (Life 50 %), identical at Life 0.
void testOrganic() {
    std::printf("\n== Organic: 8 identical notes (C4, velocity 0.7, 3 s apart; one VCO: the second one's beating is the patch's)\n");
    FILE* f = csv("organic.csv", "model,patch,life,centroid_hz,centroid_std_pct,pitch_std_cents,cards_used");
    for (int m = 0; m < AN::kNumModels; ++m) {
      for (int patch = 0; patch < (m == AN::kStrings ? 1 : 2); ++patch) {
        for (float life : {50.f, 0.f}) {
            Rig r;
            r.set("model", (float)m);
            r.set("life", life);
            if (patch == 0) r.set("vco2", 0.f);
            const double gap = 3.0;
            for (int i = 0; i < 8; ++i) r.note(0.2 + gap * i, 1.4, 60.f, 0.7f);
            std::vector<int> cardsUsed;
            r.hook = [&](double t, AN& e) {
                const int c = e.cardOf(60.f);
                if (c >= 0 && (cardsUsed.empty() || cardsUsed.back() != c) && std::fmod(t - 0.2, gap) < 0.05) cardsUsed.push_back(c);
            };
            std::vector<float> L, R;
            r.render(0.2 + gap * 8 + 0.5, L, R);
            const auto x = mono(L, R);
            std::vector<double> cen, pit;
            const double f0 = 261.6256;
            for (int i = 0; i < 8; ++i) {
                const size_t a = (size_t)std::llround((0.2 + gap * i) * 48000.0);
                cen.push_back(centroid(x, a + 2400, 16384, 48000.0));
                pit.push_back(cents(peakFreq(x, a + (size_t)(0.3 * 48000), 36000, f0, 48000.0, 40.0), f0));
            }
            const auto c = meanStd(cen), p = meanStd(pit);
            const double cpct = 100.0 * c.second / c.first;
            int distinct = 0;
            for (size_t i = 0; i < cardsUsed.size(); ++i) {
                bool seen = false;
                for (size_t j = 0; j < i; ++j) seen = seen || cardsUsed[j] == cardsUsed[i];
                distinct += seen ? 0 : 1;
            }
            std::printf("  %-8s %-17s Life %3.0f%%: centroid %6.0f Hz, std %5.2f %%, pitch std %5.2f ct, %d different cards\n",
                        kModelName[m], m == AN::kStrings ? "default" : (patch ? "default (2 VCOs)" : "one VCO"), life, c.first, cpct, p.second, distinct);
            if (f) std::fprintf(f, "%s,%s,%.0f,%.1f,%.3f,%.3f,%d\n", kModelName[m], patch ? "default" : "one_vco", life, c.first, cpct,
                                p.second, distinct);
            if (patch == 1) {
                if (life > 0.f) std::printf("    (information: free-running detuned VCOs start their beating anywhere)\n");
                else CHECK(cpct < 0.15, "%s Life 0 centroid std %.2f %%", kModelName[m], cpct);
                continue;
            }
            if (life > 0.f) {
                CHECK(p.second < 2.0, "%s pitch std %.2f ct", kModelName[m], p.second);
                CHECK(cpct >= 1.0 && cpct <= 3.0, "%s centroid std %.2f %%", kModelName[m], cpct);
                if (m != AN::kMono && m != AN::kStrings) CHECK(distinct == 8, "%s: %d cards for 8 notes", kModelName[m], distinct);
            } else {
                CHECK(cpct < 0.15, "%s Life 0 centroid std %.2f %%", kModelName[m], cpct);
            }
        }
      }
    }
    if (f) std::fclose(f);
}


// ---------------------------------------------------------------------------
/// Voice cards: rotation on a chord and on a repeated note; the spread of the cards' components with Wear.
void testCards() {
    std::printf("\n== Voice cards: rotation, and the components of each card (Wear 0 / 30 / 100)\n");
    FILE* f = csv("cards.csv", "wear,card,vco1_offset_c4_cents,vco1_c7_cents,cutoff_offset_pct");
    {
        Rig r;
        r.set("model", AN::kPoly4);
        const float chord[4] = {48.f, 55.f, 60.f, 64.f};
        for (float n : chord) r.note(0.1, 1.0, n, 0.7f);
        for (int i = 0; i < 6; ++i) r.note(1.6 + 0.4 * i, 0.3, 67.f, 0.7f);
        std::vector<int> chordCards, repCards;
        r.hook = [&](double t, AN& e) {
            if (t > 0.12 && chordCards.empty())
                for (float n : chord) chordCards.push_back(e.cardOf(n));
            for (int i = 0; i < 6; ++i)
                if (std::fabs(t - (1.62 + 0.4 * i)) < 0.0004) repCards.push_back(e.cardOf(67.f));
        };
        std::vector<float> L, R;
        r.render(4.5, L, R);
        std::printf("  chord C3 G3 C4 E4 on cards:");
        for (int c : chordCards) std::printf(" %d", c);
        std::printf("; G4 repeated six times on cards:");
        for (int c : repCards) std::printf(" %d", c);
        std::printf("\n");
        bool distinct = true;
        for (size_t i = 0; i < chordCards.size(); ++i)
            for (size_t j = 0; j < i; ++j) distinct = distinct && chordCards[i] != chordCards[j] && chordCards[i] >= 0;
        CHECK(distinct && chordCards.size() == 4, "chord not on four different cards");
        bool rotate = repCards.size() == 6;
        for (size_t i = 1; i < repCards.size(); ++i) rotate = rotate && repCards[i] != repCards[i - 1];
        CHECK(rotate, "repeated note does not rotate through the cards");
    }
    for (float wear : {0.f, 30.f, 100.f}) {
        Rig r;
        r.set("wear", wear);
        std::vector<double> off, top, cut;
        for (int c = 0; c < 8; ++c) {
            off.push_back(r.eng->cardCents(c, 60.f));
            top.push_back(r.eng->cardCents(c, 96.f));
            cut.push_back(100.0 * (std::exp2(r.eng->cardCutOffset(c)) - 1.0));
            if (f) std::fprintf(f, "%.0f,%d,%.3f,%.3f,%.3f\n", wear, c, off.back(), top.back(), cut.back());
        }
        const auto a = meanStd(off), b = meanStd(top), c = meanStd(cut);
        std::printf("  Wear %3.0f %%: VCO 1 at C4 sigma %.2f ct, at C7 sigma %.2f ct, cutoff sigma %.1f %% (8 cards)\n", wear,
                    a.second, b.second, c.second);
    }
    if (f) std::fclose(f);
}

// ---------------------------------------------------------------------------
/// Instantaneous pitch (cents re ref) from zero crossings of a low-passed copy, in windows of `win` seconds.
std::vector<double> pitchTrack(const std::vector<float>& x, double ref, double t0, double t1, double win) {
    std::vector<double> out;
    Biquad lp;
    lp.set(Biquad::LowPass, (float)std::min(ref * 3.0, 2000.0), 0.7f, 0.f, 48000.f);
    std::vector<float> y(x.size());
    for (size_t i = 0; i < x.size(); ++i) y[i] = lp.tick(x[i]);
    for (double t = t0; t + win <= t1; t += win) {
        const size_t a = (size_t)(t * 48000), b = (size_t)((t + win) * 48000);
        double first = -1, last = -1;
        int n = 0;
        for (size_t i = a + 1; i < b; ++i)
            if (y[i - 1] < 0.f && y[i] >= 0.f) {
                const double fr = (double)(i - 1) + (double)(-y[i - 1] / (y[i] - y[i - 1]));
                if (first < 0) first = fr; else ++n;
                last = fr;
            }
        out.push_back(n > 0 ? cents(48000.0 * n / (last - first), ref) : 0.0);
    }
    return out;
}

void testMono() {
    std::printf("\n== Mono: legato glide (RC), accent and its capacitor, retrigger\n");
    FILE* f = csv("mono.csv", "case,value");
    // glide: C2 -> C3 legato, glide 0.2 s: time to 90 % of the interval
    for (float g : {0.08f, 0.2f, 0.5f}) {
        Rig r;
        r.set("model", AN::kMono);
        r.set("vco2", 0.f);
        r.set("glide", g);
        r.set("life", 0.f);
        r.note(0.1, 1.0, 36.f, 0.7f);
        r.note(0.9, 1.0, 48.f, 0.7f);  // overlaps: legato
        std::vector<float> L, R;
        r.render(2.2, L, R);
        const auto x = mono(L, R);
        const double ref = 65.406;
        const auto tr = pitchTrack(x, ref, 0.9, 1.9, 0.02);
        double t90 = -1;
        for (size_t i = 0; i < tr.size(); ++i)
            if (tr[i] > 1080.0) { t90 = 0.02 * (double)i + 0.01; break; }
        std::printf("  glide %.2f s: 90 %% of the octave after %.3f s (%s)\n", g, t90, std::fabs(t90 - g) < 0.06 + 0.15 * g ? "ok" : "off");
        if (f) std::fprintf(f, "glide_%.2f_t90,%.4f\n", g, t90);
        CHECK(std::fabs(t90 - g) < 0.06 + 0.15 * g, "glide %.2f s: 90 %% after %.3f s", g, t90);
    }
    // accent: a soft note against a loud accented one, then four accents in a row (the capacitor charges)
    {
        Rig r;
        r.set("model", AN::kMono);
        r.set("accent", 100.f);
        r.set("life", 0.f);
        r.set("cutoff", 250.f);
        r.set("envamt", 40.f);
        r.set("fdecay", 0.35f);
        r.set("fsustain", 0.f);
        r.set("res", 55.f);
        const float vels[6] = {0.5f, 1.f, 1.f, 1.f, 1.f, 0.5f};
        for (int i = 0; i < 6; ++i) r.note(0.1 + 0.25 * i, 0.12, 36.f, vels[i]);
        std::vector<float> L, R;
        r.render(1.8, L, R);
        const auto x = mono(L, R);
        std::printf("  accent 100 %%, notes v0.5, then four accents, then v0.5:\n   ");
        for (int i = 0; i < 6; ++i) {
            const size_t a = (size_t)((0.1 + 0.25 * i) * 48000);
            const double c = centroid(x, a, 4096, 48000.0);
            const double p = db(peakOf(L, R, a, a + 4800));
            std::printf("  [v%.1f centroid %5.0f Hz, peak %5.1f dB]", vels[i], c, p);
            if (f) std::fprintf(f, "accent_note%d_centroid,%.1f\naccent_note%d_peak,%.2f\n", i, c, i, p);
        }
        std::printf("\n");
        std::vector<double> cs;
        for (int i = 1; i <= 4; ++i) cs.push_back(centroid(x, (size_t)((0.1 + 0.25 * i) * 48000), 4096, 48000.0));
        CHECK(cs[3] > cs[0] * 1.03, "successive accents do not climb (%.0f -> %.0f Hz)", cs[0], cs[3]);
    }
    if (f) std::fclose(f);
}

// ---------------------------------------------------------------------------
void testExpression() {
    std::printf("\n== MPE: bend -> pitch, pressure -> cutoff and VCA, timbre -> cutoff\n");
    for (int m : {AN::kPoly4, AN::kMono, AN::kStrings}) {
        Rig r;
        r.set("model", (float)m);
        r.set("vco2", 0.f);
        r.set("life", 0.f);
        r.on(0.05, 57.f, 0.7f);
        r.expr(1.0, 57.f, 0.f, 0.5f, 2.f);
        r.expr(2.0, 57.f, 0.8f, 0.5f, 2.f);
        r.expr(3.0, 57.f, 0.8f, 0.9f, 2.f);
        std::vector<float> L, R;
        r.render(4.0, L, R);
        const auto x = mono(L, R);
        const double f0 = 220.0;
        const double p0 = cents(peakFreq(x, (size_t)(0.4 * 48000), 24000, f0, 48000.0, 60.0), f0);
        const double p1 = cents(peakFreq(x, (size_t)(1.3 * 48000), 24000, f0 * std::pow(2.0, 2.0 / 12.0), 48000.0, 60.0), f0);
        const double c1 = centroid(x, (size_t)(1.4 * 48000), 16384, 48000.0), c2 = centroid(x, (size_t)(2.4 * 48000), 16384, 48000.0),
                     c3 = centroid(x, (size_t)(3.4 * 48000), 16384, 48000.0);
        const double l1 = rmsOf(x, (size_t)(1.4 * 48000), 16384), l2 = rmsOf(x, (size_t)(2.4 * 48000), 16384);
        std::printf("  %-8s pitch %+6.1f ct -> bend +2 st %+7.1f ct; pressure 0.8: centroid %5.0f -> %5.0f Hz, level %+4.1f dB; "
                    "timbre 0.9: centroid %5.0f Hz\n", kModelName[m], p0, p1, c1, c2, db(l2 / l1), c3);
        CHECK(std::fabs(p1 - 200.0) < 3.0, "%s bend: %.1f cents", kModelName[m], p1);
        CHECK(c2 > c1 * 1.02 || l2 > l1 * 1.05, "%s: pressure does nothing", kModelName[m]);
    }
}

// ---------------------------------------------------------------------------
void testClicks() {
    std::printf("\n== Clicks: burst above 8 kHz at events, dB above the steady level before / after (masked below -70 dB)\n");
    FILE* f = csv("clicks.csv", "case,db");
    auto report = [&](const std::string& name, double d, double limit) {
        std::printf("  %-48s %6.1f dB %s\n", name.c_str(), d, d < limit ? "" : "  <-- click");
        if (f) std::fprintf(f, "%s,%.2f\n", name.c_str(), d);
        CHECK(d < limit, "%s: %.1f dB", name.c_str(), d);
    };
    for (int m = 0; m < AN::kNumModels; ++m) {
        const std::string mn = kModelName[m];
        {  // release
            Rig r;
            r.set("model", (float)m);
            std::vector<double> at;
            for (int i = 0; i < 4; ++i) { r.note(0.1 + 1.2 * i, 0.8, 50.f + 5.f * i, 0.9f); at.push_back(0.9 + 1.2 * i); }
            std::vector<float> L, R;
            r.render(5.2, L, R);
            report(mn + ": release", clickAt(mono(L, R), at), 6.0);
        }
        if (m == AN::kPoly4 || m == AN::kPoly2) {  // stealing: polyphony 2, a third note; compared with no stealing
            double d[2];
            for (int k = 0; k < 2; ++k) {
                Rig r;
                r.set("model", (float)m);
                r.set("voices", k ? 2.f : 8.f);
                r.note(0.1, 3.0, 48.f, 0.9f);
                r.note(0.1, 3.0, 55.f, 0.9f);
                r.note(1.5, 1.5, 64.f, 0.3f);
                std::vector<float> L, R;
                r.render(3.5, L, R);
                d[k] = clickAt(mono(L, R), {1.5});
            }
            report(mn + ": voice stealing (excess)", d[1] - d[0], 3.0);
        }
        {  // parameter jumps under a chord
            Rig r;
            r.set("model", (float)m);
            for (float n : {48.f, 55.f, 60.f, 64.f}) r.note(0.1, 7.0, n, 0.9f);
            const char* ids[10] = {"cutoff", "res", "saw", "pulse", "vco2", "drive", "sub", "level", "violin", "filter"};
            const float hi[10] = {9000, 90, 0, 100, 100, 90, 100, 6, 0, 3};
            std::vector<double> at;
            for (int i = 0; i < 10; ++i) { r.param(0.6 + 0.6 * i, ids[i], hi[i]); at.push_back(0.6 + 0.6 * i); }
            std::vector<float> L, R;
            r.render(7.0, L, R);
            if (gVerbose) pnbtest::writeWav(kOut + "click_params_" + mn + ".wav", L, R, 48000);
            report(mn + ": parameter jumps", clickAt(mono(L, R), at), 6.0);
        }
    }
    {  // mono: legato notes without glide, retrigger, repeated notes
        Rig r;
        r.set("model", AN::kMono);
        std::vector<double> at;
        for (int i = 0; i < 6; ++i) {
            r.note(0.2 + 0.3 * i, 0.35, 36.f + 3.f * (float)(i % 3), 0.8f);
            if (i > 0) at.push_back(0.2 + 0.3 * i);  // (the first note is an attack, not a change)
        }
        std::vector<float> L, R;
        r.render(2.5, L, R);
        report("mono: legato pitch changes", clickAt(mono(L, R), at), 6.0);
    }
    {  // model change while sounding
        Rig r;
        for (float n : {48.f, 60.f, 64.f}) r.note(0.1, 4.0, n, 0.9f);
        r.param(1.0, "model", AN::kPoly2);
        r.note(1.05, 3.0, 67.f, 0.8f);
        r.param(2.0, "model", AN::kStrings);
        r.note(2.05, 2.0, 60.f, 0.8f);
        r.param(3.0, "model", AN::kMono);
        std::vector<float> L, R;
        r.render(4.0, L, R);
        report("model change while sounding", clickAt(mono(L, R), {1.0, 2.0, 3.0}), 8.0);
    }
    if (f) std::fclose(f);
}

// ---------------------------------------------------------------------------
void testFuzz() {
    std::printf("\n== Fuzz: random parameters, notes, expression, models (44.1 .. 192 kHz, Eco / High), extreme resonance\n");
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
                if (rng.uni() < 0.3f) r.P[(size_t)r.idx("res")] = 100.f;
                if (rng.uni() < 0.2f) r.P[(size_t)r.idx("drive")] = 100.f;
                r.eng->setParams(r.P.data());
                for (int k = 0; k < 10; ++k) {
                    const double t = rng.uni() * secs / nBlk;
                    const float n = rng.uni() * 127.f;
                    r.note(t, rng.uni() * 0.5, n, rng.uni() * 1.1f);
                    if (rng.uni() < 0.4f) r.expr(t + 0.05, n, rng.uni(), rng.uni(), (rng.uni() - 0.5f) * 96.f);
                }
                std::vector<float> L, R;
                r.render(secs / nBlk, L, R);
                const auto a = pnbtest::stats(L), b = pnbtest::stats(R);
                finite = finite && a.finite && b.finite;
                peak = std::max(peak, r.rawPeak);
                ++runs;
            }
            std::printf("  %6.0f Hz %s: %s, engine output peak %.3f\n", sr, q ? "High" : "Eco ", finite ? "finite" : "NAN/INF", peak);
            CHECK(finite, "fuzz not finite at %.0f Hz", sr);
            CHECK(peak <= 1.0f, "fuzz: engine output peak %.3f", peak);
        }
    }
    std::printf("  %d random segments\n", runs);
}

// ---------------------------------------------------------------------------
void testAllocations() {
    std::printf("\n== Real time: no allocation in setParams / noteOn / noteOff / noteExpression / process\n");
    long total = 0;
    for (int m = 0; m < AN::kNumModels; ++m) {
        Rig r;
        r.set("model", (float)m);
        std::vector<float> L(64), R(64);
        const int iCut = r.idx("cutoff"), iAtk = r.idx("attack");
        gAllocs = 0;
        gCountAllocs = true;
        for (int b = 0; b < 3000; ++b) {
            if (b % 37 == 0) r.eng->noteOn(36.f + (float)(b % 41), 0.8f);
            if (b % 37 == 20) r.eng->noteOff(36.f + (float)((b - 20) % 41));
            if (b % 31 == 0) r.eng->noteExpression(36.f, 0.5f, 0.7f, 0.3f);
            if (b % 500 == 0) { r.P[(size_t)iCut] = 200.f + (float)(b % 5000); r.P[(size_t)iAtk] = 0.01f * (float)(b % 7); r.eng->setParams(r.P.data()); }
            std::fill(L.begin(), L.end(), 0.f);
            std::fill(R.begin(), R.end(), 0.f);
            r.eng->process(L.data(), R.data(), 64);
        }
        r.eng->allNotesOff(true);
        r.eng->process(L.data(), R.data(), 64);
        gCountAllocs = false;
        std::printf("  %-8s %ld allocations\n", kModelName[m], gAllocs.load());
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
    // thread CPU time (the machine is shared: wall-clock time would count the other processes)
    auto now = [] {
        timespec ts;
        clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
        return (double)ts.tv_sec + 1e-9 * (double)ts.tv_nsec;
    };
    double best = 1e9;
    for (int rep = 0; rep < 3; ++rep) {
        const double t0 = now();
        for (int b = 0; b < nb; ++b) {
            r.eng->setParams(r.P.data());
            std::fill(L.begin(), L.end(), 0.f);
            std::fill(R.begin(), R.end(), 0.f);
            r.eng->process(L.data(), R.data(), bs);
        }
        best = std::min(best, 100.0 * (now() - t0) / secs);
    }
    return best;
}

void testCpu() {
    std::printf("\n== CPU (one core, 48 kHz host, thread CPU time, best of 3): %% of real time\n");
    FILE* f = csv("cpu.csv", "case,quality,percent");
    const std::vector<float> eight = {48, 52, 55, 59, 62, 64, 67, 71};
    struct Case { const char* name; int model; std::function<void(Rig&)> setup; std::vector<float> notes; bool check; };
    const Case cases[] = {
        {"poly 4-pole, 8 held notes (2 VCOs)", AN::kPoly4, nullptr, eight, true},
        {"poly 4-pole, 8 notes, sync + pulse + sub + noise", AN::kPoly4,
         [](Rig& r) { r.set("sync", 1.f); r.set("pulse", 80.f); r.set("sub", 50.f); r.set("noise", 20.f); r.set("interval", 7.f); }, eight, true},
        {"poly 2-pole, 8 held notes", AN::kPoly2, nullptr, eight, true},
        {"mono, one note", AN::kMono, nullptr, {36}, true},
        {"string machine, 8 held notes, 4 registers", AN::kStrings,
         [](Rig& r) { r.set("viola", 80.f); r.set("cello", 80.f); r.set("horn", 50.f); }, eight, true},
    };
    for (const auto& c : cases) {
        for (int q = 1; q >= 0; --q) {
            const double p = cpuPercent(c.model, q, c.setup, c.notes);
            std::printf("  %-50s %-4s %5.2f %%\n", c.name, q ? "High" : "Eco", p);
            if (f) std::fprintf(f, "%s,%s,%.3f\n", c.name, q ? "High" : "Eco", p);
            if (q == 1 && c.check) CHECK(p <= 5.0, "%s: %.2f %% of a core", c.name, p);
        }
    }
    if (f) std::fclose(f);
}


// ---------------------------------------------------------------------------
// Demonstrations (build/analog_wav/*.wav, renders/analog_mp3/demo_*.mp3 with "mp3")
// ---------------------------------------------------------------------------
/// The track's voice effects of a preset (vfx.*) applied to a dry render, as the app does after the engine.
void applyVfx(std::vector<float>& L, std::vector<float>& R, const Preset* pr, std::function<void(std::vector<float>&, ParamLayout&)> tweak = nullptr) {
    ParamLayout lay;
    auto P = pnbtest::defaultParams(VoiceFx::addParams, lay, "t1.vfx.");
    if (pr)
        for (const auto& v : pr->values) {
            if (std::strncmp(v.id, "vfx.", 4)) continue;
            const int i = lay.indexOf(std::string("t1.") + v.id);
            if (i >= 0) P[(size_t)i] = v.value;
        }
    if (tweak) tweak(P, lay);
    std::unique_ptr<VoiceFx> fx(new VoiceFx());
    fx->prepare(48000.0, 256);
    fx->setParams(P.data());
    for (size_t i = 0; i + 256 <= L.size(); i += 256) fx->process(&L[i], &R[i], 256);
}
const Preset* presetNamed(const char* name) {
    for (const auto& p : AN::presets())
        if (!std::strcmp(p.name, name)) return &p;
    return nullptr;
}
void out(const std::string& name, const std::vector<float>& L, const std::vector<float>& R) {
    save(name + ".wav", L, R);
    mp3(name + ".wav", name + ".mp3");
}

void testRenderDemos() {
    std::printf("\n== Demonstrations\n");
    std::vector<float> L, R;
    // 1. the same note eight times, Life 50 % then Life 0 (a plucked default card patch, a little room)
    for (float life : {50.f, 0.f}) {
        Rig r;
        r.set("life", life);
        r.set("decay", 1.2f);
        r.set("sustain", 0.f);
        r.set("release", 0.8f);
        r.set("fdecay", 0.6f);
        r.set("fsustain", 0.f);
        r.set("envamt", 45.f);
        for (int i = 0; i < 8; ++i) r.note(0.2 + 0.9 * i, 0.5, 57.f, 0.7f);
        std::vector<float> a, b;
        r.render(0.2 + 0.9 * 8 + 1.0, a, b);
        L.insert(L.end(), a.begin(), a.end());
        R.insert(R.end(), b.begin(), b.end());
    }
    applyVfx(L, R, nullptr, [](std::vector<float>& P, ParamLayout& l) { P[(size_t)l.indexOf("t1.vfx.reverb")] = 4; P[(size_t)l.indexOf("t1.vfx.rvmix")] = 15; });
    out("demo_same_note_life50_then_life0", L, R);
    // 2. the voice cards rotating: one chord struck six times (Wear 70 %): every time on other cards
    {
        Rig r;
        r.set("wear", 70.f);
        r.set("spread", 60.f);
        r.set("decay", 1.6f);
        r.set("sustain", 30.f);
        r.set("release", 0.7f);
        for (int k = 0; k < 6; ++k)
            for (float n : {50.f, 57.f, 62.f, 65.f}) r.note(0.2 + 1.3 * k, 1.0, n, 0.7f);
        r.render(0.2 + 1.3 * 6 + 1.5, L, R);
        applyVfx(L, R, nullptr, [](std::vector<float>& P, ParamLayout& l) { P[(size_t)l.indexOf("t1.vfx.reverb")] = 3; P[(size_t)l.indexOf("t1.vfx.rvmix")] = 18; });
        out("demo_cards_rotating_chord_wear70", L, R);
    }
    // 3. a resonant filter sweep on each core (saw, C2, resonance 75 %): OTA cascade, ladder, 2-pole
    {
        std::vector<float> aL, aR;
        for (int ft = 1; ft <= 3; ++ft) {
            Rig r;
            r.set("filter", (float)ft);
            r.set("vco2", 50.f);
            r.set("res", 75.f);
            r.set("envamt", 0.f);
            r.set("keytrack", 0.f);
            r.set("sustain", 100.f);
            r.set("attack", 0.05f);
            r.set("release", 0.4f);
            r.set("cutoff", 80.f);
            r.note(0.1, 5.6, 36.f, 0.8f);
            for (int i = 0; i <= 60; ++i) {
                const double t = 0.2 + 5.2 * i / 60.0;
                const double u = i <= 30 ? i / 30.0 : (60 - i) / 30.0;
                r.param(t, "cutoff", (float)(80.0 * std::pow(100.0, u)));
            }
            std::vector<float> a, b;
            r.render(6.3, a, b);
            aL.insert(aL.end(), a.begin(), a.end());
            aR.insert(aR.end(), b.begin(), b.end());
        }
        out("demo_filter_sweep_cascade_ladder_2pole", aL, aR);
    }
    // 4. the bass: legato glides and accents (Deep Pulse Bass, then Rubber Bass)
    {
        std::vector<float> aL, aR;
        for (const char* name : {"Deep Pulse Bass", "Rubber Bass"}) {
            Rig r;
            r.preset(*presetNamed(name));
            const float notes[16] = {33, 33, 45, 33, 36, 36, 38, 40, 33, 33, 45, 43, 41, 40, 38, 36};
            const float vel[16] = {.95f, .6f, .7f, .6f, .95f, .6f, .7f, .65f, .95f, .6f, 1.f, .7f, .95f, .65f, .7f, .6f};
            const bool slide[16] = {0, 0, 1, 0, 0, 0, 1, 1, 0, 0, 1, 1, 0, 1, 1, 0};
            const double step = 0.22;
            for (int i = 0; i < 16; ++i) {
                const double len = (i + 1 < 16 && slide[i + 1]) ? step * 1.15 : step * 0.6;
                r.note(0.1 + step * i, len, notes[i], vel[i]);
            }
            std::vector<float> a, b;
            r.render(0.1 + step * 16 + 0.6, a, b);
            applyVfx(a, b, presetNamed(name));
            aL.insert(aL.end(), a.begin(), a.end());
            aR.insert(aR.end(), b.begin(), b.end());
        }
        out("demo_bass_glide_accent", aL, aR);
    }
    // 5. the string machine: a chord dry (phase-locked octaves, no ensemble), then through the Ensemble
    {
        const Preset* pr = presetNamed("Ensemble Strings");
        std::vector<float> aL, aR;
        for (int pass = 0; pass < 2; ++pass) {
            Rig r;
            r.preset(*pr);
            for (float n : {45.f, 52.f, 57.f, 60.f, 64.f}) r.note(0.2, 3.5, n, 0.7f);
            for (float n : {41.f, 48.f, 57.f, 60.f, 65.f}) r.note(4.2, 3.5, n, 0.7f);
            std::vector<float> a, b;
            r.render(9.5, a, b);
            if (pass == 1) applyVfx(a, b, pr);
            aL.insert(aL.end(), a.begin(), a.end());
            aR.insert(aR.end(), b.begin(), b.end());
        }
        out("demo_string_machine_dry_then_ensemble", aL, aR);
    }
    // 6. Wear 0 % then 100 %: the same phrase on a new, freshly calibrated instrument, then on an old one
    {
        std::vector<float> aL, aR;
        const Preset* pr = presetNamed("Night Pad");
        for (float wear : {0.f, 100.f}) {
            Rig r;
            r.preset(*pr);
            r.set("wear", wear);
            r.set("attack", 0.15f);
            r.set("release", 1.5f);
            const float ch[3][4] = {{45, 52, 60, 64}, {41, 48, 57, 64}, {43, 50, 59, 62}};
            for (int k = 0; k < 3; ++k)
                for (float n : ch[k]) r.note(0.2 + 2.2 * k, 2.0, n + 12.f, 0.7f);
            r.note(6.9, 2.5, 69.f, 0.7f);
            r.note(6.9, 2.5, 81.f, 0.6f);
            std::vector<float> a, b;
            r.render(10.5, a, b);
            applyVfx(a, b, pr);
            aL.insert(aL.end(), a.begin(), a.end());
            aR.insert(aR.end(), b.begin(), b.end());
        }
        out("demo_wear0_then_wear100", aL, aR);
    }
    // 7. the self-oscillating ladder played as an oscillator (resonance 100 %, key tracking 100 %), a fifth melody
    {
        Rig r;
        r.set("model", AN::kMono);
        r.set("saw", 0.f);
        r.set("vco2", 0.f);
        r.set("res", 100.f);
        r.set("keytrack", 100.f);
        r.set("cutoff", 261.63f);
        r.set("envamt", 0.f);
        r.set("glide", 0.08f);
        r.set("sustain", 100.f);
        r.set("attack", 0.03f);
        r.set("release", 0.5f);
        r.set("level", 9.f);
        const float mel[8] = {60, 67, 72, 71, 67, 64, 62, 60};
        for (int i = 0; i < 8; ++i) r.note(0.2 + 0.5 * i, 0.55, mel[i], 0.8f);
        r.render(5.0, L, R);
        applyVfx(L, R, nullptr, [](std::vector<float>& P, ParamLayout& l) { P[(size_t)l.indexOf("t1.vfx.reverb")] = 2; P[(size_t)l.indexOf("t1.vfx.rvmix")] = 25; });
        out("demo_self_oscillating_ladder_melody", L, R);
    }
}


// ---------------------------------------------------------------------------
/// Every preset, dry, on the audition's phrases (tools/audition.cpp): the engine's own peak must stay below its
/// output limiter (0.8 = -1.9 dBFS), with some headroom.
void testPresetPeaks() {
    std::printf("\n== Presets: engine output (dry) on the audition phrases, before the track's level and effects\n");
    struct Ev { double t; float note; float vel; double dur; };
    const std::vector<Ev> keys = {
        {0.00, 57, .58f, 3.2}, {0.00, 64, .52f, 3.2}, {0.02, 72, .70f, 0.85}, {0.90, 71, .55f, 0.75}, {1.70, 69, .62f, 1.5},
        {3.40, 53, .60f, 3.2}, {3.40, 60, .52f, 3.2}, {3.42, 69, .64f, 0.75}, {4.20, 72, .68f, 0.75}, {5.00, 76, .74f, 1.6},
        {6.80, 55, .60f, 2.8}, {6.80, 62, .50f, 2.8}, {6.82, 74, .70f, 0.75}, {7.60, 71, .60f, 0.75}, {8.40, 67, .55f, 1.2},
        {9.90, 76, .55f, 0.30}, {10.25, 76, .62f, 0.30}, {10.60, 76, .58f, 0.30}, {10.95, 76, .66f, 0.55},
        {11.80, 45, .62f, 3.2}, {11.82, 52, .56f, 3.2}, {11.84, 60, .58f, 3.2}, {11.86, 64, .60f, 3.2}, {11.88, 69, .66f, 3.2}};
    const std::vector<Ev> bass = {
        {0.00, 33, .70f, 1.5}, {1.70, 33, .55f, 0.4}, {2.20, 40, .62f, 1.0}, {3.40, 29, .72f, 2.4}, {6.00, 36, .60f, 0.6},
        {6.80, 31, .70f, 1.4}, {8.40, 38, .58f, 1.2}, {9.90, 33, .55f, 0.3}, {10.25, 33, .62f, 0.3}, {10.60, 33, .58f, 0.3},
        {10.95, 33, .66f, 0.5}, {11.80, 33, .72f, 3.2}};
    FILE* f = csv("presets.csv", "preset,category,engine_peak_dbfs,engine_rms_dbfs");
    for (const auto& pr : AN::presets()) {
        Rig r;
        r.preset(pr);
        const bool isBass = !std::strcmp(pr.category, "Bass");
        for (const auto& e : isBass ? bass : keys) r.note(0.1 + e.t, e.dur, e.note, e.vel);
        std::vector<float> L, R;
        r.render(19.0, L, R);
        const double pk = db(peakOf(L, R)), rm = db(rmsOf(mono(L, R), 0, L.size()));
        std::printf("  %-18s %-8s peak %6.1f dBFS  rms %6.1f dBFS\n", pr.name, pr.category, pk, rm);
        if (f) std::fprintf(f, "%s,%s,%.2f,%.2f\n", pr.name, pr.category, pk, rm);
        CHECK(pk < -3.0, "%s: engine peak %.1f dBFS (the output limiter starts at -1.9)", pr.name, pk);
    }
    if (f) std::fclose(f);
}

}  // namespace

int main(int argc, char** argv) {
    std::vector<std::string> only;
    for (int a = 1; a < argc; ++a) {
        if (!std::strcmp(argv[a], "quick")) gQuick = true;
        else if (!std::strcmp(argv[a], "mp3")) gMp3 = true;
        else if (!std::strcmp(argv[a], "verbose")) gVerbose = true;
        else if (!std::strcmp(argv[a], "only")) continue;
        else only.push_back(argv[a]);
    }
    auto want = [&](const char* n) { if (only.empty()) return true; for (auto& o : only) if (o == n) return true; return false; };
    if (std::system(("mkdir -p " + kOut + " " + kMp3 + " " + kDoc).c_str()) != 0) return 2;
    if (want("params")) testParams();
    if (want("level")) testLevel();
    if (want("pitch")) testPitch();
    if (want("selfosc")) testSelfOsc();
    if (want("alias")) testAlias();
    if (want("organic")) testOrganic();
    if (want("cards")) testCards();
    if (want("mono")) testMono();
    if (want("mpe")) testExpression();
    if (want("clicks")) testClicks();
    if (want("fuzz")) testFuzz();
    if (want("alloc")) testAllocations();
    if (want("cpu")) testCpu();
    if (want("presets")) testPresetPeaks();
    if (want("render")) testRenderDemos();
    std::printf("\n%s (%d)\n", gFail ? "FAILED" : "ALL PASSED", gFail);
    return gFail ? 1 : 0;
}
