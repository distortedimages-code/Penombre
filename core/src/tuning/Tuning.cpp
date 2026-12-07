// Penombre — microtonal tunings (see Tuning.h and docs/TUNING.md for the sources of every table).
#include "Tuning.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "../seq/Harmony.h"

namespace pnb {

namespace {

constexpr double kFifth = 701.9550008653874;      // 3/2
constexpr double kPythComma = 23.460010384649;    // 531441/524288
constexpr double kSyntComma = 21.506289596715;    // 81/80
constexpr double kSchisma = kPythComma - kSyntComma;

double ratioCents(double n, double d) { return 1200.0 * std::log2(n / d); }

void copyText(char* dst, int cap, const char* s) {
    int i = 0;
    for (; s && s[i] && i < cap - 1; ++i) dst[i] = s[i];
    dst[i] = 0;
    // never cut a UTF-8 sequence in half
    if (i == cap - 1) {
        int k = i;
        while (k > 0 && ((unsigned char)dst[k - 1] & 0xC0) == 0x80) --k;
        if (k > 0 && ((unsigned char)dst[k - 1] & 0xC0) == 0xC0) dst[k - 1] = 0;
    }
}

Tuning base(const char* name, const char* desc, TuningFamily fam) {
    Tuning t;
    copyText(t.name, sizeof t.name, name);
    copyText(t.desc, sizeof t.desc, desc);
    t.family = (int)fam;
    return t;
}

/// 12 slots from cents (C = 0 for temperaments, tonic = 0 otherwise).
Tuning cents12(const char* name, const char* desc, TuningFamily fam, const double* c, bool anchorC) {
    Tuning t = base(name, desc, fam);
    t.steps = 12;
    t.period = 1200.0;
    for (int k = 0; k < 12; ++k) t.cents[k] = c[k];
    t.anchorC = anchorC;
    return t;
}

/// Chain of 12 fifths of size `fifth` from Eb (-3) to G# (+8): Pythagorean, meantone.
void chain(double fifth, double* c) {
    for (int k = -3; k <= 8; ++k) {
        double v = std::fmod(k * fifth, 1200.0);
        if (v < 0) v += 1200.0;
        c[((k * 7) % 12 + 12) % 12] = v;
    }
}

/// Closed circle of fifths C-G-D-A-E-B-F#-C#-G#-D#-A#-F(-C), each pure fifth narrowed by temper[i] cents.
void circle(const double* temper, double* c) {
    double pos = 0.0;
    int pc = 0;
    c[0] = 0.0;
    for (int i = 0; i < 11; ++i) {
        pos += kFifth - temper[i];
        pc = (pc + 7) % 12;
        c[pc] = std::fmod(pos, 1200.0);
    }
}

/// A 7-degree scale placed on 12 slots: given cents on the given slots, the other slots from `other`.
Tuning mode12(const char* name, const char* desc, TuningFamily fam, const double* deg, const int* slots, int n,
              const double* other) {
    double c[12];
    for (int k = 0; k < 12; ++k) c[k] = other ? other[k] : 100.0 * k;
    for (int i = 0; i < n; ++i) c[slots[i]] = deg[i];
    Tuning t = cents12(name, desc, fam, c, false);
    t.modeRule = (int)ModeRule::Fixed;
    t.modeSize = n;
    for (int i = 0; i < n; ++i) t.mode[i] = slots[i];
    return t;
}

Tuning steps(const char* name, const char* desc, TuningFamily fam, const double* c, int n, double period, ModeRule rule,
             const int* mode = nullptr, int modeSize = 0) {
    Tuning t = base(name, desc, fam);
    t.steps = n;
    t.period = period;
    for (int k = 0; k < n; ++k) t.cents[k] = c[k];
    t.modeRule = (int)rule;
    t.modeSize = modeSize;
    for (int i = 0; i < modeSize; ++i) t.mode[i] = mode[i];
    return t;
}

Tuning equal(const char* name, const char* desc, TuningFamily fam, int n, double period, ModeRule rule,
             const int* mode = nullptr, int modeSize = 0) {
    double c[kMaxTuningSteps];
    for (int k = 0; k < n; ++k) c[k] = period * k / n;
    return steps(name, desc, fam, c, n, period, rule, mode, modeSize);
}

/// The standard twelve-note 5-limit table (asymmetric), used for the slots a raga leaves free.
const int kJi5[12][2] = {{1, 1}, {16, 15}, {9, 8}, {6, 5}, {5, 4}, {4, 3}, {45, 32}, {3, 2}, {8, 5}, {5, 3}, {9, 5}, {15, 8}};

struct Library {
    static constexpr int kCount = 34;
    Tuning t[kCount];
    Library() {
        int i = 0;
        double c[kMaxTuningSteps];
        // ---------------------------------------------------------------- equal temperament
        for (int k = 0; k < 12; ++k) c[k] = 100.0 * k;
        t[i++] = cents12("12-TET", "Tempérament égal : douze demi-tons identiques, la référence.", TuningFamily::Equal, c, false);
        // ---------------------------------------------------------------- historical temperaments (on C)
        chain(kFifth, c);
        t[i++] = cents12("Pythagoricien", "Onze quintes pures 3/2 de Mi♭ à Sol♯ (loup Sol♯–Mi♭) : tierces larges, quintes parfaites.",
                         TuningFamily::Temperament, c, true);
        chain(kFifth - kSyntComma / 4.0, c);
        t[i++] = cents12("Mésotonique 1/4", "Mésotonique au quart de comma (Aron, 1523) : huit tierces majeures pures 5/4, loup Sol♯–Mi♭.",
                         TuningFamily::Temperament, c, true);
        {
            const double q = kPythComma / 4.0;
            const double tw[12] = {q, q, q, 0, 0, q, 0, 0, 0, 0, 0, 0};  // C-G G-D D-A, B-F#
            circle(tw, c);
            t[i++] = cents12("Werckmeister III", "Werckmeister (1691) : quatre quintes réduites d'1/4 de comma pythagoricien ; chaque tonalité a sa couleur.",
                             TuningFamily::Temperament, c, true);
            const double s = kPythComma / 6.0;
            const double tv[12] = {s, s, s, s, s, 0, 0, 0, 0, 0, 0, s};  // F-C-G-D-A-E-B
            circle(tv, c);
            t[i++] = cents12("Vallotti", "Vallotti (v. 1750) : six quintes Fa–Si réduites d'1/6 de comma pythagoricien, les autres pures.",
                             TuningFamily::Temperament, c, true);
            const double k4 = kSyntComma / 4.0;
            const double tk[12] = {k4, k4, k4, k4, 0, 0, kSchisma, 0, 0, 0, 0, 0};  // C-G-D-A-E, F#-C#
            circle(tk, c);
            t[i++] = cents12("Kirnberger III", "Kirnberger (1779) : Do–Mi en quatre quintes mésotoniques (tierce pure), schisma sur Fa♯–Do♯.",
                             TuningFamily::Temperament, c, true);
        }
        // ---------------------------------------------------------------- just intonation (on the tonic)
        for (int k = 0; k < 12; ++k) c[k] = ratioCents(kJi5[k][0], kJi5[k][1]);
        const double ji5[12] = {c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7], c[8], c[9], c[10], c[11]};
        t[i++] = cents12("Juste 5-limite", "Intonation juste à douze notes sur la tonique (Ptolémée, Zarlino) : 5/4, 6/5, 3/2, 15/8…",
                         TuningFamily::Just, c, false);
        {
            const int r7[12][2] = {{1, 1}, {15, 14}, {9, 8}, {7, 6}, {5, 4}, {4, 3}, {7, 5}, {3, 2}, {14, 9}, {5, 3}, {7, 4}, {15, 8}};
            for (int k = 0; k < 12; ++k) c[k] = ratioCents(r7[k][0], r7[k][1]);
            t[i++] = cents12("Juste 7-limite", "Intonation juste septimale : tierce mineure 7/6, septième harmonique 7/4, triton 7/5.",
                             TuningFamily::Just, c, false);
        }
        // ---------------------------------------------------------------- Arabic maqamat (24-TET notation, on the tonic)
        {
            const int major[7] = {0, 2, 4, 5, 7, 9, 11}, minor[7] = {0, 2, 3, 5, 7, 8, 10};
            const double rast[7] = {0, 200, 350, 500, 700, 900, 1050};
            t[i++] = mode12("Maqam Rast", "Do Ré Mi½♭ Fa Sol La Si½♭ : tierce et septième neutres (jins Rast).", TuningFamily::Maqam,
                            rast, major, 7, nullptr);
            const double bayati[7] = {0, 150, 300, 500, 700, 800, 1000};
            t[i++] = mode12("Maqam Bayati", "Ré Mi½♭ Fa Sol La Si♭ Do : seconde neutre d'environ 150 c (jins Bayati).", TuningFamily::Maqam,
                            bayati, minor, 7, nullptr);
            const double hijaz[7] = {0, 100, 400, 500, 700, 850, 1000};
            const int hijazS[7] = {0, 1, 4, 5, 7, 9, 10};
            t[i++] = mode12("Maqam Hijaz", "Ré Mi♭ Fa♯ Sol La Si½♭ Do : seconde augmentée (jins Hijaz, puis jins Rast sur Sol).",
                            TuningFamily::Maqam, hijaz, hijazS, 7, nullptr);
            const double saba[7] = {0, 150, 300, 400, 700, 800, 1000};
            const int sabaS[7] = {0, 2, 3, 4, 7, 8, 10};
            t[i++] = mode12("Maqam Saba", "Ré Mi½♭ Fa Sol♭ La Si♭ Do : quarte diminuée, la plus sombre des couleurs.", TuningFamily::Maqam,
                            saba, sabaS, 7, nullptr);
            const double sikah[7] = {0, 150, 350, 550, 700, 850, 1050};
            t[i++] = mode12("Maqam Sikah", "Mi½♭ Fa Sol La Si½♭ Do Ré : tonique neutre (jins Sikah, puis jins Rast).", TuningFamily::Maqam,
                            sikah, major, 7, nullptr);
            // ------------------------------------------------------------ Turkish makam (Arel-Ezgi-Uzdilek, 53 commas)
            const double cm = 1200.0 / 53.0;
            const double hicaz[7] = {0, 5 * cm, 17 * cm, 22 * cm, 31 * cm, 39 * cm, 44 * cm};
            const int hicazS[7] = {0, 1, 4, 5, 7, 9, 10};
            t[i++] = mode12("Makam Hicaz", "Hicaz (Arel–Ezgi–Uzdilek) : tétracorde 5 + 12 + 5 commas, pentacorde Rast sur la quarte.",
                            TuningFamily::Makam, hicaz, hicazS, 7, nullptr);
            const double ussak[7] = {0, 8 * cm, 13 * cm, 22 * cm, 31 * cm, 35 * cm, 44 * cm};
            t[i++] = mode12("Makam Uşşak", "Uşşak (Arel–Ezgi–Uzdilek) : seconde de 8 commas, tétracorde Uşşak + pentacorde Buselik.",
                            TuningFamily::Makam, ussak, minor, 7, nullptr);
            // ------------------------------------------------------------ Persian dastgah
            const double shur[7] = {0, 135, 295, 500, 700, 795, 995};
            t[i++] = mode12("Dastgah Shur", "Shur (intervalles de Farhat) : secondes neutres de 135 et 160 c.", TuningFamily::Dastgah,
                            shur, minor, 7, nullptr);
            const double segah[7] = {0, 150, 350, 500, 650, 850, 1050};
            t[i++] = mode12("Dastgah Segah", "Segah (koron de Vaziri, 24-TET) : tonique neutre, quinte basse.", TuningFamily::Dastgah,
                            segah, major, 7, nullptr);
            // ------------------------------------------------------------ Hindustani ragas on the 22 shrutis
            auto rc = [](int n, int d) { return ratioCents(n, d); };
            const double yaman[7] = {0, rc(9, 8), rc(5, 4), rc(45, 32), rc(3, 2), rc(5, 3), rc(15, 8)};
            const int yamanS[7] = {0, 2, 4, 6, 7, 9, 11};
            t[i++] = mode12("Raga Yaman", "Yaman (thaat Kalyan) sur les shrutis : Ma tivra 45/32, Ga 5/4, Ni 15/8.", TuningFamily::Raga,
                            yaman, yamanS, 7, ji5);
            const double bhairav[7] = {0, rc(256, 243), rc(5, 4), rc(4, 3), rc(3, 2), rc(128, 81), rc(15, 8)};
            const int bhairavS[7] = {0, 1, 4, 5, 7, 8, 11};
            t[i++] = mode12("Raga Bhairav", "Bhairav : Re et Dha ati-komal (256/243, 128/81), Ga 5/4, Ni 15/8.", TuningFamily::Raga,
                            bhairav, bhairavS, 7, ji5);
            const double bhairavi[7] = {0, rc(16, 15), rc(6, 5), rc(4, 3), rc(3, 2), rc(8, 5), rc(9, 5)};
            const int bhairaviS[7] = {0, 1, 3, 5, 7, 8, 10};
            t[i++] = mode12("Raga Bhairavi", "Bhairavi : Re, Ga, Dha et Ni komal (16/15, 6/5, 8/5, 9/5).", TuningFamily::Raga,
                            bhairavi, bhairaviS, 7, ji5);
            // ------------------------------------------------------------ 22 shrutis (degree tuning)
            const int sh[22][2] = {{1, 1},     {256, 243}, {16, 15}, {10, 9},   {9, 8},  {32, 27}, {6, 5},   {5, 4},
                                   {81, 64},   {4, 3},     {27, 20}, {45, 32},  {729, 512}, {3, 2}, {128, 81}, {8, 5},
                                   {5, 3},     {27, 16},   {16, 9},  {9, 5},    {15, 8}, {243, 128}};
            for (int k = 0; k < 22; ++k) c[k] = rc(sh[k][0], sh[k][1]);
            t[i++] = steps("22 shrutis", "Les 22 shrutis en rapports justes : la Gamme choisit les shrutis les plus proches de l'intonation juste.",
                           TuningFamily::Raga, c, 22, 1200.0, ModeRule::FromScale);
        }
        // ---------------------------------------------------------------- harmonic series
        for (int k = 0; k < 8; ++k) c[k] = ratioCents(8 + k, 8);
        t[i++] = steps("Série harmonique", "Harmoniques 8 à 16 : huit notes, septième 7/4, onzième 11/8, treizième 13/8.",
                       TuningFamily::Just, c, 8, 1200.0, ModeRule::AllSteps);
        // ---------------------------------------------------------------- gamelan (averages of Surjodiningrat et al. 1972)
        {
            const double sl[5] = {0, 231, 474, 717, 955};
            t[i++] = steps("Slendro", "Gamelan javanais : cinq notes, moyenne de 28 gamelans (Surjodiningrat et al. 1972), octave 1208 c.",
                           TuningFamily::Gamelan, sl, 5, 1208.0, ModeRule::AllSteps);
            const double pe[7] = {0, 120, 258, 539, 675, 785, 943};
            const int bem[5] = {0, 1, 2, 4, 5};
            t[i++] = steps("Pelog bem", "Gamelan javanais, pelog moyen (octave 1206 c) : notes 1 2 3 5 6 (pathet nem et lima).",
                           TuningFamily::Gamelan, pe, 7, 1206.0, ModeRule::Fixed, bem, 5);
            double rot[7];
            for (int k = 0; k < 7; ++k) rot[k] = (k < 6 ? pe[k + 1] : 1206.0) - pe[1];
            const int barang[5] = {0, 1, 3, 4, 5};  // notes 2 3 5 6 7
            t[i++] = steps("Pelog barang", "Gamelan javanais, pelog moyen (octave 1206 c) : notes 2 3 5 6 7 (pathet barang).",
                           TuningFamily::Gamelan, rot, 7, 1206.0, ModeRule::Fixed, barang, 5);
        }
        t[i++] = equal("Thaï 7-EDO", "Musique classique thaïe : sept pas égaux de 171,4 c (Morton 1976).", TuningFamily::Edo, 7, 1200.0,
                       ModeRule::FromScale);
        // ---------------------------------------------------------------- equal divisions of the octave
        t[i++] = equal("19-EDO", "19 divisions égales : tierces mineures quasi pures, proche du mésotonique 1/3 de comma.",
                       TuningFamily::Edo, 19, 1200.0, ModeRule::FromScale);
        t[i++] = equal("22-EDO", "22 divisions égales : septièmes harmoniques, quintes larges (superpyth), shrutis tempérés.",
                       TuningFamily::Edo, 22, 1200.0, ModeRule::FromScale);
        t[i++] = equal("24-EDO", "Quarts de ton : la grille d'écriture de la musique arabe moderne.", TuningFamily::Edo, 24, 1200.0,
                       ModeRule::FromScale);
        t[i++] = equal("31-EDO", "31 divisions égales (Huygens, Fokker) : mésotonique étendu, septième 7/4 à 1 c près.",
                       TuningFamily::Edo, 31, 1200.0, ModeRule::FromScale);
        t[i++] = equal("53-EDO", "53 divisions égales (Mercator, Holder) : quintes et tierces justes à 1,4 c près ; commas turcs.",
                       TuningFamily::Edo, 53, 1200.0, ModeRule::FromScale);
        // ---------------------------------------------------------------- non-octave scales
        {
            const int lambda[9] = {0, 2, 3, 4, 6, 7, 9, 10, 12};
            t[i++] = equal("Bohlen–Pierce", "13 pas égaux par tritave 3/1, mode Lambda : accords 3:5:7 des harmoniques impairs.",
                           TuningFamily::NonOctave, 13, ratioCents(3, 1), ModeRule::Fixed, lambda, 9);
            const double alpha = 77.965, beta = 63.833;  // Carlos 1987
            t[i++] = equal("Carlos Alpha", "Wendy Carlos (1986) : pas de 78 c sans octave (15 pas = 1170 c), tierces et quintes justes.",
                           TuningFamily::NonOctave, 15, 15 * alpha, ModeRule::FromScale);
            t[i++] = equal("Carlos Beta", "Wendy Carlos : pas de 63,8 c, quinte presque pure (11 pas), octave étirée (19 pas = 1213 c).",
                           TuningFamily::NonOctave, 19, 19 * beta, ModeRule::FromScale);
        }
        (void)i;
    }
};

const Library& library() {
    static const Library lib;
    return lib;
}

// ---------------------------------------------------------------------------------------------- parsing helpers
struct Cursor {
    const char* p;
    const char* end;
};

bool nextLine(Cursor& c, const char*& a, const char*& b) {
    if (c.p >= c.end) return false;
    a = c.p;
    while (c.p < c.end && *c.p != '\n' && *c.p != '\r') ++c.p;
    b = c.p;
    if (c.p < c.end && *c.p == '\r') ++c.p;
    if (c.p < c.end && *c.p == '\n') ++c.p;
    return true;
}

inline bool isSpace(char ch) { return ch == ' ' || ch == '\t' || ch == '\f' || ch == '\v'; }
inline bool isDigit(char ch) { return ch >= '0' && ch <= '9'; }

void trim(const char*& a, const char*& b) {
    while (a < b && isSpace(*a)) ++a;
    while (b > a && isSpace(b[-1])) --b;
}

/// [sign] digits [. digits] — locale independent. Returns false if no digit.
bool parseDecimal(const char*& p, const char* end, double& v) {
    bool neg = false;
    if (p < end && (*p == '+' || *p == '-')) { neg = *p == '-'; ++p; }
    double x = 0.0;
    int digits = 0;
    while (p < end && isDigit(*p)) { x = x * 10.0 + (*p - '0'); ++p; ++digits; }
    if (p < end && *p == '.') {
        ++p;
        double scale = 0.1;
        while (p < end && isDigit(*p)) { x += (*p - '0') * scale; scale *= 0.1; ++p; ++digits; }
    }
    if (!digits || !std::isfinite(x)) return false;
    v = neg ? -x : x;
    return true;
}

bool parseInt(const char*& p, const char* end, long long& v) {
    bool neg = false;
    if (p < end && (*p == '+' || *p == '-')) { neg = *p == '-'; ++p; }
    long long x = 0;
    int digits = 0;
    while (p < end && isDigit(*p)) {
        if (x > 100000000000000000LL) return false;
        x = x * 10 + (*p - '0');
        ++p;
        ++digits;
    }
    if (!digits) return false;
    v = neg ? -x : x;
    return true;
}

void setErr(char* err, int errLen, const char* msg, int line = -1) {
    if (!err || errLen <= 0) return;
    char buf[160];
    if (line > 0) {
        int n = 0;
        for (const char* s = msg; *s && n < 120; ++s) buf[n++] = *s;
        const char* l = " (ligne ";
        for (const char* s = l; *s; ++s) buf[n++] = *s;
        char digits[12];
        int nd = 0;
        int x = line;
        do { digits[nd++] = (char)('0' + x % 10); x /= 10; } while (x && nd < 10);
        while (nd) buf[n++] = digits[--nd];
        buf[n++] = ')';
        buf[n] = 0;
        copyText(err, errLen, buf);
    } else {
        copyText(err, errLen, msg);
    }
}

}  // namespace

