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
// Reverb.
//
// Penombre port (modified from clouds/dsp/fx/reverb.h, see README.md):
//  * float delay memory; every delay length and modulation depth is scaled by
//    sample_rate / 32000 (Clouds runs at 32 kHz) so the character is the same
//    at any rate; LFO rates are kept in Hz (0.5 Hz and 0.3 Hz nominal, i.e. the
//    effective ~0.45 / ~0.27 Hz of the original approximate oscillators);
//  * the damping coefficient is given for 32 kHz (as in Clouds) and converted
//    to the running sample rate (same cutoff frequency);
//  * per-sample processing with the input given as a mono sum and the 100 %
//    wet output returned (Clouds mixed it with `amount`; amount = 1 here);
//  * a modulation depth multiplier (1 = original); the modulated lines reserve
//    extra history so depths up to 2x stay inside their own memory.

#ifndef PNB_CLOUDS_REVERB_H_
#define PNB_CLOUDS_REVERB_H_

#include <cmath>

#include "fx_engine.h"

namespace pnb {
namespace clouds {

class Reverb {
 public:
  Reverb() { }
  ~Reverb() { }
  Reverb(const Reverb&) = delete;
  Reverb& operator=(const Reverb&) = delete;

  static constexpr float kMaxModulation = 2.0f;

  void Init(float sample_rate) {
    sample_rate_ = sample_rate;
    scale_ = sample_rate / 32000.0f;
    auto len = [this](int32_t l) {
      return static_cast<int32_t>(std::lround(static_cast<double>(l) * scale_));
    };
    // Original layout (lengths at 32 kHz):
    // 113, 162, 241, 399, 1653, 2038, 3411, 1913, 1663, 4782
    engine_.BeginLayout();
    const int32_t ap1_extra = std::max<int32_t>(
        0, static_cast<int32_t>(std::ceil((10.0f + 60.0f * kMaxModulation + 2.0f) * scale_)) - len(113));
    const int32_t del2_extra = std::max<int32_t>(
        0, static_cast<int32_t>(std::ceil((4680.0f + 100.0f * kMaxModulation + 2.0f) * scale_)) - len(4782));
    ap1_ = engine_.Reserve(len(113), ap1_extra);
    ap2_ = engine_.Reserve(len(162));
    ap3_ = engine_.Reserve(len(241));
    ap4_ = engine_.Reserve(len(399));
    dap1a_ = engine_.Reserve(len(1653));
    dap1b_ = engine_.Reserve(len(2038));
    del1_ = engine_.Reserve(len(3411));
    dap2a_ = engine_.Reserve(len(1913));
    dap2b_ = engine_.Reserve(len(1663));
    del2_ = engine_.Reserve(len(4782), del2_extra);
    engine_.Allocate();
    engine_.SetLFOFrequency(LFO_1, 0.5f, sample_rate);
    engine_.SetLFOFrequency(LFO_2, 0.3f, sample_rate);
    smear_offset_ = 10.0f * scale_;
    smear_write_ = static_cast<int32_t>(std::lround(100.0f * scale_));
    del2_offset_ = 4680.0f * scale_;
    set_modulation(1.0f);
    lp_ = 0.7f;
    diffusion_ = 0.625f;
    reverb_time_ = 0.5f;
    input_gain_ = 0.2f;
    set_lp(0.7f);
    lp_decay_1_ = lp_decay_2_ = 0.0f;
  }

  void Clear() {
    engine_.Clear();
    lp_decay_1_ = lp_decay_2_ = 0.0f;
  }

