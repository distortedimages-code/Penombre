// Penombre — tonality, chords and progressions (see Harmony.h).
#include "Harmony.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace pnb {

namespace {

const int kScales[(int)ScaleId::Count][8] = {
    {0, 2, 4, 5, 7, 9, 11}, {0, 2, 3, 5, 7, 8, 10}, {0, 2, 3, 5, 7, 9, 10}, {0, 1, 3, 5, 7, 8, 10},
    {0, 2, 4, 6, 7, 9, 11}, {0, 2, 4, 5, 7, 9, 10}, {0, 2, 3, 5, 7, 8, 11}, {0, 2, 3, 5, 7, 9, 11},
    {0, 2, 4, 7, 9},        {0, 3, 5, 7, 10},
};
const int kScaleSize[(int)ScaleId::Count] = {7, 7, 7, 7, 7, 7, 7, 7, 5, 5};
const char* kScaleNames[(int)ScaleId::Count] = {"Majeur",  "Mineur",       "Dorien",        "Phrygien",    "Lydien",
                                                "Mixolydien", "Mineur harm.", "Mineur mél.", "Penta maj.", "Penta min."};
const char* kNoteNames[12] = {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};
const int kMajorDeg[7] = {0, 2, 4, 5, 7, 9, 11};

inline uint32_t hash3(uint32_t a, uint32_t b, uint32_t c) {
    uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA77u ^ (c + 0x165667B1u) * 0xC2B2AE3Du;
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
    return h;
}
inline float hashUnit(uint32_t a, uint32_t b, uint32_t c) { return (float)(hash3(a, b, c) >> 8) * (1.f / 16777216.f); }

// ----------------------------------------------------------------------------------------------
// Progression templates.  [style][minor?][changes-1] -> list of templates (nullptr-terminated rows)
// Each template is a string of space-separated chord symbols.
struct TemplateSet { const char* const* items; int count; };

#define PNB_SET(name, ...) static const char* const name[] = {__VA_ARGS__};

// ---- Glass, minor
PNB_SET(gm1, "i")
PNB_SET(gm2, "i bVI", "i bVII", "i V")
PNB_SET(gm3, "i bVI bVII", "i iv bVI", "i bVI V")
PNB_SET(gm4, "i bVI bIII bVII", "i bVI iv V", "i bVII bVI V", "i iv bVII bIII")
PNB_SET(gm5, "i bVI bIII bVII V", "i iv bVI bII V", "i bVI bVII bIII iv")
PNB_SET(gm6, "i bVI bIII bVII iv V", "i bVI i bVII bVI V")
PNB_SET(gm7, "i bVI bIII bVII iv bII V", "i bVII bVI bIII iv bVI V")
PNB_SET(gm8, "i bVI bIII bVII i iv bVI V", "i bVI iv V i bVI bII V")
// ---- Glass, major
PNB_SET(gM1, "I")
PNB_SET(gM2, "I vi", "I bVI", "I IV/1")
PNB_SET(gM3, "I vi IV", "I bVI bVII", "I iii vi")
PNB_SET(gM4, "I vi IV V", "I bVI IV V", "I iii vi IV", "I V/7 vi iii")
PNB_SET(gM5, "I vi iii IV V", "I bVI bVII IV V")
PNB_SET(gM6, "I vi IV ii bVI V", "I iii vi IV ii V")
PNB_SET(gM7, "I vi iii IV ii bVI V")
PNB_SET(gM8, "I vi iii IV I bVI IV V", "I V/7 vi iii IV I/3 ii V")
// ---- Part (tintinnabuli), minor
PNB_SET(pm1, "i")
PNB_SET(pm2, "i i/b7", "i iv", "i bVI")
PNB_SET(pm3, "i i/b7 i/b6", "i iv i", "i bVI iv")
PNB_SET(pm4, "i i/b7 i/b6 i/5", "i bVI iv i", "i bVII bVI i")
PNB_SET(pm5, "i i/b7 i/b6 i/5 i/4", "i iv bVI iv i")
PNB_SET(pm6, "i i/b7 i/b6 i/5 i/4 i/b3", "i bVI iv i bVII i")
PNB_SET(pm7, "i i/b7 i/b6 i/5 i/4 i/b3 i/2")
PNB_SET(pm8, "i i/b7 i/b6 i/5 i/4 i/b3 i/2 i", "i bVI iv i i/b7 bVI iv i")
// ---- Part, major
PNB_SET(pM1, "I")
PNB_SET(pM2, "I I/6", "I IV")
PNB_SET(pM3, "I I/7 I/6", "I IV I")
PNB_SET(pM4, "I I/7 I/6 I/5", "I vi IV I")
PNB_SET(pM5, "I I/7 I/6 I/5 I/4")
PNB_SET(pM6, "I I/7 I/6 I/5 I/4 I/3")
PNB_SET(pM7, "I I/7 I/6 I/5 I/4 I/3 I/2")
PNB_SET(pM8, "I I/7 I/6 I/5 I/4 I/3 I/2 I")
// ---- Frahm, major
PNB_SET(fM1, "Iadd9")
PNB_SET(fM2, "Imaj7 IVmaj7", "Iadd9 IV/1", "vi7 IVadd9")
PNB_SET(fM3, "vi IV I", "I iii IV", "Iadd9 V/7 vi7")
PNB_SET(fM4, "vi IV I V", "I V/7 vi IV", "IVmaj7 I V vi", "Iadd9 iii7 IVmaj7 IV/5")
PNB_SET(fM5, "I V/7 vi IV Vsus4", "vi IV I V IV")
PNB_SET(fM6, "I V/7 vi iii IV Vsus4", "vi IV I V ii7 IV")
PNB_SET(fM7, "I V/7 vi iii IV I/3 ii7")
PNB_SET(fM8, "I V/7 vi iii IV I/3 ii7 Vsus4", "vi IV I V vi IV Imaj7 Vsus4")
// ---- Frahm, minor
PNB_SET(fm1, "iadd9")
PNB_SET(fm2, "i bVImaj7", "iadd9 iv7", "i7 bVII")
PNB_SET(fm3, "i bVI bIII", "i iv bVI")
PNB_SET(fm4, "iadd9 bVImaj7 bIII bVIIsus2", "i v bVI bIII", "i bIII bVII iv")
PNB_SET(fm5, "i bVI bIII bVII iv7")
PNB_SET(fm6, "i v bVI bIII iv bVII")
PNB_SET(fm7, "i v bVI bIII iv i bVII")
PNB_SET(fm8, "i v bVI bIII iv i iv V", "iadd9 bVImaj7 bIII bVIIsus2 iv7 bVI bIIImaj7 V")
// ---- Reznor / Ross, minor
PNB_SET(rm1, "iadd9")
PNB_SET(rm2, "i bVI", "i bII", "i iv")
PNB_SET(rm3, "i bVI bVII", "i bII i", "i iv bVI")
PNB_SET(rm4, "i i(maj7) i7 i6", "i v bVI iv", "i bVI bIII bVII", "i bVI iv bII")
PNB_SET(rm5, "i i(maj7) i7 i6 bVI", "i bVI bVII i bII")
PNB_SET(rm6, "i i(maj7) i7 i6 bVI V", "i v bVI iv bII V")
PNB_SET(rm7, "i bVI bIII bVII iv bII V")
PNB_SET(rm8, "i i(maj7) i7 i6 bVI iv bII V", "i v bVI iv i bVI bII i")
// ---- Reznor / Ross, major (luminous, modal mixture)
PNB_SET(rM1, "Iadd9")
PNB_SET(rM2, "Imaj7 bVImaj7", "I bVII", "I iv")
PNB_SET(rM3, "I bVII IV", "I bVI bVII")
PNB_SET(rM4, "I bVII IV I", "Imaj7 bVImaj7 IVmaj7 iv", "I iii bVI IV")
PNB_SET(rM5, "I bVII IV iv I")
PNB_SET(rM6, "I bVI bVII I iv I")
PNB_SET(rM7, "I bVII IV iv bVI bVII I")
PNB_SET(rM8, "Imaj7 bVImaj7 IVmaj7 iv I bVII bVI V")
#undef PNB_SET

#define PNB_ROW(a1, a2, a3, a4, a5, a6, a7, a8)                                                              \
    {{a1, (int)(sizeof(a1) / sizeof(a1[0]))}, {a2, (int)(sizeof(a2) / sizeof(a2[0]))},                       \
     {a3, (int)(sizeof(a3) / sizeof(a3[0]))}, {a4, (int)(sizeof(a4) / sizeof(a4[0]))},                       \
     {a5, (int)(sizeof(a5) / sizeof(a5[0]))}, {a6, (int)(sizeof(a6) / sizeof(a6[0]))},                       \
     {a7, (int)(sizeof(a7) / sizeof(a7[0]))}, {a8, (int)(sizeof(a8) / sizeof(a8[0]))}}

// [style 0..3][0 = major, 1 = minor][changes-1]
const TemplateSet kTemplates[4][2][8] = {
    {PNB_ROW(gM1, gM2, gM3, gM4, gM5, gM6, gM7, gM8), PNB_ROW(gm1, gm2, gm3, gm4, gm5, gm6, gm7, gm8)},
    {PNB_ROW(pM1, pM2, pM3, pM4, pM5, pM6, pM7, pM8), PNB_ROW(pm1, pm2, pm3, pm4, pm5, pm6, pm7, pm8)},
    {PNB_ROW(fM1, fM2, fM3, fM4, fM5, fM6, fM7, fM8), PNB_ROW(fm1, fm2, fm3, fm4, fm5, fm6, fm7, fm8)},
    {PNB_ROW(rM1, rM2, rM3, rM4, rM5, rM6, rM7, rM8), PNB_ROW(rm1, rm2, rm3, rm4, rm5, rm6, rm7, rm8)},
};
#undef PNB_ROW

void setTriad(Chord& c, bool minor) {
    c.n = 3; c.iv[0] = 0; c.iv[1] = minor ? 3 : 4; c.iv[2] = 7;
}
void sortUnique(Chord& c) {
    // insertion sort intervals, remove duplicates
    for (int i = 1; i < c.n; ++i) {
        int v = c.iv[i], j = i - 1;
        while (j >= 0 && c.iv[j] > v) { c.iv[j + 1] = c.iv[j]; --j; }
        c.iv[j + 1] = v;
    }
    int w = 1;
    for (int i = 1; i < c.n; ++i) if (c.iv[i] != c.iv[w - 1]) c.iv[w++] = c.iv[i];
    c.n = w;
}
void addInterval(Chord& c, int iv) { if (c.n < 6) { c.iv[c.n++] = iv; sortUnique(c); } }
void setThird(Chord& c, int newThird) {
    for (int k = 0; k < c.n; ++k) if (c.iv[k] == 3 || c.iv[k] == 4) c.iv[k] = newThird;
    sortUnique(c);
}

/// Markov walk among diatonic degrees (functional harmony), returns roman symbols into buffer.
void buildLibre(int changes, uint32_t seed, bool minor, Chord* out) {
    // degrees 0..6 ; transition weights (rows: from, cols: to) — tonic/predominant/dominant flow
    static const float W[7][7] = {
        // I    ii   iii  IV   V    vi   vii
        {0.0f, 0.8f, 0.6f, 1.2f, 1.0f, 1.2f, 0.2f},  // I
        {0.2f, 0.0f, 0.2f, 0.4f, 1.4f, 0.3f, 0.4f},  // ii
        {0.3f, 0.2f, 0.0f, 0.9f, 0.3f, 1.2f, 0.1f},  // iii
        {0.9f, 0.6f, 0.3f, 0.0f, 1.2f, 0.4f, 0.3f},  // IV
        {1.4f, 0.2f, 0.4f, 0.4f, 0.0f, 0.9f, 0.1f},  // V
        {0.4f, 0.9f, 0.5f, 1.2f, 0.6f, 0.0f, 0.1f},  // vi
        {1.2f, 0.1f, 0.6f, 0.1f, 0.4f, 0.4f, 0.0f},  // vii
    };
    static const char* majSyms[7] = {"I", "ii", "iii", "IV", "V", "vi", "viio"};
    static const char* minSyms[7] = {"i", "iio", "bIII", "iv", "v", "bVI", "bVII"};
    int deg = 0;
    for (int k = 0; k < changes; ++k) {
        parseChord(minor ? minSyms[deg] : majSyms[deg], out[k]);
        // choose next
        float total = 0.f;
        for (int j = 0; j < 7; ++j) total += W[deg][j];
        float r = hashUnit(seed, (uint32_t)k, 77u) * total;
        int nd = 0;
        for (int j = 0; j < 7; ++j) { r -= W[deg][j]; if (r <= 0.f) { nd = j; break; } }
        // last chord tends toward dominant so the cycle loops back to the tonic
        if (k == changes - 2 && changes > 2 && hashUnit(seed, (uint32_t)k, 91u) < 0.6f) nd = 4;
        deg = nd;
    }
    if (minor && changes >= 2) {
        // in minor, make the penultimate dominant major (harmonic minor colour) if it is v
        Chord& c = out[changes - 1];
        if (c.root == 7) setThird(c, 4);
    }
}

void mutateChord(Chord& c, uint32_t h, bool minor) {
    const int kind = (int)(h % 5u);
    switch (kind) {
        case 0: {  // relative / mediant substitution (keep two common tones)
            const bool isMinor = (c.n >= 2 && c.iv[1] == 3);
            const int newRoot = isMinor ? (c.root + 3) % 12 : (c.root + 9) % 12;  // m -> relative M, M -> relative m
            c.root = newRoot; c.bass = newRoot; c.slash = false;
            setTriad(c, !isMinor);
        } break;
        case 1: { // suspension
            for (int k = 0; k < c.n; ++k) if (c.iv[k] == 3 || c.iv[k] == 4) c.iv[k] = (h & 32u) ? 2 : 5;
            sortUnique(c);
        } break;
        case 2: addInterval(c, 14); break;  // add9
        case 3: { // inversion: third or fifth in the bass
            c.bass = (c.root + ((h & 64u) ? c.iv[1 % c.n] : 7)) % 12; c.slash = true;
        } break;
        case 4: default: { // modal mixture: flip third
            if (c.n >= 2 && (c.iv[1] == 3 || c.iv[1] == 4)) setThird(c, c.iv[1] == 3 ? 4 : 3);
            (void)minor;
        } break;
    }
}

}  // namespace

