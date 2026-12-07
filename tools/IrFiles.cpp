// Penombre — offline tools: reads assets/ir/*.flac (see IrFiles.h).
#include "IrFiles.h"

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#endif
#define DR_FLAC_IMPLEMENTATION
#include "dr_libs/dr_flac.h"
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

namespace pnbtools {

bool readFlac(const std::string& path, std::vector<float>& L, std::vector<float>& R, double& sampleRate) {
    unsigned int channels = 0, rate = 0;
    drflac_uint64 frames = 0;
    float* data = drflac_open_file_and_read_pcm_frames_f32(path.c_str(), &channels, &rate, &frames, nullptr);
    if (!data || channels == 0 || frames == 0) {
        if (data) drflac_free(data, nullptr);
        return false;
    }
    L.resize((size_t)frames);
    R.resize((size_t)frames);
    for (size_t i = 0; i < (size_t)frames; ++i) {
        L[i] = data[i * channels];
        R[i] = data[i * channels + (channels > 1 ? 1 : 0)];
    }
    drflac_free(data, nullptr);
    sampleRate = (double)rate;
    return true;
}

int loadImpulses(pnb::Engine& engine, const std::string& dir) {
    int n = 0;
    std::vector<float> L, R;
    for (int i = 0; i < pnb::kNumImpulses; ++i) {
        double sr = 0.0;
        if (readFlac(dir + "/" + pnb::kImpulses[i].file, L, R, sr) &&
            engine.setImpulse(i, L.data(), R.data(), (int)L.size(), sr))
            ++n;
    }
    return n;
}

std::string defaultImpulseDir() {
#ifdef PENOMBRE_IR_DIR
    return PENOMBRE_IR_DIR;
#else
    return "";
#endif
}

}  // namespace pnbtools