// ================================================================================================
bool Tuning::chromatic() const { return steps == 12 && std::fabs(period - 1200.0) < 1e-6; }

int numBuiltinTunings() { return Library::kCount; }

const Tuning& builtinTuning(int i) {
    const Library& L = library();
    return L.t[(i >= 0 && i < Library::kCount) ? i : 0];
}

const char* tuningFamilyName(int f) {
    static const char* const names[] = {"Égal", "Tempérament", "Juste", "Maqam", "Makam", "Dastgah", "Raga",
                                        "Gamelan", "EDO", "Sans octave", "Importé"};
    return names[(f >= 0 && f <= (int)TuningFamily::Imported) ? f : 0];
}

double justTargetCents(int s) {
    const int k = ((s % 12) + 12) % 12;
    return ratioCents(kJi5[k][0], kJi5[k][1]) + 1200.0 * floorDiv(s, 12);
}

// ---------------------------------------------------------------------------------------------- Scala .scl
bool parseScl(const char* text, int len, Tuning& out, char* err, int errLen) {
    if (err && errLen > 0) err[0] = 0;
    if (!text || len <= 0) { setErr(err, errLen, "Fichier .scl vide"); return false; }
    Cursor c{text, text + len};
    // UTF-8 byte order mark
    if (len >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB && (unsigned char)text[2] == 0xBF) c.p += 3;
    int stage = 0, line = 0, count = 0, got = 0;
    char desc[200] = {};
    double vals[kMaxTuningSteps];
    const char *a, *b;
    while (got < count || stage < 2) {
        if (!nextLine(c, a, b)) break;
        ++line;
        if (a < b && *a == '!') continue;  // comment
        if (stage == 0) {  // description (may be empty)
            trim(a, b);
            const int n = (int)std::min<long>(b - a, (long)sizeof desc - 1);
            for (int k = 0; k < n; ++k) desc[k] = (a[k] == '\t') ? ' ' : a[k];
            desc[n] = 0;
            stage = 1;
            continue;
        }
        trim(a, b);
        if (a == b) continue;  // tolerate blank lines
        if (stage == 1) {
            long long n = 0;
            const char* p = a;
            if (!parseInt(p, b, n) || (p < b && !isSpace(*p))) { setErr(err, errLen, "Nombre de notes illisible", line); return false; }
            if (n < 1) { setErr(err, errLen, "La gamme doit avoir au moins une note", line); return false; }
            if (n > kMaxTuningSteps) { setErr(err, errLen, "Trop de notes (128 au plus)", line); return false; }
            count = (int)n;
            stage = 2;
            continue;
        }
        // pitch line: cents if the first token has a '.', otherwise a ratio n/d or an integer n (= n/1)
        const char* tokEnd = a;
        while (tokEnd < b && !isSpace(*tokEnd)) ++tokEnd;
        bool hasDot = false;
        for (const char* q = a; q < tokEnd; ++q) hasDot |= *q == '.';
        double cents = 0.0;
        const char* p = a;
        if (hasDot) {
            if (!parseDecimal(p, tokEnd, cents) || p != tokEnd) { setErr(err, errLen, "Valeur en cents illisible", line); return false; }
        } else {
            long long num = 0, den = 1;
            if (!parseInt(p, tokEnd, num)) { setErr(err, errLen, "Rapport illisible", line); return false; }
            if (p < tokEnd && *p == '/') {
                ++p;
                if (!parseInt(p, tokEnd, den)) { setErr(err, errLen, "Rapport illisible", line); return false; }
            }
            if (p != tokEnd) { setErr(err, errLen, "Rapport illisible", line); return false; }
            if (num <= 0 || den <= 0) { setErr(err, errLen, "Rapport négatif ou nul", line); return false; }
            cents = ratioCents((double)num, (double)den);
        }
        if (!std::isfinite(cents) || std::fabs(cents) > 1e6) { setErr(err, errLen, "Valeur hors limites", line); return false; }
        vals[got++] = cents;
    }
    if (stage < 2) { setErr(err, errLen, "Fichier .scl incomplet (nombre de notes manquant)"); return false; }
    if (got < count) { setErr(err, errLen, "Fichier .scl incomplet : il manque des notes"); return false; }
    const double period = vals[count - 1];
    if (!(period >= 1.0) || period > 12000.0) { setErr(err, errLen, "Période (dernière note) invalide"); return false; }
    // degrees 1..count-1 folded into [0, period), sorted, without duplicates; degree 0 is 1/1
    double st[kMaxTuningSteps];
    int n = 0;
    st[n++] = 0.0;
    for (int k = 0; k < count - 1; ++k) {
        double v = std::fmod(vals[k], period);
        if (v < 0.0) v += period;
        if (v > period - 1e-6) v = 0.0;
        bool dup = false;
        for (int j = 0; j < n; ++j) dup |= std::fabs(st[j] - v) < 1e-6;
        if (!dup && n < kMaxTuningSteps) st[n++] = v;
    }
    for (int k = 1; k < n; ++k) {
        const double v = st[k];
        int j = k - 1;
        while (j >= 0 && st[j] > v) { st[j + 1] = st[j]; --j; }
        st[j + 1] = v;
    }
    Tuning t;
    copyText(t.name, sizeof t.name, desc[0] ? desc : "Gamme importée");
    copyText(t.desc, sizeof t.desc, desc);
    t.family = (int)TuningFamily::Imported;
    t.steps = n;
    t.period = period;
    for (int k = 0; k < n; ++k) t.cents[k] = st[k];
    t.anchorC = false;
    t.modeRule = (int)((!t.chromatic() && n <= 12) ? ModeRule::AllSteps : ModeRule::FromScale);
    out = t;
    return true;
}

