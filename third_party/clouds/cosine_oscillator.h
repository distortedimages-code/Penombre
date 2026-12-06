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
// Cosine oscillator. Generates a cosine between 0.0 and 1.0 with minimal
// CPU use (2nd-order resonant recursion).
//
// Penombre port of stmlib/dsp/cosine_oscillator.h (MIT, same author), used by
// the Clouds FX engine LFOs. Modified: the recursion state is kept in double
// precision (stable over hours at any sample rate), and a helper returns the
// effective frequency of the "approximate" initialisation so that the original
// Clouds LFO rates can be reproduced exactly.

#ifndef PNB_CLOUDS_COSINE_OSCILLATOR_H_
#define PNB_CLOUDS_COSINE_OSCILLATOR_H_

#include <cmath>

namespace pnb {
namespace clouds {

enum CosineOscillatorMode {
  COSINE_OSCILLATOR_APPROXIMATE,
  COSINE_OSCILLATOR_EXACT
};

class CosineOscillator {
 public:
  CosineOscillator() { }
  ~CosineOscillator() { }

  // frequency in cycles per call to Next().
  template<CosineOscillatorMode mode>
  inline void Init(float frequency) {
    if (mode == COSINE_OSCILLATOR_APPROXIMATE) {
      iir_coefficient_ = ApproximateCoefficient(frequency);
    } else {
      iir_coefficient_ = 2.0 * std::cos(2.0 * 3.14159265358979323846 * frequency);
    }
    initial_amplitude_ = iir_coefficient_ * 0.25;
    Start();
  }

  // Polynomial approximation of 2 cos(2 pi f) used by the original.
  static inline double ApproximateCoefficient(float frequency) {
    double sign = 16.0;
    double f = frequency - 0.25;
    if (f < 0.0) {
      f = -f;
    } else {
      if (f > 0.5) {
        f -= 0.5;
      } else {
        sign = -16.0;
      }
    }
    return sign * f * (1.0 - 2.0 * f);
  }

  // Frequency actually produced by an APPROXIMATE initialisation at `frequency`.
  static inline float ApproximateEffectiveFrequency(float frequency) {
    double c = ApproximateCoefficient(frequency) * 0.5;
    c = c > 1.0 ? 1.0 : (c < -1.0 ? -1.0 : c);
    return static_cast<float>(std::acos(c) / (2.0 * 3.14159265358979323846));
  }

  inline void Start() {
    y1_ = initial_amplitude_;
    y0_ = 0.5;
  }

  inline float value() const {
    return static_cast<float>(y1_ + 0.5);
  }

  inline float Next() {
    const double temp = y0_;
    y0_ = iir_coefficient_ * y0_ - y1_;
    y1_ = temp;
    return static_cast<float>(temp + 0.5);
  }

 private:
  double y1_ = 0.0;
  double y0_ = 0.5;
  double iir_coefficient_ = 2.0;
  double initial_amplitude_ = 0.5;
};

}  // namespace clouds
}  // namespace pnb

#endif  // PNB_CLOUDS_COSINE_OSCILLATOR_H_
