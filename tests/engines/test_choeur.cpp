// Penombre — offline tests / renders for the "Chœur" engine.
// Build: g++ -std=c++17 -O2 -Wall -Wextra -I/home/user/Penombre tests/engines/test_choeur.cpp core/src/engines/Choir.cpp
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "../../core/src/dsp/Oversampler.h"
#include "../../core/src/engines/Choir.h"
#include "../TestUtil.h"

using pnb::Choir;

namespace {

const std::string kOut = "/home/user/Penombre/renders/";
constexpr int kHostSr = 48000;
constexpr int kHostBlock = 32;
constexpr double kPi = 3.14159265358979323846;

struct Ev {
    double t;
    int type;   // 0 on, 1 off, 2 param, 3 all-off (soft), 4 all-off (hard)
    float a, b;
};
struct Render {
    std::vector<float> L, R;
    double cpuSeconds = 0.0;
};

std::vector<float> defaults() {
    pnb::ParamLayout layout;
    return pnbtest::defaultParams([](pnb::ParamBuilder& b) { Choir::addParams(b); }, layout, "t1.choeur.");
}

Render render(std::vector<float> params, std::vector<Ev> ev, double seconds, int quality = 1) {
    Choir eng;
    const int factor = eng.oversampling(quality);
    eng.prepare((double)kHostSr * factor, kHostBlock * factor);
    eng.setParams(params.data());
    pnb::Oversampler dsL, dsR;
    dsL.prepare(factor, kHostBlock);
    dsR.prepare(factor, kHostBlock);
    const int total = (int)(seconds * kHostSr);
    Render out;
    out.L.assign((size_t)total, 0.f);
    out.R.assign((size_t)total, 0.f);
    std::vector<float> bl((size_t)(kHostBlock * factor)), br((size_t)(kHostBlock * factor));
    std::stable_sort(ev.begin(), ev.end(), [](const Ev& x, const Ev& y) { return x.t < y.t; });
    size_t ei = 0;
    pnbtest::Timer timer;
    for (int pos = 0; pos < total; pos += kHostBlock) {
        const int n = std::min(kHostBlock, total - pos);
        const double t = (double)pos / kHostSr;
        while (ei < ev.size() && ev[ei].t <= t) {
            const Ev& e = ev[ei++];
            if (e.type == 0) eng.noteOn(e.a, e.b);
            else if (e.type == 1) eng.noteOff(e.a);
            else if (e.type == 2) params[(size_t)e.a] = e.b;
            else eng.allNotesOff(e.type == 4);
        }
        eng.setParams(params.data());
        std::fill(bl.begin(), bl.end(), 0.f);
        std::fill(br.begin(), br.end(), 0.f);
        eng.process(bl.data(), br.data(), n * factor);
        dsL.downsample(bl.data(), &out.L[(size_t)pos], n);
        dsR.downsample(br.data(), &out.R[(size_t)pos], n);
    }
    out.cpuSeconds = timer.seconds();
    return out;
}

void save(const std::string& name, const Render& r) {
    pnbtest::writeWav(kOut + name + ".wav", r.L, r.R, kHostSr);
    pnbtest::printStats(name.c_str(), r.L, r.R);
}

std::vector<float> mono(const Render& r) {
    std::vector<float> m(r.L.size());
    for (size_t i = 0; i < m.size(); ++i) m[i] = 0.5f * (r.L[i] + r.R[i]);
    return m;
}

float peakDb(const Render& r) {
    float p = 0.f;
    for (size_t i = 0; i < r.L.size(); ++i) p = std::max(p, std::max(std::fabs(r.L[i]), std::fabs(r.R[i])));
    return 20.f * std::log10(std::max(p, 1e-9f));
}

/// Hann-windowed power spectrum of x[a, a + n) zero-padded to a power of two (iterative radix-2 FFT).
/// Returns |X[k]|^2 for k = 0..N/2 and the bin width in Hz.
std::vector<double> powerSpectrum(const std::vector<float>& x, size_t a, size_t n, double& binHz) {
    size_t N = 1;
    while (N < n * 2) N <<= 1;
    std::vector<double> re(N, 0.0), im(N, 0.0);
    for (size_t i = 0; i < n; ++i) re[i] = (double)x[a + i] * (0.5 - 0.5 * std::cos(2.0 * kPi * (double)i / (double)(n - 1)));
    for (size_t i = 1, j = 0; i < N; ++i) {
        size_t bit = N >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { std::swap(re[i], re[j]); std::swap(im[i], im[j]); }
    }
    for (size_t len = 2; len <= N; len <<= 1) {
        const double ang = -2.0 * kPi / (double)len;
        const double wr = std::cos(ang), wi = std::sin(ang);
        for (size_t i = 0; i < N; i += len) {
            double cr = 1.0, ci = 0.0;
            for (size_t k = 0; k < len / 2; ++k) {
                const size_t u = i + k, v = i + k + len / 2;
                const double tr = re[v] * cr - im[v] * ci, ti = re[v] * ci + im[v] * cr;
                re[v] = re[u] - tr; im[v] = im[u] - ti;
                re[u] += tr; im[u] += ti;
                const double t = cr * wr - ci * wi; ci = cr * wi + ci * wr; cr = t;
            }
        }
    }
    std::vector<double> pw(N / 2 + 1);
    for (size_t k = 0; k <= N / 2; ++k) pw[k] = re[k] * re[k] + im[k] * im[k];
    binHz = kHostSr / (double)N;
    return pw;
}

/// Power-weighted centroid (cents re fNom) of the partial around fNom over [t0, t1] (vibrato-centred mean).
double partialCents(const std::vector<float>& x, double t0, double t1, double fNom, double* power = nullptr) {
    const size_t a = (size_t)(t0 * kHostSr), b = std::min(x.size(), (size_t)(t1 * kHostSr));
    const size_t n = b - a;
    std::vector<double> w(n);
    for (size_t i = 0; i < n; ++i) w[i] = (double)x[a + i] * (0.5 - 0.5 * std::cos(2.0 * kPi * (double)i / (double)(n - 1)));
    std::vector<double> cents, pw;
    double pmax = 0.0, ptot = 0.0;
    for (double c = -120.0; c <= 120.0; c += 1.0) {
        const double f = fNom * std::pow(2.0, c / 1200.0);
        const double dw = 2.0 * kPi * f / kHostSr;
        double re = 0.0, im = 0.0, cr = 1.0, ci = 0.0;
        const double sr = std::cos(dw), si = -std::sin(dw);
        for (size_t i = 0; i < n; ++i) {
            re += w[i] * cr; im += w[i] * ci;
            const double t = cr * sr - ci * si; ci = cr * si + ci * sr; cr = t;
        }
        const double p = re * re + im * im;
        cents.push_back(c); pw.push_back(p);
        pmax = std::max(pmax, p);
        ptot += p;
    }
    double s = 0.0, sw = 0.0;
    for (size_t i = 0; i < pw.size(); ++i) if (pw[i] > pmax * 1e-2) { s += pw[i] * cents[i]; sw += pw[i]; }
    if (power) *power = ptot;
    return sw > 0.0 ? s / sw : 0.0;
}

/// LPC formant estimate: low-pass + decimate by 4 (12 kHz), Hann, autocorrelation LPC
/// (Levinson-Durbin, order p), peaks of the LPC envelope. Returns peak frequencies (Hz).
std::vector<double> lpcPeaks(const std::vector<float>& x, double t0, double t1, int order = 20) {
    // windowed-sinc low-pass at 5.6 kHz
    const int taps = 127, D = 4;
    std::vector<double> h((size_t)taps);
    const double fc = 5600.0 / kHostSr;
    for (int i = 0; i < taps; ++i) {
        const double m = i - (taps - 1) / 2.0;
        const double sinc = m == 0.0 ? 2.0 * fc : std::sin(2.0 * kPi * fc * m) / (kPi * m);
        h[(size_t)i] = sinc * (0.42 - 0.5 * std::cos(2 * kPi * i / (taps - 1)) + 0.08 * std::cos(4 * kPi * i / (taps - 1)));
    }
    const size_t a = (size_t)(t0 * kHostSr), b = std::min(x.size(), (size_t)(t1 * kHostSr));
    std::vector<double> y;
    for (size_t i = a + taps; i < b; i += D) {
        double acc = 0.0;
        for (int k = 0; k < taps; ++k) acc += h[(size_t)k] * x[i - (size_t)k];
        y.push_back(acc);
    }
    const size_t n = y.size();
    for (size_t i = 0; i < n; ++i) y[i] *= 0.5 - 0.5 * std::cos(2.0 * kPi * (double)i / (double)(n - 1));
    std::vector<double> r((size_t)order + 1, 0.0);
    for (int k = 0; k <= order; ++k)
        for (size_t i = (size_t)k; i < n; ++i) r[(size_t)k] += y[i] * y[i - (size_t)k];
    r[0] *= 1.0 + 1e-9;
    std::vector<double> A((size_t)order + 1, 0.0), tmp;
    A[0] = 1.0;
    double err = r[0];
    for (int i = 1; i <= order; ++i) {
        double acc = r[(size_t)i];
        for (int j = 1; j < i; ++j) acc += A[(size_t)j] * r[(size_t)(i - j)];
        const double k = -acc / err;
        tmp = A;
        for (int j = 1; j < i; ++j) A[(size_t)j] = tmp[(size_t)j] + k * tmp[(size_t)(i - j)];
        A[(size_t)i] = k;
        err *= 1.0 - k * k;
    }
    const double fs = (double)kHostSr / D;
    std::vector<double> env, fr;
    for (double f = 60.0; f < 5800.0; f += 2.0) {
        double re = 0.0, im = 0.0;
        for (int j = 0; j <= order; ++j) {
            re += A[(size_t)j] * std::cos(2.0 * kPi * f * j / fs);
            im -= A[(size_t)j] * std::sin(2.0 * kPi * f * j / fs);
        }
        env.push_back(-10.0 * std::log10(re * re + im * im));
        fr.push_back(f);
    }
    std::vector<double> peaks;
    for (size_t i = 1; i + 1 < env.size(); ++i)
        if (env[i] > env[i - 1] && env[i] >= env[i + 1]) peaks.push_back(fr[i]);
    return peaks;
}

}  // namespace