// ---------------------------------------------------------------------------------------------- Scala .kbm
bool parseKbm(const char* text, int len, KeyboardMap& out, char* err, int errLen) {
    if (err && errLen > 0) err[0] = 0;
    if (!text || len <= 0) { setErr(err, errLen, "Fichier .kbm vide"); return false; }
    Cursor c{text, text + len};
    if (len >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB && (unsigned char)text[2] == 0xBF) c.p += 3;
    KeyboardMap m;
    for (int k = 0; k < 128; ++k) m.map[k] = -1;
    int field = 0, line = 0, mapped = 0;
    const char *a, *b;
    while (nextLine(c, a, b)) {
        ++line;
        if (a < b && *a == '!') continue;
        trim(a, b);
        if (a == b) continue;
        const char* tokEnd = a;
        while (tokEnd < b && !isSpace(*tokEnd)) ++tokEnd;
        const char* p = a;
        if (field == 5) {  // reference frequency
            double hz = 0.0;
            if (!parseDecimal(p, tokEnd, hz) || p != tokEnd || !(hz > 0.0) || hz > 1e5) {
                setErr(err, errLen, "Fréquence de référence invalide", line);
                return false;
            }
            m.refHz = hz;
            ++field;
            continue;
        }
        if (field >= 7) {  // mapping entries
            if (mapped >= m.size) break;
            if (tokEnd - a == 1 && (*a == 'x' || *a == 'X')) { m.map[mapped++] = -1; continue; }
            long long d = 0;
            if (!parseInt(p, tokEnd, d) || p != tokEnd || d < 0 || d > 1024) { setErr(err, errLen, "Degré de la table illisible", line); return false; }
            m.map[mapped++] = (int)d;
            continue;
        }
        long long v = 0;
        if (!parseInt(p, tokEnd, v) || p != tokEnd) { setErr(err, errLen, "Valeur entière illisible", line); return false; }
        switch (field) {
            case 0: if (v < 0 || v > 128) { setErr(err, errLen, "Taille de table invalide", line); return false; } m.size = (int)v; break;
            case 1: case 2: case 3: case 4:
                if (v < 0 || v > 127) { setErr(err, errLen, "Note MIDI hors de 0..127", line); return false; }
                if (field == 1) m.firstKey = (int)v;
                else if (field == 2) m.lastKey = (int)v;
                else if (field == 3) m.middleKey = (int)v;
                else m.refKey = (int)v;
                break;
            case 6: if (v < 0 || v > 1024) { setErr(err, errLen, "Degré d'octave invalide", line); return false; } m.octaveDegree = (int)v; break;
            default: break;
        }
        ++field;
    }
    if (field < 7) { setErr(err, errLen, "Fichier .kbm incomplet"); return false; }
    if (m.firstKey > m.lastKey) { const int x = m.firstKey; m.firstKey = m.lastKey; m.lastKey = x; }
    out = m;
    return true;
}

