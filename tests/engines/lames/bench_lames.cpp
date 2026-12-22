// Penombre — CPU benchmark of the "Lames" (Mallets) engine, the same cases as the CPU test of test_lames.cpp, built for
// WebAssembly (or natively):
//   source /opt/emsdk/emsdk_env.sh
//   em++ -std=c++17 -O3 -msimd128 -fno-exceptions -fno-rtti -fno-math-errno -ffp-contract=fast -Icore/src -I. \
//        tests/engines/lames/bench_lames.cpp core/src/engines/Lames.cpp core/src/engines/lames/*.cpp \
//        core/src/engines/Macros.cpp -sENVIRONMENT=node -sALLOW_MEMORY_GROWTH=1 -o /tmp/bench_lames.js && node /tmp/bench_lames.js
// Prints "case,quality,percent of a core" (48 kHz host, 32-sample host blocks, the 2x decimator included).
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

#include "../../../core/src/dsp/Oversampler.h"
#include "../../../core/src/engines/Lames.h"

using namespace pnb;
using namespace pnb::lames;

namespace {
double runCase(int model, int quality, float blend, double secs) {
    ParamLayout lay;
    ParamBuilder b(lay, "t1.lames.", "T1", "Lames");
    Lames::addParams(b);
    std::vector<float> P;
    for (int i = 0; i < lay.size(); ++i) P.push_back(lay.def(i).def);
    P[Lames::kModel] = (float)model;
    P[Lames::kDecay] = 0.8f;
    P[Lames::kPedal] = 1.f;
    P[Lames::kMotor] = model == kVibraphone ? 1.f : 0.f;
    if (blend > 0.f) { P[Lames::kModelB] = (float)(kCrotales + 1); P[Lames::kBlend] = blend; }
    std::unique_ptr<Lames> ep(new Lames());
    Lames& e = *ep;
    e.setInstanceSeed(0x4C414D45u);
    const int os = e.oversampling(quality);
    e.prepare(48000.0 * os, 32 * os);
    e.setParams(P.data());
    Oversampler dL, dR;
    dL.prepare(os, 32);
    dR.prepare(os, 32);
    std::vector<float> iL((size_t)(32 * os)), iR((size_t)(32 * os)), L(32), R(32);
    static const int kRange[kNumModels] = {60, 79, 60, 72, 60, 50, 55, 55, 84, 67, 36, 53};
    const int iv[8] = {0, 2, 4, 7, 9, 12, 14, 16};
    const int blocks = (int)(secs * 48000.0 / 32.0);
    const auto t0 = std::chrono::steady_clock::now();
    for (int bl = 0; bl < blocks; ++bl) {
        const double t = bl * 32.0 / 48000.0;
        const double prev = (bl - 1) * 32.0 / 48000.0;
        for (int v = 0; v < 8; ++v) {
            // every 0.4 s, the eight notes 10 ms apart (as in test_lames.cpp "cpu")
            const double phase = std::fmod(t - 0.01 * v + 1.0, 0.4), phasePrev = std::fmod(prev - 0.01 * v + 1.0, 0.4);
            if (bl == 0 ? v == 0 : phase < phasePrev) e.noteOn((float)(kRange[model] + iv[v]), 0.7f);
        }
        e.setParams(P.data());
        std::fill(iL.begin(), iL.end(), 0.f);
        std::fill(iR.begin(), iR.end(), 0.f);
        e.process(iL.data(), iR.data(), 32 * os);
        dL.downsample(iL.data(), L.data(), 32);
        dR.downsample(iR.data(), R.data(), 32);
    }
    const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    return 100.0 * s / secs;
}
}  // namespace

int main() {
    std::printf("case,quality,percent_of_a_core\n");
    for (int m = 0; m < kNumModels; ++m) {
        double best = 1e9;
        for (int r = 0; r < 3; ++r) best = std::min(best, runCase(m, 1, 0.f, 4.0));
        std::printf("%s,1,%.2f\n", modelSpec(m).name, best);
    }
    for (int m : {(int)kMarimba, (int)kVibraphone}) {
        double best = 1e9;
        for (int r = 0; r < 3; ++r) best = std::min(best, runCase(m, 0, 0.f, 4.0));
        std::printf("%s eco (1x),0,%.2f\n", modelSpec(m).name, best);
    }
    double best = 1e9;
    for (int r = 0; r < 3; ++r) best = std::min(best, runCase(kGender, 1, 0.5f, 4.0));
    std::printf("Parallel gender x crotales,1,%.2f\n", best);
    return 0;
}
