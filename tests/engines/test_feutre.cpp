// Penombre — offline test / measurement bench for the "Feutre" felt piano engine.
// Renders musical scenes to renders/feutre_*.wav (48 kHz) and prints objective measurements:
// tuning, inharmonicity, decay per register, attack brightness vs velocity, levels, CPU.
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "../../core/src/engines/FeltPiano.h"
#include "../TestUtil.h"

using pnb::FeltPiano;

namespace {

const int kSr = 48000;
const std::string kDir = "/home/user/Penombre/renders/";
int gFailures = 0;

struct Ev {
    double t;
    int kind;  // 0 on, 1 off, 2 param
    float a, b;
    int idx;
};
Ev on(double t, float n, float v) { return {t, 0, n, v, 0}; }
Ev off(double t, float n) { return {t, 1, n, 0.f, 0}; }
Ev par(double t, int idx, float v) { return {t, 2, v, 0.f, idx}; }

std::vector<float> defaults() {
    pnb::ParamLayout layout;
    return pnbtest::defaultParams(&FeltPiano::addParams, layout, "t1.feutre.");
}

struct Out {
    std::vector<float> L, R;
    double cpu = 0.0;
};

Out render(std::vector<float> p, std::vector<Ev> evs, double seconds, int sr = kSr, int quality = 1) {
    auto e = std::make_unique<FeltPiano>();
    e->oversampling(quality);
    e->prepare(sr, 32);
    e->setParams(p.data());
    std::stable_sort(evs.begin(), evs.end(), [](const Ev& x, const Ev& y) { return x.t < y.t; });
    const int total = (int)(seconds * sr);
    Out o;
    o.L.assign((size_t)total, 0.f);
    o.R.assign((size_t)total, 0.f);
    size_t ei = 0;
    pnbtest::Timer tm;
    for (int pos = 0; pos < total;) {
        int n = std::min(32, total - pos);
        while (ei < evs.size() && evs[ei].t * sr <= pos) {
            const Ev& ev = evs[ei++];
            if (ev.kind == 2) { p[(size_t)ev.idx] = ev.a; e->setParams(p.data()); }
            else if (ev.kind == 0) e->noteOn(ev.a, ev.b);
            else e->noteOff(ev.a);
        }
        if (ei < evs.size()) {
            const int nextS = (int)std::ceil(evs[ei].t * sr);
            if (nextS > pos && nextS - pos < n) n = nextS - pos;
        }
        e->setParams(p.data());
        e->process(&o.L[(size_t)pos], &o.R[(size_t)pos], n);
        pos += n;
    }
    o.cpu = tm.seconds();
    return o;
}

void save(const std::string& name, const Out& o) {
    pnbtest::writeWav(kDir + name, o.L, o.R, kSr);
    pnbtest::printStats(name.c_str(), o.L, o.R);
    for (size_t i = 0; i < o.L.size(); ++i)
        if (!std::isfinite(o.L[i]) || !std::isfinite(o.R[i])) { ++gFailures; std::printf("  !! non-finite output\n"); break; }
}

float peakDb(const Out& o) {
    float pk = 0.f;
    for (size_t i = 0; i < o.L.size(); ++i) pk = std::max(pk, std::max(std::fabs(o.L[i]), std::fabs(o.R[i])));
    return 20.f * std::log10(std::max(pk, 1e-9f));
}

std::vector<float> mono(const Out& o) {
    std::vector<float> m(o.L.size());
    for (size_t i = 0; i < m.size(); ++i) m[i] = 0.5f * (o.L[i] + o.R[i]);
    return m;
}

/// Hann-windowed DFT magnitude at an arbitrary frequency over [t0, t1).
double dftMag(const std::vector<float>& x, double f, double t0, double t1, int sr = kSr) {
    const int a = (int)(t0 * sr), b = std::min((int)x.size(), (int)(t1 * sr));
    const int n = b - a;
    if (n <= 8) return 0.0;
    const double w = 2.0 * M_PI * f / sr;
    std::complex<double> rot(std::cos(w), -std::sin(w)), ph(1.0, 0.0), acc(0.0, 0.0);
    for (int i = 0; i < n; ++i) {
        const double win = 0.5 - 0.5 * std::cos(2.0 * M_PI * (i + 0.5) / n);
        acc += ph * (double)x[(size_t)(a + i)] * win;
        ph *= rot;
        if ((i & 1023) == 0) ph /= std::abs(ph);
    }
    return std::abs(acc) * 2.0 / (0.5 * n);
}

/// Finds the spectral peak near fGuess (+-rangeCents) with progressive refinement.
double findPeak(const std::vector<float>& x, double fGuess, double rangeCents, double t0, double t1, double* mag = nullptr) {
    double best = fGuess, bestM = -1.0;
    double step = rangeCents / 20.0;
    double lo = -rangeCents, hi = rangeCents;
    for (int pass = 0; pass < 4; ++pass) {
        for (double c = lo; c <= hi + 1e-9; c += step) {
            const double f = fGuess * std::pow(2.0, c / 1200.0);
            const double m = dftMag(x, f, t0, t1);
            if (m > bestM) { bestM = m; best = f; }
        }
        const double cBest = 1200.0 * std::log2(best / fGuess);
        lo = cBest - 2.0 * step;
        hi = cBest + 2.0 * step;
        step /= 8.0;
    }
    if (mag) *mag = bestM;
    return best;
}

// radix-2 FFT magnitude spectrum
void fftMag(std::vector<double>& re, std::vector<double>& im) {
    const size_t n = re.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { std::swap(re[i], re[j]); std::swap(im[i], im[j]); }
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const double ang = -2.0 * M_PI / (double)len;
        for (size_t i = 0; i < n; i += len)
            for (size_t k = 0; k < len / 2; ++k) {
                const double wr = std::cos(ang * k), wi = std::sin(ang * k);
                const double ur = re[i + k], ui = im[i + k];
                const double vr = re[i + k + len / 2] * wr - im[i + k + len / 2] * wi;
                const double vi = re[i + k + len / 2] * wi + im[i + k + len / 2] * wr;
                re[i + k] = ur + vr; im[i + k] = ui + vi;
                re[i + k + len / 2] = ur - vr; im[i + k + len / 2] = ui - vi;
            }
    }
}

