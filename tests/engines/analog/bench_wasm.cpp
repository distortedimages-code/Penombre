// Penombre — "Analog": CPU benchmark of the engine alone, built natively or with Emscripten (docs/analog/README.md).
//   native:  c++ -O3 -fno-math-errno -ffp-contract=fast -std=c++17 -Icore/src tests/engines/analog/bench_wasm.cpp \
//            core/src/engines/analog/*.cpp core/src/engines/Macros.cpp -o build/analog_bench
//   wasm:    source /opt/emsdk/emsdk_env.sh && em++ -O3 -msimd128 -fno-math-errno -ffp-contract=fast -std=c++17 \
//            -Icore/src tests/engines/analog/bench_wasm.cpp core/src/engines/analog/*.cpp core/src/engines/Macros.cpp \
//            -sENVIRONMENT=node -o build/analog_bench.js && node build/analog_bench.js
// Prints the share of one core that each case needs in real time (48 kHz host, engine blocks of 32 host samples,
// the Engine's oversampling of the quality; the host's decimator is not included).
#include <chrono>
#include <cstdio>
#include <functional>
#include <vector>

#include "engines/analog/Analog.h"

using namespace pnb;

namespace {
double run(int model, int quality, const std::vector<float>& notes, std::function<void(std::vector<float>&, ParamLayout&)> setup) {
    ParamLayout lay;
    ParamBuilder b(lay, "a.", "A", "A");
    Analog::addParams(b);
    std::vector<float> P;
    for (int i = 0; i < lay.size(); ++i) P.push_back(lay.def(i).def);
    P[(size_t)lay.indexOf("a.model")] = (float)model;
    if (setup) setup(P, lay);
    Analog eng;
    eng.setInstanceSeed(0x50454E4Fu + 977u * 2u + 131u * 7u);
    const int os = eng.oversampling(quality);
    eng.prepare(48000.0 * os, 32 * os);
    eng.setParams(P.data());
    for (float n : notes) eng.noteOn(n, 0.8f);
    const int bs = 32 * os;
    std::vector<float> L((size_t)bs), R((size_t)bs);
    const double secs = 4.0;
    const int nb = (int)(secs * 48000.0 / 32.0);
    double best = 1e9;
    for (int rep = 0; rep < 3; ++rep) {
        const auto t0 = std::chrono::steady_clock::now();
        for (int k = 0; k < nb; ++k) {
            eng.setParams(P.data());
            for (int i = 0; i < bs; ++i) L[(size_t)i] = R[(size_t)i] = 0.f;
            eng.process(L.data(), R.data(), bs);
        }
        const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        best = std::min(best, 100.0 * t / secs);
    }
    return best;
}
}  // namespace

int main() {
    const std::vector<float> eight = {48, 52, 55, 59, 62, 64, 67, 71};
    auto set = [](const char* id, float v) {
        return [id, v](std::vector<float>& P, ParamLayout& l) { P[(size_t)l.indexOf(std::string("a.") + id)] = v; };
    };
    struct Case { const char* name; int model; std::vector<float> notes; std::function<void(std::vector<float>&, ParamLayout&)> s; };
    const Case cases[] = {
        {"poly 4-pole, 8 held notes (2 VCOs)", Analog::kPoly4, eight, nullptr},
        {"poly 2-pole, 8 held notes", Analog::kPoly2, eight, nullptr},
        {"poly, ladder filter, 8 held notes", Analog::kPoly4, eight, set("filter", 2.f)},
        {"mono, one note", Analog::kMono, {36}, nullptr},
        {"string machine, 8 held notes", Analog::kStrings, eight, nullptr},
    };
    for (const auto& c : cases)
        for (int q = 1; q >= 0; --q)
            std::printf("%-40s %-4s %6.2f %%\n", c.name, q ? "High" : "Eco", run(c.model, q, c.notes, c.s));
    return 0;
}