bool kbmReference(const Tuning& t, int& tonic, double& diapasonHz) {
    if (!t.hasKbm) return false;
    const KeyboardMap& m = t.kbm;
    tonic = floorMod(m.middleKey, 12);
    // cents from the middle key (degree 0) to the reference key through the mapping
    const int rel = m.refKey - m.middleKey;
    double cents = 0.0;
    if (m.size > 0) {
        const int oct = floorDiv(rel, m.size);
        const int deg = m.map[rel - oct * m.size];
        if (deg < 0) return false;
        const int octDeg = m.octaveDegree > 0 ? m.octaveDegree : t.steps;
        const int d = oct * octDeg + deg;
        const int p = floorDiv(d, t.steps);
        cents = p * t.period + t.cents[d - p * t.steps];
    } else {
        const int p = floorDiv(rel, t.steps);
        cents = p * t.period + t.cents[rel - p * t.steps];
    }
    // the middle key sounds at its 12-TET pitch times the diapason: refKey must sound at refHz
    const double refPitch = 69.0 + 12.0 * std::log2(m.refHz / 440.0);
    const double off = refPitch - m.middleKey - cents / 100.0;  // semitones
    diapasonHz = 440.0 * std::pow(2.0, off / 12.0);
    return true;
}

// ================================================================================================ TuningMap
void TuningMap::build(const Tuning& t, int tonicPc, int scaleId, int anchor, float amt, float refHz) {
    tuning = &t;
    tonic = ((tonicPc % 12) + 12) % 12;
    degree = !t.chromatic();
    P = degree ? std::max(1, std::min(t.steps, kMaxTuningSteps)) : 12;
    period = degree ? t.period : 1200.0;
    K0 = 60 + tonic;
    amount = amt < 0.f ? 0.f : (amt > 1.f ? 1.f : amt);
    offset = refHz > 1.f ? 12.0 * std::log2((double)refHz / 440.0) : 0.0;
    anchorPc = (anchor == 2 || (anchor == 0 && t.anchorC)) ? 0 : tonic;
    for (int k = 0; k < P; ++k) {
        cents[k] = t.cents[k];
        keyCents[k] = degree ? t.cents[k] : 100.0 * k;
    }
    tonicOff = degree ? std::max(0, std::min(P - 1, (int)std::lround(tonic * 100.0 / period * P))) : tonic;

    // ---- the mode
    fixedMode = false;
    int rule = t.modeRule;
    if (rule == (int)ModeRule::AllSteps && P > kMaxModeSize) rule = (int)ModeRule::FromScale;
    if (rule == (int)ModeRule::Fixed && t.modeSize > 0) {
        modeSize = std::min(t.modeSize, kMaxModeSize);
        for (int i = 0; i < modeSize; ++i) mode[i] = t.mode[i];
        fixedMode = true;
        copyText(modeName, sizeof modeName, t.name);
    } else if (!degree) {
        int pcs[8];
        modeSize = scalePcs(scaleId, pcs);
        for (int i = 0; i < modeSize; ++i) mode[i] = pcs[i];
        copyText(modeName, sizeof modeName, scaleName(scaleId));
    } else if (rule == (int)ModeRule::AllSteps) {
        modeSize = P;
        for (int i = 0; i < P; ++i) mode[i] = i;
        fixedMode = true;
        copyText(modeName, sizeof modeName, t.name);
    } else {
        // the global scale's degrees, each placed on the step nearest its just-intonation target
        int pcs[8];
        const int n = scalePcs(scaleId, pcs);
        const double scale = (period > 1100.0 && period < 1300.0) ? 1.0 : period / 1200.0;
        modeSize = 0;
        for (int i = 0; i < n; ++i) {
            const double target = justTargetCents(pcs[i]) * scale;
            int best = 0;
            double bestD = 1e9;
            for (int k = 0; k <= P; ++k) {  // k == P: the next period (folds to 0)
                const double ck = k < P ? keyCents[k] : period;
                const double d = std::fabs(ck - target);
                if (d < bestD - 1e-9) { bestD = d; best = k % P; }
            }
            bool dup = false;
            for (int j = 0; j < modeSize; ++j) dup |= mode[j] == best;
            if (!dup) mode[modeSize++] = best;
        }
        for (int i = 1; i < modeSize; ++i) {
            const int v = mode[i];
            int j = i - 1;
            while (j >= 0 && mode[j] > v) { mode[j + 1] = mode[j]; --j; }
            mode[j + 1] = v;
        }
        if (modeSize < std::min(5, P) && P <= kMaxModeSize) {
            modeSize = P;
            for (int i = 0; i < P; ++i) mode[i] = i;
        }
        copyText(modeName, sizeof modeName, scaleName(scaleId));
    }
    // ---- chord stacking (mode degrees) and the fifth
    const int M = modeSize;
    if (t.stack > 0) {
        stack = t.stack;
    } else if (M <= 6) {
        stack = M >= 4 ? 2 : 1;
    } else {
        stack = 1;
        double bestD = 1e9;
        for (int s = 1; s <= M / 2; ++s) {
            const double d = std::fabs(s * period / M - 350.0);
            if (d < bestD - 1e-9) { bestD = d; stack = s; }
        }
    }
    if (!degree) {
        stack = 2;
        fifth = 7;
        if (fixedMode) {
            bool has3 = false;
            for (int i = 0; i < M; ++i) has3 |= mode[i] == 3;
            minor = has3;
        } else {
            minor = scaleIsMinor(scaleId);
        }
    } else {
        if (t.modeRule == (int)ModeRule::FromScale && !fixedMode) minor = scaleIsMinor(scaleId);
        else minor = keyCents[mode[std::min(stack, M - 1)]] < 340.0;
        const double target = (period > 1100.0 && period < 1300.0) ? kFifth : (period > 1700.0 ? ratioCents(5, 3) : period * 0.585);
        fifth = 1;
        double bestD = 1e9;
        for (int k = 1; k < P; ++k) {
            const double d = std::fabs(keyCents[k] - target);
            if (d < bestD) { bestD = d; fifth = k; }
        }
    }
    // ---- key range (pitch inside MIDI 0..127)
    if (!degree) {
        keyLo = 0;
        keyHi = 127;
    } else {
        int k = K0;
        while (tuned(k - 1) >= 0.0 && k > -100000) --k;
        keyLo = k;
        k = K0;
        while (tuned(k + 1) <= 127.0 && k < 100000) ++k;
        keyHi = k;
    }
}

