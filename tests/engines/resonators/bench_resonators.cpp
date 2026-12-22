// Penombre — CPU benchmark of the "Resonators" engine (same cases as the cpu test of test_resonators.cpp), for
// WebAssembly and native:
//   source /opt/emsdk/emsdk_env.sh
//   em++ -std=c++17 -O3 -msimd128 -fno-exceptions -fno-rtti -fno-math-errno -ffp-contract=fast -Icore/src -I. \
//        tests/engines/resonators/bench_resonators.cpp core/src/engines/resonators/*.cpp core/src/engines/Macros.cpp \
//        -sENVIRONMENT=node -sALLOW_MEMORY_GROWTH=1 -o build/bench_resonators.js && node build/bench_resonators.js
//   g++ -std=c++17 -O3 -fno-math-errno -ffp-contract=fast -Icore/src -I. tests/engines/resonators/bench_resonators.cpp \
//        core/src/engines/resonators/*.cpp core/src/engines/Macros.cpp -o build/bench_resonators && build/bench_resonators
// Prints "case,quality,percent of a core" (48 kHz, 32-sample blocks, 8 notes held; wall clock, best of 3).
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <memory>
#include <vector>

#include "../../../core/src/engines/resonators/Resonators.h"

using namespace pnb;

namespace {
double runCase(int model, int excite, float vel, int quality, double secs) {
    ParamLayout lay;
    ParamBuilder b(lay, "t1.resonators.", "T1", "Resonators");
    Resonators::addParams(b);
    std::vector<float> P;
    for (int i = 0; i < lay.size(); ++i) P.push_back(lay.def(i).def);
    P[Resonators::kModel] = (float)model;
    P[Resonators::kExcite] = (float)excite;
    P[Resonators::kVoices] = 16.f;
    std::unique_ptr<Resonators> ep(new Resonators());
    Resonators& e = *ep;
    e.setInstanceSeed(0x50454E4Fu);
    e.oversampling(quality);
    e.prepare(48000.0, 32);
    e.setParams(P.data());
    static const float kBase[11] = {48, 65, 55, 69, 24, 58, 48, 38, 38, 53, 62};
    const float chord[8] = {0, 4, 7, 11, 14, 16, 19, 23};
    for (int v = 0; v < 8; ++v) e.noteOn(kBase[model] + chord[v], vel);
    std::vector<float> L(32), R(32);
    const int warm = (int)(0.5 * 48000.0 / 32.0), blocks = (int)(secs * 48000.0 / 32.0);
    for (int bl = 0; bl < warm; ++bl) { e.setParams(P.data()); e.process(L.data(), R.data(), 32); }
    const auto t0 = std::chrono::steady_clock::now();
    for (int bl = 0; bl < blocks; ++bl) {
        e.setParams(P.data());
        std::fill(L.begin(), L.end(), 0.f);
        std::fill(R.begin(), R.end(), 0.f);
        e.process(L.data(), R.data(), 32);
    }
    const double dt = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    return 100.0 * dt / secs;
}
}  // namespace

int main() {
    static const char* kNames[11] = {"Church Bell", "Handbell", "Singing Bowl", "Glass Harmonica", "Tam-tam", "Opera Gong",
                                     "Bell Plate", "Frame Drum", "Timpani", "Slit Drum", "Lithophone"};
    std::printf("case,quality,percent\n");
    for (int m = 0; m < 13; ++m) {
        const int model = m < 11 ? m : (m == 11 ? 2 : 4);
        const int ex = m == 11 ? 2 : 1;
        const float vel = m == 12 ? 1.f : 0.7f;
        const char* name = m < 11 ? kNames[m] : (m == 11 ? "Singing Bowl rubbed" : "Tam-tam fortissimo");
        for (int q = 0; q < 2; ++q) {
            double best = 1e9;
            for (int k = 0; k < 3; ++k) best = std::min(best, runCase(model, ex, vel, q, 3.0));
            std::printf("%s,%s,%.2f\n", name, q ? "High" : "Eco", best);
            std::fflush(stdout);
        }
    }
    return 0;
}