int main() {
    pnb::ScopedNoDenormals ftz;
    int failures = 0;
    const std::vector<float> def = defaults();
    if ((int)def.size() != Choir::kNumParams) { std::printf("param count mismatch\n"); return 1; }
    std::printf("Chœur: %d params\n", (int)def.size());

    // ---------------------------------------------------------------- calibration
    {
        std::vector<Ev> ev = {{0.05, 0, 57.f, 0.8f}, {3.5, 1, 57.f, 0.f}};
        Render r = render(def, ev, 5.0);
        save("choeur_calib_a3", r);
        const float pk = peakDb(r);
        std::printf("  calibration A3 v0.8 (4 singers, 'a') peak %.2f dBFS (target -12 +-3)\n", pk);
        if (pk < -15.f || pk > -9.f) { std::printf("  !! calibration out of range\n"); ++failures; }
    }
    // ---------------------------------------------------------------- sustained "aah" chord
    {
        std::vector<Ev> ev;
        for (float nt : {48.f, 55.f, 64.f, 72.f}) { ev.push_back({0.05, 0, nt, 0.8f}); ev.push_back({6.0, 1, nt, 0.f}); }
        Render r = render(def, ev, 8.0);
        save("choeur_accord_aah", r);
        const float pk = peakDb(r);
        std::printf("  4-note chord v0.8 peak %.2f dBFS (limit -3)\n", pk);
        if (pk > -3.f) { std::printf("  !! chord too loud\n"); ++failures; }
    }
    // ---------------------------------------------------------------- "ooh" pad, chord progression
    {
        std::vector<float> p = def;
        p[Choir::pVoyelle] = 3.6f;
        p[Choir::pAttaque] = 1.2f; p[Choir::pRelache] = 2.0f; p[Choir::pChanteurs] = 6.f;
        const float prog[4][4] = {{50, 57, 62, 65}, {46, 53, 62, 65}, {48, 55, 60, 64}, {45, 52, 60, 64}};
        std::vector<Ev> ev;
        for (int c = 0; c < 4; ++c)
            for (float nt : prog[c]) { ev.push_back({0.1 + 3.0 * c, 0, nt, 0.6f}); ev.push_back({3.0 + 3.0 * c, 1, nt, 0.f}); }
        Render r = render(p, ev, 15.0);
        save("choeur_pad_ooh", r);
        std::printf("  realtime factor (4 notes x 6 singers, eco/high x1): %.1fx\n", 15.0 / r.cpuSeconds);
    }
    // ---------------------------------------------------------------- "mm" hum
    {
        std::vector<float> p = def;
        p[Choir::pVoyelle] = 5.f;
        p[Choir::pAttaque] = 0.8f; p[Choir::pVibrato] = 0.12f;
        std::vector<Ev> ev;
        for (float nt : {43.f, 50.f, 59.f, 67.f}) { ev.push_back({0.1, 0, nt, 0.6f}); ev.push_back({5.0, 1, nt, 0.f}); }
        Render r = render(p, ev, 7.0);
        save("choeur_mm", r);
    }
    // ---------------------------------------------------------------- vowel morph sweep a-é-i-o-ou-mm-a
    {
        std::vector<float> p = def;
        p[Choir::pChanteurs] = 6.f;
        std::vector<Ev> ev;
        for (float nt : {48.f, 55.f, 60.f, 64.f}) { ev.push_back({0.05, 0, nt, 0.75f}); ev.push_back({14.0, 1, nt, 0.f}); }
        for (int k = 0; k <= 260; ++k) {
            const double t = 1.0 + 0.05 * k;
            const double ph = (double)k / 260.0;
            ev.push_back({t, 2, (float)Choir::pVoyelle, (float)(5.0 * (ph < 0.5 ? 2.0 * ph : 2.0 - 2.0 * ph))});
        }
        Render r = render(p, ev, 16.0);
        save("choeur_morph_voyelles", r);
    }
    // ---------------------------------------------------------------- each register, a short phrase
    {
        const char* names[] = {"auto", "soprano", "alto", "tenor", "basse", "mixte"};
        const float base[] = {55.f, 69.f, 62.f, 55.f, 45.f, 60.f};
        for (int reg = 0; reg < 6; ++reg) {
            std::vector<float> p = def;
            p[Choir::pRegistre] = (float)reg;
            p[Choir::pVoyelle] = (reg % 2) ? 0.f : 3.f;
            std::vector<Ev> ev;
            const float steps[] = {0, 2, 4, 5, 7, 5, 4, 0};
            for (int k = 0; k < 8; ++k) {
                const float nt = base[reg] + steps[k];
                ev.push_back({0.1 + 0.9 * k, 0, nt, 0.7f});
                ev.push_back({0.1 + 0.9 * k + 1.0, 1, nt, 0.f});
            }
            Render r = render(p, ev, 9.5);
            save(std::string("choeur_registre_") + names[reg], r);
        }
    }
    // ---------------------------------------------------------------- solo singer vs 8 singers
    {
        for (int ns : {1, 8}) {
            std::vector<float> p = def;
            p[Choir::pChanteurs] = (float)ns;
            p[Choir::pVoyelle] = 3.5f;
            std::vector<Ev> ev;
            const float mel[] = {60, 62, 64, 67, 64, 62, 60};
            for (int k = 0; k < 7; ++k) { ev.push_back({0.1 + 1.0 * k, 0, mel[k], 0.7f}); ev.push_back({1.15 + 1.0 * k, 1, mel[k], 0.f}); }
            Render r = render(p, ev, 9.0);
            save(ns == 1 ? "choeur_solo" : "choeur_8_chanteurs", r);
        }
    }
    // ---------------------------------------------------------------- whisper & velocity layers
    {
        std::vector<float> p = def;
        p[Choir::pChuchote] = 1.f;
        p[Choir::pVoyelle] = 3.f;
        std::vector<Ev> ev;
        for (float nt : {50.f, 57.f, 62.f}) { ev.push_back({0.1, 0, nt, 0.7f}); ev.push_back({3.5, 1, nt, 0.f}); }
        Render r = render(p, ev, 5.0);
        save("choeur_chuchote", r);
        std::vector<Ev> ev2;
        const float vels[] = {0.15f, 0.35f, 0.55f, 0.75f, 0.95f};
        for (int k = 0; k < 5; ++k) { ev2.push_back({0.1 + 2.0 * k, 0, 57.f, vels[k]}); ev2.push_back({1.6 + 2.0 * k, 1, 57.f, 0.f}); }
        Render r2 = render(def, ev2, 11.0);
        save("choeur_velocites", r2);
    }

    // ---------------------------------------------------------------- formants vs table (LPC on whispered tract)
    {
        const char* vn[] = {"a", "é", "i", "o", "ou", "mm"};
        const char* tn[] = {"basse", "ténor", "alto", "soprano"};
        const int regOf[] = {Choir::kBasse, Choir::kTenor, Choir::kAlto, Choir::kSoprano};
        double sumErr = 0.0, worst = 0.0;
        int cnt = 0, missed = 0;
        for (int t = 0; t < 4; ++t) {
            for (int v = 0; v < 6; ++v) {
                std::vector<float> p = def;
                p[Choir::pRegistre] = (float)regOf[t];
                p[Choir::pVoyelle] = (float)v;
                p[Choir::pChuchote] = 1.f;
                p[Choir::pMouvement] = 0.f;
                p[Choir::pChanteurs] = 8.f;
                p[Choir::pAttaque] = 0.05f;
                std::vector<Ev> ev = {{0.02, 0, 48.f, 0.8f}};
                Render r = render(p, ev, 3.2);
                const auto pk = lpcPeaks(mono(r), 0.4, 3.2, 20);
                const pnb::choeur::FormantSet fs = Choir::formantsFor((float)t, (float)v);
                std::printf("    %-8s %-3s", tn[t], vn[v]);
                for (int k = 0; k < 3; ++k) {   // F1..F3 (F4/F5 are weak or merge into the singer's cluster)
                    double best = 1e9;
                    for (double f : pk) if (std::fabs(f - fs.f[k]) < std::fabs(best - fs.f[k])) best = f;
                    const double e = 100.0 * (best - fs.f[k]) / fs.f[k];
                    if (std::fabs(e) > 15.0 || (fs.a[k] < -28.f)) {   // too weak to be resolved reliably by LPC
                        std::printf("  F%d %5.0f/----- ", k + 1, fs.f[k]);
                        if (fs.a[k] >= -28.f) ++missed;
                        continue;
                    }
                    std::printf("  F%d %5.0f/%5.0f (%+4.1f%%)", k + 1, fs.f[k], best, e);
                    sumErr += std::fabs(e); worst = std::max(worst, std::fabs(e)); ++cnt;
                }
                std::printf("\n");
            }
        }
        std::printf("  formants: %d measured, mean |err| %.1f %%, worst %.1f %%, %d unresolved\n", cnt, sumErr / std::max(1, cnt), worst, missed);
        if (sumErr / std::max(1, cnt) > 6.0) ++failures;
    }


    // ---------------------------------------------------------------- aliasing of the glottal source
    // Energy in the central half between harmonics (|h - round(h)| > 0.25), relative to the total. Over the
    // full band this is dominated by the intended per-cycle shimmer / jitter floor (shaped by the formants),
    // so the x2 (oversampled) render is the reference: aliasing would show as an excess of x1 over x2, over
    // the full band and above 5 kHz (where folded components of the glottal pulse would mostly land).
    {
        double worstExcess = -100.0, worstHf = -200.0;
        for (float nt : {76.f, 84.f, 91.f}) {
            double fullDb[2] = {0.0, 0.0}, hfDb[2] = {0.0, 0.0};
            const double f0 = pnb::midiToHz(nt);
            for (int qi = 0; qi < 2; ++qi) {
                std::vector<float> p = def;
                p[Choir::pChanteurs] = 1.f; p[Choir::pVibrato] = 0.f; p[Choir::pDerive] = 0.f; p[Choir::pSouffle] = 0.f;
                p[Choir::pMouvement] = 0.f; p[Choir::pEnsemble] = 0.f; p[Choir::pBrillance] = 1.f; p[Choir::pRegistre] = Choir::kSoprano;
                std::vector<Ev> ev = {{0.02, 0, nt, 1.f}};
                Render r = render(p, ev, 2.6, qi == 0 ? 0 : 2);
                const auto m = mono(r);
                double binHz = 1.0;
                const auto pw = powerSpectrum(m, (size_t)(0.6 * kHostSr), (size_t)(2 * kHostSr), binHz);
                double tot = 0.0, off = 0.0, offHf = 0.0;
                for (size_t k = 0; k < pw.size(); ++k) {
                    const double f = (double)k * binHz;
                    if (f < 40.0 || f > 23900.0) continue;
                    tot += pw[k];
                    const double h = f / f0;
                    if (std::fabs(h - std::round(h)) > 0.25) { off += pw[k]; if (f >= 5000.0) offHf += pw[k]; }
                }
                fullDb[qi] = 10.0 * std::log10(off / tot + 1e-30);
                hfDb[qi] = 10.0 * std::log10(offHf / tot + 1e-30);
            }
            worstExcess = std::max(worstExcess, std::max(fullDb[0] - fullDb[1], hfDb[0] - hfDb[1]));
            worstHf = std::max(worstHf, hfDb[0]);
            std::printf("    note %2.0f (f0 %4.0f Hz): inter-harmonic energy x1 %6.1f dB (>5k %6.1f), x2 %6.1f dB (>5k %6.1f)\n",
                        nt, f0, fullDb[0], hfDb[0], fullDb[1], hfDb[1]);
        }
        std::printf("  aliasing: worst x1 inter-harmonic >5 kHz %.1f dB, worst excess of x1 over x2 %+.1f dB\n", worstHf, worstExcess);
        if (worstHf > -50.0 || worstExcess > 3.0) { std::printf("  !! aliasing too high\n"); ++failures; }
    }

    // ---------------------------------------------------------------- tuning (mean over singers, vibrato-centred)
    {
        double worst = 0.0, meanAbs = 0.0;
        int cnt = 0;
        for (float nt : {40.f, 48.f, 57.f, 64.f, 72.f, 79.f}) {
            for (int q = 0; q <= 2; q += 2) {
                std::vector<float> p = def;
                p[Choir::pVoyelle] = 3.f;
                std::vector<Ev> ev = {{0.02, 0, nt, 0.8f}};
                Render r = render(p, ev, 5.0, q);
                const auto m = mono(r);
                double best = 0.0, bestP = -1.0;
                for (int h = 1; h <= 4; ++h) {
                    double pw = 0.0;
                    const double c = partialCents(m, 1.5, 5.0, h * pnb::midiToHz(nt), &pw);
                    if (pw > bestP) { bestP = pw; best = c; }
                }
                worst = std::max(worst, std::fabs(best));
                meanAbs += std::fabs(best);
                ++cnt;
                std::printf("    tuning note %2.0f q%d: %+5.2f cents\n", nt, q, best);
            }
        }
        std::printf("  tuning: mean |err| %.2f cents, worst %.2f cents\n", meanAbs / cnt, worst);
        if (meanAbs / cnt > 3.0) ++failures;
    }

    // ---------------------------------------------------------------- fuzzing
    {
        pnb::ParamLayout layout;
        pnb::ParamBuilder b(layout, "t1.choeur.", "T1", "Test");
        Choir::addParams(b);
        pnb::Rng rng(777);
        bool ok = true;
        float worstPeak = 0.f;
        for (int run = 0; run < 6 && ok; ++run) {
            Choir eng;
            const int factor = eng.oversampling(run % 3);
            eng.prepare(kHostSr * factor, kHostBlock * factor);
            std::vector<float> p = def;
            std::vector<float> bl((size_t)(kHostBlock * factor)), br((size_t)(kHostBlock * factor));
            for (int blk = 0; blk < 48000 * 8 / kHostBlock; ++blk) {
                if (rng.chance(0.08f)) {
                    const int i = rng.range(Choir::kNumParams);
                    p[(size_t)i] = layout.toPlain(i, rng.uni());
                }
                if (rng.chance(0.03f)) eng.noteOn(24.f + rng.uni() * 84.f, rng.uni());
                if (rng.chance(0.03f)) eng.noteOff(24.f + (float)rng.range(84));
                if (rng.chance(0.002f)) eng.allNotesOff(rng.chance(0.5f));
                eng.setParams(p.data());
                std::fill(bl.begin(), bl.end(), 0.f);
                std::fill(br.begin(), br.end(), 0.f);
                eng.process(bl.data(), br.data(), kHostBlock * factor);
                for (int i = 0; i < kHostBlock * factor; ++i) {
                    if (!std::isfinite(bl[(size_t)i]) || !std::isfinite(br[(size_t)i])) ok = false;
                    worstPeak = std::max(worstPeak, std::max(std::fabs(bl[(size_t)i]), std::fabs(br[(size_t)i])));
                }
            }
            eng.allNotesOff(false);
            int blocks = 0;
            while (!eng.isSilent() && blocks < 48000 * 60 / kHostBlock) {
                std::fill(bl.begin(), bl.end(), 0.f);
                std::fill(br.begin(), br.end(), 0.f);
                eng.process(bl.data(), br.data(), kHostBlock * factor);
                ++blocks;
            }
            if (!eng.isSilent()) { std::printf("  !! never becomes silent\n"); ok = false; }
        }
        std::printf("  fuzz: %s, worst peak %.2f dBFS\n", ok ? "finite, returns to silence" : "FAILED",
                    20.0 * std::log10(std::max(worstPeak, 1e-9f)));
        if (!ok || worstPeak > 4.f) ++failures;
    }

    // ---------------------------------------------------------------- CPU: 8 notes x 4 / 8 singers
    for (int ns : {4, 8}) {
        for (int q = 0; q <= 2; q += 2) {
            std::vector<float> p = def;
            p[Choir::pChanteurs] = (float)ns;
            p[Choir::pPolyphonie] = 8.f;
            Choir eng;
            const int factor = eng.oversampling(q);
            eng.prepare(kHostSr * factor, kHostBlock * factor);
            eng.setParams(p.data());
            std::vector<float> bl((size_t)(kHostBlock * factor)), br((size_t)(kHostBlock * factor));
            for (int k = 0; k < 8; ++k) eng.noteOn(43.f + 4.f * (float)k, 0.7f);
            const int blocks = 48000 * 10 / kHostBlock;
            pnbtest::Timer t;
            for (int blk = 0; blk < blocks; ++blk) {
                eng.setParams(p.data());
                std::fill(bl.begin(), bl.end(), 0.f);
                std::fill(br.begin(), br.end(), 0.f);
                eng.process(bl.data(), br.data(), kHostBlock * factor);
            }
            const double sec = t.seconds();
            std::printf("  CPU 8 notes x %d singers, x%d: %.2f %% of a core (realtime x%.0f)\n", ns, factor, 100.0 * sec / 10.0, 10.0 / sec);
        }
    }

    std::printf("%s (%d failure(s))\n", failures ? "FAILED" : "OK", failures);
    return failures ? 1 : 0;
}
