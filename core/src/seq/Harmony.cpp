// Penombre — tonality, chords and progressions (see Harmony.h).
#include "Harmony.h"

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
            if (s[i] != nums[k][i]) up = false;
            if (s[i] != (char)(nums[k][i] - 'A' + 'a')) lo = false;
        }
        if (up || lo) { deg = numDeg[k]; lower = lo; s += L; }
    }
    if (deg < 0) { setTriad(c, false); return false; }
    c.root = ((kMajorDeg[deg] + acc) % 12 + 12) % 12;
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
        if (d >= 1 && d <= 7) { c.bass = ((kMajorDeg[d - 1] + bacc) % 12 + 12) % 12; c.slash = true; }
    }
    return true;
}

int chordScale(int scaleId, const Chord& c, int* out) {
    int pcs[8];
    const int n = scalePcs(scaleId, pcs);
    for (int k = 0; k < c.n; ++k) {
        const int t = (c.root + c.iv[k]) % 12;
        bool present = false;
        for (int i = 0; i < n; ++i) if (pcs[i] == t) present = true;
        if (present) continue;
        // replace nearest degree (cyclic distance) that is not itself a chord tone
        int best = -1, bestD = 99;
        for (int i = 0; i < n; ++i) {
            int d = std::abs(pcs[i] - t); d = d > 6 ? 12 - d : d;
            if (d < bestD && !c.contains(pcs[i])) { bestD = d; best = i; }
        }
        if (best >= 0) pcs[best] = t;
    }
    // sort ascending
    for (int i = 1; i < n; ++i) { int v = pcs[i], j = i - 1; while (j >= 0 && pcs[j] > v) { pcs[j + 1] = pcs[j]; --j; } pcs[j + 1] = v; }
    for (int i = 0; i < n; ++i) out[i] = pcs[i];
    return n;
}

void buildProgression(int style, int changes, int variation, int scaleId, float mutation, uint32_t cycle,
                      uint32_t seed, Progression& out) {
    if (changes < 1) changes = 1;
    if (changes > kMaxChanges) changes = kMaxChanges;
    const bool minor = scaleIsMinor(scaleId);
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
    // per-cycle mutations (never on the first chord: keeps the tonal anchor)
    if (mutation > 0.f) {
        for (int k = 1; k < changes; ++k) {
            const uint32_t h = hash3(seed + 13u, cycle, (uint32_t)k);
            if ((float)(h >> 8) * (1.f / 16777216.f) < mutation) mutateChord(out.chords[k], hash3(h, 5u, 9u), minor);
        }
    }
}

// ----------------------------------------------------------------------------------------------
int HarmonyContext::rootDegree() const {
    const int r = chord.root % 12;
    int best = 0, bestD = 99;
    for (int i = 0; i < chordScaleSize; ++i) {
        int d = std::abs(chordScale[i] - r); d = d > 6 ? 12 - d : d;
        if (d < bestD) { bestD = d; best = i; }
    }
    return best;
}

int HarmonyContext::degreeToMidi(int deg, int baseOctave) const {
    const int n = chordScaleSize > 0 ? chordScaleSize : 7;
    int oct = deg >= 0 ? deg / n : -((-deg + n - 1) / n);
    int idx = deg - oct * n;
    return 12 * (baseOctave + 1) + tonic + chordScale[idx] + 12 * oct;
}

int HarmonyContext::chordToneMidi(int k, int baseOctave) const {
    // ladder of chord pitch classes inside one octave above the root (a 9th becomes a 2nd), ascending
    const int n = chord.n > 0 ? chord.n : 1;
    int lad[6];
    for (int i = 0; i < n; ++i) lad[i] = chord.iv[i] % 12;
    for (int i = 1; i < n; ++i) { int v = lad[i], j = i - 1; while (j >= 0 && lad[j] > v) { lad[j + 1] = lad[j]; --j; } lad[j + 1] = v; }
    int oct = k >= 0 ? k / n : -((-k + n - 1) / n);
    int idx = k - oct * n;
    return 12 * (baseOctave + 1) + tonic + chord.root + lad[idx] + 12 * oct;
}

int HarmonyContext::snapToScale(int midi) const {
    int best = midi, bestD = 99;
    for (int o = -1; o <= 1; ++o)
        for (int i = 0; i < chordScaleSize; ++i) {
            const int base = midi - ((midi - tonic) % 12 + 12) % 12;  // C-of-octave relative to tonic
            const int cand = base + chordScale[i] + 12 * o;
            const int d = std::abs(cand - midi);
            if (d < bestD || (d == bestD && cand < best)) { bestD = d; best = cand; }
        }
    return best;
}

int HarmonyContext::nearestChordTone(int midi) const {
    int best = midi, bestD = 99;
    const int base = midi - ((midi - tonic) % 12 + 12) % 12;
    for (int o = -1; o <= 1; ++o)
        for (int k = 0; k < chord.n; ++k) {
            const int cand = base + (chord.root + chord.iv[k]) % 12 + 12 * o;
            const int d = std::abs(cand - midi);
            if (d < bestD) { bestD = d; best = cand; }
        }
    return best;
}

}  // namespace pnb
