// Penombre — algorithmic sequencer tracks (see Sequencer.h).
#include "Sequencer.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "../dsp/Dsp.h"

namespace pnb {

namespace {

const char* kDivNames[] = {"1/1", "1/2", "1/4", "1/8", "1/16", "1/32", "1/4T", "1/8T", "1/16T", "1/8.", "1/16."};
const double kDivBeats[] = {4.0, 2.0, 1.0, 0.5, 0.25, 0.125, 2.0 / 3.0, 1.0 / 3.0, 1.0 / 6.0, 0.75, 0.375};
constexpr int kNumDiv = (int)(sizeof(kDivBeats) / sizeof(kDivBeats[0]));

inline uint32_t mix32(uint32_t h) {
    h ^= h >> 16; h *= 0x7FEB352Du; h ^= h >> 15; h *= 0x846CA68Bu; h ^= h >> 16;
    return h;
}

// Harmony stacks in scale steps for the T1 "Harmonie" parameter (index 6 = tintinnabuli, special).
const int kStacks[8][6] = {
    {0, 2, 4, 7, 9, 11},   // Tierces (triad + octave doublings)
    {0, 2, 4, 6, 7, 9},    // Septièmes
    {0, 2, 4, 6, 8, 11},   // Neuvièmes
    {0, 3, 6, 9, 12, 15},  // Quartes
    {0, 4, 7, 11, 14, 18}, // Quintes / octaves ouvertes
    {0, 1, 4, 7, 8, 11},   // Sus2
    {0, 0, 0, 0, 0, 0},    // Tintinnabuli (computed)
    {0, 1, 2, 3, 4, 5},    // Cluster
};

struct Figure { int len; int v[12]; bool scale; };
const Figure kFigures[] = {
    {4, {0, 1, 2, 3}, false},                    // Arpège
    {6, {0, 1, 2, 3, 2, 1}, false},              // Aller-retour
    {2, {0, 2}, false},                          // Oscillation
    {4, {0, 2, 1, 2}, false},                    // Alberti
    {8, {0, 2, 1, 3, 2, 4, 3, 5}, true},         // Tierces brisées (scale)
    {4, {0, 1, 2, 1}, true},                     // Ondulation (scale)
    {3, {0, 1, 2}, false},                       // Cellule 3
    {10, {0, 1, 2, 3, 4, 5, 4, 3, 2, 1}, false}, // Grande vague
};
constexpr int kNumFigures = (int)(sizeof(kFigures) / sizeof(kFigures[0]));

int styleIndex(int style, long long c, int N, float r) {
    if (N <= 1) return 0;
    const int m = (int)(c % N);
    switch (style) {
        case 1: return m;                                   // Montant
        case 2: return N - 1 - m;                           // Descendant
        case 3: { const int P = 2 * N - 2; const int k = (int)(c % P); return k < N ? k : P - k; }  // Aller-retour
        case 4: return (m % 2 == 0) ? m / 2 : N - 1 - m / 2;  // Convergent
        case 5: {                                           // Divergent
            const int mid = (N - 1) / 2; const int k = (m + 1) / 2;
            int idx = (m % 2) ? mid + k : mid - k;
            return std::clamp(idx, 0, N - 1);
        }
        case 6: return std::min(N - 1, (int)(r * (float)N)); // Aléatoire
        default: return m;
    }
}

// phrase contour 0..1 at position x in [0,1)
float phraseContour(int phrase, float x, int ord, float r) {
    switch (phrase) {
        case 1: return x;                                              // Montée
        case 2: return 1.f - x;                                        // Descente
        case 3: return std::sin(kPi * x);                              // Arche
        case 4: return 1.f - std::sin(kPi * x);                        // Vallée
        case 5: return 0.5f + 0.5f * std::sin(kTwoPi * x);             // Pendule
        case 6: return (ord % 2 ? 0.35f : 0.f) + 0.65f * x;           // Vague (ripple rising)
        case 7: return x < 0.6f ? 0.5f + 0.5f * (x / 0.6f) * 0.6f : 0.8f * (1.f - (x - 0.6f) / 0.4f);  // Cadence
        case 8: return (float)((ord % 3) + (ord / 3)) / 8.f;           // Marche (sequence 3 notes, step up)
        case 9: return r;                                              // Aléatoire
        default: return 0.f;
    }
}

}  // namespace

int numDivisions() { return kNumDiv; }
const char* divisionName(int i) { return kDivNames[std::clamp(i, 0, kNumDiv - 1)]; }
double divisionBeats(int i) { return kDivBeats[std::clamp(i, 0, kNumDiv - 1)]; }

// ------------------------------------------------------------------------------------------------
void addSequencerParams(ParamBuilder& b, int t) {
    std::vector<std::string> divs(kDivNames, kDivNames + kNumDiv);
    // Default "song": T1 Frahm felt piano, T2 Glass organ, T3 euclid marimba, T4 bass, T5 choir pad, T6 ondes melody
    static const int dAlgo[kNumTracks] = {2, 0, 1, 3, 0, 0};
    static const int dDiv[kNumTracks] = {3, 2, 3, 3, 0, 2};
    static const int dOct[kNumTracks] = {4, 4, 4, 2, 4, 5};
    static const float dVel[kNumTracks] = {0.62f, 0.62f, 0.5f, 0.7f, 0.55f, 0.7f};
    static const float dGate[kNumTracks] = {0.9f, 1.6f, 0.8f, 0.95f, 1.0f, 1.2f};
    static const int dSteps[kNumTracks] = {16, 8, 16, 16, 1, 8};
    static const int dPulses[kNumTracks] = {7, 3, 8, 4, 1, 3};
    static const int dVoicing[kNumTracks] = {1, 1, 1, 1, 4, 1};
    static const int dStyle[kNumTracks] = {1, 1, 1, 1, 0, 1};
    static const int dPhrase[kNumTracks] = {0, 3, 0, 0, 0, 3};
    static const float dMelody[kNumTracks] = {0.f, 0.3f, 0.f, 0.f, 0.f, 0.35f};

    b.setSection("Séquence");
    b.choice("algo", "Motif", {"Euclide (T1)", "Processus (Glass)", "Ostinato (Frahm)", "Basse"}, dAlgo[t]);
    b.toggle("mute", "Muet", t == 5);
    b.choice("follow", "Harmonie", {"Gamme", "Progression"}, 1);
    b.choice("div", "Division", divs, dDiv[t]);
    b.i("oct", "Octave", 1, 7, dOct[t]);
    b.f("vel", "Vélocité", 0.f, 1.f, dVel[t]);
    b.f("gate", "Durée", 0.05f, 4.f, dGate[t], 0.5f);
    b.f("swing", "Swing", 50.f, 75.f, 50.f, 1.f, "%");
    b.f("human", "Humain", 0.f, 1.f, 0.15f);
    b.f("prob", "Probabilité", 0.f, 1.f, 1.f);
    b.i("seed", "Graine", 0, 127, 7 + 11 * t);
    b.toggle("lock", "Verrou", true);

    b.setSection("Euclide");
    b.i("steps", "Pas", 1, 64, dSteps[t]);
    b.i("pulses", "Impulsions", 0, 64, dPulses[t]);
    b.i("rotate", "Rotation", 0, 63, 0);
    b.i("repeats", "Répétitions", 0, 8, 0);
    b.choice("rtime", "Temps répét.", {"1/1", "1/2", "1/3", "1/4", "1/6", "1/8"}, 1);
    b.f("pace", "Rebond", -1.f, 1.f, 0.f);
    b.i("voicing", "Voix", 1, 6, dVoicing[t]);
    b.choice("style", "Style", {"Accord", "Montant", "Descendant", "Aller-retour", "Convergent", "Divergent", "Aléatoire", "Arpégé"}, dStyle[t]);
    b.i("range", "Ambitus", 1, 4, 1, "oct");
    b.i("pitch", "Hauteur", -14, 14, 0);
    b.choice("harm", "Empilement", {"Tierces", "Septièmes", "Neuvièmes", "Quartes", "Quintes", "Sus2", "Tintinnabuli", "Cluster"}, t == 4 ? 2 : 0);
    b.choice("phrase", "Phrase", {"Aucune", "Montée", "Descente", "Arche", "Vallée", "Pendule", "Vague", "Cadence", "Marche", "Aléatoire"}, dPhrase[t]);
    b.i("phamt", "Amplitude", 0, 14, 4);
    b.i("phlen", "Long. phrase", 1, 16, 2);
    b.f("melody", "Mélodie", 0.f, 1.f, dMelody[t]);
    b.i("accent", "Accents", 0, 16, 0);

    b.setSection("Glass");
    b.choice("gfig", "Figure", {"Arpège", "Aller-retour", "Oscillation", "Alberti", "Tierces brisées", "Ondulation", "Cellule 3", "Grande vague"}, 0);
    b.choice("gproc", "Processus", {"Fixe", "Additif", "Soustractif", "Add.+Soustr.", "Expansion"}, 3);
    b.i("greps", "Répétitions", 1, 16, 4);
    b.choice("gcross", "Contre-voix", {"Aucune", "3 contre 2", "4 contre 3", "2 contre 3", "Octave"}, 0);
    b.choice("ginv", "Renversement", {"Auto (fluide)", "Fondamental", "1er", "2e"}, 0);
    b.f("gacc", "Accent cellule", 0.f, 1.f, 0.25f);

    b.setSection("Frahm");
    b.choice("fost", "Ostinato", {"Note répétée", "Balancement", "Arpège lent", "Cascade", "Pulsation", "Dyades"}, 1);
    b.f("fmel", "Mélodie", 0.f, 1.f, 0.55f);
    b.toggle("fbass", "Main gauche", true);
    b.i("fswell", "Houle", 2, 32, 8, "mes");
    b.f("fswdep", "Prof. houle", 0.f, 1.f, 0.6f);
    b.f("frub", "Rubato", 0.f, 1.f, 0.35f);
    b.f("fbreath", "Respiration", 0.f, 1.f, 0.25f);
    b.f("fdens", "Densité", 0.f, 1.f, 0.85f);
    b.f("fped", "Pédale", 0.f, 1.f, 0.6f);

    b.setSection("Basse");
    b.choice("bsrc", "Source", {"Piste 1", "Piste 2", "Piste 3", "Piste 4", "Piste 5", "Piste 6"}, 0);
    b.choice("bstyle", "Style basse", {"Fondamentale", "Pédale", "Suiveuse", "Pulsation", "Marche", "Octaves", "Glass", "Contrepoint"}, 0);
    b.choice("brhy", "Rythme", {"Propre", "Source", "Accords"}, 2);
    b.f("bdens", "Densité", 0.f, 1.f, 0.5f);
    b.toggle("bglide", "Liaison", true);
}

// ------------------------------------------------------------------------------------------------
SeqTrack::SeqTrack() {
    for (auto& p : pend_) p.state = 0;
    for (auto& o : log) o = Onset{-1.0, 0, 0.f};
}

float SeqTrack::rnd(uint32_t salt, uint64_t key) const {
    const uint32_t h = mix32(seedBase_ ^ mix32((uint32_t)key ^ (uint32_t)(key >> 32) * 0x9E3779B1u) ^ (salt * 0x85EBCA77u));
    return (float)(h >> 8) * (1.f / 16777216.f);
}

double SeqTrack::humanDelay(const float* P, double bpm, uint64_t key) const {
    const float h = P[SeqP::Human];
    if (h <= 0.f) return 0.0;
    // up to ~14 ms late, skewed towards small values
    const float r = rnd(901u, key);
    return (double)(h * r * r * 0.014f) * bpm / 60.0;
}

void SeqTrack::schedule(double onBeat, double lenBeats, float note, float vel) {
    if (note < (float)keyLo_ || note > (float)keyHi_) return;  // keys whose pitch lies in MIDI 0..127
    lenBeats = std::max(lenBeats, 1.0 / 64.0);
    if (tap_) {
        if (onBeat < tapTo_ && onBeat + lenBeats > tapFrom_ && tapN_ < tapCap_)
            tap_[tapN_++] = Tap{onBeat, lenBeats, note, std::clamp(vel, 0.02f, 1.f)};
        log[logCount % kLog] = Onset{onBeat, (int)note, vel};
        ++logCount;
        return;
    }
    for (auto& p : pend_) {
        if (p.state == 0) {
            p.on = onBeat; p.off = onBeat + lenBeats; p.note = note; p.vel = std::clamp(vel, 0.02f, 1.f); p.state = 1;
            log[logCount % kLog] = Onset{onBeat, (int)note, vel};
            ++logCount;
            return;
        }
    }
}

void SeqTrack::flush(SeqNoteEvent* out, int& nOut, int maxOut, int offset) {
    for (auto& p : pend_) {
        if (p.state == 2 && nOut < maxOut) out[nOut++] = SeqNoteEvent{offset, p.note, 0.f, false};
        p.state = 0;
    }
    synced_ = false;
}

void SeqTrack::process(double b0, double b1, double samplesPerBeat, double bpm, const float* P, HarmonyProvider& hp,
                       SeqTrack* const* all, SeqNoteEvent* out, int& nOut, int maxOut) {
    seedBase_ = mix32((uint32_t)P[SeqP::Seed] * 2654435761u + (uint32_t)index_ * 40503u + 17u);
    const double stepDur = divisionBeats((int)P[SeqP::Division]);
    const bool mute = P[SeqP::Mute] > 0.5f;

    if (!synced_ || std::fabs(stepDur - lastStepDur_) > 1e-9 || std::fabs(b0 - lastB1_) > 1e-6) {
        nextStep_ = (long long)std::ceil(b0 / stepDur - 1e-9);
        if (nextStep_ < 0) nextStep_ = 0;
        lastStepDur_ = stepDur;
        synced_ = true;
        havePrevT_ = seeded_;
        seeded_ = false;
        numVoicings_ = 0;
        for (int i = 0; i < kNumTracks; ++i) followRead_[i] = all[i] ? all[i]->logCount : 0;
    }
    lastB1_ = b1;

    const int algo = (int)P[SeqP::Algo];
    while ((double)nextStep_ * stepDur < b1) {
        const double t = (double)nextStep_ * stepDur;
        if (!mute) onStep(nextStep_, t, stepDur, bpm, P, hp, all);
        ++nextStep_;
    }
    if (!mute && algo == (int)SeqAlgo::Bass && (int)P[SeqP::BRhythm] == 1) genBassFromOnsets(b0, b1, bpm, P, hp, all);

    // ---- emit events in [b0, b1)
    const int first = nOut;
    for (auto& p : pend_) {
        if (p.state == 1 && p.on < b1) {
            const int off = std::max(0, (int)((p.on - b0) * samplesPerBeat));
            // retrigger: close any sounding note of the same pitch
            for (auto& q : pend_)
                if (&q != &p && q.state == 2 && q.note == p.note) {
                    if (nOut < maxOut) out[nOut++] = SeqNoteEvent{off, q.note, 0.f, false};
                    q.state = 0;
                }
            if (nOut < maxOut) out[nOut++] = SeqNoteEvent{off, p.note, p.vel, true};
            p.state = 2;
            uiLastNote_ = p.note;
            uiActivity_ = std::max(uiActivity_, p.vel);
        }
        if (p.state == 2 && p.off < b1) {
            const int off = std::max(0, (int)((p.off - b0) * samplesPerBeat));
            if (nOut < maxOut) out[nOut++] = SeqNoteEvent{off, p.note, 0.f, false};
            p.state = 0;
        }
    }
    // stable sort by offset (note-offs first at equal offsets, except an off that belongs to a note started
    // at the same offset — prevented by the minimum note length)
    std::stable_sort(out + first, out + nOut, [](const SeqNoteEvent& a, const SeqNoteEvent& c) {
        if (a.offset != c.offset) return a.offset < c.offset;
        return (!a.on) && c.on;
    });
}

void SeqTrack::onStep(long long n, double t, double stepDur, double bpm, const float* P, HarmonyProvider& hp,
                      SeqTrack* const* all) {
    stepBeat_ = t;
    HarmonyContext H;
    hp.harmonyAt(t + 1e-7, H);
    keyLo_ = H.keyLo();
    keyHi_ = H.keyHi();
    if ((int)P[SeqP::Follow] == 0) H.useKeyScale();  // stay on the key's scale: tonic chord, scale as chord-scale
    if (H.chordIndex != lastChordIdx_) { lastChordIdx_ = H.chordIndex; }

    switch ((SeqAlgo)(int)P[SeqP::Algo]) {
        case SeqAlgo::Euclid: genEuclid(n, t, stepDur, bpm, P, H); break;
        case SeqAlgo::Glass: genGlass(n, t, stepDur, bpm, P, H, hp); break;
        case SeqAlgo::Frahm: genFrahm(n, t, stepDur, bpm, P, H, hp); break;
        case SeqAlgo::Bass:
            if ((int)P[SeqP::BRhythm] != 1) genBassStep(n, t, stepDur, bpm, P, H, all);
            break;
        default: break;
    }
}

// ------------------------------------------------------------------------------------------------
// Euclide (T1-style)
void SeqTrack::genEuclid(long long n, double t, double stepDur, double bpm, const float* P, const HarmonyContext& H) {
    const int steps = std::max(1, (int)P[SeqP::Steps]);
    const int pulses = std::min((int)P[SeqP::Pulses], steps);
    const int rot = ((int)P[SeqP::Rotate]) % steps;
    const int j = (int)(n % steps);
    const long long cyc = n / steps;
    const bool lock = P[SeqP::Lock] > 0.5f;

    // UI: pattern bits
    uiCycleLen_ = steps;
    uiStep_ = j;
    uiPattern_ = 0;
    if (pulses > 0)
        for (int s = 0; s < std::min(steps, 64); ++s) {
            const int ss = (s - rot + steps) % steps;
            if ((ss * pulses) % steps < pulses) uiPattern_ |= (1ull << s);
        }
    if (pulses <= 0) return;
    const int jj = (j - rot + steps) % steps;
    if ((jj * pulses) % steps >= pulses) return;
    const int ord = (jj * pulses) / steps;
    const int phLen = std::max(1, (int)P[SeqP::PhraseLen]);
    const uint64_t key = lock ? (uint64_t)((cyc % phLen) * steps + j) : (uint64_t)n;

    if (rnd(1u, key) > P[SeqP::Prob]) return;

    // ---- base degree
    const bool follow = (int)P[SeqP::Follow] == 1;
    int d0 = (follow ? H.rootDegree() : 0) + (int)P[SeqP::Pitch];
    const int amp = (int)P[SeqP::PhraseAmt];
    const int phrase = (int)P[SeqP::Phrase];
    if (phrase > 0 && amp > 0) {
        const float x = (float)((cyc % phLen) * pulses + ord) / (float)(pulses * phLen);
        d0 += (int)std::lround(phraseContour(phrase, x, ord, rnd(2u, key)) * (float)amp);
    }
    // random melodic walk ("Mélodie")
    const float mel = P[SeqP::Melody];
    if (mel > 0.f) {
        if (ord == 0 && (lock ? (cyc % phLen) == 0 : false)) melodyWalk_ = 0;
        if (rnd(3u, key) < mel) {
            int stepv = rnd(4u, key) < 0.5f ? -1 : 1;
            if (rnd(5u, key) < 0.25f) stepv *= 2;
            melodyWalk_ += stepv;
            const int lim = std::max(2, amp + 2);
            if (melodyWalk_ > lim) melodyWalk_ = 2 * lim - melodyWalk_;
            if (melodyWalk_ < -lim) melodyWalk_ = -2 * lim - melodyWalk_;
        }
        d0 += melodyWalk_;
    }

    // ---- chord notes (voicing + harmony stack)
    const int octave = (int)P[SeqP::Octave];
    const int nv = std::clamp((int)P[SeqP::Voicing], 1, 6);
    const int harm = std::clamp((int)P[SeqP::Harm], 0, 7);
    const int PK = H.keysPerPeriod();
    int notes[6];
    if (harm == 6) {  // tintinnabuli: M-voice + successive chord tones above it
        notes[0] = H.degreeToMidi(d0, octave);
        int cur = notes[0];
        for (int v = 1; v < nv; ++v) {
            int best = cur + PK;
            for (int o = -1; o <= 1; ++o)
                for (int k = 0; k < H.chord.n; ++k) {
                    const int base = cur - floorMod(cur - H.tonicRef(), PK);
                    const int c = base + (H.chord.root + H.chord.iv[k]) % PK + PK * o;
                    if (c > cur && c < best) best = c;
                }
            notes[v] = cur = best;
        }
    } else {
        for (int v = 0; v < nv; ++v) notes[v] = H.degreeToMidi(d0 + kStacks[harm][v], octave);
    }
    // pool across the range (octaves)
    const int range = std::clamp((int)P[SeqP::Range], 1, 4);
    int pool[24];
    int N = 0;
    for (int o = 0; o < range; ++o)
        for (int v = 0; v < nv; ++v) pool[N++] = notes[v] + PK * o;
    std::sort(pool, pool + N);

    // ---- velocity / accent
    float vel = P[SeqP::Velocity];
    const int acc = (int)P[SeqP::Accent];
    if (acc > 0) vel = ((ord * acc) % std::max(1, pulses) < acc) ? std::min(1.f, vel + 0.22f) : vel * 0.82f;
    vel += P[SeqP::Human] * 0.12f * (rnd(6u, key) - 0.5f);

    // ---- repeats (bouncing ball)
    static const double kRT[6] = {1.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125};
    const int R = (int)P[SeqP::Repeats];
    const double dt0 = stepDur * kRT[std::clamp((int)P[SeqP::RTime], 0, 5)];
    const double ratio = 1.0 - 0.5 * (double)P[SeqP::Pace];
    const int style = (int)P[SeqP::Style];
    const double gate = P[SeqP::Gate];
    double swingOff = 0.0;
    if (n & 1) swingOff = ((double)P[SeqP::Swing] / 100.0 - 0.5) * 2.0 * stepDur;

    double tk = t + swingOff + humanDelay(P, bpm, key);
    double interval = dt0;
    for (int k = 0; k <= R; ++k) {
        const long long counter = ((lock ? (long long)((cyc % phLen) * pulses) : cyc * pulses) + ord) * (R + 1) + k;
        const float vk = vel * (float)std::pow(P[SeqP::Pace] > 0.f ? 0.86 : 0.93, k);
        const double len = gate * (R > 0 ? std::min(stepDur, interval) : stepDur);
        if (style == 0) {  // Accord
            const int shift = PK * (int)(counter % range);
            for (int v = 0; v < nv; ++v) schedule(tk, len, (float)(notes[v] + shift), vk * (v == 0 ? 1.f : 0.9f));
        } else if (style == 7) {  // Arpégé (strum)
            for (int v = 0; v < N; ++v) schedule(tk + stepDur * 0.045 * v, len, (float)pool[v], vk * (1.f - 0.04f * v));
        } else {
            const int idx = styleIndex(style, counter, N, rnd(7u, (uint64_t)counter * 31u + key));
            schedule(tk, len, (float)pool[idx], vk);
        }
        tk += interval;
        interval *= ratio;
        if (interval < 1.0 / 128.0) interval = 1.0 / 128.0;
    }
}

// ------------------------------------------------------------------------------------------------
void SeqTrack::voiceLeadChord(const HarmonyContext& H, int octave, int inversionMode, int* T, int m) {
    auto build = [&](int shift, int* out) { for (int i = 0; i < m; ++i) out[i] = H.chordToneMidi(i + shift, octave); };
    if (inversionMode >= 1) {
        build(inversionMode - 1, T);
    } else {
        int bestShift = 0;
        float bestCost = 1e9f;
        int tmp[12];
        const int center = H.registerBaseKey(octave) + H.fifthKeys();  // stay around the octave's G
        for (int s = -3; s <= 3; ++s) {
            build(s, tmp);
            float cost = 0.f;
            if (havePrevT_) for (int i = 0; i < 3; ++i) cost += (float)std::abs(tmp[i] - prevT_[i]);
            cost += 0.35f * (float)std::abs(tmp[1] - center);
            if (cost < bestCost) { bestCost = cost; bestShift = s; }
        }
        build(bestShift, T);
    }
    bool same = havePrevT_;
    for (int i = 0; i < std::min(m, 8); ++i) { same = same && prevT_[i] == T[i]; prevT_[i] = T[i]; }
    havePrevT_ = true;
    if (same && numVoicings_ > 0) return;
    Voicing& v = voicings_[numVoicings_++ % kVoicings];
    v.beat = stepBeat_;
    std::copy(prevT_, prevT_ + 8, v.T);
}

void SeqTrack::seedVoicing(const SeqTrack& live, double beat) {
    for (int k = live.numVoicings_ - 1; k >= 0 && k >= live.numVoicings_ - kVoicings; --k) {
        const Voicing& v = live.voicings_[k % kVoicings];
        if (v.beat > beat + 1e-6) continue;
        std::copy(v.T, v.T + 8, prevT_);
        seeded_ = true;
        return;
    }
}

// Glass
void SeqTrack::genGlass(long long n, double t, double stepDur, double bpm, const float* P, const HarmonyContext& H,
                        HarmonyProvider& hp) {
    (void)hp;
    const Figure& F = kFigures[std::clamp((int)P[SeqP::GFigure], 0, kNumFigures - 1)];
    const int proc = (int)P[SeqP::GProcess];
    const int R = std::max(1, (int)P[SeqP::GRepeats]);
    const bool lock = P[SeqP::Lock] > 0.5f;
    const int octave = (int)P[SeqP::Octave];

    // stages
    int stageLen[24], stageMul[24], ns = 0;
    const int L = F.len;
    switch (proc) {
        case 1: for (int s = 1; s <= L; ++s) { stageLen[ns] = s; stageMul[ns++] = 1; } break;
        case 2: for (int s = L; s >= 1; --s) { stageLen[ns] = s; stageMul[ns++] = 1; } break;
        case 3:
            for (int s = 1; s <= L; ++s) { stageLen[ns] = s; stageMul[ns++] = 1; }
            for (int s = L - 1; s >= 2; --s) { stageLen[ns] = s; stageMul[ns++] = 1; }
            break;
        case 4: { const int mul[4] = {1, 2, 3, 2}; for (int k = 0; k < 4; ++k) { stageLen[ns] = L * mul[k]; stageMul[ns++] = mul[k]; } } break;
        default: stageLen[ns] = L; stageMul[ns++] = 1; break;
    }
    long long total = 0;
    for (int s = 0; s < ns; ++s) total += (long long)stageLen[s] * R;

    // chord tones in register, smoothly voice-led when the chord changes
    const int PK = H.keysPerPeriod();
    int T[8];
    const int inv = (int)P[SeqP::GInversion];
    voiceLeadChord(H, octave, inv, T, 8);
    // keep the same voicing during a chord: recompute only when chord changes is implicit (voice-leading cost
    // keeps it stable).

    const float accAmt = P[SeqP::GAccent];
    auto figureNote = [&](long long counter, int octShift, bool& cellStart) -> int {
        long long pos = counter % std::max<long long>(1, total);
        int s = 0;
        while (s < ns && pos >= (long long)stageLen[s] * R) { pos -= (long long)stageLen[s] * R; ++s; }
        if (s >= ns) s = ns - 1;
        const int inStage = (int)(pos % stageLen[s]);
        cellStart = inStage == 0;
        const int fi = (proc == 4) ? (inStage / stageMul[s]) % L : inStage % L;
        const int v = F.v[fi];
        if (F.scale) {
            const int shift = (inv == 0) ? 0 : 2 * (inv - 1);
            const int baseDeg = H.rootDegree() + shift;
            int note = H.degreeToMidi(baseDeg + v, octave);
            // keep the scale figure near the voiced chord
            while (note < T[0] - H.semis(2)) note += PK;
            while (note > T[0] + H.semis(14)) note -= PK;
            return note + PK * octShift;
        }
        return T[v % 8] + PK * octShift;
    };

    const uint64_t key = (uint64_t)n;
    const long long counter = lock ? n % std::max<long long>(1, total * 64) : n;
    bool cellStart = false;
    const int note = figureNote(counter, 0, cellStart);
    uiStep_ = (int)(counter % std::max<long long>(1, total));
    uiCycleLen_ = (int)std::min<long long>(total, 4096);
    uiPattern_ = 0;

    float vel = P[SeqP::Velocity] * (cellStart ? 1.f + 0.35f * accAmt : 1.f - 0.15f * accAmt);
    vel += P[SeqP::Human] * 0.08f * (rnd(11u, key) - 0.5f);
    const double len = P[SeqP::Gate] * stepDur;
    double swingOff = (n & 1) ? ((double)P[SeqP::Swing] / 100.0 - 0.5) * 2.0 * stepDur : 0.0;
    if (rnd(12u, key) <= P[SeqP::Prob]) schedule(t + swingOff + humanDelay(P, bpm, key), len, (float)note, vel);

    // cross-rhythm voice
    const int cross = (int)P[SeqP::GCross];
    if (cross > 0) {
        static const int A[5] = {1, 2, 3, 3, 1};
        static const int B[5] = {1, 3, 4, 2, 1};
        const int a = A[cross], bcount = B[cross];
        if (n % a == 0) {
            const double span = a * stepDur;
            for (int k = 0; k < bcount; ++k) {
                const long long c2 = (counter / a) * bcount + k;
                bool cs = false;
                const int nt = figureNote(c2 + (cross == 4 ? 0 : 1), -1, cs);
                const double tt = t + span * k / bcount;
                schedule(tt + humanDelay(P, bpm, key + 7 * k), P[SeqP::Gate] * span / bcount, (float)nt,
                         vel * (cs ? 0.85f : 0.75f));
            }
        }
    }
}

// ------------------------------------------------------------------------------------------------
// Frahm
void SeqTrack::genFrahm(long long n, double t, double stepDur, double bpm, const float* P, const HarmonyContext& H,
                        HarmonyProvider& hp) {
    (void)bpm;
    const int bpb = hp.beatsPerBar();
    const int octave = (int)P[SeqP::Octave];
    const bool lock = P[SeqP::Lock] > 0.5f;
    const long long phraseSteps = std::max(2LL, (long long)std::llround(2.0 * bpb / stepDur));
    const long long posInPhrase = n % phraseSteps;
    const long long phraseIdx = n / phraseSteps;
    const uint64_t pkey = lock ? (uint64_t)(phraseIdx % 4) : (uint64_t)phraseIdx;
    const uint64_t key = lock ? (uint64_t)(posInPhrase + phraseSteps * (phraseIdx % 4)) : (uint64_t)n;
    uiStep_ = (int)posInPhrase;
    uiCycleLen_ = (int)phraseSteps;
    uiPattern_ = 0;

    // slow dynamic swell
    const double swellBeats = std::max(2.0, (double)P[SeqP::FSwell] * bpb);
    const float sw = 0.5f - 0.5f * (float)std::cos(kTwoPi * std::fmod(t, swellBeats) / swellBeats);
    const float depth = P[SeqP::FSwellDepth];
    const float dyn = (1.f - depth) + depth * (0.35f + 0.65f * sw);
    const float baseVel = P[SeqP::Velocity];

    // rubato: ritardando towards the end of each phrase + small jitter (delays only)
    const float rub = P[SeqP::FRubato];
    const float x = (float)posInPhrase / (float)phraseSteps;
    const float rit = std::max(0.f, (x - 0.7f) / 0.3f);
    const double rubDelay = (double)rub * stepDur * (0.03 + 0.22 * rit * rit + 0.07 * rnd(21u, key));

    const double chordEnd = H.chordStartBeat + H.chordLengthBeats;
    const double remain = std::max(stepDur, chordEnd - t);
    const float ped = P[SeqP::FPedal];

    int T[8];
    voiceLeadChord(H, octave, 0, T, 8);

    // ---- left hand pedal bass
    const bool chordStart = std::fabs(t - H.chordStartBeat) < 1e-6;
    const bool barStart = std::fabs(std::fmod(t, (double)bpb)) < 1e-6;
    const int PK = H.keysPerPeriod();
    if (P[SeqP::FBass] > 0.5f && (chordStart || barStart)) {
        const int bass = H.pcKey(H.chord.bass, H.registerBaseKey(octave - 2));  // two octaves below the ostinato register
        const float v = baseVel * dyn * (chordStart ? 0.85f : 0.6f);
        const double len = chordStart ? H.chordLengthBeats : std::min((double)bpb, chordEnd - t);
        schedule(t, len, (float)bass, v);
        if (chordStart && P[SeqP::FDensity] > 0.5f && sw > 0.5f) schedule(t + 0.01, len, (float)(bass + PK), v * 0.7f);
    }

    // ---- breathing rests at the end of some phrases
    const bool breath = rnd(31u, pkey) < P[SeqP::FBreath] && x >= 0.75f;

    // ---- ostinato
    if (!breath) {
        float dens = P[SeqP::FDensity] * (0.65f + 0.35f * sw);
        const bool beat = std::fabs(std::fmod(t, 1.0)) < 1e-6;
        bool play = (posInPhrase == 0) || rnd(32u, key) < dens;
        if (play && rnd(33u, key) <= P[SeqP::Prob]) {
            const int ost = (int)P[SeqP::FOstinato];
            // rocking pair: two chord tones a third to a fifth apart (chosen per chord, stable)
            int pa = 1, pb = 2;
            {
                int cand[12][2], nc = 0;
                for (int i = 0; i < 4; ++i)
                    for (int k2 = i + 1; k2 < 5; ++k2) {
                        const double iv = H.intervalCents(T[i], T[k2]);  // a third to a fifth
                        if (iv >= 250.0 && iv <= 750.0 && nc < 12) { cand[nc][0] = i; cand[nc][1] = k2; ++nc; }
                    }
                if (nc > 0) {
                    const int sel = (int)(rnd(34u, (uint64_t)H.chordIndex + 1000u * pkey) * (float)nc) % nc;
                    pa = cand[sel][0]; pb = cand[sel][1];
                }
            }
            int nn[3] = {-1, -1, -1};
            switch (ost) {
                case 0: nn[0] = T[2]; if (n % 4 == 0) nn[1] = T[3]; break;           // repeated note (+ upper on 1)
                case 1: nn[0] = (n & 1) ? T[pa] : T[pb]; break;                       // rocking
                case 2: nn[0] = T[(int)(n % 4)]; break;                                // slow arpeggio
                case 3: nn[0] = T[3 - (int)(n % 4)] + 0; break;                        // cascade
                case 4: if (beat) { nn[0] = T[0]; nn[1] = T[1]; nn[2] = T[2]; } break; // soft chord pulse
                case 5: if (n & 1) { nn[0] = T[1]; nn[1] = T[3]; } else { nn[0] = T[0]; nn[1] = T[2]; } break;  // dyads
                default: nn[0] = T[2]; break;
            }
            float v = baseVel * dyn * (beat ? 1.f : 0.84f);
            v += P[SeqP::Human] * 0.1f * (rnd(35u, key) - 0.5f);
            const double len = (1.0 - ped * ped) * (0.9 * stepDur) + ped * ped * remain;
            for (int k = 0; k < 3; ++k)
                if (nn[k] >= 0) schedule(t + rubDelay + 0.004 * k, len, (float)nn[k], v * (k == 0 ? 1.f : 0.85f));
        }
    }

    // ---- singing upper motif (memorised per phrase, varied on repetition)
    if (rnd(41u, pkey) < P[SeqP::FMelody]) {
        static const float rhythms[5][6] = {
            {0.f, 0.25f, 0.375f, 0.5f, -1.f, -1.f},
            {0.f, 0.1875f, 0.25f, 0.5f, 0.75f, -1.f},
            {0.125f, 0.25f, 0.5f, -1.f, -1.f, -1.f},
            {0.f, 0.375f, 0.5f, 0.625f, -1.f, -1.f},
            {0.f, 0.5f, -1.f, -1.f, -1.f, -1.f},
        };
        const uint64_t mkey = (uint64_t)H.chordIndex * 131u + (uint64_t)((phraseIdx % 2) * 7);
        const int rsel = (int)(rnd(42u, mkey) * 5.f) % 5;
        const float* rh = rhythms[rsel];
        int count = 0;
        while (count < 6 && rh[count] >= 0.f) ++count;
        for (int k = 0; k < count; ++k) {
            const long long onStep = (long long)std::llround(rh[k] * (float)phraseSteps);
            if (onStep != posInPhrase) continue;
            // pitch walk from a chord tone (3rd or 5th) one octave above the ostinato
            int deg = H.rootDegree() + (rnd(43u, mkey) < 0.5f ? 2 : 4) + H.chordScaleSize;
            static const int walk[6] = {-1, -1, 1, -2, 2, 0};
            for (int s = 0; s < k; ++s) deg += walk[(int)(rnd(44u, mkey * 17u + (uint64_t)s) * 6.f) % 6];
            // variation on repetition: one note may change
            if (rnd(45u, pkey * 3u + (uint64_t)k) < 0.18f) deg += rnd(46u, pkey + (uint64_t)k) < 0.5f ? -1 : 1;
            int note = H.degreeToMidi(deg, octave);
            const bool last = (k == count - 1);
            const bool suspension = (k == 0) && rnd(47u, mkey) < 0.3f;
            if (suspension) note = H.degreeToMidi(deg + 1, octave);
            // keep the singing voice in a comfortable upper register
            const int loM = H.registerBaseKey(octave) + H.semis(7);
            const int hiM = std::max(loM + H.semis(17), loM + PK);
            while (note < loM) note += PK;
            while (note > hiM) note -= PK;
            if (last) note = H.nearestChordTone(note);
            const double nextOn = (k + 1 < count) ? rh[k + 1] * (double)phraseSteps * stepDur : phraseSteps * stepDur * 0.95;
            const double len = std::max(stepDur, nextOn - rh[k] * phraseSteps * stepDur) * (1.0 + 0.4 * ped);
            const float v = std::min(1.f, baseVel * (0.8f + 0.25f * sw) + 0.12f);
            schedule(t + rubDelay * 0.4, len, (float)note, v);
        }
    }
}

// ------------------------------------------------------------------------------------------------
// Bass follower
int SeqTrack::bassPitch(int style, double t, double stepDur, const float* P, const HarmonyContext& H, SeqTrack* src,
                        int srcLowNote, bool onBeat) {
    const int octave = (int)P[SeqP::Octave];
    const int PK = H.keysPerPeriod();
    const int base = H.registerBaseKey(octave);
    const int rootOff = H.chord.slash ? H.chord.bass : H.chord.root;
    const int root = H.pcKey(rootOff, base);
    const int fifth = H.pcKey(rootOff + H.fifthKeys(), base);
    const long long stepInChord = (long long)std::llround((t - H.chordStartBeat) / stepDur);
    const uint64_t key = (uint64_t)std::llround(t * 96.0);
    const int below = H.semis(3);
    auto fold = [&](int nnote) { while (nnote < base - below) nnote += PK; while (nnote > base + PK) nnote -= PK; return nnote; };
    switch (style) {
        case 0: return root;                                         // Fondamentale
        case 1: return H.pcKey(0, base);                             // Pédale
        case 2: {                                                    // Suiveuse
            if (srcLowNote < 0) return root;
            if (onBeat && !H.chord.contains(floorMod(srcLowNote - H.tonicRef(), PK))) return root;
            return base + floorMod(srcLowNote - base, PK);
        }
        case 3: {                                                    // Pulsation
            if (onBeat) return root;
            const float r = rnd(51u, key);
            if (r < 0.12f) return fold(fifth);
            if (r < 0.2f) return root + PK;
            return root;
        }
        case 4: {                                                    // Marche (walking)
            const double toNext = (H.chordStartBeat + H.chordLengthBeats) - t;
            if (stepInChord == 0) return root;
            if (toNext <= stepDur + 1e-6) {
                const int nextRoot = fold(H.pcKey(H.nextChord.root, base));
                return H.snapToScale(nextRoot + (rnd(52u, key) < 0.5f ? H.semis(2) : H.semis(-1)));
            }
            static const int walkIdx[4] = {0, 1, 2, 1};
            const int k = walkIdx[stepInChord % 4];
            return fold(H.pcKey(H.chord.root + H.chord.iv[k % H.chord.n], base));
        }
        case 5: return (stepInChord % 2 == 0) ? root : root + PK;    // Octaves
        case 6: {                                                    // Glass broken octave/fifth
            const int pat[4] = {0, H.fifthKeys(), PK, H.fifthKeys()};
            return root + pat[stepInChord % 4];
        }
        case 7: {                                                    // Contrepoint (contrary motion)
            int dir = 0;
            if (src && src->logCount >= 2) {
                const Onset& a = src->log[(src->logCount - 1) % kLog];
                const Onset& b = src->log[(src->logCount - 2) % kLog];
                dir = (a.note > b.note) ? 1 : (a.note < b.note ? -1 : 0);
            }
            int prev = lastBassNote_ >= 0 ? lastBassNote_ : root;
            if (dir == 0) return fold(prev);
            // next chord tone in the opposite direction
            int best = root;
            int bestD = 1 << 30;
            for (int o = -1; o <= 1; ++o)
                for (int k = 0; k < H.chord.n; ++k) {
                    const int c = H.pcKey(H.chord.root + H.chord.iv[k], base) + PK * o;
                    const int d = (c - prev) * (-dir);
                    if (d > 0 && d < bestD) { bestD = d; best = c; }
                }
            return fold(best);
        }
        default: return root;
    }
}

void SeqTrack::genBassStep(long long n, double t, double stepDur, double bpm, const float* P, const HarmonyContext& H,
                           SeqTrack* const* all) {
    const int srcIdx = std::clamp((int)P[SeqP::BSource], 0, kNumTracks - 1);
    SeqTrack* src = (srcIdx != index_) ? all[srcIdx] : nullptr;
    const int rhythm = (int)P[SeqP::BRhythm];
    const int style = (int)P[SeqP::BStyle];
    const bool chordStart = std::fabs(t - H.chordStartBeat) < 1e-6 || (t > H.chordStartBeat && t - stepDur < H.chordStartBeat - 1e-9);
    const bool onBeat = std::fabs(std::fmod(t, 1.0)) < 1e-6;
    const uint64_t key = P[SeqP::Lock] > 0.5f ? (uint64_t)(n % 64) : (uint64_t)n;
    bool play = false;
    double len;
    if (rhythm == 2) {
        play = chordStart;
        // pulse-like styles keep moving even in "Accords" rhythm
        if (style == 3 || style == 4 || style == 5 || style == 6) play = true;
        len = (style <= 2) ? H.chordLengthBeats : stepDur;
    } else {
        const float d = P[SeqP::BDensity];
        play = chordStart || rnd(61u, key) < (onBeat ? std::min(1.f, d * 1.5f) : d * 0.6f);
        len = stepDur;
    }
    if (!play || rnd(62u, key) > P[SeqP::Prob]) return;
    // lowest recent source note
    int low = -1;
    if (src) {
        for (int k = 0; k < kLog && (uint64_t)k < src->logCount; ++k) {
            const Onset& o = src->log[(src->logCount - 1 - k) % kLog];
            if (o.beat < t - 4.0) break;
            if (o.beat <= t + stepDur && (low < 0 || o.note < low)) low = o.note;
        }
    }
    const int note = bassPitch(style, t, stepDur, P, H, src, low, onBeat);
    const bool glide = P[SeqP::BGlide] > 0.5f;
    const double L = glide ? std::max(len, stepDur) * 1.02 : len * std::min(1.0, (double)P[SeqP::Gate]);
    float vel = P[SeqP::Velocity] * (onBeat ? 1.f : 0.82f) * (chordStart ? 1.08f : 1.f);
    vel += P[SeqP::Human] * 0.08f * (rnd(63u, key) - 0.5f);
    const double sw = (n & 1) ? ((double)P[SeqP::Swing] / 100.0 - 0.5) * 2.0 * stepDur : 0.0;
    schedule(t + sw + humanDelay(P, bpm, key), L, (float)note, vel);
    lastBassNote_ = note;
    uiStep_ = (int)(n % 16);
    uiCycleLen_ = 16;
}

void SeqTrack::genBassFromOnsets(double b0, double b1, double bpm, const float* P, HarmonyProvider& hp,
                                 SeqTrack* const* all) {
    (void)b0; (void)b1;
    const int srcIdx = std::clamp((int)P[SeqP::BSource], 0, kNumTracks - 1);
    if (srcIdx == index_ || !all[srcIdx]) return;
    SeqTrack* src = all[srcIdx];
    uint64_t& rd = followRead_[srcIdx];
    if (src->logCount - rd > (uint64_t)kLog) rd = src->logCount - kLog;
    const double stepDur = divisionBeats((int)P[SeqP::Division]);
    while (rd < src->logCount) {
        // group simultaneous onsets, keep the lowest
        const Onset first = src->log[rd % kLog];
        int low = first.note;
        uint64_t k = rd + 1;
        while (k < src->logCount && std::fabs(src->log[k % kLog].beat - first.beat) < 0.02) {
            low = std::min(low, src->log[k % kLog].note);
            ++k;
        }
        rd = k;
        if (first.beat < lastBassOnset_ + stepDur * 0.9) continue;  // density limit
        const uint64_t key = (uint64_t)std::llround(first.beat * 96.0);
        if (rnd(64u, key) > std::max(0.15f, P[SeqP::BDensity]) * 1.2f) continue;
        HarmonyContext H;
        hp.harmonyAt(first.beat + 1e-7, H);
        keyLo_ = H.keyLo();
        keyHi_ = H.keyHi();
        const bool onBeat = std::fabs(std::fmod(first.beat, 1.0)) < 0.02;
        const int note = bassPitch((int)P[SeqP::BStyle], first.beat, stepDur, P, H, src, low, onBeat);
        const bool glide = P[SeqP::BGlide] > 0.5f;
        const double len = glide ? stepDur * 1.5 : stepDur * std::min(1.0, (double)P[SeqP::Gate]);
        schedule(first.beat + humanDelay(P, bpm, key), len, (float)note, P[SeqP::Velocity] * (onBeat ? 1.f : 0.85f));
        lastBassNote_ = note;
        lastBassOnset_ = first.beat;
    }
}

}  // namespace pnb