const char* scaleName(int s) { return kScaleNames[(s >= 0 && s < (int)ScaleId::Count) ? s : 0]; }
const char* noteName(int pc) { return kNoteNames[((pc % 12) + 12) % 12]; }

int scalePcs(int scaleId, int* out) {
    if (scaleId < 0 || scaleId >= (int)ScaleId::Count) scaleId = 0;
    const int n = kScaleSize[scaleId];
    for (int i = 0; i < n; ++i) out[i] = kScales[scaleId][i];
    return n;
}
bool scaleIsMinor(int scaleId) {
    switch ((ScaleId)scaleId) {
        case ScaleId::Minor: case ScaleId::Dorian: case ScaleId::Phrygian: case ScaleId::HarmonicMinor:
        case ScaleId::MelodicMinor: case ScaleId::PentaMinor: return true;
        default: return false;
    }
}

bool parseChord(const char* s, Chord& c) {
    c = Chord();
    if (!s || !*s) return false;
    int acc = 0;
    while (*s == 'b' || *s == '#') { acc += (*s == 'b') ? -1 : 1; ++s; }
    // numeral
    static const char* nums[7] = {"VII", "III", "VI", "IV", "II", "V", "I"};  // longest first
    static const int numDeg[7] = {6, 2, 5, 3, 1, 4, 0};
    int deg = -1;
    bool lower = false;
    for (int k = 0; k < 7 && deg < 0; ++k) {
        const size_t L = std::strlen(nums[k]);
        bool up = true, lo = true;
        for (size_t i = 0; i < L; ++i) {
            if (!s[i]) { up = lo = false; break; }  // never read past the end of the symbol
            if (s[i] != nums[k][i]) up = false;
            if (s[i] != (char)(nums[k][i] - 'A' + 'a')) lo = false;
        }
        if (up || lo) { deg = numDeg[k]; lower = lo; s += L; }
    }
    if (deg < 0) { setTriad(c, false); return false; }
    c.root = ((kMajorDeg[deg] + acc) % 12 + 12) % 12;
    c.deg = deg;
    setTriad(c, lower);
    // suffixes
    while (*s && *s != '/') {
        if (!std::strncmp(s, "(maj7)", 6)) { addInterval(c, 11); s += 6; }
        else if (!std::strncmp(s, "maj7", 4)) { addInterval(c, 11); s += 4; }
        else if (!std::strncmp(s, "add9", 4)) { addInterval(c, 14); s += 4; }
        else if (!std::strncmp(s, "sus2", 4)) { setThird(c, 2); s += 4; }
        else if (!std::strncmp(s, "sus4", 4)) { setThird(c, 5); s += 4; }
        else if (*s == '9') { addInterval(c, 10); addInterval(c, 14); ++s; }
        else if (*s == '7') { addInterval(c, (c.iv[1] == 3 && c.iv[2] == 6) ? 10 : 10); ++s; }
        else if (*s == '6') { addInterval(c, 9); ++s; }
        else if (*s == 'o') { c.iv[1] = 3; c.iv[2] = 6; sortUnique(c); ++s; }
        else if (*s == '+') { c.iv[1] = 4; c.iv[2] = 8; sortUnique(c); ++s; }
        else ++s;  // ignore unknown
    }
    c.bass = c.root;
    if (*s == '/') {
        ++s;
        int bacc = 0;
        while (*s == 'b' || *s == '#') { bacc += (*s == 'b') ? -1 : 1; ++s; }
        const int d = std::atoi(s);
        if (d >= 1 && d <= 7) { c.bass = ((kMajorDeg[d - 1] + bacc) % 12 + 12) % 12; c.slash = true; c.bassDeg = d - 1; }
    }
    return true;
}

