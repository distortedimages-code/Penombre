// Penombre — tiny helpers for offline engine tests (WAV writing, default params, stats).
#pragma once

#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "../core/src/Params.h"

namespace pnbtest {

/// Writes a 32-bit float stereo WAV.
inline bool writeWav(const std::string& path, const std::vector<float>& L, const std::vector<float>& R, int sr) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const uint32_t n = (uint32_t)L.size();
    const uint32_t dataBytes = n * 2 * 4;
    auto w32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto w16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); w32(36 + dataBytes); std::fwrite("WAVE", 1, 4, f);
    std::fwrite("fmt ", 1, 4, f); w32(16); w16(3); w16(2); w32((uint32_t)sr); w32((uint32_t)sr * 8); w16(8); w16(32);
    std::fwrite("data", 1, 4, f); w32(dataBytes);
    for (uint32_t i = 0; i < n; ++i) { float a = L[i], b = R[i]; std::fwrite(&a, 4, 1, f); std::fwrite(&b, 4, 1, f); }
    std::fclose(f);
    return true;
}

/// Registers a module's params into a fresh layout and returns the default plain values.
template <typename AddParamsFn>
inline std::vector<float> defaultParams(AddParamsFn addParams, pnb::ParamLayout& layout, const char* prefix = "t1.x.") {
    pnb::ParamBuilder b(layout, prefix, "T1", "Test");
    addParams(b);
    std::vector<float> v;
    for (int i = b.first(); i < layout.size(); ++i) v.push_back(layout.def(i).def);
    return v;
}

struct Stats {
    float peak = 0.f, rms = 0.f, dc = 0.f;
    bool finite = true;
};
inline Stats stats(const std::vector<float>& x) {
    Stats s;
    double sum = 0, sum2 = 0;
    for (float v : x) {
        if (!std::isfinite(v)) { s.finite = false; continue; }
        s.peak = std::max(s.peak, std::fabs(v));
        sum += v; sum2 += (double)v * v;
    }
    if (!x.empty()) { s.dc = (float)(sum / x.size()); s.rms = (float)std::sqrt(sum2 / x.size()); }
    return s;
}
inline void printStats(const char* label, const std::vector<float>& L, const std::vector<float>& R) {
    Stats a = stats(L), b = stats(R);
    std::printf("%-28s peak %6.2f dBFS  rms %6.2f dBFS  dc %+.5f  %s\n", label,
                20 * std::log10(std::max(1e-9f, std::max(a.peak, b.peak))),
                20 * std::log10(std::max(1e-9f, 0.5f * (a.rms + b.rms))), 0.5f * (a.dc + b.dc),
                (a.finite && b.finite) ? "finite" : "NAN/INF!");
}

struct Timer {
    std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
    double seconds() const { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); }
};

}  // namespace pnbtest
