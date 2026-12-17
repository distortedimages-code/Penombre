// Penombre — CPU benchmark of the "Piano" engine, the same cases as the CPU test of test_piano.cpp, for WebAssembly:
//   source /opt/emsdk/emsdk_env.sh
//   em++ -std=c++17 -O3 -msimd128 -fno-exceptions -fno-rtti -fno-math-errno -ffp-contract=fast -Icore/src -I. \
//        tests/engines/piano/bench_piano.cpp core/src/engines/piano/*.cpp core/src/engines/Macros.cpp \
//        -sENVIRONMENT=node -sALLOW_MEMORY_GROWTH=1 -o /tmp/bench_piano.js && node /tmp/bench_piano.js
// (also builds natively: g++ -O3 ... ). Prints "case,quality,percent of a core" lines (48 kHz, 32-sample blocks).
#include <chrono>
#include <cstdio>
#include <memory>
#include <vector>

#include "../../../core/src/engines/piano/Piano.h"

using namespace pnb;

namespace {
double runCase(int model, int quality, float pedal, int notes, double secs) {
    ParamLayout lay;
    ParamBuilder b(lay, "t1.piano.", "T1", "Piano");
    Piano::addParams(b);
    std::vector<float> P;
    for (int i = 0; i < lay.size(); ++i) P.push_back(lay.def(i).def);
    P[Piano::kModel] = (float)model;
    P[Piano::kPedal] = pedal;
    std::unique_ptr<Piano> ep(new Piano());  // large object: on the heap, as the host creates engines
    Piano& e = *ep;
    e.setInstanceSeed(0x50454E4Fu);
    e.oversampling(quality);
    e.prepare(48000.0, 32);
    e.setParams(P.data());
    const float chord8[8] = {36.f, 40.f, 43.f, 48.f, 52.f, 55.f, 60.f, 64.f};
    std::vector<float> L(32), R(32);
    const int blocks = (int)(secs * 48000.0 / 32.0);
    const auto t0 = std::chrono::steady_clock::now();
    for (int bl = 0; bl < blocks; ++bl) {
        const double t = bl * 32.0 / 48000.0;
        if (notes == 8) {
            if (bl % 1500 == 0)
                for (int v = 0; v < 8; ++v) e.noteOn(chord8[v], 0.7f);
        } else if (bl == 0) {
            for (int v = 0; v < 32; ++v) e.noteOn(28.f + 2.f * (float)v, 0.6f);
        }
        (void)t;
        e.setParams(P.data());
        for (int i = 0; i < 32; ++i) L[(size_t)i] = R[(size_t)i] = 0.f;
        e.process(L.data(), R.data(), 32);
    }
    const double el = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    return 100.0 * el / secs;
}
}  // namespace

int main() {
    struct Case { const char* name; int model, quality; float pedal; int notes; };
    const Case cases[] = {
        {"Concert Grand - pedal", 0, 1, 100.f, 8}, {"Concert Grand - pedal", 0, 0, 100.f, 8},
        {"Concert Grand - no pedal", 0, 1, 0.f, 8}, {"Felt Upright - pedal", 3, 1, 100.f, 8},
        {"Prepared - pedal", 5, 1, 100.f, 8},       {"32 notes - pedal", 0, 1, 100.f, 32},
        {"32 notes - pedal", 0, 0, 100.f, 32},
    };
    for (const Case& c : cases) {
        double best = 1e9;
        for (int run = 0; run < 3; ++run) {
            const double p = runCase(c.model, c.quality, c.pedal, c.notes, 4.0);
            if (p < best) best = p;
        }
        std::printf("%s,%s,%.3f\n", c.name, c.quality ? "haute" : "eco", best);
    }
    return 0;
}