int chordScale(int scaleId, const Chord& c, int* out) {
    int pcs[8];
    const int n = scalePcs(scaleId, pcs);
    int tmp[kMaxModeSize];
    chordScaleKeys(pcs, n, 12, c, tmp);
    for (int i = 0; i < n; ++i) out[i] = tmp[i];
    return n;
}

int chordScaleKeys(const int* mode, int n, int P, const Chord& c, int* out) {
    if (n > kMaxModeSize) n = kMaxModeSize;
    int pcs[kMaxModeSize];
    for (int i = 0; i < n; ++i) pcs[i] = mode[i];
    const int half = P / 2;
    for (int k = 0; k < c.n; ++k) {
        const int t = (c.root + c.iv[k]) % P;
        bool present = false;
        for (int i = 0; i < n; ++i) if (pcs[i] == t) present = true;
        if (present) continue;
        // replace nearest degree (cyclic distance) that is not itself a chord tone
        int best = -1, bestD = 1 << 30;
        for (int i = 0; i < n; ++i) {
            int d = std::abs(pcs[i] - t); d = d > half ? P - d : d;
            if (d < bestD && !c.contains(pcs[i])) { bestD = d; best = i; }
        }
        if (best >= 0) pcs[best] = t;
    }
    // sort ascending
    for (int i = 1; i < n; ++i) { int v = pcs[i], j = i - 1; while (j >= 0 && pcs[j] > v) { pcs[j + 1] = pcs[j]; --j; } pcs[j + 1] = v; }
    for (int i = 0; i < n; ++i) out[i] = pcs[i];
    return n;
}