/// Spectral centroid (Hz) of x over [t0, t0 + 8192 samples).
double centroid(const std::vector<float>& x, double t0) {
    const size_t N = 8192;
    std::vector<double> re(N, 0.0), im(N, 0.0);
    const size_t a = (size_t)(t0 * kSr);
    for (size_t i = 0; i < N && a + i < x.size(); ++i)
        re[i] = x[a + i] * (0.5 - 0.5 * std::cos(2.0 * M_PI * (i + 0.5) / N));
    fftMag(re, im);
    double num = 0, den = 0;
    for (size_t k = 1; k < N / 2; ++k) {
        const double m = std::sqrt(re[k] * re[k] + im[k] * im[k]);
        const double f = (double)k * kSr / N;
        num += f * m; den += m;
    }
    return den > 0 ? num / den : 0.0;
}

/// Level (dB) of a partial over time: frames of 85 ms.
std::vector<double> partialEnvelope(const std::vector<float>& x, double f, double hop, double len, double total) {
    std::vector<double> env;
    for (double t = 0.0; t + len < total; t += hop) env.push_back(20.0 * std::log10(dftMag(x, f, t, t + len) + 1e-12));
    return env;
}

std::vector<float> dryParams() {
    std::vector<float> p = defaults();
    p[FeltPiano::kMech] = 0.f;
    p[FeltPiano::kBody] = 0.f;
    p[FeltPiano::kResonance] = 0.f;
    p[FeltPiano::kWidth] = 0.f;
    return p;
}

const char* kModelNames[] = {"feutre_droit", "feutre_epais", "droit", "queue"};

}  // namespace

