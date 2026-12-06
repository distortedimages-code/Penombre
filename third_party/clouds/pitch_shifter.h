// Copyright 2014 Emilie Gillet.
//
// Author: Emilie Gillet (emilie.o.gillet@gmail.com)
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
// THE SOFTWARE.
//
// See http://creativecommons.org/licenses/MIT/ for more information.
//
// -----------------------------------------------------------------------------
//
// Pitch shifter.
//
// Penombre port (modified from clouds/dsp/fx/pitch_shifter.h, see README.md):
// float memory, window sizes scaled by sample_rate / 32000, mono Process()
// (the original processed a stereo frame with two identical lines).

#ifndef PNB_CLOUDS_PITCH_SHIFTER_H_
#define PNB_CLOUDS_PITCH_SHIFTER_H_

#include <cmath>

#include "fx_engine.h"

namespace pnb {
namespace clouds {

class PitchShifter {
 public:
  PitchShifter() { }
  ~PitchShifter() { }
  PitchShifter(const PitchShifter&) = delete;
  PitchShifter& operator=(const PitchShifter&) = delete;

  void Init(float sample_rate) {
    scale_ = sample_rate / 32000.0f;
    engine_.BeginLayout();
    line_ = engine_.Reserve(static_cast<int32_t>(std::ceil(2047.0f * scale_)) + 2);
    engine_.Allocate();
    phase_ = 0.0f;
    size_ = 2047.0f * scale_;
    ratio_ = 1.0f;
  }

  void Clear() {
    engine_.Clear();
  }

  inline float Process(float input) {
    FxEngine::Context c;
    engine_.Start(&c);

    phase_ += (1.0f - ratio_) / size_;
    if (phase_ >= 1.0f) {
      phase_ -= 1.0f;
    }
    if (phase_ <= 0.0f) {
      phase_ += 1.0f;
    }
    float tri = 2.0f * (phase_ >= 0.5f ? 1.0f - phase_ : phase_);
    float phase = phase_ * size_;
    float half = phase + size_ * 0.5f;
    if (half >= size_) {
      half -= size_;
    }

    float out;
    c.Read(input, 1.0f);
    c.Write(line_, 0.0f);
    c.Interpolate(line_, phase, tri);
    c.Interpolate(line_, half, 1.0f - tri);
    c.Write(out, 0.0f);
    return out;
  }

  inline void set_ratio(float ratio) {
    ratio_ = ratio;
  }

  // size in [0, 1]; the window glides towards its target (one-pole, as ONE_POLE
  // in stmlib) each time this is called.
  inline void set_size(float size) {
    float target_size = (128.0f + (2047.0f - 128.0f) * size * size * size) * scale_;
    size_ += 0.05f * (target_size - size_);
  }

 private:
  FxEngine engine_;
  FxEngine::DelayLine line_;
  float scale_ = 1.0f;
  float phase_ = 0.0f;
  float ratio_ = 1.0f;
  float size_ = 2047.0f;
};

}  // namespace clouds
}  // namespace pnb

#endif  // PNB_CLOUDS_PITCH_SHIFTER_H_
