// Penombre — real FFT for the partitioned convolution (power-of-two sizes, split complex).
//
// A real transform of size n is computed with one complex transform of size m = n/2 (even samples in the
// real part, odd samples in the imaginary part) followed by the usual "untangling" pass.
// The complex transform is a Stockham auto-sort FFT (radix 4, plus one radix-2 pass when log2(m) is odd):
// every pass reads one buffer and writes another, so no bit reversal is needed and all inner loops run
// over contiguous split arrays (re[], im[]) — plain element-wise code that GCC, Clang and Emscripten
// (-msimd128) vectorise without any intrinsic. The inverse uses the swap trick IFFT(x) = swap(FFT(swap(x))).
//
// Packed spectrum (n/2 bins): re[0] = DC, im[0] = Nyquist (both are real), re[k] + i im[k] for 1 <= k < n/2.
// Scaling: forward() is the exact DFT; inverse(forward(x)) = (n/2) x.
// Real-time safe: forward() / inverse() never allocate; init() does.
#pragma once

#include <vector>

namespace pnb {

class RealFft {
public:
    /// n: power of two, >= 16.
    void init(int n);
    int size() const { return n_; }
    /// in[n] -> re[n/2], im[n/2] (packed). `work` must hold 2n floats and must not overlap the other arrays.
    void forward(const float* in, float* re, float* im, float* work) const;
    /// re[n/2], im[n/2] (packed, read only) -> out[n] = (n/2) * IDFT. `work` must hold 2n floats.
    void inverse(const float* re, const float* im, float* out, float* work) const;

    /// Element-wise product of packed spectra, accumulated: acc += x * h (complex; DC and Nyquist real).
    static void multiplyAccumulate(const float* xr, const float* xi, const float* hr, const float* hi, float* ar,
                                   float* ai, int bins);
    /// Same, over the bin range [b0, b1) (the packed DC/Nyquist bin 0 is handled when b0 == 0).
    static void multiplyAccumulateRange(const float* xr, const float* xi, const float* hr, const float* hi, float* ar,
                                        float* ai, int b0, int b1);

private:
    void complexFft(const float* xr, const float* xi, float* yr, float* yi, float* tr, float* ti) const;

    int n_ = 0, m_ = 0;
    int numR4_ = 0;            // radix-4 passes
    bool lastR2_ = false;      // final radix-2 pass
    std::vector<float> tw_;    // twiddles of every radix-4 pass: w1r w1i w2r w2i w3r w3i (each len/4)
    std::vector<int> twOff_;   // start of each pass in tw_
    std::vector<float> rc_, rs_;  // cos / sin(2 pi k / n), k < m (real untangling)
};

}  // namespace pnb
