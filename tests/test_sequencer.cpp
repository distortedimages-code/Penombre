// Penombre — sequencer test: runs each algorithm, prints a text piano-roll and musical statistics,
// and renders a simple sine-pluck preview so the note output can be checked offline.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "../core/src/seq/Harmony.h"
#include "../core/src/seq/Sequencer.h"
#include "TestUtil.h"

using namespace pnb;

struct Provider : HarmonyProvider {
    int tonic = 9, scale = 1, style = 2, changes = 4, variation = 0, bpb = 4;
    double barsPerChord = 2.0;
    float mutation = 0.f;
    Progression prog;
    uint32_t cyc = 0xFFFFFFFF;
    void harmonyAt(double beat, HarmonyContext& out) override {
        const double chordLen = barsPerChord * bpb;
        const uint32_t c = (uint32_t)std::floor(beat / (chordLen * changes)) + 1000u * (uint32_t)style + 100000u * (uint32_t)changes;
        if (c != cyc) { buildProgression(style, changes, variation, scale, mutation, c % 1000u, 977u * variation + 1u, prog); cyc = c; }
        const long long abs = (long long)std::floor(beat / chordLen);
        const int idx = (int)(abs % prog.count);
        out.tonic = tonic; out.scaleId = scale; out.chord = prog.chords[idx];
        out.nextChord = prog.chords[(idx + 1) % prog.count]; out.chordIndex = idx; out.changes = prog.count;
        out.chordStartBeat = abs * chordLen; out.chordLengthBeats = chordLen;
        out.chordScaleSize = chordScale(scale, out.chord, out.chordScale);
    }
    int beatsPerBar() const override { return bpb; }
};

struct Note { double t; int note; float vel; double len; };

static std::vector<float> defaults(int track) {
    ParamLayout l;
    ParamBuilder b(l, "t.", "T", "S");
    addSequencerParams(b, track);
    std::vector<float> v;
    for (int i = 0; i < l.size(); ++i) v.push_back(l.def(i).def);
    return v;
}

static std::vector<Note> run(std::vector<std::vector<float>>& P, Provider& hp, int focus, double bars, double bpm) {
    const double sr = 48000.0;
    SeqTrack tracks[kNumTracks];
    SeqTrack* all[kNumTracks];
    for (int i = 0; i < kNumTracks; ++i) { tracks[i].setIndex(i); all[i] = &tracks[i]; }
    std::vector<Note> notes;
    std::map<int, std::pair<double, float>> on;
    const int block = 256;
    const double bps = bpm / 60.0 / sr;
    const double total = bars * hp.bpb;
    double beat = 0.0;
    SeqNoteEvent ev[600];
    while (beat < total) {
        const double b1 = beat + block * bps;
        for (int pass = 0; pass < 2; ++pass)
            for (int t = 0; t < kNumTracks; ++t) {
                const bool isBass = (int)P[t][SeqP::Algo] == 3;
                if ((pass == 0) == isBass) continue;
                int n = 0;
                tracks[t].process(beat, b1, 1.0 / bps, bpm, P[t].data(), hp, all, ev, n, 600);
                if (t != focus) continue;
                for (int k = 0; k < n; ++k) {
                    const double tb = beat + ev[k].offset * bps;
                    const int nn = (int)ev[k].note;
                    if (ev[k].on) on[nn] = {tb, ev[k].vel};
                    else if (on.count(nn)) { notes.push_back({on[nn].first, nn, on[nn].second, tb - on[nn].first}); on.erase(nn); }
                }
            }
        beat = b1;
    }
    std::sort(notes.begin(), notes.end(), [](const Note& a, const Note& b) { return a.t < b.t; });
    return notes;
}

static void report(const char* label, const std::vector<Note>& notes, Provider& hp, double bars) {
    int chordTones = 0, scaleTones = 0, lo = 127, hi = 0;
    float vmin = 1, vmax = 0;
    for (auto& n : notes) {
        HarmonyContext H; hp.harmonyAt(n.t + 1e-6, H);
        const int pc = ((n.note - H.tonic) % 12 + 12) % 12;
        if (H.chord.contains(pc)) ++chordTones;
        int sp[8]; int ns = scalePcs(H.scaleId, sp);
        for (int i = 0; i < ns; ++i) if (sp[i] == pc) ++scaleTones;
        lo = std::min(lo, n.note); hi = std::max(hi, n.note);
        vmin = std::min(vmin, n.vel); vmax = std::max(vmax, n.vel);
    }
    std::printf("\n=== %s: %zu notes over %.0f bars (%.1f/bar), range %d-%d, vel %.2f-%.2f, chord tones %.0f%%, in key %.0f%%\n",
                label, notes.size(), bars, notes.size() / bars, lo, hi, vmin, vmax,
                notes.empty() ? 0.0 : 100.0 * chordTones / notes.size(), notes.empty() ? 0.0 : 100.0 * scaleTones / notes.size());
    // text roll of the first 4 bars, 16th grid
    static const char* names[12] = {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};
    for (int bar = 0; bar < 4; ++bar) {
        HarmonyContext H; hp.harmonyAt(bar * hp.bpb + 1e-6, H);
        std::printf("bar %d [%s%s]: ", bar + 1, names[(H.tonic + H.chord.root) % 12], H.chord.iv[1] == 3 ? "m" : "");
        for (auto& n : notes)
            if (n.t >= bar * hp.bpb && n.t < (bar + 1) * hp.bpb)
                std::printf("%s%d@%.2f ", names[n.note % 12], n.note / 12 - 1, n.t - bar * hp.bpb);
        std::printf("\n");
    }
}