namespace {

/// The template chords (12-TET, roman numerals) of a progression, without mutations.
void templateChords(int style, int changes, int variation, bool minor, uint32_t seed, Progression& out) {
    out.count = changes;
    if (style == (int)ProgStyle::Libre || style < 0 || style >= (int)ProgStyle::Count) {
        buildLibre(changes, seed * 7919u + (uint32_t)variation * 104729u, minor, out.chords);
    } else {
        const TemplateSet& set = kTemplates[style][minor ? 1 : 0][changes - 1];
        const char* tpl = set.items[(variation % set.count + set.count) % set.count];
        char sym[24];
        int k = 0;
        const char* p = tpl;
        while (*p && k < changes) {
            while (*p == ' ') ++p;
            int L = 0;
            while (p[L] && p[L] != ' ' && L < 23) { sym[L] = p[L]; ++L; }
            sym[L] = 0;
            p += L;
            if (L) parseChord(sym, out.chords[k++]);
        }
        for (; k < changes; ++k) out.chords[k] = out.chords[0];
    }
}

// ---- degree tunings: chords as stacks of mode degrees ------------------------------------------
/// A chord in mode degrees: root degree r, offsets d[] (d[0] = 0), optional bass degree.
struct DegChord {
    int r = 0, n = 3, d[6] = {0, 2, 4, 0, 0, 0}, bass = -1;
};

/// Heptatonic number (0 unison, 1 second, 2 third, 3 fourth, 4 fifth, 5 sixth, 6 seventh, 8 ninth) of an
/// interval of the 12-TET templates.
int heptaNumber(int semis) {
    static const int kH[15] = {0, 1, 1, 2, 2, 3, 4, 4, 4, 5, 6, 6, 7, 8, 8};
    return semis >= 0 && semis < 15 ? kH[semis] : 0;
}

/// Mode-degree offset of a heptatonic number for a mode of M degrees stacked by s (M = 7, s = 2: identity).
int degreeOffset(int h, int M, int s) {
    const int sec = std::max(1, s - 1);
    switch (h) {
        case 0: return 0;
        case 1: return sec;
        case 2: return s;
        case 3: return s + 1;
        case 4: return 2 * s;
        case 5: return 2 * s + 1;
        case 6: return 3 * s;
        case 7: return M;
        default: return M + sec;
    }
}

int keyOfDegree(const TuningMap& tm, int x) {
    const int M = std::max(1, tm.modeSize);
    const int o = floorDiv(x, M);
    return tm.mode[x - o * M] + tm.P * o;
}

double keyOffsetCents(const TuningMap& tm, int key) {
    const int o = floorDiv(key, tm.P);
    return o * tm.period + tm.keyCents[key - o * tm.P];
}

double degreeCents(const TuningMap& tm, int r, int x) {
    return keyOffsetCents(tm, keyOfDegree(tm, r + x)) - keyOffsetCents(tm, keyOfDegree(tm, r));
}

/// Nearest mode degree to an interval above the tonic (cents, 12-TET reference scaled to the period).
int nearestDegree(const TuningMap& tm, double cents) {
    const double target = cents * ((tm.period > 1100.0 && tm.period < 1300.0) ? 1.0 : tm.period / 1200.0);
    int best = 0;
    double bestD = 1e18;
    const int M = std::max(1, tm.modeSize);
    for (int i = 0; i <= M; ++i) {
        const double c = i < M ? tm.keyCents[tm.mode[i]] : tm.period;
        const double d = std::fabs(c - target);
        if (d < bestD - 1e-9) { bestD = d; best = i % M; }
    }
    return best;
}

/// Thirds and fifths of modes of 6 or more than 7 degrees: a neighbour degree when the stacked one is far from
/// any third (230..470 c) or fifth (620..790 c; up to 1000 c in non-octave tunings).
void guardDegree(const TuningMap& tm, int r, int& d, int h) {
    // heptatonic modes keep diatonic thirds (and diminished fifths); pentatonic modes keep their open stacks
    // (slendro: kempyung, ~480 c); larger or non-octave modes are checked
    if (tm.modeSize == 7 || tm.modeSize <= 5 || (h != 2 && h != 4)) return;
    const bool octave = tm.period > 1100.0 && tm.period < 1300.0;
    const double lo = h == 2 ? 230.0 : 620.0, hi = h == 2 ? 470.0 : (octave ? 790.0 : 1000.0);
    const double mid = h == 2 ? 350.0 : (octave ? 702.0 : 0.5 * (lo + hi));
    const double c0 = degreeCents(tm, r, d);
    if (c0 >= lo && c0 <= hi) return;
    int best = d;
    double bestD = 1e18;
    for (int x = d - 1; x <= d + 1; x += 2) {
        if (x <= 0) continue;
        const double c = degreeCents(tm, r, x);
        if (c >= lo && c <= hi && std::fabs(c - mid) < bestD) { bestD = std::fabs(c - mid); best = x; }
    }
    d = best;
}

DegChord toDegChord(const Chord& tpl, const TuningMap& tm) {
    DegChord dc;
    const int M = std::max(1, tm.modeSize), s = tm.stack;
    dc.r = (M == 7 && tpl.deg >= 0) ? tpl.deg : nearestDegree(tm, 100.0 * tpl.root);
    dc.n = 0;
    for (int k = 0; k < tpl.n && dc.n < 6; ++k) {
        const int h = heptaNumber(tpl.iv[k]);
        int d = degreeOffset(h, M, s);
        guardDegree(tm, dc.r, d, h);
        bool dup = false;
        for (int j = 0; j < dc.n; ++j) dup |= dc.d[j] == d;
        if (!dup) dc.d[dc.n++] = d;
    }
    if (tpl.slash) dc.bass = (M == 7 && tpl.bassDeg >= 0) ? tpl.bassDeg : nearestDegree(tm, 100.0 * tpl.bass);
    return dc;
}

void degToKeys(const DegChord& dc, const TuningMap& tm, Chord& c) {
    const int M = std::max(1, tm.modeSize);
    c = Chord();
    c.P = tm.P;
    const int r = floorMod(dc.r, M);
    c.deg = r;
    c.root = tm.mode[r];
    const int k0 = keyOfDegree(tm, r);
    c.n = 0;
    for (int i = 0; i < dc.n && c.n < 6; ++i) {
        const int iv = keyOfDegree(tm, r + dc.d[i]) - k0;
        bool dup = false;
        for (int j = 0; j < c.n; ++j) dup |= c.iv[j] == iv;
        if (!dup) c.iv[c.n++] = iv;
    }
    for (int i = 1; i < c.n; ++i) { int v = c.iv[i], j = i - 1; while (j >= 0 && c.iv[j] > v) { c.iv[j + 1] = c.iv[j]; --j; } c.iv[j + 1] = v; }
    if (c.n == 0) { c.n = 1; c.iv[0] = 0; }
    c.bass = c.root;
    if (dc.bass >= 0) {
        const int b = floorMod(dc.bass, M);
        c.bass = tm.mode[b];
        c.bassDeg = b;
        c.slash = b != r;
    }
}

void mutateDegree(DegChord& dc, uint32_t h, const TuningMap& tm) {
    const int M = std::max(1, tm.modeSize), s = tm.stack;
    switch ((int)(h % 5u)) {
        case 0: {  // relative: a third up (minor chord) or down (major chord), diatonic triad
            const bool isMinor = degreeCents(tm, dc.r, s) < 340.0;
            dc.r = floorMod(dc.r + (isMinor ? s : -s), M);
            dc.n = 3; dc.d[0] = 0; dc.d[1] = s; dc.d[2] = 2 * s; dc.bass = -1;
            guardDegree(tm, dc.r, dc.d[1], 2);
            guardDegree(tm, dc.r, dc.d[2], 4);
        } break;
        case 1:  // suspension
            for (int k = 0; k < dc.n; ++k) if (dc.d[k] == s) dc.d[k] = (h & 32u) ? std::max(1, s - 1) : s + 1;
            break;
        case 2:  // add9
            if (dc.n < 6) dc.d[dc.n++] = M + std::max(1, s - 1);
            break;
        case 3:  // inversion: third or fifth in the bass
            dc.bass = dc.r + ((h & 64u) ? (dc.n > 1 ? dc.d[1] : s) : 2 * s);
            break;
        default:  // colour: the seventh
            if (dc.n < 6) {
                bool has = false;
                for (int k = 0; k < dc.n; ++k) has |= dc.d[k] == 3 * s;
                if (!has) dc.d[dc.n++] = 3 * s;
            }
            break;
    }
}

}  // namespace

