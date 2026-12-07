// Penombre — real FFT (see Fft.h).
#include "Fft.h"

#include <cmath>

namespace pnb {

namespace {
#if defined(__GNUC__) || defined(__clang__)
#define PNB_RESTRICT __restrict__
#elif defined(_MSC_VER)
#define PNB_RESTRICT __restrict
#else
#define PNB_RESTRICT
#endif

// One radix-4 Stockham DIF pass: len = current sub-transform length, s = stride (len * s = m).
//   a = x[q + s p], b = x[q + s (p + len/4)], c = x[q + s (p + len/2)], d = x[q + s (p + 3 len/4)]
//   y[q + s 4p]       = (a + c) + (b + d)
//   y[q + s (4p + 1)] = w^p   ((a - c) - i (b - d))
//   y[q + s (4p + 2)] = w^2p  ((a + c) - (b + d))
//   y[q + s (4p + 3)] = w^3p  ((a - c) + i (b - d))           with w = exp(-2 pi i / len)
void radix4(int len, int s, const float* PNB_RESTRICT xr, const float* PNB_RESTRICT xi, float* PNB_RESTRICT yr,
            float* PNB_RESTRICT yi, const float* tw) {
    const int q4 = len / 4;
    const float* w1r = tw;
    const float* w1i = tw + q4;
    const float* w2r = tw + 2 * q4;
    const float* w2i = tw + 3 * q4;
    const float* w3r = tw + 4 * q4;
    const float* w3i = tw + 5 * q4;
    const int n1 = s * q4, n2 = 2 * n1, n3 = 3 * n1;
    if (s == 1) {
        // first pass: the long loop runs over p (strided stores, contiguous loads)
        for (int p = 0; p < q4; ++p) {
            const float ar = xr[p], ai = xi[p], br = xr[p + n1], bi = xi[p + n1];
            const float cr = xr[p + n2], ci = xi[p + n2], dr = xr[p + n3], di = xi[p + n3];
            const float apcr = ar + cr, apci = ai + ci, amcr = ar - cr, amci = ai - ci;
            const float bpdr = br + dr, bpdi = bi + di, bmdr = br - dr, bmdi = bi - di;
            // i (b - d) = (-bmdi, bmdr)
            const float t1r = amcr + bmdi, t1i = amci - bmdr;  // (a - c) - i (b - d)
            const float t2r = apcr - bpdr, t2i = apci - bpdi;
            const float t3r = amcr - bmdi, t3i = amci + bmdr;  // (a - c) + i (b - d)
            yr[4 * p] = apcr + bpdr;
            yi[4 * p] = apci + bpdi;
            yr[4 * p + 1] = t1r * w1r[p] - t1i * w1i[p];
            yi[4 * p + 1] = t1r * w1i[p] + t1i * w1r[p];
            yr[4 * p + 2] = t2r * w2r[p] - t2i * w2i[p];
            yi[4 * p + 2] = t2r * w2i[p] + t2i * w2r[p];
            yr[4 * p + 3] = t3r * w3r[p] - t3i * w3i[p];
            yi[4 * p + 3] = t3r * w3i[p] + t3i * w3r[p];
        }
        return;
    }
    for (int p = 0; p < q4; ++p) {
        const float c1r = w1r[p], c1i = w1i[p], c2r = w2r[p], c2i = w2i[p], c3r = w3r[p], c3i = w3i[p];
        const float* PNB_RESTRICT ar = xr + s * p;
        const float* PNB_RESTRICT ai = xi + s * p;
        float* PNB_RESTRICT o0r = yr + s * (4 * p);
        float* PNB_RESTRICT o0i = yi + s * (4 * p);
        float* PNB_RESTRICT o1r = o0r + s;
        float* PNB_RESTRICT o1i = o0i + s;
        float* PNB_RESTRICT o2r = o0r + 2 * s;
        float* PNB_RESTRICT o2i = o0i + 2 * s;
        float* PNB_RESTRICT o3r = o0r + 3 * s;
        float* PNB_RESTRICT o3i = o0i + 3 * s;
        for (int q = 0; q < s; ++q) {
            const float a_r = ar[q], a_i = ai[q], b_r = ar[q + n1], b_i = ai[q + n1];
            const float c_r = ar[q + n2], c_i = ai[q + n2], d_r = ar[q + n3], d_i = ai[q + n3];
            const float apcr = a_r + c_r, apci = a_i + c_i, amcr = a_r - c_r, amci = a_i - c_i;
            const float bpdr = b_r + d_r, bpdi = b_i + d_i, bmdr = b_r - d_r, bmdi = b_i - d_i;
            const float t1r = amcr + bmdi, t1i = amci - bmdr;
            const float t2r = apcr - bpdr, t2i = apci - bpdi;
            const float t3r = amcr - bmdi, t3i = amci + bmdr;
            o0r[q] = apcr + bpdr;
            o0i[q] = apci + bpdi;
            o1r[q] = t1r * c1r - t1i * c1i;
            o1i[q] = t1r * c1i + t1i * c1r;
            o2r[q] = t2r * c2r - t2i * c2i;
            o2i[q] = t2r * c2i + t2i * c2r;
            o3r[q] = t3r * c3r - t3i * c3i;
            o3i[q] = t3r * c3i + t3i * c3r;
        }
    }
}

// Final radix-2 pass (len = 2, s = m / 2).
void radix2(int s, const float* PNB_RESTRICT xr, const float* PNB_RESTRICT xi, float* PNB_RESTRICT yr,
            float* PNB_RESTRICT yi) {
    for (int q = 0; q < s; ++q) {
        const float ar = xr[q], ai = xi[q], br = xr[q + s], bi = xi[q + s];
        yr[q] = ar + br;
        yi[q] = ai + bi;
        yr[q + s] = ar - br;
        yi[q + s] = ai - bi;
    }
}
}  // namespace

void RealFft::init(int n) {
    n_ = n;
    m_ = n / 2;
    int lg = 0;
    while ((1 << lg) < m_) ++lg;
    numR4_ = lg / 2;
    lastR2_ = (lg & 1) != 0;
    tw_.clear();
    twOff_.clear();
    int len = m_;
    for (int p = 0; p < numR4_; ++p) {
        twOff_.push_back((int)tw_.size());
        const int q4 = len / 4;
        const size_t base = tw_.size();
        tw_.resize(base + (size_t)(6 * q4));
        for (int k = 0; k < q4; ++k) {
            for (int j = 1; j <= 3; ++j) {
                const double a = -2.0 * 3.14159265358979323846 * (double)(j * k) / (double)len;
                tw_[base + (size_t)((2 * j - 2) * q4 + k)] = (float)std::cos(a);
                tw_[base + (size_t)((2 * j - 1) * q4 + k)] = (float)std::sin(a);
            }
        }
        len /= 4;
    }
    rc_.resize((size_t)m_);
    rs_.resize((size_t)m_);
    for (int k = 0; k < m_; ++k) {
        const double a = 2.0 * 3.14159265358979323846 * (double)k / (double)n_;
        rc_[(size_t)k] = (float)std::cos(a);
        rs_[(size_t)k] = (float)std::sin(a);
    }
}

void RealFft::complexFft(const float* xr, const float* xi, float* yr, float* yi, float* tr, float* ti) const {
    const int total = numR4_ + (lastR2_ ? 1 : 0);
    const float* sr = xr;
    const float* si = xi;
    int len = m_, s = 1;
    for (int p = 0; p < total; ++p) {
        // the last pass must land in y: pass p writes y when (total - p) is odd
        float* dr = ((total - p) & 1) ? yr : tr;
        float* di = ((total - p) & 1) ? yi : ti;
        if (p < numR4_) {
            radix4(len, s, sr, si, dr, di, tw_.data() + twOff_[(size_t)p]);
            len /= 4;
            s *= 4;
        } else {
            radix2(s, sr, si, dr, di);
        }
        sr = dr;
        si = di;
    }
}

void RealFft::forward(const float* in, float* re, float* im, float* work) const {
    const int m = m_;
    float* PNB_RESTRICT zr = work;
    float* PNB_RESTRICT zi = work + m;
    for (int j = 0; j < m; ++j) {
        zr[j] = in[2 * j];
        zi[j] = in[2 * j + 1];
    }
    complexFft(zr, zi, re, im, work + 2 * m, work + 3 * m);
    // untangle, in place, pairs (k, m - k)
    const float z0r = re[0], z0i = im[0];
    re[0] = z0r + z0i;  // DC
    im[0] = z0r - z0i;  // Nyquist
    const float* c = rc_.data();
    const float* s = rs_.data();
    for (int k = 1; k <= m / 2; ++k) {
        const int j = m - k;
        const float ar = re[k], ai = im[k], cr = re[j], ci = im[j];
        const float er = 0.5f * (ar + cr), ei = 0.5f * (ai - ci);
        const float orr = 0.5f * (ai + ci), oi = -0.5f * (ar - cr);
        const float P = c[k] * orr + s[k] * oi;
        const float Q = c[k] * oi - s[k] * orr;
        re[k] = er + P;
        im[k] = ei + Q;
        if (j != k) {
            re[j] = er - P;
            im[j] = Q - ei;
        }
    }
}

void RealFft::inverse(const float* re, const float* im, float* out, float* work) const {
    const int m = m_;
    float* PNB_RESTRICT zr = work;
    float* PNB_RESTRICT zi = work + m;
    zr[0] = 0.5f * (re[0] + im[0]);
    zi[0] = 0.5f * (re[0] - im[0]);
    const float* c = rc_.data();
    const float* s = rs_.data();
    for (int k = 1; k <= m / 2; ++k) {
        const int j = m - k;
        const float xr = re[k], xi = im[k], yr = re[j], yi = im[j];
        const float er = 0.5f * (xr + yr), ei = 0.5f * (xi - yi);
        const float dr = 0.5f * (xr - yr), di = 0.5f * (xi + yi);
        const float orr = dr * c[k] - di * s[k];
        const float oi = dr * s[k] + di * c[k];
        zr[k] = er - oi;
        zi[k] = ei + orr;
        if (j != k) {
            zr[j] = er + oi;
            zi[j] = orr - ei;
        }
    }
    // IFFT(z) = swap(FFT(swap(z))): feed (zi, zr) and read the result as (yi, yr); `out` is the scratch
    float* yr = work + 2 * m;
    float* yi = work + 3 * m;
    complexFft(zi, zr, yi, yr, out, out + m);
    for (int j = 0; j < m; ++j) {
        out[2 * j] = yr[j];
        out[2 * j + 1] = yi[j];
    }
}

void RealFft::multiplyAccumulate(const float* xr, const float* xi, const float* hr, const float* hi, float* ar,
                                 float* ai, int bins) {
    multiplyAccumulateRange(xr, xi, hr, hi, ar, ai, 0, bins);
}

void RealFft::multiplyAccumulateRange(const float* PNB_RESTRICT xr, const float* PNB_RESTRICT xi,
                                      const float* PNB_RESTRICT hr, const float* PNB_RESTRICT hi,
                                      float* PNB_RESTRICT ar, float* PNB_RESTRICT ai, int b0, int b1) {
    if (b0 >= b1) return;
    if (b0 == 0) {
        // packed bin 0: DC (re) and Nyquist (im) are independent real products
        ar[0] += xr[0] * hr[0];
        ai[0] += xi[0] * hi[0];
        b0 = 1;
    }
    for (int k = b0; k < b1; ++k) {
        const float a = xr[k], b = xi[k], c = hr[k], d = hi[k];
        ar[k] += a * c - b * d;
        ai[k] += a * d + b * c;
    }
}

}  // namespace pnb