static void renderPreview(const std::string& path, const std::vector<Note>& notes, double bpm, double seconds) {
    const int sr = 48000;
    std::vector<float> L((size_t)(seconds * sr), 0.f), R = L;
    for (auto& n : notes) {
        const double t0 = n.t * 60.0 / bpm;
        const double dur = std::min(4.0, n.len * 60.0 / bpm + 0.6);
        const double f = 440.0 * std::pow(2.0, (n.note - 69) / 12.0);
        const size_t s0 = (size_t)(t0 * sr);
        for (size_t i = 0; i < (size_t)(dur * sr) && s0 + i < L.size(); ++i) {
            const double tt = i / (double)sr;
            const double env = std::exp(-tt * 3.0) * std::min(1.0, tt * 200.0);
            const double v = 0.12 * n.vel * env * (std::sin(2 * M_PI * f * tt) + 0.3 * std::sin(4 * M_PI * f * tt) * std::exp(-tt * 6));
            L[s0 + i] += (float)v; R[s0 + i] += (float)v;
        }
    }
    pnbtest::writeWav(path, L, R, sr);
}

int main() {
    Provider hp;
    const double bpm = 92.0;
    std::vector<std::vector<float>> P(kNumTracks);
    for (int t = 0; t < kNumTracks; ++t) P[t] = defaults(t);
    const char* styles[5] = {"Glass", "Part", "Frahm", "Reznor/Ross", "Libre"};
    for (int s = 0; s < 5; ++s) {
        hp.style = s;
        std::printf("Progression %-12s minor(A): ", styles[s]);
        for (int ch = 1; ch <= 8; ch += 3) {
            Progression pr; buildProgression(s, ch, 0, 1, 0.f, 0, 1, pr);
            std::printf(" [%d:", ch);
            for (int k = 0; k < pr.count; ++k) std::printf(" %s%s", noteName(9 + pr.chords[k].root), pr.chords[k].iv[1] == 3 ? "m" : "");
            std::printf("]");
        }
        std::printf("\n");
    }
    hp.style = 2;
    const double bars = 32;
    const char* algoNames[4] = {"Euclide", "Glass", "Frahm", "Basse"};
    // T1 Frahm, T2 Euclide (melody), T3 Glass, T4 Bass(follow T1)
    for (int t : {0, 1, 2, 3}) {
        auto notes = run(P, hp, t, bars, bpm);
        char label[64];
        std::snprintf(label, sizeof label, "T%d %s", t + 1, algoNames[(int)P[t][SeqP::Algo]]);
        report(label, notes, hp, bars);
        renderPreview("/home/user/Penombre/renders/seq_T" + std::to_string(t + 1) + ".wav", notes, bpm, bars * 4 * 60 / bpm);
    }
    // Glass processes on a Glass progression
    hp.style = 0;
    for (int proc = 0; proc < 5; ++proc) {
        P[2][SeqP::GProcess] = (float)proc;
        auto notes = run(P, hp, 2, 8, bpm);
        char label[64]; std::snprintf(label, sizeof label, "Glass process %d", proc);
        report(label, notes, hp, 8);
    }
    P[2][SeqP::GCross] = 1;
    report("Glass 3:2", run(P, hp, 2, 8, bpm), hp, 8);
    // Euclid T1 features: repeats + pace, tintinnabuli, strum
    P[1][SeqP::Steps] = 16; P[1][SeqP::Pulses] = 5; P[1][SeqP::Repeats] = 3; P[1][SeqP::Pace] = 0.6f; P[1][SeqP::Voicing] = 3; P[1][SeqP::Style] = 3;
    report("Euclide repeats+pace", run(P, hp, 1, 8, bpm), hp, 8);
    hp.style = 1;
    P[1][SeqP::Repeats] = 0; P[1][SeqP::Harm] = 6; P[1][SeqP::Voicing] = 2; P[1][SeqP::Style] = 0; P[1][SeqP::Phrase] = 2;
    report("Euclide tintinnabuli (Part)", run(P, hp, 1, 8, bpm), hp, 8);
    // Bass styles
    hp.style = 3;
    for (int st = 0; st < 8; ++st) {
        P[3][SeqP::BStyle] = (float)st;
        P[3][SeqP::BRhythm] = (st >= 3 && st <= 6) ? 0.f : 2.f;
        char label[64]; std::snprintf(label, sizeof label, "Bass style %d", st);
        report(label, run(P, hp, 3, 8, bpm), hp, 8);
    }
    P[3][SeqP::BStyle] = 0; P[3][SeqP::BRhythm] = 1;
    report("Bass from source onsets", run(P, hp, 3, 8, bpm), hp, 8);
    return 0;
}