void buildProgression(int style, int changes, int variation, int scaleId, float mutation, uint32_t cycle,
                      uint32_t seed, Progression& out) {
    if (changes < 1) changes = 1;
    if (changes > kMaxChanges) changes = kMaxChanges;
    const bool minor = scaleIsMinor(scaleId);
    templateChords(style, changes, variation, minor, seed, out);
    // per-cycle mutations (never on the first chord: keeps the tonal anchor)
    if (mutation > 0.f) {
        for (int k = 1; k < changes; ++k) {
            const uint32_t h = hash3(seed + 13u, cycle, (uint32_t)k);
            if ((float)(h >> 8) * (1.f / 16777216.f) < mutation) mutateChord(out.chords[k], hash3(h, 5u, 9u), minor);
        }
    }
}

void buildProgression(int style, int changes, int variation, const TuningMap& tm, float mutation, uint32_t cycle,
                      uint32_t seed, Progression& out) {
    if (changes < 1) changes = 1;
    if (changes > kMaxChanges) changes = kMaxChanges;
    const bool minor = tm.minor;
    templateChords(style, changes, variation, minor, seed, out);
    if (!tm.degree) {
        if (mutation > 0.f) {
            for (int k = 1; k < changes; ++k) {
                const uint32_t h = hash3(seed + 13u, cycle, (uint32_t)k);
                if ((float)(h >> 8) * (1.f / 16777216.f) < mutation) mutateChord(out.chords[k], hash3(h, 5u, 9u), minor);
            }
        }
        return;
    }
    for (int k = 0; k < changes; ++k) {
        DegChord dc = toDegChord(out.chords[k], tm);
        if (mutation > 0.f && k > 0) {
            const uint32_t h = hash3(seed + 13u, cycle, (uint32_t)k);
            if ((float)(h >> 8) * (1.f / 16777216.f) < mutation) mutateDegree(dc, hash3(h, 5u, 9u), tm);
        }
        degToKeys(dc, tm, out.chords[k]);
    }
}

