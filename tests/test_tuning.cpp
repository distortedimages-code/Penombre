// Penombre — tests of the microtonal tunings and of the MIDI output (docs/TUNING.md, docs/MIDI.md).
//   built by CMake as penombre_test_tuning (tools/CMakeLists.txt); run without arguments (or "quick": a 2-minute
//   clock run instead of one hour, e.g. under valgrind).
//   Exit code = number of failed checks.
//
// Covered: the tuning tables against their sources (cents), the Scala .scl / .kbm parsers on good and bad files,
// key -> pitch mapping (12-TET identity, anchors, periods, amount, reference pitch, keyboard maps), harmony in
// non-12 tunings (progressions of every style, chord tones inside the mode), the sequencer output of every
// algorithm in several tunings, and the MIDI output of the engine (channels, destinations, MPE bend math, MTS
// SysEx bytes, clock timing over an hour, no stuck notes on stop / destination / channel / mode changes).
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "../core/src/Engine.h"
#include "../core/src/midi/MidiOut.h"
#include "../core/src/seq/Harmony.h"
#include "../core/src/seq/Sequencer.h"
#include "../core/src/tuning/Tuning.h"

using namespace pnb;

namespace {

int gFail = 0, gChecks = 0;
bool gQuick = false;  // "quick": 2 minutes of clock instead of an hour (valgrind)
#define CHECK(cond, ...)                \
    do {                                \
        ++gChecks;                      \
        if (!(cond)) {                  \
            std::printf("  ** FAIL: "); \
            std::printf(__VA_ARGS__);   \
            std::printf("\n");          \
            ++gFail;                    \
        }                               \
    } while (0)

double ratio(double n, double d) { return 1200.0 * std::log2(n / d); }

int findTuning(const char* name) {
    for (int i = 0; i < numBuiltinTunings(); ++i)
        if (!std::strcmp(builtinTuning(i).name, name)) return i;
    std::printf("  ** unknown tuning %s\n", name);
    ++gFail;
    return 0;
}

bool near(double a, double b, double tol) { return std::fabs(a - b) <= tol; }

// ================================================================================================ tables
void testTables() {
    std::printf("== Tuning tables (cents) against their sources\n");
    CHECK(numBuiltinTunings() >= 30, "library size %d", numBuiltinTunings());
    for (int i = 0; i < numBuiltinTunings(); ++i) {
        const Tuning& t = builtinTuning(i);
        bool ok = t.steps >= 1 && t.cents[0] == 0.0 && t.period > 0.0;
        for (int k = 1; k < t.steps; ++k) ok &= t.cents[k] > t.cents[k - 1] && t.cents[k] < t.period;
        for (int k = 0; k < t.modeSize; ++k) ok &= t.mode[k] >= 0 && t.mode[k] < t.steps && (k == 0 || t.mode[k] > t.mode[k - 1]);
        ok &= t.modeRule != (int)ModeRule::Fixed || (t.modeSize > 0 && t.mode[0] == 0);
        ok &= std::strlen(t.name) > 0 && std::strlen(t.desc) > 10;
        CHECK(ok, "tuning %d (%s) malformed", i, t.name);
    }
    auto expect12 = [](const char* name, const double* want, double tol) {
        const Tuning& t = builtinTuning(findTuning(name));
        double worst = 0.0;
        for (int k = 0; k < 12; ++k) worst = std::max(worst, std::fabs(t.cents[k] - want[k]));
        CHECK(t.chromatic() && worst <= tol, "%s: max deviation %.4f c", name, worst);
        std::printf("  %-18s ok (max dev %.4f c)\n", name, worst);
    };
    {   // Pythagorean: Eb..G# chain of pure fifths
        const double w[12] = {0, ratio(2187, 2048), ratio(9, 8), ratio(32, 27), ratio(81, 64), ratio(4, 3), ratio(729, 512),
                              ratio(3, 2), ratio(6561, 4096), ratio(27, 16), ratio(16, 9), ratio(243, 128)};
        expect12("Pythagoricien", w, 1e-6);
    }
    {   // quarter-comma meantone (Barbour 1951, table 5): C# 76.0, D 193.2, Eb 310.3, E 386.3, F 503.4, F# 579.5
        const double w[12] = {0, 76.049, 193.157, 310.265, 386.314, 503.422, 579.471, 696.578, 772.627, 889.735, 1006.843, 1082.892};
        expect12("Mésotonique 1/4", w, 0.001);
    }
    {   // Werckmeister III (Werckmeister 1691; values as in the Scala archive werck3.scl)
        const double w[12] = {0, 90.225, 192.180, 294.135, 390.225, 498.045, 588.270, 696.090, 792.180, 888.270, 996.090, 1092.180};
        expect12("Werckmeister III", w, 0.001);
    }
    {   // Vallotti (vallotti.scl)
        const double w[12] = {0, 94.135, 196.090, 298.045, 392.180, 501.955, 592.180, 698.045, 796.090, 894.135, 1000.000, 1090.225};
        expect12("Vallotti", w, 0.001);
    }
    {   // Kirnberger III (kirnberger.scl)
        const double w[12] = {0, 90.225, 193.157, 294.135, 386.314, 498.045, 590.224, 696.578, 792.180, 889.735, 996.090, 1088.269};
        expect12("Kirnberger III", w, 0.001);
    }
    {
        const double w[12] = {0, ratio(16, 15), ratio(9, 8), ratio(6, 5), ratio(5, 4), ratio(4, 3), ratio(45, 32), ratio(3, 2),
                              ratio(8, 5), ratio(5, 3), ratio(9, 5), ratio(15, 8)};
        expect12("Juste 5-limite", w, 1e-9);
        const double w7[12] = {0, ratio(15, 14), ratio(9, 8), ratio(7, 6), ratio(5, 4), ratio(4, 3), ratio(7, 5), ratio(3, 2),
                               ratio(14, 9), ratio(5, 3), ratio(7, 4), ratio(15, 8)};
        expect12("Juste 7-limite", w7, 1e-9);
    }
    {   // maqamat in 24-TET notation (maqamworld): mode degrees
        const Tuning& r = builtinTuning(findTuning("Maqam Rast"));
        CHECK(r.modeRule == (int)ModeRule::Fixed && r.modeSize == 7 && r.cents[4] == 350.0 && r.cents[11] == 1050.0, "Rast");
        const Tuning& b = builtinTuning(findTuning("Maqam Bayati"));
        CHECK(b.cents[2] == 150.0 && b.cents[3] == 300.0 && b.cents[10] == 1000.0, "Bayati");
        const Tuning& h = builtinTuning(findTuning("Makam Hicaz"));  // AEU: 5 + 12 + 5 commas, then Rast pentachord
        const double cm = 1200.0 / 53.0;
        CHECK(near(h.cents[1], 5 * cm, 1e-9) && near(h.cents[4], 17 * cm, 1e-9) && near(h.cents[5], 22 * cm, 1e-9) &&
                  near(h.cents[9], 39 * cm, 1e-9),
              "Hicaz commas");
        const Tuning& u = builtinTuning(findTuning("Makam Uşşak"));
        CHECK(near(u.cents[2], 8 * cm, 1e-9) && near(u.cents[3], 13 * cm, 1e-9) && near(u.cents[8], 35 * cm, 1e-9), "Uşşak commas");
        const Tuning& y = builtinTuning(findTuning("Raga Yaman"));
        CHECK(near(y.cents[6], ratio(45, 32), 1e-9) && near(y.cents[4], ratio(5, 4), 1e-9) && y.modeSize == 7, "Yaman");
        const Tuning& bh = builtinTuning(findTuning("Raga Bhairav"));
        CHECK(near(bh.cents[1], ratio(256, 243), 1e-9) && near(bh.cents[8], ratio(128, 81), 1e-9), "Bhairav ati-komal");
        const Tuning& sh = builtinTuning(findTuning("Dastgah Shur"));
        CHECK(sh.cents[2] == 135.0 && sh.cents[3] == 295.0, "Shur (Farhat)");
    }
    {
        const Tuning& s = builtinTuning(findTuning("22 shrutis"));
        CHECK(s.steps == 22 && near(s.cents[7], ratio(5, 4), 1e-9) && near(s.cents[13], ratio(3, 2), 1e-9) &&
                  near(s.cents[21], ratio(243, 128), 1e-9),
              "22 shrutis");
        const Tuning& h = builtinTuning(findTuning("Série harmonique"));
        CHECK(h.steps == 8 && near(h.cents[6], ratio(7, 4), 1e-9) && near(h.cents[3], ratio(11, 8), 1e-9), "harmonic series");
        const Tuning& sl = builtinTuning(findTuning("Slendro"));
        CHECK(sl.steps == 5 && sl.period == 1208.0 && sl.cents[1] == 231.0 && sl.cents[4] == 955.0, "slendro (Surjodiningrat avg)");
        const Tuning& pb = builtinTuning(findTuning("Pelog bem"));
        const Tuning& pr = builtinTuning(findTuning("Pelog barang"));
        CHECK(pb.steps == 7 && pb.cents[3] == 539.0 && pb.period == 1206.0 && pr.cents[1] == 138.0 && pr.cents[6] == 1086.0, "pelog");
        CHECK(near(builtinTuning(findTuning("Thaï 7-EDO")).cents[1], 1200.0 / 7, 1e-9), "Thai 7-EDO");
        for (int n : {19, 22, 24, 31, 53}) {
            char name[16];
            std::snprintf(name, sizeof name, "%d-EDO", n);
            const Tuning& e = builtinTuning(findTuning(name));
            CHECK(e.steps == n && near(e.cents[1], 1200.0 / n, 1e-9), "%s", name);
        }
        const Tuning& bp = builtinTuning(findTuning("Bohlen–Pierce"));
        CHECK(bp.steps == 13 && near(bp.period, 1901.955, 0.001) && near(bp.cents[1], 146.304, 0.001) && bp.modeSize == 9, "BP");
        const Tuning& al = builtinTuning(findTuning("Carlos Alpha"));
        const Tuning& be = builtinTuning(findTuning("Carlos Beta"));
        CHECK(near(al.cents[1], 77.965, 1e-6) && near(be.cents[1], 63.833, 1e-6) && near(be.cents[11], 702.163, 0.01), "Alpha/Beta");
    }
}

// ================================================================================================ Scala
void testScala() {
    std::printf("== Scala parser (.scl / .kbm)\n");
    char err[160];
    auto scl = [&](const char* text, Tuning& t) { return parseScl(text, (int)std::strlen(text), t, err, sizeof err); };
    Tuning t;
    {   // the example of the Scala help file, with comments, CRLF and trailing text
        const char* f =
            "! meanquar.scl\r\n!\r\n1/4-comma meantone scale. Pietro Aaron's temperament (1523)\r\n 12\r\n!\r\n"
            " 76.04900\r\n 193.15686\r\n 310.26471\r\n 5/4\r\n 503.42157\r\n 579.47057\r\n 696.57843\r\n 25/16\r\n"
            " 889.73529\r\n 1006.84314\r\n 1082.89214\r\n 2/1\r\n";
        const bool ok = scl(f, t);
        CHECK(ok && t.steps == 12 && t.chromatic() && near(t.cents[4], 386.3137, 1e-3) && near(t.cents[8], ratio(25, 16), 1e-9),
              "meanquar.scl (%s)", err);
        CHECK(!std::strcmp(t.desc, "1/4-comma meantone scale. Pietro Aaron's temperament (1523)") && std::strlen(t.name) > 20,
              "description");
    }
    {   // empty description, integer "2" as period, unsorted, comments in the middle, trailing text, BOM
        const char* f = "\xEF\xBB\xBF! x\n\n5\n! comment\n700.0 fifth\n3/2\n 200.000 tone\n9/8\n2\n";
        const bool ok = scl(f, t);
        // 700.0 and 3/2 are distinct; 200 and 9/8 are distinct; sorted
        CHECK(ok && t.steps == 5 && t.cents[1] == 200.0 && near(t.cents[2], ratio(9, 8), 1e-9) && t.cents[3] == 700.0 &&
                  t.period == 1200.0 && t.modeRule == (int)ModeRule::AllSteps,
              "unsorted scale (%s) steps %d", err, t.steps);
        CHECK(!std::strcmp(t.name, "Gamme importée"), "default name");
    }
    {   // non-octave: Bohlen-Pierce equal tempered, period 3/1
        std::string f = "BP\n13\n";
        for (int k = 1; k < 13; ++k) { char b[32]; std::snprintf(b, sizeof b, "%.5f\n", k * ratio(3, 1) / 13); f += b; }
        f += "3/1\n";
        const bool ok = scl(f.c_str(), t);
        CHECK(ok && t.steps == 13 && near(t.period, 1901.955, 1e-3) && !t.chromatic(), "BP .scl (%s)", err);
    }
    {   // a 53-EDO file (larger than a mode): the global scale chooses the degrees
        std::string f = "53\n 53\n";
        for (int k = 1; k <= 53; ++k) { char b[32]; std::snprintf(b, sizeof b, "%.6f\n", k * 1200.0 / 53); f += b; }
        CHECK(scl(f.c_str(), t) && t.steps == 53 && t.modeRule == (int)ModeRule::FromScale, "53-EDO .scl");
    }
    struct Bad { const char* text; const char* why; };
    const Bad bad[] = {
        {"", "empty"},
        {"desc only\n", "missing count"},
        {"d\nabc\n", "count not a number"},
        {"d\n3\n100.0\n200.0\n", "fewer notes than announced"},
        {"d\n2\n-3/2\n2/1\n", "negative ratio"},
        {"d\n2\n3/0\n2/1\n", "zero denominator"},
        {"d\n2\n3/2x\n2/1\n", "garbage in a ratio"},
        {"d\n2\n1.2.3\n2/1\n", "bad cents"},
        {"d\n0\n", "zero notes"},
        {"d\n500\n", "too many notes"},
        {"d\n1\n0.0\n", "period zero"},
        {"d\n1\n-1200.0\n", "negative period"},
    };
    for (const Bad& b : bad) {
        err[0] = 0;
        const bool ok = scl(b.text, t);
        CHECK(!ok && err[0], "bad .scl accepted: %s", b.why);
    }
    CHECK(!parseScl(nullptr, 0, t, err, sizeof err), "null text");
    // ---- .kbm
    KeyboardMap m;
    auto kbm = [&](const char* text) { return parseKbm(text, (int)std::strlen(text), m, err, sizeof err); };
    {
        const char* f = "! 7 white keys\n12\n0\n127\n60\n69\n440.0\n7\n0\nx\n1\nx\n2\n3\nx\n4\nx\n5\nx\n6\n";
        CHECK(kbm(f) && m.size == 12 && m.middleKey == 60 && m.refKey == 69 && m.refHz == 440.0 && m.octaveDegree == 7 &&
                  m.map[0] == 0 && m.map[1] == -1 && m.map[11] == 6,
              "white-key .kbm (%s)", err);
        CHECK(kbm("0\n0\n127\n60\n60\n261.6255653\n0\n") && m.size == 0, "linear .kbm");
        CHECK(!kbm("12\n0\n127\n60\n69\n"), "incomplete .kbm");
        CHECK(!kbm("12\n0\n200\n60\n69\n440\n12\n"), "key out of range");
        CHECK(!kbm("12\n0\n127\n60\n69\n-1\n12\n"), "negative frequency");
        CHECK(!kbm("2\n0\n127\n60\n69\n440\n2\n0\nfoo\n"), "bad mapping entry");
    }
    {   // keyboard map applied to the input of an imported 7-note scale: white keys -> degrees, black keys unmapped
        Tuning t7;
        CHECK(scl("maj\n7\n9/8\n5/4\n4/3\n3/2\n5/3\n15/8\n2/1\n", t7), "7-note scale");
        t7.hasKbm = kbm("12\n0\n127\n60\n69\n440.0\n7\n0\nx\n1\nx\n2\n3\nx\n4\nx\n5\nx\n6\n");
        t7.kbm = m;
        TuningMap tm;
        tm.build(t7, 0, 0, 0, 1.f, 440.f);
        int key = 0;
        CHECK(tm.inputKey(60, key) && key == 60, "middle C -> tonic key (%d)", key);
        CHECK(!tm.inputKey(61, key), "black key unmapped");
        CHECK(tm.inputKey(64, key) && key == 62 && near(tm.pitch((float)key), 60 + ratio(5, 4) / 100, 1e-4), "E -> degree 2");
        CHECK(tm.inputKey(72, key) && key == 67 && near(tm.pitch((float)key), 72.0, 1e-4), "C5 -> next period");
        CHECK(tm.inputKey(59, key) && key == 59 && near(tm.pitch((float)key), 60 + (ratio(15, 8) - 1200) / 100, 1e-4), "B3");
    }
}

// ================================================================================================ key -> pitch
void testMapping() {
    std::printf("== Key -> pitch mapping\n");
    TuningMap tm;
    tm.build(builtinTuning(0), 9, 1, 0, 1.f, 440.f);
    bool ident = true;
    for (int k = -60; k < 300; ++k) ident &= tm.pitch((float)k) == (float)k;
    CHECK(ident && !tm.degree && tm.P == 12, "12-TET is the identity (bit exact)");
    CHECK(tm.pitch(60.5f) == 60.5f, "fractional key");
    // just intonation on the tonic (A): A is exact, C# is a pure 5/4 above
    const int ji = findTuning("Juste 5-limite");
    tm.build(builtinTuning(ji), 9, 0, 0, 1.f, 440.f);
    CHECK(tm.pitch(69.f) == 69.f && near(tm.pitch(73.f), 69 + ratio(5, 4) / 100, 1e-4) && near(tm.pitch(64.f), 57 + ratio(3, 2) / 100, 1e-4),
          "JI anchored on the tonic");
    tm.build(builtinTuning(ji), 9, 0, 0, 0.5f, 440.f);
    CHECK(near(tm.pitch(73.f), 73 + 0.5 * (ratio(5, 4) - 400) / 100, 1e-4), "amount 50 %%");
    tm.build(builtinTuning(ji), 9, 0, 0, 1.f, 432.f);
    CHECK(near(tm.pitch(69.f), 69 + 12 * std::log2(432.0 / 440.0), 1e-4), "reference pitch 432 Hz");
    // historical temperament anchored on C, whatever the tonic; or on the tonic when asked
    const int w3 = findTuning("Werckmeister III");
    tm.build(builtinTuning(w3), 2, 0, 0, 1.f, 440.f);
    CHECK(tm.pitch(60.f) == 60.f && near(tm.pitch(64.f), 63.90225, 1e-4) && near(tm.pitch(62.f), 61.9218, 1e-4), "Werckmeister on C");
    tm.build(builtinTuning(w3), 2, 0, 1, 1.f, 440.f);
    CHECK(tm.pitch(62.f) == 62.f && near(tm.pitch(66.f), 65.90225, 1e-4), "Werckmeister on the tonic (D)");
    // degree tunings: one key per step, the tonic on key 60 + tonic, periods
    const int e31 = findTuning("31-EDO");
    tm.build(builtinTuning(e31), 0, 0, 0, 1.f, 440.f);
    CHECK(tm.degree && tm.P == 31 && tm.pitch(60.f) == 60.f && near(tm.pitch(91.f), 72.0, 1e-4) && near(tm.pitch(70.f), 60 + 10 * 12.0 / 31, 1e-4),
          "31-EDO keys");
    int want[7] = {0, 5, 10, 13, 18, 23, 28};  // meantone major
    bool same = tm.modeSize == 7;
    for (int i = 0; i < 7 && same; ++i) same &= tm.mode[i] == want[i];
    CHECK(same && tm.fifth == 18 && tm.stack == 2 && !tm.minor, "31-EDO major mode / fifth");
    tm.build(builtinTuning(e31), 0, 0, 0, 0.f, 440.f);
    CHECK(tm.pitch(70.f) == 64.f && tm.pitch(65.f) == 62.f, "31-EDO amount 0 -> nearest semitone (%g)", tm.pitch(70.f));
    const int e53 = findTuning("53-EDO");
    tm.build(builtinTuning(e53), 0, 0, 0, 1.f, 440.f);
    CHECK(tm.mode[2] == 17 && tm.mode[1] == 9 && tm.mode[4] == 31, "53-EDO just major (5/4 = 17 steps)");
    tm.build(builtinTuning(e53), 0, 1, 0, 1.f, 440.f);
    CHECK(tm.mode[2] == 14 && tm.minor, "53-EDO minor third 6/5 = 14 steps");
    CHECK(near(tm.pitch((float)tm.keyLo), 0.0, 0.3) && tm.pitch((float)tm.keyLo - 1) < 0.f && tm.pitch((float)tm.keyHi) <= 127.f &&
              tm.pitch((float)tm.keyHi + 1) > 127.f,
          "key range of 53-EDO (%d..%d)", tm.keyLo, tm.keyHi);
    const int bp = findTuning("Bohlen–Pierce");
    tm.build(builtinTuning(bp), 0, 0, 0, 1.f, 440.f);
    CHECK(tm.P == 13 && near(tm.pitch(73.f), 60 + 19.01955, 1e-4) && tm.modeSize == 9 && tm.fifth == 6 && tm.registerPeriods(6) == 1,
          "BP tritave");
    const int sl = findTuning("Slendro");
    tm.build(builtinTuning(sl), 9, 1, 0, 1.f, 440.f);
    CHECK(tm.modeSize == 5 && tm.stack == 2 && near(tm.pitch(69.f + 5.f), 69 + 12.08, 1e-4), "slendro");
}

// ================================================================================================ harmony
struct TProvider : HarmonyProvider {
    TuningMap tm;
    int tonic = 9, scale = 1, style = 2, changes = 4, variation = 0, bpb = 4;
    double barsPerChord = 2.0;
    float mutation = 0.f;
    Progression prog;
    uint32_t cyc = 0xFFFFFFFF;
    void setTuning(int index) { tm.build(builtinTuning(index), tonic, scale, 0, 1.f, 440.f); cyc = 0xFFFFFFFF; }
    void harmonyAt(double beat, HarmonyContext& out) override {
        const double chordLen = barsPerChord * bpb;
        const uint32_t c = (uint32_t)std::floor(beat / (chordLen * changes));
        if (c != cyc) { buildProgression(style, changes, variation, tm, mutation, c, 977u * variation + 1u, prog); cyc = c; }
        const long long abs = (long long)std::floor(beat / chordLen);
        const int idx = (int)(abs % prog.count);
        out.tonic = tonic; out.scaleId = scale; out.chord = prog.chords[idx];
        out.nextChord = prog.chords[(idx + 1) % prog.count]; out.chordIndex = idx; out.changes = prog.count;
        out.chordStartBeat = abs * chordLen; out.chordLengthBeats = chordLen;
        out.tm = &tm;
        out.chordScaleSize = chordScaleKeys(tm.mode, tm.modeSize, tm.degree ? tm.P : 12, out.chord, out.chordScale);
    }
    int beatsPerBar() const override { return bpb; }
};

bool inMode(const TuningMap& tm, int off) {
    for (int i = 0; i < tm.modeSize; ++i) if (tm.mode[i] == off) return true;
    return false;
}

void testHarmony() {
    std::printf("== Harmony in every tuning: progressions of every style, chords inside the mode\n");
    TProvider hp;
    for (int ti = 0; ti < numBuiltinTunings(); ++ti) {
        hp.setTuning(ti);
        const TuningMap& tm = hp.tm;
        const int P = tm.degree ? tm.P : 12;
        int bad = 0, total = 0, outside = 0, thin = 0;
        for (int style = 0; style < (int)ProgStyle::Count; ++style)
            for (int ch = 1; ch <= kMaxChanges; ++ch)
                for (int var = 0; var < 3; ++var)
                    for (int cyc = 0; cyc < 3; ++cyc) {
                        Progression pr;
                        buildProgression(style, ch, var, tm, cyc ? 0.7f : 0.f, (uint32_t)cyc, 977u * var + 1u, pr);
                        for (int k = 0; k < pr.count; ++k) {
                            const Chord& c = pr.chords[k];
                            ++total;
                            if (c.P != P || c.root < 0 || c.root >= P || c.bass < 0 || c.bass >= P || c.n < 1 || c.iv[0] != 0) ++bad;
                            if (c.n < 2) ++thin;
                            if (tm.degree)
                                for (int j = 0; j < c.n; ++j) outside += !inMode(tm, (c.root + c.iv[j]) % P);
                        }
                    }
        CHECK(bad == 0 && thin == 0, "%s: %d malformed / %d thin chords of %d", builtinTuning(ti).name, bad, thin, total);
        if (tm.degree) CHECK(outside == 0, "%s: %d chord tones outside the mode", builtinTuning(ti).name, outside);
    }
    // names and a sample progression for a few tunings
    for (const char* name : {"Slendro", "31-EDO", "Bohlen–Pierce", "22 shrutis", "Série harmonique", "Pelog bem"}) {
        hp.setTuning(findTuning(name));
        Progression pr;
        buildProgression(2, 4, 0, hp.tm, 0.f, 0, 1, pr);
        std::printf("  %-18s mode %2d/%-3d stack %d fifth %2d %s:", name, hp.tm.modeSize, hp.tm.P, hp.tm.stack, hp.tm.fifth,
                    hp.tm.minor ? "min" : "maj");
        for (int k = 0; k < pr.count; ++k) {
            char buf[48];
            degreeChordName(pr.chords[k], hp.tm, buf, sizeof buf);
            std::printf(" %s", buf);
        }
        std::printf("\n");
    }
    // a heptatonic degree tuning keeps the diatonic triad qualities of the mode (31-EDO A minor: i, III, iv, v, VI...)
    hp.tonic = 9; hp.scale = 1;
    hp.setTuning(findTuning("31-EDO"));
    Chord tpl, c;
    parseChord("iv", tpl);
    degreeChord(tpl, hp.tm, c);
    CHECK(c.n == 3 && c.root == 13 && c.iv[1] == 8 && c.iv[2] == 18, "31-EDO iv = 6/5 + 3/2 stack (%d: %d %d)", c.root, c.iv[1], c.iv[2]);
    parseChord("bVImaj7", tpl);
    degreeChord(tpl, hp.tm, c);
    CHECK(c.n == 4 && c.root == 21 && c.iv[1] == 10 && c.iv[3] == 28, "31-EDO bVImaj7 (root %d, %d, %d)", c.root, c.iv[1], c.iv[3]);
}

// ================================================================================================ sequencer
std::vector<float> seqDefaults(int track) {
    ParamLayout l;
    ParamBuilder b(l, "t.", "T", "S");
    addSequencerParams(b, track);
    std::vector<float> v;
    for (int i = 0; i < l.size(); ++i) v.push_back(l.def(i).def);
    return v;
}

struct NoteOut { double t; int key; float vel; };

std::vector<NoteOut> runSeq(std::vector<std::vector<float>>& P, TProvider& hp, int focus, double bars) {
    const double sr = 48000.0, bpm = 92.0;
    SeqTrack tracks[kNumTracks];
    SeqTrack* all[kNumTracks];
    for (int i = 0; i < kNumTracks; ++i) { tracks[i].setIndex(i); all[i] = &tracks[i]; }
    std::vector<NoteOut> notes;
    const int block = 256;
    const double bps = bpm / 60.0 / sr;
    double beat = 0.0;
    SeqNoteEvent ev[600];
    while (beat < bars * hp.bpb) {
        const double b1 = beat + block * bps;
        for (int pass = 0; pass < 2; ++pass)
            for (int t = 0; t < kNumTracks; ++t) {
                const bool isBass = (int)P[t][SeqP::Algo] == 3;
                if ((pass == 0) == isBass) continue;
                int n = 0;
                tracks[t].process(beat, b1, 1.0 / bps, bpm, P[t].data(), hp, all, ev, n, 600);
                if (t != focus) continue;
                for (int k = 0; k < n; ++k)
                    if (ev[k].on) notes.push_back({beat + ev[k].offset * bps, (int)ev[k].note, ev[k].vel});
            }
        beat = b1;
    }
    return notes;
}

void testSequencer() {
    std::printf("== Sequencer output: every algorithm x tunings (keys inside the chord-scale, pitches in range)\n");
    const char* tunings[] = {"12-TET", "Juste 5-limite", "Maqam Rast", "Slendro", "Pelog barang", "22 shrutis", "31-EDO",
                             "53-EDO", "Bohlen–Pierce", "Carlos Alpha", "Série harmonique"};
    const char* algoNames[] = {"Euclide", "Glass", "Frahm", "Basse"};
    for (const char* name : tunings) {
        TProvider hp;
        hp.setTuning(findTuning(name));
        const TuningMap& tm = hp.tm;
        const int P = tm.degree ? tm.P : 12;
        std::printf("  %-18s", name);
        double worstFrac = 1.0;
        for (int algo = 0; algo < 4; ++algo)
            for (int variant = 0; variant < 2; ++variant) {
                std::vector<std::vector<float>> Pm(kNumTracks);
                for (int t = 0; t < kNumTracks; ++t) Pm[t] = seqDefaults(t);
                const int focus = 1;
                Pm[focus][SeqP::Algo] = (float)algo;
                Pm[focus][SeqP::Mute] = 0.f;
                if (algo == 3) { Pm[focus][SeqP::BSource] = 0.f; Pm[focus][SeqP::Octave] = 2.f; }
                if (variant == 1) {  // the other features of each algorithm
                    Pm[focus][SeqP::Harm] = 6.f; Pm[focus][SeqP::Voicing] = 3.f; Pm[focus][SeqP::Style] = 7.f;
                    Pm[focus][SeqP::Range] = 2.f; Pm[focus][SeqP::Phrase] = 3.f; Pm[focus][SeqP::Melody] = 0.6f;
                    Pm[focus][SeqP::GFigure] = 4.f; Pm[focus][SeqP::GCross] = 1.f; Pm[focus][SeqP::FOstinato] = 5.f;
                    Pm[focus][SeqP::BStyle] = 4.f; Pm[focus][SeqP::BRhythm] = 0.f;
                    Pm[focus][SeqP::Follow] = 0.f;
                }
                auto notes = runSeq(Pm, hp, focus, 16);
                int inScale = 0, inRange = 0, lo = 1 << 30, hi = -(1 << 30);
                std::map<int, int> distinct;
                for (const auto& n : notes) {
                    HarmonyContext H;
                    hp.harmonyAt(n.t + 1e-6, H);
                    const int off = floorMod(n.key - H.tonicRef(), P);
                    bool ok = false;
                    for (int i = 0; i < H.chordScaleSize; ++i) ok |= H.chordScale[i] == off;
                    // bass fifths and the key's own scale (Follow off) are fine too
                    ok |= floorMod(off - (H.chord.slash ? H.chord.bass : H.chord.root) - H.fifthKeys(), P) == 0;
                    ok |= inMode(tm, off);
                    inScale += ok;
                    const float p = tm.pitch((float)n.key);
                    inRange += p >= 0.f && p <= 127.f;
                    lo = std::min(lo, (int)p); hi = std::max(hi, (int)p);
                    distinct[n.key]++;
                }
                const double frac = notes.empty() ? 0.0 : (double)inScale / (double)notes.size();
                worstFrac = std::min(worstFrac, frac);
                CHECK(notes.size() >= 8, "%s %s v%d: only %zu notes", name, algoNames[algo], variant, notes.size());
                CHECK(frac >= 0.97, "%s %s v%d: %.1f %% in the chord-scale", name, algoNames[algo], variant, 100 * frac);
                CHECK(inRange == (int)notes.size(), "%s %s: pitches outside MIDI", name, algoNames[algo]);
                CHECK(distinct.size() >= 2, "%s %s v%d: %zu distinct keys", name, algoNames[algo], variant, distinct.size());
                CHECK(lo >= 12 && hi <= 112, "%s %s v%d: register %d..%d", name, algoNames[algo], variant, lo, hi);
                if (variant == 0) std::printf(" %s %3zu", algoNames[algo], notes.size());
            }
        std::printf("   in chord-scale >= %.1f %%\n", 100.0 * worstFrac);
    }
}

// ================================================================================================ MIDI
struct MidiLog {
    struct Ev { long long sample; std::vector<uint8_t> b; };
    std::vector<Ev> ev;
    void take(const Engine& e, long long blockStart) {
        int n = 0;
        const MidiOutEvent* m = e.midiOut(n);
        int last = -1;
        for (int i = 0; i < n; ++i) {
            if (m[i].offset < last) { std::printf("  ** FAIL: unsorted MIDI events\n"); ++gFail; }
            last = m[i].offset;
            ev.push_back({blockStart + m[i].offset, std::vector<uint8_t>(m[i].data, m[i].data + m[i].len)});
        }
    }
    /// sounding notes per (channel, note) after replaying the log
    int stuck() const {
        std::map<int, int> on;
        for (const auto& e : ev) {
            if (e.b.size() != 3) continue;
            const int st = e.b[0] & 0xF0, key = ((e.b[0] & 15) << 8) | e.b[1];
            if (st == 0x90 && e.b[2] > 0) on[key]++;
            else if (st == 0x80 || (st == 0x90 && e.b[2] == 0)) { if (on[key] > 0) on[key]--; }
        }
        int s = 0;
        for (auto& kv : on) s += kv.second;
        return s;
    }
};

struct Rig {
    Engine e;
    MidiLog log;
    long long pos = 0;
    static constexpr int kBlock = 256;
    float L[kBlock], R[kBlock];
    Rig() { e.prepare(48000.0, kBlock); }
    void set(const char* id, float plain) {
        const int i = e.paramIndex(id);
        if (i < 0) { std::printf("  ** unknown param %s\n", id); ++gFail; return; }
        e.setParamNorm(i, e.layout().toNorm(i, plain));
    }
    void run(double seconds) {
        const long long end = pos + (long long)(seconds * 48000.0);
        while (pos < end) {
            e.process(L, R, kBlock);
            log.take(e, pos);
            pos += kBlock;
        }
    }
};

void testMidiHelpers() {
    std::printf("== MIDI helpers: pitch bend, MTS frequency data\n");
    CHECK(MidiOutGen::bendValue(0.0, 48) == 8192 && MidiOutGen::bendValue(48.0, 48) == 16383 && MidiOutGen::bendValue(-48.0, 48) == 0,
          "bend extremes");
    CHECK(MidiOutGen::bendValue(0.25, 48) == 8235 && MidiOutGen::bendValue(-0.5, 2) == 6144, "bend values");
    uint8_t xyz[3];
    MidiOutGen::mtsFrequency(60.0, xyz);
    CHECK(xyz[0] == 60 && xyz[1] == 0 && xyz[2] == 0, "MTS 60.0");
    MidiOutGen::mtsFrequency(69.0 + 0.5, xyz);
    CHECK(xyz[0] == 69 && xyz[1] == 0x40 && xyz[2] == 0, "MTS 69.5");
    MidiOutGen::mtsFrequency(64.0 + 320.0 / 16384.0, xyz);
    CHECK(xyz[0] == 64 && xyz[1] == 2 && xyz[2] == 64, "MTS fraction bytes");
    MidiOutGen::mtsFrequency(61.99999999, xyz);
    CHECK(xyz[0] == 62 && xyz[1] == 0 && xyz[2] == 0, "MTS rounding up to the next semitone");
    // MIDI Tuning spec example: 8.2.3 "frequency data format": 00 00 01 = 8.1758 Hz + 1 step (0.0061 cents)
    MidiOutGen::mtsFrequency(1.0 / 16384.0, xyz);
    CHECK(xyz[0] == 0 && xyz[1] == 0 && xyz[2] == 1, "MTS one fraction step");
    uint8_t msg[16];
    const uint8_t key = 64;
    const double p = 64.0 + 320.0 / 16384.0;
    const int len = MidiOutGen::mtsSingleNoteMessage(&key, &p, 1, msg);
    const uint8_t want[12] = {0xF0, 0x7F, 0x7F, 0x08, 0x02, 0x00, 0x01, 64, 64, 2, 64, 0xF7};
    CHECK(len == 12 && !std::memcmp(msg, want, 12), "single-note tuning change bytes");
}

void testMidiEngine() {
    std::printf("== Engine MIDI output\n");
    {   // destinations and channels: track 2 -> MIDI channel 5, the others stay internal
        Rig r;
        r.set("t2.mix.dest", 1.f);
        r.set("t2.mix.chan", 5.f);
        r.set("g.play", 1.f);
        r.run(8.0);
        int on = 0, wrong = 0;
        for (const auto& ev : r.log.ev)
            if (ev.b.size() == 3 && (ev.b[0] & 0xF0) == 0x90) { ++on; wrong += (ev.b[0] & 15) != 4; }
        CHECK(on >= 4 && wrong == 0, "notes on channel 5 only (%d notes, %d elsewhere)", on, wrong);
        // change the channel while notes sound: their note-offs leave on channel 5
        r.set("t2.mix.chan", 9.f);
        r.run(4.0);
        r.set("t2.mix.dest", 0.f);  // back to internal: everything released
        r.run(1.0);
        CHECK(r.log.stuck() == 0, "no stuck note after channel / destination changes (%d)", r.log.stuck());
        r.set("t2.mix.dest", 2.f);
        r.run(3.0);
        r.set("g.play", 0.f);
        r.run(0.5);
        CHECK(r.log.stuck() == 0, "no stuck note after stop (%d)", r.log.stuck());
        size_t before = r.log.ev.size();
        r.run(2.0);
        CHECK(r.log.ev.size() == before, "silence after stop");
    }
    {   // MPE: one member channel per note, pitch bend = tuned pitch - note (JI on A)
        Rig r;
        r.set("g.tuning", (float)findTuning("Juste 5-limite"));
        r.set("g.midipitch", 2.f);
        r.set("t1.mix.dest", 1.f);
        r.run(0.1);
        // configuration: MPE zone message (RPN 6 = 15 on channel 1) and bend range 48 on members
        bool mcm = false, range = false;
        for (size_t i = 0; i + 2 < r.log.ev.size(); ++i) {
            const auto& a = r.log.ev[i].b; const auto& b = r.log.ev[i + 1].b; const auto& c = r.log.ev[i + 2].b;
            if (a.size() == 3 && a[0] == 0xB0 && a[1] == 101 && a[2] == 0 && b[1] == 100 && b[2] == 6 && c[1] == 6 && c[2] == 15) mcm = true;
            if (a.size() == 3 && a[0] == 0xB3 && a[1] == 101 && b[1] == 100 && b[2] == 0 && c[1] == 6 && c[2] == 48) range = true;
        }
        CHECK(mcm && range, "MPE configuration (MCM %d, bend range %d)", mcm, range);
        r.log.ev.clear();
        r.e.liveNoteOn(0, 73.f, 0.8f);   // C#: 5/4 above A = 72.8631
        r.e.liveNoteOn(0, 76.f, 0.8f);   // E: 3/2 above A = 76.01955
        r.run(0.1);
        int bends = 0, ok = 0;
        std::map<int, int> bendOf;
        for (const auto& ev : r.log.ev) {
            if (ev.b.size() == 3 && (ev.b[0] & 0xF0) == 0xE0) bendOf[ev.b[0] & 15] = ev.b[1] | (ev.b[2] << 7);
            if (ev.b.size() == 3 && (ev.b[0] & 0xF0) == 0x90) {
                const int ch = ev.b[0] & 15;
                ++bends;
                const double pitch = ev.b[1] + (bendOf[ch] - 8192) / 8192.0 * 48.0;
                const double want = ev.b[1] == 73 ? 69 + ratio(5, 4) / 100 : 69 + ratio(3, 2) / 100;
                ok += ch >= 1 && bendOf.count(ch) && near(pitch, want, 48.0 / 16384);
            }
        }
        CHECK(bends == 2 && ok == 2, "MPE bends reproduce the JI pitches (%d/%d)", ok, bends);
        r.e.liveNoteOff(0, 73.f);
        r.e.liveNoteOff(0, 76.f);
        r.run(0.1);
        CHECK(r.log.stuck() == 0, "MPE notes released");
    }
    {   // MTS: a single-note tuning change precedes the note-on of each retuned key
        Rig r;
        r.set("g.tuning", (float)findTuning("Juste 5-limite"));
        r.set("g.midipitch", 3.f);
        r.set("t1.mix.dest", 1.f);
        r.run(0.05);
        r.log.ev.clear();
        r.e.liveNoteOn(0, 76.f, 0.8f);
        r.run(0.05);
        bool seenSysex = false, order = false;
        for (const auto& ev : r.log.ev) {
            if (ev.b.size() == 12 && ev.b[0] == 0xF0) {
                seenSysex = true;
                uint8_t xyz[3];
                MidiOutGen::mtsFrequency(69 + ratio(3, 2) / 100, xyz);
                CHECK(ev.b[7] == 76 && ev.b[8] == xyz[0] && ev.b[9] == xyz[1] && ev.b[10] == xyz[2], "MTS bytes for E (%02X %02X %02X)",
                      ev.b[8], ev.b[9], ev.b[10]);
            }
            if (ev.b.size() == 3 && (ev.b[0] & 0xF0) == 0x90) order = seenSysex;
        }
        CHECK(seenSysex && order, "SysEx before the note-on");
        r.e.liveNoteOff(0, 76.f);
        r.run(0.05);
        r.log.ev.clear();
        r.e.liveNoteOn(0, 76.f, 0.8f);  // same key, same tuning: no new SysEx
        r.run(0.05);
        int sysex = 0;
        for (const auto& ev : r.log.ev) sysex += ev.b[0] == 0xF0;
        CHECK(sysex == 0, "no repeated SysEx for an already retuned key");
        r.set("g.midipitch", 0.f);  // leaving MTS: retuned keys restored, notes released
        r.run(0.05);
        CHECK(r.log.stuck() == 0, "MTS -> rounded: no stuck notes");
    }
    {   // rounded mode: transposition and range folding by octaves
        Rig r;
        r.set("t1.mix.dest", 1.f);
        r.set("t1.mix.transp", 12.f);
        r.set("t1.mix.lo", 60.f);
        r.set("t1.mix.hi", 71.f);
        r.e.liveNoteOn(0, 40.f, 0.5f);
        r.run(0.05);
        int note = -1;
        for (const auto& ev : r.log.ev) if (ev.b.size() == 3 && (ev.b[0] & 0xF0) == 0x90) note = ev.b[1];
        CHECK(note == 64, "transpose + fold (%d)", note);
        r.e.allNotesOff();
        r.run(0.05);
        CHECK(r.log.stuck() == 0, "panic releases MIDI notes");
    }
    {   // degree tuning in Keys mode: the raw keys (one per step)
        Rig r;
        r.set("g.tuning", (float)findTuning("31-EDO"));
        r.set("g.tonic", 0.f);
        r.set("g.midipitch", 1.f);
        r.set("t1.mix.dest", 1.f);
        r.e.liveNoteOn(0, 70.f, 0.5f);
        r.run(0.05);
        int note = -1;
        for (const auto& ev : r.log.ev) if (ev.b.size() == 3 && (ev.b[0] & 0xF0) == 0x90) note = ev.b[1];
        CHECK(note == 70 && near(r.e.keyPitch(70.f), 60 + 10 * 1200.0 / 31 / 100, 1e-4), "Keys mode sends the key (%d)", note);
    }
}

/// The slow one (an hour of clock through the whole engine), on its own so that it can run beside the others.
void testMidiClock() {
    std::printf("== Engine MIDI clock\n");
    {   // clock: one hour at 120 BPM, 256-sample blocks: 24 ticks per beat, each on its sample
        Rig r;
        r.set("g.midiclock", 1.f);
        r.set("g.quality", 0.f);  // the clock does not depend on the oversampling
        r.set("g.tempo", 120.f);
        for (int t = 1; t <= kNumTracks; ++t) {  // no voices: the hour renders quickly
            char id[24];
            std::snprintf(id, sizeof id, "t%d.mute", t);
            r.set(id, 1.f);
            std::snprintf(id, sizeof id, "t%d.mix.dest", t);
            r.set(id, 1.f);
        }
        r.set("g.play", 1.f);
        r.run(gQuick ? 120.0 : 3600.0);
        long long ticks = 0, worst = 0, starts = 0;
        for (const auto& ev : r.log.ev) {
            if (ev.b.size() == 1 && ev.b[0] == 0xF8) {
                const long long ideal = ticks * 1000;  // 48000 * 60 / 120 / 24
                worst = std::max(worst, std::llabs(ev.sample - ideal));
                ++ticks;
            }
            starts += ev.b.size() == 1 && ev.b[0] == 0xFA;
        }
        const long long want = gQuick ? 5760 : 172800;
        CHECK(ticks == want && worst <= 1 && starts == 1, "clock: %lld ticks (%lld), worst error %lld samples", ticks, want, worst);
        std::printf("  clock: %lld ticks over %s, worst error %lld sample(s)\n", ticks, gQuick ? "2 min" : "1 h", worst);
        r.log.ev.clear();
        r.set("g.play", 0.f);
        r.run(0.1);
        bool stop = false;
        for (const auto& ev : r.log.ev) stop |= ev.b.size() == 1 && ev.b[0] == 0xFC;
        CHECK(stop, "clock stop");
    }
    {   // hosted transport: a jump sends Stop, Song Position, Continue
        Rig r;
        r.set("g.midiclock", 1.f);
        double ppq = 8.0;
        for (int b = 0; b < 200; ++b) {
            if (b == 100) ppq = 32.0;  // loop back
            r.e.setHostTransport(true, 120.0, ppq, 4);
            r.e.process(r.L, r.R, Rig::kBlock);
            r.log.take(r.e, r.pos);
            r.pos += Rig::kBlock;
            ppq += Rig::kBlock * 2.0 / 48000.0;
        }
        int spp = 0, cont = 0, stops = 0, sppValue = -1;
        for (const auto& ev : r.log.ev) {
            if (ev.b[0] == 0xF2) { ++spp; sppValue = ev.b[1] | (ev.b[2] << 7); }
            cont += ev.b[0] == 0xFB;
            stops += ev.b[0] == 0xFC;
        }
        CHECK(spp == 2 && cont == 2 && stops == 1 && sppValue == 128, "host start at 8 + jump to 32: SPP %d (last %d) cont %d stop %d",
              spp, sppValue, cont, stops);
    }
}

}  // namespace

int main(int argc, char** argv) {
    // penombre_test_tuning [quick] [only <part>]: the parts do not depend on each other and can run side by side
    const char* only = nullptr;
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "quick")) gQuick = true;
        if (!std::strcmp(argv[i], "only") && i + 1 < argc) only = argv[++i];
    }
    const auto part = [&](const char* name, void (*f)()) { if (!only || !std::strcmp(only, name)) f(); };
    part("tables", testTables);
    part("scala", testScala);
    part("mapping", testMapping);
    part("harmony", testHarmony);
    part("sequencer", testSequencer);
    part("helpers", testMidiHelpers);
    part("engine", testMidiEngine);
    part("clock", testMidiClock);
    std::printf("\n%d checks, %d failed\n", gChecks, gFail);
    return gFail;
}
