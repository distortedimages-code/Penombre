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
// Base class for building reverbs.
//
// Penombre port (modified from clouds/dsp/fx/fx_engine.h, see README.md):
//  * float storage only (the 12/16-bit compressed formats are gone);
//  * delay lines are reserved at run time (lengths are scaled with the sample
//    rate by the effects), instead of the compile-time Reserve<> type lists.
//    A line keeps its nominal length (used by TAIL reads) and may reserve extra
//    history for deeper modulated reads;
//  * the LFOs run every sample with their rate given in Hz;
//  * values written to the delay memory are flushed to zero below 1e-20 so long
//    decaying tails never become denormal (WebAssembly has no FTZ);
//  * no stmlib dependency, no macros (TAIL is the constant kTail).

#ifndef PNB_CLOUDS_FX_ENGINE_H_
#define PNB_CLOUDS_FX_ENGINE_H_

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "cosine_oscillator.h"

namespace pnb {
namespace clouds {

constexpr int32_t kTail = -1;

enum LFOIndex {
  LFO_1,
  LFO_2
};

class FxEngine {
 public:
  FxEngine() { }
  ~FxEngine() { }
  FxEngine(const FxEngine&) = delete;
  FxEngine& operator=(const FxEngine&) = delete;

  struct DelayLine {
    int32_t base = 0;
    int32_t length = 0;   // nominal length: TAIL reads/writes at length - 1
    int32_t reserve = 0;  // memory actually reserved (>= length)
  };

  // Layout: call Reserve() for every line, then Allocate().
  void BeginLayout() {
    next_base_ = 0;
  }

  DelayLine Reserve(int32_t length, int32_t extra = 0) {
    DelayLine d;
    d.base = next_base_;
    d.length = std::max<int32_t>(2, length);
    d.reserve = d.length + std::max<int32_t>(0, extra);
    next_base_ += d.reserve + 1;
    return d;
  }

  void Allocate() {
    int32_t size = 1;
    while (size < next_base_) size <<= 1;
    buffer_.assign(static_cast<size_t>(size), 0.0f);
    mask_ = size - 1;
    write_ptr_ = 0;
  }

  void Clear() {
    std::fill(buffer_.begin(), buffer_.end(), 0.0f);
    write_ptr_ = 0;
  }

  class Context {
   friend class FxEngine;
   public:
    Context() { }
    ~Context() { }
    Context(const Context&) = delete;
    Context& operator=(const Context&) = delete;

    inline void Load(float value) {
      accumulator_ = value;
    }

    inline void Read(float value, float scale) {
      accumulator_ += value * scale;
    }

    inline void Read(float value) {
      accumulator_ += value;
    }

    inline void Write(float& value) {
      value = accumulator_;
    }

    inline void Write(float& value, float scale) {
      value = accumulator_;
      accumulator_ *= scale;
    }

    inline void Write(const DelayLine& d, int32_t offset, float scale) {
      const float w = std::fabs(accumulator_) < 1e-20f ? 0.0f : accumulator_;
      if (offset == -1) {
        buffer_[(write_ptr_ + d.base + d.length - 1) & mask_] = w;
      } else {
        buffer_[(write_ptr_ + d.base + offset) & mask_] = w;
      }
      accumulator_ *= scale;
    }

    inline void Write(const DelayLine& d, float scale) {
      Write(d, 0, scale);
    }

    inline void WriteAllPass(const DelayLine& d, int32_t offset, float scale) {
      Write(d, offset, scale);
      accumulator_ += previous_read_;
    }

    inline void WriteAllPass(const DelayLine& d, float scale) {
      WriteAllPass(d, 0, scale);
    }

    inline void Read(const DelayLine& d, int32_t offset, float scale) {
      float r;
      if (offset == -1) {
        r = buffer_[(write_ptr_ + d.base + d.length - 1) & mask_];
      } else {
        r = buffer_[(write_ptr_ + d.base + offset) & mask_];
      }
      previous_read_ = r;
      accumulator_ += r * scale;
    }

    inline void Read(const DelayLine& d, float scale) {
      Read(d, 0, scale);
    }

    inline void Lp(float& state, float coefficient) {
      state += coefficient * (accumulator_ - state);
      accumulator_ = state;
    }

    inline void Hp(float& state, float coefficient) {
      state += coefficient * (accumulator_ - state);
      accumulator_ -= state;
    }

    inline void Interpolate(const DelayLine& d, float offset, float scale) {
      const int32_t offset_integral = static_cast<int32_t>(offset);
      const float offset_fractional = offset - static_cast<float>(offset_integral);
      const float a = buffer_[(write_ptr_ + offset_integral + d.base) & mask_];
      const float b = buffer_[(write_ptr_ + offset_integral + d.base + 1) & mask_];
      const float x = a + (b - a) * offset_fractional;
      previous_read_ = x;
      accumulator_ += x * scale;
    }

    inline void Interpolate(
        const DelayLine& d, float offset, LFOIndex index, float amplitude, float scale) {
      offset += amplitude * lfo_value_[index];
      Interpolate(d, offset, scale);
    }

   private:
    float accumulator_ = 0.0f;
    float previous_read_ = 0.0f;
    float lfo_value_[2] = {0.0f, 0.0f};
    float* buffer_ = nullptr;
    int32_t write_ptr_ = 0;
    int32_t mask_ = 0;
  };

  // Rate in Hz at the given sample rate. `clouds_approximate` reproduces the
  // effective rate of the original (stmlib's approximate cosine oscillator, as
  // initialised by Clouds: updated every 32 samples at 32 kHz), which runs
  // about 10 % slower than the nominal value.
  inline void SetLFOFrequency(LFOIndex index, float hz, float sample_rate,
                              bool clouds_approximate = true) {
    float f = hz;
    if (clouds_approximate) {
      f = CosineOscillator::ApproximateEffectiveFrequency(hz / 1000.0f) * 1000.0f;
    }
    lfo_[index].Init<COSINE_OSCILLATOR_EXACT>(f / sample_rate);
  }

  inline void Start(Context* c) {
    --write_ptr_;
    if (write_ptr_ < 0) {
      write_ptr_ += mask_ + 1;
    }
    c->accumulator_ = 0.0f;
    c->previous_read_ = 0.0f;
    c->buffer_ = buffer_.data();
    c->write_ptr_ = write_ptr_;
    c->mask_ = mask_;
    c->lfo_value_[0] = lfo_[0].Next();
    c->lfo_value_[1] = lfo_[1].Next();
  }

 private:
  int32_t write_ptr_ = 0;
  int32_t mask_ = 0;
  int32_t next_base_ = 0;
  std::vector<float> buffer_;
  CosineOscillator lfo_[2];
};

}  // namespace clouds
}  // namespace pnb

#endif  // PNB_CLOUDS_FX_ENGINE_H_
