// Penombre — offline renderer: plays the generative song through the full engine and writes a WAV.
//   penombre_render out.wav [seconds] [key=value ...]
//   scene=<n> loads a factory scene (1-based) before the other keys (with the engine presets it names).
//   preset=<track>:<engine id>:<n> applies factory preset n (0-based) of an engine on a track (1-based).
//   irdir=<dir> reads the impulse responses from <dir> (default: assets/ir of the source tree; irdir=none: no IR).
//   keys are parameter ids (e.g. g.style=0 g.tonic=2 t1.algo=1 t2.mix.engine=3) with PLAIN values,
//   e.g. fx.space.ir=8 (Espace room, 0-based) t1.mix.body=1 (Corps: 0 = none) t1.mix.bodymix=70.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "Engine.h"
#include "IrFiles.h"
#include "Scenes.h"
#include "presets/PresetApply.h"
#include "../tests/TestUtil.h"

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: %s out.wav [seconds] [param=value ...] [--list]\n", argv[0]);
        return 1;
    }
    pnb::Engine engine;
    const pnb::ParamLayout& L = engine.layout();
    if (!std::strcmp(argv[1], "--list")) {
        for (int i = 0; i < L.size(); ++i) {
            const auto& d = L.def(i);
            std::printf("%4d %-26s %-14s [%s/%s] %g..%g def %g\n", i, d.id.c_str(), d.name.c_str(), d.page.c_str(),
                        d.section.c_str(), d.min, d.max, d.def);
        }
        std::printf("%d parameters\n", L.size());
        return 0;
    }
    const std::string out = argv[1];
    const double seconds = argc > 2 ? std::atof(argv[2]) : 60.0;
    const int sr = 48000;
    const int block = 256;
    std::string irdir = pnbtools::defaultImpulseDir();
    for (int a = 3; a < argc; ++a)
        if (!std::strncmp(argv[a], "irdir=", 6)) irdir = argv[a] + 6;
    if (!irdir.empty() && irdir != "none")
        std::printf("impulse responses: %d / %d loaded from %s\n", pnbtools::loadImpulses(engine, irdir), pnb::kNumImpulses,
                    irdir.c_str());
    engine.prepare(sr, block);
    auto setPlain = [&](const std::string& id, float v) {
        const int i = engine.paramIndex(id);
        if (i < 0) { std::printf("unknown param %s\n", id.c_str()); return; }
        engine.setParamNorm(i, L.toNorm(i, v));
    };
    for (int a = 3; a < argc; ++a) {
        const char* eq = std::strchr(argv[a], '=');
        if (!eq || !std::strncmp(argv[a], "irdir=", 6)) continue;
        if (!std::strncmp(argv[a], "scene=", 6)) {  // scene=<n> (1-based) applies a factory scene first
            const pnb::Scene& sc = pnb::scene(std::atoi(eq + 1) - 1);
            std::printf("scene: %s\n", sc.name.c_str());
            engine.applyPlainChanges(pnb::sceneChanges(engine, sc));
            for (const auto& m : sc.mods) engine.assignMod(m.lfo, engine.paramIndex(m.paramId), m.amount);
            continue;
        }
        if (!std::strncmp(argv[a], "preset=", 7)) {  // preset=<track>:<engine id>:<n>
            char eng[64] = {0};
            int t = 0, k = 0;
            if (std::sscanf(eq + 1, "%d:%63[^:]:%d", &t, eng, &k) == 3) {
                const int e = pnb::engineIndexOf(eng);
                if (e < 0 || !engine.applyPreset(t - 1, e, k)) std::printf("no preset %d of engine %s\n", k, eng);
                else std::printf("preset: T%d %s %s\n", t, eng, pnb::presetOf(e, k)->name);
            }
            continue;
        }
        if (!std::strncmp(argv[a], "mod", 3)) {  // mod<lfo>:<paramId>=amount
            const char* colon = std::strchr(argv[a], ':');
            if (!colon) continue;
            const int lfo = std::atoi(argv[a] + 3) - 1;
            const std::string id(colon + 1, eq);
            engine.assignMod(lfo, engine.paramIndex(id), (float)std::atof(eq + 1));
            continue;
        }
        setPlain(std::string((const char*)argv[a], eq), (float)std::atof(eq + 1));
    }
    setPlain("g.play", 1.f);
    engine.finishImpulseBuilds();  // offline: the chosen rooms / bodies are ready from the first sample

    const size_t total = (size_t)(seconds * sr);
    std::vector<float> outL(total), outR(total);
    std::vector<float> bl(block), br(block);
    const auto t0 = std::chrono::steady_clock::now();
    int lastChord = -1;
    for (size_t pos = 0; pos < total; pos += block) {
        const int n = (int)std::min<size_t>(block, total - pos);
        engine.process(bl.data(), br.data(), n);
        std::memcpy(&outL[pos], bl.data(), sizeof(float) * (size_t)n);
        std::memcpy(&outR[pos], br.data(), sizeof(float) * (size_t)n);
        if (engine.chordIndex() != lastChord) {
            lastChord = engine.chordIndex();
            std::printf("  %6.2fs  chord %d/%d  %s\n", pos / (double)sr, lastChord + 1, engine.chordCount(),
                        engine.chordName(lastChord).c_str());
        }
    }
    const double cpu = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    pnbtest::printStats(out.c_str(), outL, outR);
    std::printf("rendered %.1fs in %.2fs (%.1f%% of realtime, one core)\n", seconds, cpu, 100.0 * cpu / seconds);
    return pnbtest::writeWav(out, outL, outR, sr) ? 0 : 2;
}
