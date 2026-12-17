// Penombre — drives a voice reverberation unit offline (impulse responses, sines, noise) for the tests.
#pragma once

#include <vector>

#include "../../core/src/fx/voice/VoiceReverb.h"

namespace pnbm {

struct RevSetup {
    int type = 2;
    pnb::vfx::RevSettings s;
    float predelayMs = 0.f, width = 1.f, mix = 1.f;
};

/// Wet response (mix 100 %) to `in` (mono, sent to both channels), `seconds` long.
inline void runReverb(const RevSetup& st, const std::vector<float>& in, double seconds, std::vector<float>& L,
                      std::vector<float>& R, float sr = 48000.f, int block = 256) {
    pnb::vfx::VoiceReverb rv;
    rv.prepare(sr, block);
    rv.setParams(st.type, st.s, st.predelayMs, st.width, st.mix);
    const size_t total = (size_t)(seconds * sr);
    L.assign(total, 0.f);
    R.assign(total, 0.f);
    for (size_t i = 0; i < std::min(total, in.size()); ++i) { L[i] = in[i]; R[i] = in[i]; }
    for (size_t pos = 0; pos < total; pos += (size_t)block) {
        const int n = (int)std::min<size_t>((size_t)block, total - pos);
        rv.setParams(st.type, st.s, st.predelayMs, st.width, st.mix);
        rv.process(&L[pos], &R[pos], n);
    }
}

inline void impulseResponse(const RevSetup& st, double seconds, std::vector<float>& L, std::vector<float>& R,
                            float sr = 48000.f) {
    std::vector<float> imp(1, 1.f);
    runReverb(st, imp, seconds, L, R, sr);
}

}  // namespace pnbm