void degreeChord(const Chord& tpl, const TuningMap& tm, Chord& out) {
    if (!tm.degree) { out = tpl; return; }
    degToKeys(toDegChord(tpl, tm), tm, out);
}

void degreeChordName(const Chord& c, const TuningMap& tm, char* out, int cap) {
    static const char* const kRoman[16] = {"I", "II", "III", "IV", "V", "VI", "VII", "VIII",
                                           "IX", "X", "XI", "XII", "XIII", "XIV", "XV", "XVI"};
    if (cap <= 0) return;
    out[0] = 0;
    const int M = std::max(1, tm.modeSize);
    int r = c.deg;
    if (r < 0)
        for (int i = 0; i < M; ++i) if (tm.mode[i] == floorMod(c.root, tm.P)) r = i;
    if (r < 0 || r >= 16) return;
    const double base = keyOffsetCents(tm, c.root);
    const double third = c.n > 1 ? keyOffsetCents(tm, c.root + c.iv[1]) - base : 400.0;
    double fifth = 700.0;
    for (int k = 1; k < c.n; ++k) {
        const double x = keyOffsetCents(tm, c.root + c.iv[k]) - base;
        if (x > 550.0 && x < 1000.0) { fifth = x; break; }
    }
    const bool minor = third < 340.0, sus = third < 230.0 || third > 470.0;
    const bool octave = tm.period > 1100.0 && tm.period < 1300.0;
    char buf[48];
    int n = 0;
    for (const char* p = kRoman[r]; *p; ++p) buf[n++] = (minor && !sus) ? (char)(*p - 'A' + 'a') : *p;
    if (octave && minor && !sus && fifth < 660.0) { buf[n++] = (char)0xC2; buf[n++] = (char)0xB0; }  // degree sign
    else if (octave && !minor && !sus && fifth > 750.0) buf[n++] = '+';
    if (sus) for (const char* t = "sus"; *t; ++t) buf[n++] = *t;
    // added tones: seventh (900..1150 c above the root, "maj7" from 1050 c) and ninth (beyond the period)
    bool sev = false, maj7 = false, add9 = false;
    for (int k = 1; k < c.n; ++k) {
        const double x = keyOffsetCents(tm, c.root + c.iv[k]) - base;
        if (x >= tm.period - 1e-6) add9 = true;
        else if (octave && x > 900.0) { sev = true; maj7 |= x >= 1050.0; }
    }
    if (c.n >= 4 && !sev && !add9) sev = true;  // non-octave tunings: a fourth tone
    if (maj7) for (const char* t = "maj7"; *t; ++t) buf[n++] = *t;
    else if (sev) buf[n++] = '7';
    if (add9) for (const char* t = "add9"; *t && n < 40; ++t) buf[n++] = *t;
    if (c.slash && c.bassDeg >= 0 && c.bassDeg < 16) {
        buf[n++] = '/';
        for (const char* p = kRoman[c.bassDeg]; *p && n < 46; ++p) buf[n++] = *p;
    }
    buf[n] = 0;
    int i = 0;
    for (; i < cap - 1 && buf[i]; ++i) out[i] = buf[i];
    out[i] = 0;
}

