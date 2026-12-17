// Penombre — per-track voice effects (see VoiceFx.h).
#include "VoiceFx.h"

#include <algorithm>
#include <cmath>

namespace pnb {

void VoiceFx::addParams(ParamBuilder& b) {
    b.setSection("Voice FX");
    b.choice("chorus", "Chorus", {"Off", "Chorus I", "Chorus II", "Ensemble", "Dimension", "Vibrato"}, 0);
    b.f("chrate", "Chorus rate", 0.05f, 8.f, 0.6f, 0.3f, "Hz");
    b.f("chdepth", "Chorus depth", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("chmix", "Chorus mix", 0.f, 100.f, 50.f, 1.f, "%");
    b.choice("color", "Colour", {"Off", "Tape", "Dust", "Rotary", "Tremolo", "Halo", "Swell"}, 0);
    b.f("coloramt", "Colour amount", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("colorrate", "Colour rate", 0.f, 100.f, 50.f, 1.f, "%");
    b.choice("reverb", "Reverb", {"Off", "Plate", "Hall", "Chamber", "Wood Room", "Cloud", "Shimmer", "Spring"}, 0);
    b.f("rvsize", "Size", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("rvdecay", "Decay", 0.2f, 30.f, 2.5f, 0.27f, "s");
    b.f("rvpredelay", "Pre-delay", 0.f, 250.f, 12.f, 0.5f, "ms");
    b.f("rvdamp", "Damping", 0.f, 100.f, 40.f, 1.f, "%");
    b.f("rvlow", "Low decay", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("rvmod", "Modulation", 0.f, 100.f, 30.f, 1.f, "%");
    b.f("rvwidth", "Width", 0.f, 100.f, 100.f, 1.f, "%");
    b.f("rvmix", "Reverb mix", 0.f, 100.f, 25.f, 1.f, "%");
    ParamLayout& L = b.layout();
    for (int k : {VfxP::Chorus, VfxP::Color, VfxP::Reverb}) L.defMutable(b.first() + k).modulatable = false;
}

void VoiceFx::prepare(double sampleRate, int maxBlock) {
    sr_ = sampleRate;
    colour_.prepare(sampleRate, maxBlock);
    chorus_.prepare(sampleRate, maxBlock);
    reverb_.prepare(sampleRate, maxBlock);
    quiet_ = 0;
}

void VoiceFx::reset() {
    colour_.reset();
    chorus_.reset();
    reverb_.reset();
    quiet_ = 0;
}

void VoiceFx::setParams(const float* p) {
    colour_.setParams((int)p[VfxP::Color], p[VfxP::ColorAmt] * 0.01f, p[VfxP::ColorRate] * 0.01f);
    chorus_.setParams((int)p[VfxP::Chorus], p[VfxP::ChRate], p[VfxP::ChDepth] * 0.01f, p[VfxP::ChMix] * 0.01f);
    vfx::RevSettings s;
    s.size = p[VfxP::RvSize] * 0.01f;
    s.t60 = p[VfxP::RvDecay];
    s.damp = p[VfxP::RvDamp] * 0.01f;
    s.low = p[VfxP::RvLow] * 0.01f;
    s.mod = p[VfxP::RvMod] * 0.01f;
    reverb_.setParams((int)p[VfxP::Reverb], s, p[VfxP::RvPredelay], p[VfxP::RvWidth] * 0.01f, p[VfxP::RvMix] * 0.01f);
}

void VoiceFx::process(float* L, float* R, int n) {
    if (idle()) return;
    // a NaN or an infinity from upstream must not get into the feedback loops
    float peak = 0.f, sum = 0.f;
    for (int i = 0; i < n; ++i) {
        peak = std::max(peak, std::max(std::fabs(L[i]), std::fabs(R[i])));
        sum += L[i] + R[i];
    }
    if (!std::isfinite(sum) || !std::isfinite(peak)) {
        std::fill(L, L + n, 0.f);
        std::fill(R, R + n, 0.f);
        peak = 0.f;
    }
    quiet_ = peak < 1e-9f ? quiet_ + n : 0;
    // 100 ms of silence empties every short delay (chorus, rotary, tape): only tails keep the chain awake
    const bool resting = quiet_ > (long)(0.1 * sr_);
    if (colour_.busy() && !(resting && !colour_.ringing())) colour_.process(L, R, n);
    const bool colourSilent = resting && !colour_.ringing();
    if (chorus_.busy() && !colourSilent) chorus_.process(L, R, n);
    reverb_.process(L, R, n);
}

}  // namespace pnb
