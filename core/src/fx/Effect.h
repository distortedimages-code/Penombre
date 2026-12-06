// Penombre — base interface for stereo effects on the master bus / sends.
#pragma once

#include "../Params.h"
#include "../dsp/Dsp.h"

namespace pnb {

/// Same parameter conventions as Instrument: a static `void addParams(ParamBuilder&)`
/// registers parameters in fixed order; setParams() receives the contiguous slice of plain values.
class StereoEffect {
public:
    virtual ~StereoEffect() = default;
    virtual void prepare(double sampleRate, int maxBlock) = 0;  // host sample rate
    virtual void reset() = 0;
    virtual void setParams(const float* p) = 0;                // once per control block (<= 32 samples)
    virtual void setTempo(double bpm) { (void)bpm; }
    /// In-place stereo processing; the input is the send bus, the output is the 100% wet signal
    /// unless the effect has its own dry/wet control (documented per effect).
    virtual void process(float* L, float* R, int numSamples) = 0;
};

}  // namespace pnb