  // in: mono input (the original summed l + r), out: 100 % wet stereo.
  inline void Process(float in, float* out_l, float* out_r) {
    // This is the Griesinger topology described in the Dattorro paper
    // (4 AP diffusers on the input, then a loop of 2x 2AP+1Delay).
    // Modulation is applied in the loop of the first diffuser AP for additional
    // smearing; and to the two long delays for a slow shimmer/chorus effect.
    FxEngine::Context c;

    const float kap = diffusion_;
    const float klp = lp_coefficient_;
    const float krt = reverb_time_;
    const float gain = input_gain_;

    float lp_1 = lp_decay_1_;
    float lp_2 = lp_decay_2_;

    float wet;
    float apout = 0.0f;
    engine_.Start(&c);

    // Smear AP1 inside the loop.
    c.Interpolate(ap1_, smear_offset_, LFO_1, smear_amplitude_, 1.0f);
    c.Write(ap1_, smear_write_, 0.0f);

    c.Read(in, gain);

    // Diffuse through 4 allpasses.
    c.Read(ap1_, kTail, kap);
    c.WriteAllPass(ap1_, -kap);
    c.Read(ap2_, kTail, kap);
    c.WriteAllPass(ap2_, -kap);
    c.Read(ap3_, kTail, kap);
    c.WriteAllPass(ap3_, -kap);
    c.Read(ap4_, kTail, kap);
    c.WriteAllPass(ap4_, -kap);
    c.Write(apout);

    // Main reverb loop.
    c.Load(apout);
    c.Interpolate(del2_, del2_offset_, LFO_2, del2_amplitude_, krt);
    c.Lp(lp_1, klp);
    c.Read(dap1a_, kTail, -kap);
    c.WriteAllPass(dap1a_, kap);
    c.Read(dap1b_, kTail, kap);
    c.WriteAllPass(dap1b_, -kap);
    c.Write(del1_, 2.0f);
    c.Write(wet, 0.0f);

    *out_l = wet;

    c.Load(apout);
    c.Read(del1_, kTail, krt);
    c.Lp(lp_2, klp);
    c.Read(dap2a_, kTail, kap);
    c.WriteAllPass(dap2a_, -kap);
    c.Read(dap2b_, kTail, -kap);
    c.WriteAllPass(dap2b_, kap);
    c.Write(del2_, 2.0f);
    c.Write(wet, 0.0f);

    *out_r = wet;

    lp_decay_1_ = std::fabs(lp_1) < 1e-20f ? 0.0f : lp_1;
    lp_decay_2_ = std::fabs(lp_2) < 1e-20f ? 0.0f : lp_2;
  }

  inline void set_input_gain(float input_gain) {
    input_gain_ = input_gain;
  }

  inline void set_time(float reverb_time) {
    reverb_time_ = reverb_time;
  }

  inline void set_diffusion(float diffusion) {
    diffusion_ = diffusion;
  }

  // Damping coefficient as defined at 32 kHz in Clouds (0.6 .. 0.97 there).
  inline void set_lp(float lp) {
    lp_ = lp;
    const double pole = 1.0 - static_cast<double>(lp);
    lp_coefficient_ = static_cast<float>(
        1.0 - std::pow(pole < 0.0 ? 0.0 : pole, 32000.0 / static_cast<double>(sample_rate_)));
  }

  // Modulation depth multiplier (1 = original), clamped to [0, kMaxModulation].
  inline void set_modulation(float depth) {
    depth = depth < 0.0f ? 0.0f : (depth > kMaxModulation ? kMaxModulation : depth);
    smear_amplitude_ = 60.0f * scale_ * depth;
    del2_amplitude_ = 100.0f * scale_ * depth;
  }

 private:
  FxEngine engine_;
  FxEngine::DelayLine ap1_, ap2_, ap3_, ap4_, dap1a_, dap1b_, del1_, dap2a_, dap2b_, del2_;

  float sample_rate_ = 32000.0f;
  float scale_ = 1.0f;
  float smear_offset_ = 10.0f;
  int32_t smear_write_ = 100;
  float smear_amplitude_ = 60.0f;
  float del2_offset_ = 4680.0f;
  float del2_amplitude_ = 100.0f;

  float input_gain_ = 0.2f;
  float reverb_time_ = 0.5f;
  float diffusion_ = 0.625f;
  float lp_ = 0.7f;
  float lp_coefficient_ = 0.7f;

  float lp_decay_1_ = 0.0f;
  float lp_decay_2_ = 0.0f;
};

}  // namespace clouds
}  // namespace pnb

#endif  // PNB_CLOUDS_REVERB_H_