// ----------------------------------------------------------------------------------------------
int HarmonyContext::registerTonicKey(int oct) const {
    if (degreeTuning()) return tm->K0 + tm->P * tm->registerPeriods(oct);
    return 12 * (oct + 1) + tonic;
}

int HarmonyContext::registerBaseKey(int oct) const {
    if (degreeTuning()) return registerTonicKey(oct) - tm->tonicOff;
    return 12 * (oct + 1);
}

int HarmonyContext::pcKey(int off, int base) const {
    if (degreeTuning()) return base + floorMod(tm->tonicOff + off, tm->P);
    return base + floorMod(tonic + off, 12);
}

int HarmonyContext::semis(int x) const {
    if (!degreeTuning()) return x;
    int k = (int)std::lround(x * 100.0 * tm->P / tm->period);
    if (k == 0 && x != 0) k = x > 0 ? 1 : -1;
    return k;
}

double HarmonyContext::intervalCents(int a, int b) const {
    if (!degreeTuning()) return 100.0 * (b - a);
    return tm->keyHarmonyCents(b) - tm->keyHarmonyCents(a);
}

void HarmonyContext::useKeyScale() {
    if (tm && (tm->degree || tm->fixedMode)) {
        chordScaleSize = std::min(tm->modeSize, kMaxModeSize);
        for (int i = 0; i < chordScaleSize; ++i) chordScale[i] = tm->mode[i];
        Chord tpl;
        parseChord(tm->minor ? "i" : "I", tpl);
        if (tm->degree) degreeChord(tpl, *tm, chord);
        else chord = tpl;
        return;
    }
    parseChord(scaleIsMinor(scaleId) ? "i" : "I", chord);
    chordScaleSize = scalePcs(scaleId, chordScale);
}

