// Penombre — the preview shown by the interface must be what the tracks really play.
//   every factory scene, tracks 1..6 : the notes heard during a window = the preview computed at its start
//   the four patterns at their fastest settings : cost of a block, delay before a new preview
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

#include "../core/src/Engine.h"
#include "../core/src/Scenes.h"
#include "../core/src/presets/PresetApply.h"

using namespace pnb;

namespace {
constexpr double kSr = 8000.0;  // only the notes matter here
constexpr int kBlock = 64;
int failures = 0;

struct N { double start, pitch; bool used; };

void set(Engine& e, int i, float v) { e.setParamNorm(i, e.layout().toNorm(i, v)); }

/// Runs the engine until the beat passes `to`; collects the notes that started on track t.
void run(Engine& e, int t, double to, std::vector<N>* notes) {
    static float L[kBlock], R[kBlock], f[Engine::kUiFrameSize];
    double before = e.beatPosition();
    while (e.beatPosition() < to) {
        e.process(L, R, kBlock);
        const double now = e.beatPosition();
        if (notes) {
            e.uiFrame(t, f);
            for (int k = 0; k < Engine::kUiNotes; ++k) {
                const float* o = f + Engine::kUiNotesAt + 4 * k;
                if (o[2] <= 0.f) continue;
                const double st = now + o[0];
                if (st >= before - 1e-6 && st < now - 1e-9) notes->push_back({st, o[2], false});
            }
        }
        before = now;
    }
}

void scenes() {
    int total = 0, missing = 0, extra = 0;
    for (int s = 0; s < numScenes(); ++s) {
        const Scene& sc = scene(s);
        auto e = std::make_unique<Engine>();
        e->prepare(kSr, kBlock);
        e->applyPlainChanges(sceneChanges(*e, sc));
        for (int t = 0; t < kNumTracks; ++t) {
            set(*e, e->seqParam(t, SeqP::Mute), 0.f);
            set(*e, e->mixParam(t, MixP::Dest), 1.f);  // MIDI only: no voice to compute
        }
        set(*e, e->globalParam(GlobP::Quality), 0.f);
        set(*e, e->globalParam(GlobP::Tempo), 220.f);
        set(*e, e->globalParam(GlobP::Play), 1.f);
        int sceneBad = 0;
        for (int t = 0; t < kNumTracks; ++t) {
            // wait for a window to begin, take its preview, then listen to it
            e->setPreviewTrack(t);
            run(*e, t, e->beatPosition() + 1.0, nullptr);
            const double next = e->preview()[1] + e->preview()[2];
            run(*e, t, next + 1e-3, nullptr);
            const uint32_t s0 = e->previewSerial();
            std::vector<N> heard;
            const double from = next, to = next + e->preview()[2];
            run(*e, t, to, &heard);
            if (e->previewSerial() == s0) { std::printf("  no preview for %s T%d\n", sc.name.c_str(), t + 1); ++failures; continue; }
            // (a new one may have been started for the following window: it is not complete yet)
            const float* p = e->preview();
            if (std::fabs(p[1] - from) > 1e-3 || (int)p[0] != t) { std::printf("  wrong window %g %g\n", p[1], from); ++failures; continue; }
            int bad = 0, n = 0;
            for (int k = 0; k < (int)p[3]; ++k) {
                const double st = from + p[4 + 4 * k], pitch = p[4 + 4 * k + 2];
                if (st < from + 0.05 || st > to - 0.1) continue;  // edges: played by the neighbouring window
                ++n;
                bool found = false;
                for (auto& h : heard)
                    if (!h.used && std::fabs(h.start - st) < 0.03 && std::fabs(h.pitch - pitch) < 0.02) { h.used = found = true; break; }
                if (!found) ++bad;
            }
            int over = 0;
            for (auto& h : heard) if (!h.used && h.start > from + 0.08 && h.start < to - 0.13) ++over;
            total += n; missing += bad; extra += over;
            sceneBad += bad + over;
            if (bad + over) std::printf("  %-22s T%d algo %d: %d shown, %d not played, %d played but not shown\n", sc.name.c_str(), t + 1,
                                        (int)e->paramPlain(e->seqParam(t, SeqP::Algo)), n, bad, over);
        }
        (void)sceneBad;
    }
    const double ok = total ? 1.0 - (double)(missing + extra) / total : 0.0;
    std::printf("scenes: %d notes compared, %d not played, %d not shown: %.1f %% exact\n", total, missing, extra, 100.0 * ok);
    if (total < 300 || ok < 0.97) ++failures;
}

void cost() {
    // the heaviest settings: 1/32, six voices strummed over four octaves, eight repeats; a bass following it
    auto e = std::make_unique<Engine>();
    e->prepare(48000.0, 128);
    set(*e, e->globalParam(GlobP::Play), 0.f);
    for (int t : {0, 1}) set(*e, e->mixParam(t, MixP::Dest), 1.f);
    const auto sp = [&](int t, int k, float v) { set(*e, e->seqParam(t, k), v); };
    sp(0, SeqP::Algo, 0); sp(0, SeqP::Division, 5); sp(0, SeqP::Steps, 64); sp(0, SeqP::Pulses, 64); sp(0, SeqP::Voicing, 6);
    sp(0, SeqP::Range, 4); sp(0, SeqP::Style, 7); sp(0, SeqP::Repeats, 8); sp(0, SeqP::Melody, 1.f); sp(0, SeqP::PhraseLen, 16);
    sp(1, SeqP::Algo, 3); sp(1, SeqP::BSource, 0); sp(1, SeqP::BRhythm, 1); sp(1, SeqP::BStyle, 7); sp(1, SeqP::Division, 5);
    static float L[128], R[128];
    for (int i = 0; i < 400; ++i) e->process(L, R, 128);
    const auto time = [&](int blocks) {
        double worst = 1e9;
        for (int rep = 0; rep < 5; ++rep) {
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < blocks; ++i) e->process(L, R, 128);
            worst = std::min(worst, std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count() / blocks);
        }
        return worst;
    };
    e->setPreviewTrack(-1);
    const double base = time(200);
    e->setPreviewTrack(1);
    const uint32_t s0 = e->previewSerial();
    int blocks = 0;
    while (e->previewSerial() == s0 && blocks < 1000) { e->process(L, R, 128); ++blocks; }
    double with = 1e9;
    for (int rep = 0; rep < 8; ++rep) {
        sp(0, SeqP::Seed, (float)(rep + 1));  // starts a new one
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < blocks; ++i) e->process(L, R, 128);
        with = std::min(with, std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count() / blocks);
    }
    const double ms = blocks * 128 / 48.0;
    std::printf("cost: block of 128 samples %.0f us, %.0f us while a heavy preview is computed (+%.1f %% of real time); ready after %.0f ms\n",
                base, with, 100.0 * (with - base) / (128 / 0.048), ms);
    if (ms > 260.0 || with - base > 0.12 * 128 / 0.048) ++failures;
    // an ordinary pattern
    sp(0, SeqP::Division, 3); sp(0, SeqP::Steps, 16); sp(0, SeqP::Pulses, 7); sp(0, SeqP::Voicing, 1); sp(0, SeqP::Range, 1);
    sp(0, SeqP::Repeats, 0); sp(0, SeqP::Melody, 0.f); sp(0, SeqP::PhraseLen, 2);
    e->setPreviewTrack(0);
    for (int i = 0; i < 400; ++i) e->process(L, R, 128);
    const uint32_t s1 = e->previewSerial();
    sp(0, SeqP::Pulses, 9);
    blocks = 0;
    while (e->previewSerial() == s1 && blocks < 1000) { e->process(L, R, 128); ++blocks; }
    std::printf("an ordinary pattern: ready %.0f ms after the knob moves\n", blocks * 128 / 48.0);
    if (blocks * 128 / 48.0 > 40.0) ++failures;
}
}  // namespace

int main() {
    scenes();
    cost();
    std::printf(failures ? "FAILED (%d)\n" : "OK\n", failures);
    return failures ? 1 : 0;
}