int main() {
    pnb::ScopedNoDenormals nd;
    const std::vector<float> def = defaults();
    std::printf("== Feutre: %d parameters\n", (int)def.size());
    {
        pnb::ParamLayout layout;
        pnb::ParamBuilder b(layout, "t1.feutre.", "T1", "Test");
        FeltPiano::addParams(b);
        for (int i = 0; i < layout.size(); ++i) {
            const auto& d = layout.def(i);
            std::printf("  %2d %-22s %-14s [%g .. %g] def %g %s\n", i, d.id.c_str(), d.name.c_str(), d.min, d.max, d.def,
                        d.unit.c_str());
        }
    }

    // ------------------------------------------------------------------ tuning
    std::printf("\n== Tuning (fundamental, cents vs expected; stretch 0 and default)\n");
    {
        double worst = 0.0, worstStretch = 0.0;
        for (int s = 0; s < 2; ++s) {
            std::vector<float> p = dryParams();
            if (s == 0) p[FeltPiano::kStretch] = 0.f;
            FeltPiano probe;
            probe.prepare(kSr, 32);
            probe.setParams(p.data());
            for (int note = 21; note <= 108; note += 6) {
                Out o = render(p, {on(0.0, (float)note, 0.6f)}, 2.6);
                auto m = mono(o);
                const double fe = probe.expectedFundamental((float)note);
                const double fm = findPeak(m, fe, 40.0, 0.05, 2.55);
                const double err = 1200.0 * std::log2(fm / fe);
                const double vsEt = 1200.0 * std::log2(fm / pnb::midiToHz((float)note));
                if (s == 0) worst = std::max(worst, std::fabs(err));
                else worstStretch = std::max(worstStretch, std::fabs(err));
                std::printf("  %s note %3d  exp %8.2f Hz  meas %8.2f Hz  err %+6.2f ct  (vs ET %+6.2f ct)\n",
                            s == 0 ? "flat   " : "stretch", note, fe, fm, err, vsEt);
            }
        }
        std::printf("  worst |err| stretch=0: %.2f ct, default stretch: %.2f ct\n", worst, worstStretch);
        if (worst > 3.0 || worstStretch > 3.0) { ++gFailures; std::printf("  !! tuning error above 3 cents\n"); }
    }

    // ------------------------------------------------------------------ inharmonicity
    std::printf("\n== Inharmonicity (measured partials vs stiff-string theory)\n");
    {
        std::vector<float> p = dryParams();
        p[FeltPiano::kModel] = FeltPiano::kDroit;  // brighter hammer -> more measurable partials
        p[FeltPiano::kDetune] = 0.f;
        FeltPiano probe;
        probe.prepare(kSr, 32);
        probe.setParams(p.data());
        for (int note : {21, 33, 45, 57, 69, 81}) {
            Out o = render(p, {on(0.0, (float)note, 0.9f)}, 2.2);
            auto m = mono(o);
            const double B = probe.inharmonicity((float)note);
            const double f1t = probe.expectedFundamental((float)note);
            const double f1 = findPeak(m, f1t, 20.0, 0.03, 2.1);
            std::vector<double> bs;
            double maxDev = 0.0;
            for (int n = 2; n <= 12; ++n) {
                const double ft = n * f1 * std::sqrt((1.0 + B * n * n) / (1.0 + B));
                if (ft > 0.4 * kSr) break;
                double mag = 0.0;
                const double fm = findPeak(m, ft, 25.0, 0.03, 1.2, &mag);
                if (mag < 1e-5) continue;
                maxDev = std::max(maxDev, std::fabs(1200.0 * std::log2(fm / ft)));
                const double r = (fm / (n * f1)) * (fm / (n * f1));
                bs.push_back((r - 1.0) / (n * n - r));
            }
            std::sort(bs.begin(), bs.end());
            const double bMed = bs.empty() ? 0.0 : bs[bs.size() / 2];
            std::printf("  note %3d  B model %.2e  B measured %.2e  (%zu partials, max dev vs theory %.2f ct)\n", note, B,
                        bMed, bs.size(), maxDev);
        }
    }

    // ------------------------------------------------------------------ decay
    std::printf("\n== Decay per register (fundamental partial, key held, v=0.7)\n");
    {
        std::vector<float> p = dryParams();
        FeltPiano probe;
        probe.prepare(kSr, 32);
        probe.setParams(p.data());
        for (int note : {24, 36, 48, 60, 72, 84, 96}) {
            const double dur = note < 70 ? 14.0 : 8.0;
            Out o = render(p, {on(0.0, (float)note, 0.7f)}, dur);
            auto m = mono(o);
            const double f1 = probe.expectedFundamental((float)note);
            auto env = partialEnvelope(m, f1, 0.05, 0.17, dur);
            const double pk = *std::max_element(env.begin(), env.end());
            double t20 = -1, t40 = -1;
            for (size_t i = 0; i < env.size(); ++i) {
                if (t20 < 0 && env[i] < pk - 20) t20 = i * 0.05;
                if (t40 < 0 && env[i] < pk - 40) t40 = i * 0.05;
            }
            // broadband: time for the 50 ms RMS to fall 20 / 40 dB below its peak
            double bpk = 0;
            std::vector<double> rms;
            for (size_t a = 0; a + 2400 < m.size(); a += 2400) {
                double s = 0;
                for (size_t i = a; i < a + 2400; ++i) s += (double)m[i] * m[i];
                rms.push_back(10 * std::log10(s / 2400 + 1e-20));
                bpk = std::max(bpk, rms.back());
            }
            if (rms.empty()) continue;
            bpk = *std::max_element(rms.begin(), rms.end());
            double b20 = -1, b40 = -1;
            for (size_t i = 0; i < rms.size(); ++i) {
                if (b20 < 0 && rms[i] < bpk - 20) b20 = i * 0.05;
                if (b40 < 0 && rms[i] < bpk - 40) b40 = i * 0.05;
            }
            // linear regressions of the partial envelope: early (peak .. -15 dB) and late (second half)
            auto fit = [&](size_t a, size_t b) {
                double sx = 0, sy = 0, sxx = 0, sxy = 0; int k = 0;
                for (size_t i = a; i < b && i < env.size(); ++i) {
                    if (env[i] < pk - 75) break;
                    const double x = i * 0.05; sx += x; sy += env[i]; sxx += x * x; sxy += x * env[i]; ++k;
                }
                if (k < 3) return -1.0;
                const double slope = (k * sxy - sx * sy) / (k * sxx - sx * sx);
                return slope < 0 ? -60.0 / slope : -1.0;
            };
            size_t ipk = (size_t)(std::max_element(env.begin(), env.end()) - env.begin());
            size_t i15 = ipk;
            while (i15 < env.size() && env[i15] > pk - 15) ++i15;
            const double tEarly = fit(ipk, std::max(i15, ipk + 3));
            const double tLate = fit(env.size() / 2, env.size());
            std::printf("  note %3d  fund: -20dB %5.2fs -40dB %5.2fs  T60 early %5.1fs late %5.1fs | broadband -20dB %5.2fs -40dB %5.2fs\n",
                        note, t20, t40, tEarly, tLate, b20, b40);
        }
        // damper: release after 1 s
        for (int note : {36, 60, 84}) {
            Out o = render(p, {on(0.0, (float)note, 0.7f), off(1.0, (float)note)}, 3.0);
            auto m = mono(o);
            double before = 0, after = 0;
            for (int i = (int)(0.9 * kSr); i < (int)(1.0 * kSr); ++i) before += (double)m[(size_t)i] * m[(size_t)i];
            for (int i = (int)(1.15 * kSr); i < (int)(1.2 * kSr); ++i) after += (double)m[(size_t)i] * m[(size_t)i];
            std::printf("  damper note %3d: level 0.15-0.2 s after release %+6.1f dB\n", note, 10 * std::log10(2.0 * after / before + 1e-20));
        }
    }

    // ------------------------------------------------------------------ brightness vs velocity
    std::printf("\n== Attack spectral centroid (first 170 ms) vs velocity\n");
    {
        std::vector<float> p = dryParams();
        for (int note : {36, 60, 84}) {
            for (int model = 0; model < 4; model += 2) {
                p[FeltPiano::kModel] = (float)model;
                std::printf("  %-13s note %3d:", kModelNames[model], note);
                double prev = 0;
                bool mono_ok = true;
                for (float v : {0.1f, 0.3f, 0.5f, 0.7f, 0.9f, 1.0f}) {
                    Out o = render(p, {on(0.0, (float)note, v)}, 0.3);
                    const double c = centroid(mono(o), 0.0);
                    std::printf("  v%.1f %6.0f Hz", v, c);
                    if (c <= prev) mono_ok = false;
                    prev = c;
                }
                std::printf("  %s\n", mono_ok ? "rising" : "!! NOT rising");
                if (!mono_ok) ++gFailures;
            }
        }
        p[FeltPiano::kModel] = 0;
        std::printf("  contact time C4 (default): v0.2 %.2f ms, v0.8 %.2f ms, v1.0 %.2f ms\n", [&] {
            FeltPiano e; e.prepare(kSr, 32); e.setParams(p.data()); return e.contactTimeMs(60, 0.2f); }(),
            [&] { FeltPiano e; e.prepare(kSr, 32); e.setParams(p.data()); return e.contactTimeMs(60, 0.8f); }(),
            [&] { FeltPiano e; e.prepare(kSr, 32); e.setParams(p.data()); return e.contactTimeMs(60, 1.0f); }());
    }

    // ------------------------------------------------------------------ levels
    std::printf("\n== Levels (default params; target note v0.8 ~ -12 dBFS, 4-note chord <= -3 dBFS)\n");
    {
        for (int model = 0; model < 4; ++model) {
            std::vector<float> p = def;
            p[FeltPiano::kModel] = (float)model;
            std::printf("  %-13s", kModelNames[model]);
            float lo = 0, hi = -100;
            for (int note = 21; note <= 108; note += 6) {
                Out o = render(p, {on(0.0, (float)note, 0.8f)}, 1.0);
                const float pk = peakDb(o);
                lo = std::min(lo, pk); hi = std::max(hi, pk);
                std::printf(" %d:%5.1f", note, pk);
            }
            Out c = render(p, {on(0.0, 48, 0.8f), on(0.0, 55, 0.8f), on(0.0, 60, 0.8f), on(0.0, 64, 0.8f)}, 1.5);
            Out cf = render(p, {on(0.0, 36, 1.f), on(0.0, 48, 1.f), on(0.0, 55, 1.f), on(0.0, 64, 1.f)}, 1.5);
            std::printf(" | chord v0.8 %5.1f  chord ff %5.1f\n", peakDb(c), peakDb(cf));
            if (lo < -16.f || hi > -8.f) { std::printf("  !! single-note peak outside -12 +-4 dB\n"); ++gFailures; }
            if (peakDb(c) > -3.f) { std::printf("  !! chord too loud\n"); ++gFailures; }
        }
        std::vector<float> p = def;
        for (float v : {0.1f, 0.3f, 0.5f, 0.8f, 1.0f}) {
            Out o = render(p, {on(0.0, 60, v)}, 1.0);
            std::printf("  C4 v%.1f peak %6.1f dBFS\n", v, peakDb(o));
        }
    }

    // ------------------------------------------------------------------ mechanics, pedal resonance, body
    std::printf("\n== Mechanical noises / sympathetic resonance / cabinet (difference renders)\n");
    {
        auto diffPeak = [](const Out& a, const Out& b, double t0, double t1, double* rmsDb = nullptr) {
            float pk = 0.f; double e = 0; int n = 0;
            for (int i = (int)(t0 * kSr); i < (int)(t1 * kSr) && i < (int)a.L.size(); ++i) {
                const float d = 0.5f * ((a.L[(size_t)i] - b.L[(size_t)i]) + (a.R[(size_t)i] - b.R[(size_t)i]));
                pk = std::max(pk, std::fabs(d)); e += (double)d * d; ++n;
            }
            if (rmsDb) *rmsDb = 10 * std::log10(e / std::max(1, n) + 1e-20);
            return 20.f * std::log10(std::max(pk, 1e-9f));
        };
        for (float v : {0.3f, 0.8f}) {
            std::vector<float> p = def, q = def;
            q[FeltPiano::kMech] = 0.f;
            std::vector<Ev> ev = {on(0.0, 60, v), off(1.0, 60)};
            Out a = render(p, ev, 1.6), b = render(q, ev, 1.6);
            std::printf("  C4 v%.1f: note peak %6.1f dBFS | strike noise peak %6.1f dBFS | release noise peak %6.1f dBFS\n", v,
                        peakDb(b), diffPeak(a, b, 0.0, 0.2), diffPeak(a, b, 1.0, 1.3));
        }
        {
            std::vector<float> p = def, q = def;
            p[FeltPiano::kPedal] = 1.f; q[FeltPiano::kPedal] = 1.f; q[FeltPiano::kResonance] = 0.f;
            std::vector<Ev> ev = {on(0.0, 48, 0.7f), on(0.0, 55, 0.7f), on(0.0, 64, 0.7f)};
            Out a = render(p, ev, 4.0), b = render(q, ev, 4.0);
            double r1, r0;
            diffPeak(a, b, 0.5, 4.0, &r1);
            diffPeak(b, Out{std::vector<float>(b.L.size(), 0.f), std::vector<float>(b.L.size(), 0.f), 0.0}, 0.5, 4.0, &r0);
            std::printf("  pedal chord: sympathetic resonance rms %6.1f dB vs dry strings rms %6.1f dB (%+.1f dB)\n", r1, r0, r1 - r0);
        }
        {
            std::vector<float> p = def, q = def;
            q[FeltPiano::kBody] = 0.f;
            std::vector<Ev> ev = {on(0.0, 43, 0.7f)};
            Out a = render(p, ev, 2.0), b = render(q, ev, 2.0);
            double r1, r0;
            diffPeak(a, b, 0.0, 2.0, &r1);
            diffPeak(b, Out{std::vector<float>(b.L.size(), 0.f), std::vector<float>(b.L.size(), 0.f), 0.0}, 0.0, 2.0, &r0);
            std::printf("  G2 cabinet (body + early reflections) rms %6.1f dB vs without %6.1f dB (%+.1f dB)\n", r1, r0, r1 - r0);
        }
    }

    // ------------------------------------------------------------------ renders
    std::printf("\n== Renders\n");
    {
        // single notes across the range at three velocities
        std::vector<Ev> ev;
        double t = 0.2;
        for (int note = 21; note <= 108; note += 3) {
            for (float v : {0.3f, 0.6f, 0.9f}) {
                ev.push_back(on(t, (float)note, v));
                ev.push_back(off(t + 1.1, (float)note));
                t += 1.4;
            }
        }
        save("feutre_range.wav", render(def, ev, t + 1.5));
    }
    {
        std::vector<Ev> ev;
        double t = 0.2;
        for (float v : {0.05f, 0.15f, 0.3f, 0.45f, 0.6f, 0.75f, 0.9f, 1.0f}) {
            ev.push_back(on(t, 60, v));
            ev.push_back(off(t + 1.6, 60));
            t += 2.0;
        }
        save("feutre_velocities.wav", render(def, ev, t + 1.0));
    }
    auto frahm = [](bool pedalMoves) {
        // slow, intimate pattern: a repeated note over moving chords, soft dynamics
        std::vector<Ev> ev;
        const double beat = 60.0 / 66.0;
        const int chords[4][4] = {{45, 52, 57, 60}, {41, 48, 53, 57}, {36, 43, 52, 55}, {43, 50, 55, 59}};
        pnb::Rng r(77);
        double t = 0.3;
        for (int bar = 0; bar < 8; ++bar) {
            const int* c = chords[bar % 4];
            if (pedalMoves) { ev.push_back(par(t - 0.03, FeltPiano::kPedal, 0.f)); ev.push_back(par(t + 0.08, FeltPiano::kPedal, 1.f)); }
            for (int i = 0; i < 4; ++i) ev.push_back(on(t + 0.012 * i, (float)c[i], 0.32f + 0.08f * r.uni()));
            for (int i = 0; i < 4; ++i) ev.push_back(off(t + beat * 3.8, (float)c[i]));
            for (int k = 0; k < 8; ++k) {
                const double tk = t + k * beat * 0.5 + 0.01 * r.bi();
                const float note = (k % 4 == 3) ? 72.f : 69.f;
                ev.push_back(on(tk, note, 0.22f + 0.12f * r.uni() + (k == 0 ? 0.1f : 0.f)));
                ev.push_back(off(tk + beat * 0.42, note));
            }
            t += beat * 4.0;
        }
        return std::make_pair(ev, t + 5.0);
    };
    {
        auto f = frahm(true);
        save("feutre_frahm.wav", render(def, f.first, f.second));
        std::vector<float> p = def;
        p[FeltPiano::kModel] = FeltPiano::kFeutreEpais;
        p[FeltPiano::kFelt] = 0.85f;
        p[FeltPiano::kMech] = 0.75f;
        save("feutre_frahm_epais.wav", render(p, f.first, f.second));
    }
    {
        auto f = frahm(false);
        std::vector<float> p = def;
        save("feutre_pedal_off.wav", render(p, f.first, f.second));
        p[FeltPiano::kPedal] = 1.f;
        save("feutre_pedal_on.wav", render(p, f.first, f.second));
    }
    {
        // each model on the same short phrase
        std::vector<Ev> ev;
        const int ph[] = {48, 55, 60, 64, 67, 72, 76, 79, 84};
        double t = 0.2;
        for (int i = 0; i < 9; ++i) { ev.push_back(on(t, (float)ph[i], 0.45f + 0.05f * i)); ev.push_back(off(t + 0.5, (float)ph[i])); t += 0.32; }
        t += 0.3;
        for (int n : {36, 48, 55, 64, 67}) ev.push_back(on(t, (float)n, 0.75f));
        for (int n : {36, 48, 55, 64, 67}) ev.push_back(off(t + 3.0, (float)n));
        t += 3.5;
        ev.push_back(on(t, 33, 0.9f)); ev.push_back(off(t + 2.5, 33));
        ev.push_back(on(t + 0.6, 96, 0.6f)); ev.push_back(off(t + 1.5, 96));
        for (int model = 0; model < 4; ++model) {
            std::vector<float> p = def;
            p[FeltPiano::kModel] = (float)model;
            save(std::string("feutre_model_") + kModelNames[model] + ".wav", render(p, ev, t + 4.0));
        }
    }
    {
        // extremes / sweeps / stealing
        std::vector<float> p = def;
        std::vector<Ev> ev;
        double t = 0.1;
        ev.push_back(par(0, FeltPiano::kVoices, 3));
        for (int i = 0; i < 40; ++i) { ev.push_back(on(t, (float)(40 + (i * 7) % 40), 0.4f + 0.6f * ((i * 13) % 10) / 10.f)); t += 0.06; }
        ev.push_back(par(t, FeltPiano::kVoices, 16));
        ev.push_back(par(t, FeltPiano::kPedal, 1));
        for (int i = 0; i < 40; ++i) { ev.push_back(on(t, (float)(30 + (i * 5) % 60), 1.0f)); ev.push_back(off(t + 0.05, (float)(30 + (i * 5) % 60))); t += 0.03; }
        t += 1.0;
        ev.push_back(par(t, FeltPiano::kPedal, 0));
        // extreme notes and parameter sweeps on held notes
        ev.push_back(on(t, 0.f, 1.f)); ev.push_back(on(t + 0.2, 127.f, 1.f)); ev.push_back(on(t + 0.4, 60.5f, 1.f));
        const int sweep[] = {FeltPiano::kFelt, FeltPiano::kHardness, FeltPiano::kBright, FeltPiano::kProximity,
                             FeltPiano::kBody, FeltPiano::kWidth, FeltPiano::kMech};
        double ts = t + 0.6;
        for (int s : sweep) {
            for (int k = 0; k <= 10; ++k) {
                ev.push_back(par(ts + k * 0.05, s, (k % 2) ? 1.f : (s == FeltPiano::kBright ? -1.f : 0.f)));
                ev.push_back(on(ts + k * 0.05, 50.f + k, 0.9f));
                ev.push_back(off(ts + k * 0.05 + 0.04, 50.f + k));
            }
            ev.push_back(par(ts + 0.6, s, def[(size_t)s]));
            ts += 0.7;
        }
        ev.push_back(par(ts, FeltPiano::kDetune, 8.f));
        ev.push_back(par(ts, FeltPiano::kSustain, 3.f));
        for (int n : {28, 40, 52, 64, 76, 88}) ev.push_back(on(ts + 0.01, (float)n, 1.f));
        for (int k = 0; k < 24; ++k) ev.push_back(on(ts + 1.0 + k * 0.045, 64.f, 0.3f + 0.7f * (k % 3) / 2.f));  // fast repetition
        ev.push_back(par(ts + 2.5, FeltPiano::kModel, 3));
        for (int n : {28, 40, 52, 64, 76, 88}) ev.push_back(off(ts + 4.0, (float)n));
        ev.push_back(off(ts + 4.0, 64.f));
        save("feutre_extremes.wav", render(p, ev, ts + 7.0));
    }

    // ------------------------------------------------------------------ other sample rates
    std::printf("\n== Other internal rates (C2/C4/C7 at v0.8): tuning and level\n");
    for (int sr : {44100, 96000, 192000, 384000}) {
        std::vector<float> p = dryParams();
        FeltPiano probe;
        probe.prepare(sr, 32);
        probe.setParams(p.data());
        std::printf("  %6d Hz:", sr);
        for (int note : {36, 60, 96}) {
            Out o = render(p, {on(0.0, (float)note, 0.8f)}, 1.2, sr);
            bool fin = true;
            for (float v : o.L) if (!std::isfinite(v)) fin = false;
            // tuning via resample-free DFT at the true rate
            std::vector<float> m = mono(o);
            const double fe = probe.expectedFundamental((float)note);
            double best = fe, bestM = -1;
            for (double c = -10; c <= 10; c += 0.1) {
                const double f = fe * std::pow(2.0, c / 1200.0);
                const double mg = dftMag(m, f, 0.05, 1.15, sr);
                if (mg > bestM) { bestM = mg; best = f; }
            }
            std::printf("  n%d %+5.2f ct pk %5.1f dB %s", note, 1200 * std::log2(best / fe), peakDb(o), fin ? "" : "NaN!");
            if (!fin) ++gFailures;
        }
        std::printf("\n");
    }

    // ------------------------------------------------------------------ CPU
    std::printf("\n== CPU (10 sustained voices, pedal down, re-strikes)\n");
    for (int quality : {0, 1}) {
        std::vector<float> p = def;
        p[FeltPiano::kPedal] = 1.f;
        p[FeltPiano::kVoices] = 10.f;
        std::vector<Ev> ev;
        const int notes[10] = {36, 43, 48, 52, 55, 60, 64, 67, 71, 76};
        for (int r = 0; r < 10; ++r)
            for (int i = 0; i < 10; ++i) ev.push_back(on(r * 2.0 + 0.01 * i, (float)notes[i], 0.5f + 0.05f * (float)((i + r) % 8)));
        const double secs = 20.0;
        Out o = render(p, ev, secs, kSr, quality);
        std::printf("  quality %d: %.3f s CPU for %.1f s audio -> %.2f %% of one core (%.2f %% per voice)\n", quality, o.cpu,
                    secs, 100.0 * o.cpu / secs, 10.0 * o.cpu / secs);
    }
    {
        // single-voice cost in the most expensive register (all 64 partials x 3 strings)
        std::vector<float> p = def;
        p[FeltPiano::kPedal] = 1.f;
        Out o = render(p, {on(0.0, 52, 1.f)}, 10.0);
        std::printf("  one E3 voice ff: %.3f %% of one core\n", 100.0 * o.cpu / 10.0);
    }

    std::printf("\n%s (%d issue%s)\n", gFailures ? "FAILURES" : "ALL OK", gFailures, gFailures == 1 ? "" : "s");
    return gFailures ? 1 : 0;
}