int HarmonyContext::rootDegree() const {
    const int P = keysPerPeriod(), half = P / 2;
    const int r = chord.root % P;
    int best = 0, bestD = 1 << 30;
    for (int i = 0; i < chordScaleSize; ++i) {
        int d = std::abs(chordScale[i] - r); d = d > half ? P - d : d;
        if (d < bestD) { bestD = d; best = i; }
    }
    return best;
}

int HarmonyContext::degreeToMidi(int deg, int baseOctave) const {
    const int n = chordScaleSize > 0 ? chordScaleSize : 7;
    const int oct = floorDiv(deg, n);
    const int idx = deg - oct * n;
    return registerTonicKey(baseOctave) + chordScale[idx] + keysPerPeriod() * oct;
}

int HarmonyContext::chordToneMidi(int k, int baseOctave) const {
    // ladder of chord pitch classes inside one period above the root (a 9th becomes a 2nd), ascending
    const int P = keysPerPeriod();
    const int n = chord.n > 0 ? chord.n : 1;
    int lad[6];
    for (int i = 0; i < n; ++i) lad[i] = chord.iv[i] % P;
    for (int i = 1; i < n; ++i) { int v = lad[i], j = i - 1; while (j >= 0 && lad[j] > v) { lad[j + 1] = lad[j]; --j; } lad[j + 1] = v; }
    const int oct = floorDiv(k, n);
    const int idx = k - oct * n;
    return registerTonicKey(baseOctave) + chord.root + lad[idx] + P * oct;
}

int HarmonyContext::snapToScale(int midi) const {
    const int P = keysPerPeriod();
    const int base = midi - floorMod(midi - tonicRef(), P);  // tonic of the key's period
    int best = midi, bestD = 1 << 30;
    for (int o = -1; o <= 1; ++o)
        for (int i = 0; i < chordScaleSize; ++i) {
            const int cand = base + chordScale[i] + P * o;
            const int d = std::abs(cand - midi);
            if (d < bestD || (d == bestD && cand < best)) { bestD = d; best = cand; }
        }
    return best;
}

int HarmonyContext::nearestChordTone(int midi) const {
    const int P = keysPerPeriod();
    int best = midi, bestD = 1 << 30;
    const int base = midi - floorMod(midi - tonicRef(), P);
    for (int o = -1; o <= 1; ++o)
        for (int k = 0; k < chord.n; ++k) {
            const int cand = base + (chord.root + chord.iv[k]) % P + P * o;
            const int d = std::abs(cand - midi);
            if (d < bestD) { bestD = d; best = cand; }
        }
    return best;
}

}  // namespace pnb