double TuningMap::tuned(int key) const {
    if (!degree) {
        if (ext && key >= 0 && key <= 127) return (double)ext[key];
        const int slot = floorMod(key - anchorPc, 12);
        return (double)(key - slot) + cents[slot] / 100.0;
    }
    const int rel = key - K0;
    const int p = floorDiv(rel, P);
    const int s = rel - p * P;
    return (double)(60 + tonic) + (p * period + cents[s]) / 100.0;
}

float TuningMap::pitch(float key) const {
    auto one = [this](int k) -> double {
        const double tu = tuned(k);
        if (!degree && ext && k >= 0 && k <= 127) return tu;  // the MTS-ESP master gives absolute pitches
        const double ref = degree ? std::nearbyint(tu) : (double)k;
        return ref + (double)amount * (tu - ref) + offset;
    };
    const float lo = std::floor(key);
    const int k = (int)lo;
    const double v0 = one(k);
    if (key == lo) return (float)v0;
    const double f = (double)(key - lo);
    return (float)(v0 + f * (one(k + 1) - v0));
}

int TuningMap::registerPeriods(int oct) const {
    if (!degree) return oct - 4;
    return (int)std::lround((oct - 4) * 1200.0 / period);
}

double TuningMap::keyHarmonyCents(int key) const {
    const int rel = key - (degree ? K0 : 60 + tonic);
    const int p = floorDiv(rel, P);
    return p * period + keyCents[rel - p * P];
}

bool TuningMap::inputKey(int note, int& key) const {
    if (tuning && tuning->hasKbm && tuning->kbm.size > 0) {
        const KeyboardMap& m = tuning->kbm;
        if (note < m.firstKey || note > m.lastKey) return false;
        const int rel = note - m.middleKey;
        const int oct = floorDiv(rel, m.size);
        const int deg = m.map[rel - oct * m.size];
        if (deg < 0) return false;
        const int octDeg = m.octaveDegree > 0 ? m.octaveDegree : tuning->steps;
        const int base = degree ? K0 + P * floorDiv(m.middleKey - 60 - tonic, 12) : m.middleKey - floorMod(m.middleKey - tonic, 12);
        key = base + oct * octDeg + deg;
        return true;
    }
    key = note;
    return true;
}

}  // namespace pnb
