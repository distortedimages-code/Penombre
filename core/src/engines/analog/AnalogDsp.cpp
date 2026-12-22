// Penombre — "Analog": band-limited step / ramp tables. See AnalogDsp.h.
#include "AnalogDsp.h"

#include <algorithm>

namespace pnb {
namespace analog {

namespace {
double besselI0(double x) {
    double sum = 1.0, term = 1.0, k = 1.0;
    while (term > 1e-14 * sum) {
        term *= (x / (2.0 * k)) * (x / (2.0 * k));
        sum += term;
        k += 1.0;
    }
    return sum;
}
}  // namespace

void BlepTable::design(double fs) {
    // pass band 0..19 kHz, stop band from 29 kHz (or from fs - fpass at the host rate, the transition then centred
    // on Nyquist): the images never fold into the audio band
    const double fpass = std::min(19000.0, 0.41 * fs);
    const double fstop = std::min(fs - fpass, fpass + 10000.0);
    const double fc = 0.5 * (fpass + fstop) / fs;
    const double trans = (fstop - fpass) / fs;
    const double A = 90.0;
    const int taps = (int)std::ceil((A - 7.95) / (14.36 * trans)) + 1;
    D_ = std::max(3, std::min(kBlepMaxHalf, (taps + 1) / 2));
    const int D = D_;
    const double beta = 0.1102 * (A - 8.7);
    const double i0b = besselI0(beta);
    const int P = kBlepPhases;
    const int M = 8;
    const int total = 2 * D * P * M;
    const double h = 1.0 / (double)(P * M);
    auto kern = [&](double t) {
        const double x = 2.0 * fc * t;
        const double sinc = 2.0 * fc * ((std::fabs(x) < 1e-12) ? 1.0 : std::sin(kPiD * x) / (kPiD * x));
        const double r = t / (double)D;
        const double w = (std::fabs(r) >= 1.0) ? 0.0 : besselI0(beta * std::sqrt(1.0 - r * r)) / i0b;
        return sinc * w;
    };
    // S = integral of the kernel (band-limited step), IS = integral of S (band-limited ramp)
    std::vector<double> S((size_t)total + 1, 0.0), IS((size_t)total + 1, 0.0);
    double prev = kern(-(double)D), acc = 0.0;
    for (int i = 1; i <= total; ++i) {
        const double cur = kern(-(double)D + i * h);
        acc += 0.5 * (prev + cur) * h;
        S[(size_t)i] = acc;
        prev = cur;
    }
    const double norm = 1.0 / S[(size_t)total];
    for (auto& v : S) v *= norm;
    for (int i = 1; i <= total; ++i) IS[(size_t)i] = IS[(size_t)i - 1] + 0.5 * (S[(size_t)i - 1] + S[(size_t)i]) * h;
    const double endErr = IS[(size_t)total] - (double)D;
    const int W = 2 * D;
    step_.assign((size_t)((P + 1) * W), 0.f);
    ramp_.assign((size_t)((P + 1) * W), 0.f);
    for (int j = 0; j <= P; ++j) {
        for (int k = -D; k < D; ++k) {
            const size_t gi = (size_t)(((k + D) * P + j) * M);
            const double t = (double)k + (double)j / P;
            step_[(size_t)(j * W + (k + D))] = (float)(S[gi] - ((k >= 0) ? 1.0 : 0.0));
            const double r2 = IS[gi] - std::max(t, 0.0) - endErr * (double)gi / (double)total;
            ramp_[(size_t)(j * W + (k + D))] = (float)r2;
        }
    }
}

}  // namespace analog
}  // namespace pnb
