// Penombre — CPU benchmark of the "Winds" engine (8 held notes per case, 48 kHz host, 32-sample host blocks), for
// WebAssembly and native builds:
//   source /opt/emsdk/emsdk_env.sh
//   em++ -std=c++17 -O3 -msimd128 -fno-exceptions -fno-rtti -fno-math-errno -ffp-contract=fast -Icore/src -I. \
//        tests/engines/winds/bench_winds.cpp core/src/engines/winds/*.cpp core/src/engines/Macros.cpp \
//        -sENVIRONMENT=node -sALLOW_MEMORY_GROWTH=1 -o build/bench_winds.js && node build/bench_winds.js
//   g++ -std=c++17 -O3 -fno-math-errno -ffp-contract=fast -Icore/src -I. tests/engines/winds/bench_winds.cpp \
//        core/src/engines/winds/*.cpp core/src/engines/Macros.cpp -o build/bench_winds && build/bench_winds
// Prints "case,quality,percent of a core" lines (wall-clock time of the engine alone, best of 3 runs).
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "../../../core/src/engines/winds/Winds.h"

using namespace pnb;

namespace {
struct Case { const char* name; int model; std::vector<std::pair<int, float>> set; };

double runCase(const Case& c, int quality, double secs) {
    ParamLayout lay;
    ParamBuilder b(lay, "t1.winds.", "T1", "Winds");
    Winds::addParams(b);
    std::vector<float> P;
    for (int i = 0; i < lay.size(); ++i) P.push_back(lay.def(i).def);
    P[Winds::kModel] = (float)c.model;
    P[Winds::kVoices] = 12.f;
    for (const auto& kv : c.set) P[(size_t)kv.first] = kv.second;
    std::unique_ptr<Winds> ep(new Winds());
    Winds& e = *ep;
    e.setInstanceSeed(0x50454E4Fu);
    const int os = e.oversampling(quality);
    e.prepare(48000.0 * os, 32 * os);
    e.setParams(P.data());
    const float chord[8] = {48, 55, 60, 64, 67, 71, 74, 79};
    const float shift = winds::modelSpec(c.model).lo > 55.f ? 12.f : 0.f;
    for (float n : chord) e.noteOn(n + shift, 0.7f);
    std::vector<float> L((size_t)(32 * os)), R((size_t)(32 * os));
    const int warm = (int)(1.0 * 48000.0 / 32.0), blocks = (int)(secs * 48000.0 / 32.0);
    for (int bl = 0; bl < warm; ++bl) { e.setParams(P.data()); e.process(L.data(), R.data(), 32 * os); }
    const auto t0 = std::chrono::steady_clock::now();
    for (int bl = 0; bl < blocks; ++bl) {
        e.setParams(P.data());
        std::fill(L.begin(), L.end(), 0.f);
        std::fill(R.begin(), R.end(), 0.f);
        e.process(L.data(), R.data(), 32 * os);
    }
    const double dt = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    return 100.0 * dt / secs;
}
}  // namespace

int main() {
    using namespace winds;
    const std::vector<Case> cases = {
        {"8 notes, flute", kFlute, {}},
        {"8 notes, clarinet", kClarinet, {}},
        {"8 notes, oboe", kOboe, {}},
        {"8 notes, shakuhachi", kShakuhachi, {}},
        {"8 notes, ocarina", kOcarina, {}},
        {"8 notes, harmonium 8'", kHarmonium, {}},
        {"8 notes, accordion musette (3 reeds)", kAccordion, {{Winds::kR8b, 100.f}, {Winds::kR8c, 100.f}}},
        {"8 notes, organ 8' (1 rank)", kOrgan, {}},
        {"8 notes, organ 16'+8'+8'+4' (4 ranks)", kOrgan, {{Winds::kR16, 100.f}, {Winds::kR8b, 100.f}, {Winds::kR4, 100.f}}},
    };
    std::printf("case,quality,percent\n");
    for (const Case& c : cases) {
        for (int q = 0; q < 2; ++q) {
            double best = 1e9;
            for (int k = 0; k < 3; ++k) best = std::min(best, runCase(c, q, 4.0));
            std::printf("\"%s\",%s,%.2f\n", c.name, q == 0 ? "Eco" : "High", best);
            std::fflush(stdout);
        }
    }
    return 0;
}
