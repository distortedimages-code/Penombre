// Penombre — offline tests / renders for the "Ondes" engine.
// Build: g++ -std=c++17 -O2 -Wall -Wextra -I/home/user/Penombre tests/engines/test_ondes.cpp core/src/engines/Ondes.cpp
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "../../core/src/dsp/Oversampler.h"
#include "../../core/src/engines/Ondes.h"
#include "../TestUtil.h"

using pnb::Ondes;

namespace {

const std::string kOut = "/home/user/Penombre/renders/";
constexpr int kHostSr = 48000;
constexpr int kHostBlock = 32;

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
    return pnbtest::defaultParams([](pnb::ParamBuilder& b) { Ondes::addParams(b); }, layout, "t1.ondes.");
}

Render render(std::vector<float> params, std::vector<Ev> ev, double seconds, int quality = 1) {
    Ondes eng;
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
    size_t ei = 0;
    std::sort(ev.begin(), ev.end(), [](const Ev& x, const Ev& y) { return x.t < y.t; });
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

float peakDb(const std::vector<float>& x, double t0, double t1) {
    float p = 0.f;
    const size_t a = (size_t)(t0 * kHostSr), b = std::min(x.size(), (size_t)(t1 * kHostSr));
    for (size_t i = a; i < b; ++i) p = std::max(p, std::fabs(x[i]));
    return 20.f * std::log10(std::max(p, 1e-9f));
}
float rmsDb(const std::vector<float>& x, double t0, double t1) {
    double s = 0.0;
    const size_t a = (size_t)(t0 * kHostSr), b = std::min(x.size(), (size_t)(t1 * kHostSr));
    for (size_t i = a; i < b; ++i) s += (double)x[i] * x[i];
    return 10.f * (float)std::log10(std::max(s / std::max<size_t>(1, b - a), 1e-20));
}

/// Mean (vibrato-centred) frequency of the partial near fNom: power-weighted centroid of a fine
/// Hann-windowed DFT over +-120 cents. Returns the deviation in cents.
double partialCents(const std::vector<float>& x, double t0, double t1, double fNom) {
    const size_t a = (size_t)(t0 * kHostSr), b = std::min(x.size(), (size_t)(t1 * kHostSr));
    const size_t n = b - a;
    std::vector<double> w(n);
    for (size_t i = 0; i < n; ++i) w[i] = (double)x[a + i] * (0.5 - 0.5 * std::cos(2.0 * M_PI * (double)i / (double)(n - 1)));
    std::vector<double> cents, pw;
    double pmax = 0.0;
    for (double c = -120.0; c <= 120.0; c += 0.5) {
        const double f = fNom * std::pow(2.0, c / 1200.0);
        const double dw = 2.0 * M_PI * f / kHostSr;
        double re = 0.0, im = 0.0, cr = 1.0, ci = 0.0;
        const double sr = std::cos(dw), si = -std::sin(dw);
        for (size_t i = 0; i < n; ++i) {
            re += w[i] * cr; im += w[i] * ci;
            const double t = cr * sr - ci * si; ci = cr * si + ci * sr; cr = t;
        }
        const double p = re * re + im * im;
        cents.push_back(c); pw.push_back(p);
        pmax = std::max(pmax, p);
    }
    double s = 0.0, sw = 0.0;
    for (size_t i = 0; i < pw.size(); ++i) if (pw[i] > pmax * 1e-3) { s += pw[i] * cents[i]; sw += pw[i]; }
    return sw > 0.0 ? s / sw : 0.0;
}

std::vector<float> mono(const Render& r) {
    std::vector<float> m(r.L.size());
    for (size_t i = 0; i < m.size(); ++i) m[i] = 0.5f * (r.L[i] + r.R[i]);
    return m;
}

void setOnly(std::vector<float>& p, int first, int last, int keep, float v = 1.f) {
    for (int i = first; i <= last; ++i) p[(size_t)i] = 0.f;
    p[(size_t)keep] = v;
}

}  // namespace

int main() {
    pnb::ScopedNoDenormals ftz;
    int failures = 0;
    const std::vector<float> def = defaults();
    if ((int)def.size() != Ondes::kNumParams) { std::printf("param count mismatch\n"); return 1; }
    std::printf("Ondes: %d params\n", (int)def.size());

    // ---------------------------------------------------------------- calibration: single note v=0.8
    {
        std::vector<Ev> ev = {{0.1, 0, 69.f, 0.8f}, {2.6, 1, 69.f, 0.f}};
        Render r = render(def, ev, 4.0);
        save("ondes_calib_a4", r);
        std::printf("  calibration A4 v0.8 peak %.2f dBFS (target -12 +-3)\n", std::max(peakDb(r.L, 0, 4), peakDb(r.R, 0, 4)));
        const float pk = std::max(peakDb(r.L, 0, 4), peakDb(r.R, 0, 4));
        if (pk < -15.f || pk > -9.f) { std::printf("  !! calibration out of range\n"); ++failures; }
    }

    // ---------------------------------------------------------------- slow melody with ribbon glissandi
    {
        std::vector<float> p = def;
        p[Ondes::pMode] = 1.f;
        p[Ondes::pRuban] = 0.35f;
        p[Ondes::pVibrato] = 0.38f;
        p[Ondes::pPalme] = 0.35f;
        p[Ondes::pResonance] = 0.3f;
        // (note, start, end) — overlaps make legato glissandi
        const float mel[][3] = {{64, 0.2f, 1.6f}, {71, 1.5f, 3.2f}, {69, 3.1f, 4.0f}, {67, 3.95f, 4.8f}, {76, 4.7f, 7.4f},
                                {74, 7.6f, 8.6f}, {72, 8.5f, 9.4f}, {71, 9.3f, 10.2f}, {64, 10.1f, 13.0f}};
        std::vector<Ev> ev;
        for (auto& m : mel) { ev.push_back({m[1], 0, m[0], 0.75f}); ev.push_back({m[2], 1, m[0], 0.f}); }
        Render r = render(p, ev, 15.0);
        save("ondes_melodie_ruban", r);
        std::printf("  realtime factor (2x oversampled): %.1fx (%.2f %% of a core)\n", 15.0 / r.cpuSeconds, 100.0 * r.cpuSeconds / 15.0);
    }

    // ---------------------------------------------------------------- each timbre alone
    {
        const char* names[] = {"onde", "creux", "gambe", "nasillard", "octaviant", "souffle"};
        for (int t = 0; t < 6; ++t) {
            std::vector<float> p = def;
            setOnly(p, Ondes::pOnde, Ondes::pSouffle, Ondes::pOnde + t);
            p[Ondes::pResonance] = 0.f; p[Ondes::pPalme] = 0.f; p[Ondes::pMetallique] = 0.f; p[Ondes::pPrincipal] = 1.f;
            std::vector<Ev> ev = {{0.1, 0, 45.f, 0.8f}, {2.1, 1, 45.f, 0.f}, {2.4, 0, 57.f, 0.8f}, {4.4, 1, 57.f, 0.f},
                                  {4.7, 0, 69.f, 0.8f}, {6.7, 1, 69.f, 0.f}, {7.0, 0, 81.f, 0.8f}, {9.0, 1, 81.f, 0.f}};
            Render r = render(p, ev, 9.6);
            save(std::string("ondes_timbre_") + names[t], r);
        }
    }

    // ---------------------------------------------------------------- each diffuseur alone (+ tail check)
    {
        const char* names[] = {"principal", "resonance", "metallique", "palme"};
        for (int d = 0; d < 4; ++d) {
            std::vector<float> p = def;
            setOnly(p, Ondes::pPrincipal, Ondes::pPalme, Ondes::pPrincipal + d);
            p[Ondes::pVibrato] = 0.35f;
            std::vector<Ev> ev = {{0.1, 0, 62.f, 0.8f}, {1.0, 0, 69.f, 0.8f}, {1.05, 1, 62.f, 0.f}, {2.0, 0, 65.f, 0.8f},
                                  {2.05, 1, 69.f, 0.f}, {3.5, 1, 65.f, 0.f}};
            Render r = render(p, ev, 9.0);
            save(std::string("ondes_diffuseur_") + names[d], r);
            const auto m = mono(r);
            std::printf("    %-10s peak %6.1f dB | note rms %6.1f dB | tail rms 0.5-1.5s after off %6.1f dB, 3-4s %6.1f dB\n", names[d],
                        peakDb(m, 0, 9), rmsDb(m, 2.5, 3.5), rmsDb(m, 4.0, 5.0), rmsDb(m, 6.5, 7.5));
        }
    }

    // ---------------------------------------------------------------- keyboard staccato
    {
        std::vector<float> p = def;
        p[Ondes::pMode] = 0.f;
        p[Ondes::pAttaque] = 0.008f;
        p[Ondes::pRelache] = 0.06f;
        p[Ondes::pVibrato] = 0.15f;
        p[Ondes::pCreux] = 0.4f;
        std::vector<Ev> ev;
        const float seq[] = {60, 62, 64, 65, 67, 69, 71, 72, 71, 69, 67, 65, 64, 62, 60};
        for (int i = 0; i < 15; ++i) {
            const double t = 0.1 + 0.2 * i;
            ev.push_back({t, 0, seq[i], 0.5f + 0.4f * (float)((i * 7) % 5) / 4.f});
            ev.push_back({t + 0.09, 1, seq[i], 0.f});
        }
        Render r = render(p, ev, 4.0);
        save("ondes_clavier_staccato", r);
    }

    // ---------------------------------------------------------------- tuning (vibrato-centred)
    {
        std::vector<float> p = def;
        setOnly(p, Ondes::pOnde, Ondes::pSouffle, Ondes::pOnde);
        setOnly(p, Ondes::pPrincipal, Ondes::pPalme, Ondes::pPrincipal);
        p[Ondes::pVibrato] = 0.4f;
        double worst = 0.0, meanAbs = 0.0;
        const float notes[] = {36, 48, 57, 69, 76, 84, 96};
        int cnt = 0;
        for (int q = 0; q <= 1; ++q) {
            for (float nt : notes) {
                std::vector<Ev> ev = {{0.05, 0, nt, 0.8f}};
                Render r = render(p, ev, 4.5, q);
                const double c = partialCents(mono(r), 1.5, 4.5, pnb::midiToHz(nt));
                worst = std::max(worst, std::fabs(c));
                meanAbs += std::fabs(c);
                ++cnt;
                std::printf("    tuning q%d note %3.0f : %+6.2f cents\n", q, nt, c);
            }
        }
        std::printf("  tuning: mean |err| %.2f cents, worst %.2f cents\n", meanAbs / cnt, worst);
        if (worst > 3.0) ++failures;
    }


    // ---------------------------------------------------------------- glide: constant time per interval
    {
        std::vector<float> p = def;
        setOnly(p, Ondes::pOnde, Ondes::pSouffle, Ondes::pOnde);
        setOnly(p, Ondes::pPrincipal, Ondes::pPalme, Ondes::pPrincipal);
        p[Ondes::pVibrato] = 0.f; p[Ondes::pIrregularite] = 0.f; p[Ondes::pRuban] = 0.3f; p[Ondes::pMode] = 1.f;
        std::vector<Ev> ev = {{0.1, 0, 60.f, 0.8f}, {1.0, 0, 62.f, 0.8f}, {1.02, 1, 60.f, 0.f}, {2.0, 0, 72.f, 0.8f},
                              {2.02, 1, 62.f, 0.f}, {3.0, 0, 60.f, 0.8f}, {3.02, 1, 72.f, 0.f}, {4.0, 0, 84.f, 0.8f},
                              {4.02, 1, 60.f, 0.f}, {5.0, 1, 84.f, 0.f}};
        Render r = render(p, ev, 5.6);
        save("ondes_glissando_test", r);
    }

    // ---------------------------------------------------------------- finger vibrato (pitch track analysed offline)
    {
        std::vector<float> p = def;
        setOnly(p, Ondes::pOnde, Ondes::pSouffle, Ondes::pOnde);
        setOnly(p, Ondes::pPrincipal, Ondes::pPalme, Ondes::pPrincipal);
        p[Ondes::pVibrato] = 0.35f; p[Ondes::pVibDelai] = 0.4f; p[Ondes::pIrregularite] = 0.5f;
        std::vector<Ev> ev = {{0.1, 0, 69.f, 0.8f}, {6.1, 1, 69.f, 0.f}, {6.6, 0, 64.f, 0.8f}, {9.0, 0, 67.f, 0.8f},
                              {9.05, 1, 64.f, 0.f}, {12.0, 1, 67.f, 0.f}};
        Render r = render(p, ev, 12.8);
        save("ondes_vibrato_test", r);
    }

    // ---------------------------------------------------------------- aliasing (eco = no oversampling)
    {
        std::vector<float> p = def;
        setOnly(p, Ondes::pOnde, Ondes::pSouffle, Ondes::pNasillard);
        p[Ondes::pGambe] = 1.f;
        p[Ondes::pBrillance] = 1.f;
        setOnly(p, Ondes::pPrincipal, Ondes::pPalme, Ondes::pPalme, 0.f);   // no diffuseur colouring: raw source
        p[Ondes::pPrincipal] = 1.f;
        p[Ondes::pVibrato] = 0.f; p[Ondes::pIrregularite] = 0.f;
        double worst = -200.0;
        for (float nt : {84.f, 96.f, 103.f}) {
            std::vector<Ev> ev = {{0.05, 0, nt, 1.f}};
            Render r = render(p, ev, 1.6, 0);
            const auto m = mono(r);
            // spectrum 0.5..1.5 s: energy away from harmonics vs total
            const size_t a = (size_t)(0.5 * kHostSr), n = (size_t)kHostSr;
            const double f0 = pnb::midiToHz(nt);
            double tot = 0.0, off = 0.0;
            for (double f = 20.0; f < 23900.0; f += 2.0) {
                double re = 0, im = 0;
                const double dw = 2.0 * M_PI * f / kHostSr;
                for (size_t i = 0; i < n; i += 1) {
                    const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * (double)i / (double)(n - 1));
                    re += w * m[a + i] * std::cos(dw * (double)i);
                    im -= w * m[a + i] * std::sin(dw * (double)i);
                }
                const double pw = re * re + im * im;
                tot += pw;
                const double h = f / f0;
                if (std::fabs(h - std::round(h)) * f0 > 12.0) off += pw;
            }
            const double db = 10.0 * std::log10(off / tot + 1e-30);
            worst = std::max(worst, db);
            std::printf("    aliasing eco note %3.0f (f0 %.0f Hz): non-harmonic energy %.1f dB\n", nt, f0, db);
        }
        if (worst > -60.0) { std::printf("  !! aliasing too high\n"); ++failures; }
    }

    // ---------------------------------------------------------------- parameter sweeps to extremes
    {
        std::vector<float> p = def;
        std::vector<Ev> ev = {{0.05, 0, 48.f, 1.f}};
        for (int k = 0; k < 60; ++k) {
            const double t = 0.1 + 0.1 * k;
            ev.push_back({t, 2, (float)Ondes::pBrillance, (k % 2) ? 1.f : 0.f});
            ev.push_back({t, 2, (float)Ondes::pOctave, (float)((k % 5) - 2)});
            ev.push_back({t, 2, (float)Ondes::pVibrato, (k % 3) ? 1.f : 0.f});
            ev.push_back({t, 2, (float)Ondes::pExpression, (k % 4) * 0.33f});
            ev.push_back({t, 2, (float)(Ondes::pOnde + k % 5), (k % 2) ? 1.f : 0.f});
            ev.push_back({t, 2, (float)(Ondes::pPrincipal + k % 4), (k % 3) ? 1.f : 0.f});
        }
        ev.push_back({6.3, 1, 48.f, 0.f});
        Render r = render(p, ev, 9.0);
        save("ondes_extremes", r);
        if (!pnbtest::stats(r.L).finite || pnbtest::stats(r.L).peak > 1.5f) { std::printf("  !! extremes unstable\n"); ++failures; }
    }

    // ---------------------------------------------------------------- random fuzzing (NaN/Inf, bounds, silence)
    {
        pnb::ParamLayout layout;
        pnb::ParamBuilder b(layout, "t1.ondes.", "T1", "Test");
        Ondes::addParams(b);
        pnb::Rng rng(1234);
        bool ok = true;
        float worstPeak = 0.f;
        for (int run = 0; run < 6 && ok; ++run) {
            Ondes eng;
            const int factor = eng.oversampling(run % 3);
            eng.prepare(kHostSr * factor, kHostBlock * factor);
            std::vector<float> p = def;
            std::vector<float> bl((size_t)(kHostBlock * factor)), br((size_t)(kHostBlock * factor));
            for (int blk = 0; blk < 48000 * 8 / kHostBlock; ++blk) {
                if (rng.chance(0.05f)) {
                    const int i = rng.range(Ondes::kNumParams);
                    p[(size_t)i] = layout.toPlain(i, rng.uni());
                }
                if (rng.chance(0.02f)) eng.noteOn(24.f + rng.uni() * 84.f, rng.uni());
                if (rng.chance(0.02f)) eng.noteOff(24.f + (float)rng.range(84));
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
            else std::printf("    fuzz run %d: silent %.1f s after all-notes-off\n", run, (double)blocks * kHostBlock / kHostSr);
        }
        std::printf("  fuzz: %s, worst peak %.2f dBFS\n", ok ? "finite" : "FAILED", 20.0 * std::log10(std::max(worstPeak, 1e-9f)));
        if (!ok || worstPeak > 4.f) ++failures;
    }

    // ---------------------------------------------------------------- CPU (engine only, all diffuseurs on)
    for (int q = 0; q <= 1; ++q) {
        std::vector<float> p = def;
        p[Ondes::pGambe] = 0.5f; p[Ondes::pOctaviant] = 0.3f; p[Ondes::pSouffle] = 0.2f;
        p[Ondes::pResonance] = 1.f; p[Ondes::pMetallique] = 1.f; p[Ondes::pPalme] = 1.f;
        Ondes eng;
        const int factor = eng.oversampling(q);
        eng.prepare(kHostSr * factor, kHostBlock * factor);
        eng.setParams(p.data());
        std::vector<float> bl((size_t)(kHostBlock * factor)), br((size_t)(kHostBlock * factor));
        eng.noteOn(40.f, 0.8f);   // low note: maximum number of partials
        const int blocks = 48000 * 10 / kHostBlock;
        pnbtest::Timer t;
        for (int blk = 0; blk < blocks; ++blk) {
            eng.setParams(p.data());
            std::fill(bl.begin(), bl.end(), 0.f);
            std::fill(br.begin(), br.end(), 0.f);
            eng.process(bl.data(), br.data(), kHostBlock * factor);
        }
        const double sec = t.seconds();
        std::printf("  CPU quality %d (x%d): %.2f %% of a core (realtime x%.0f), all diffuseurs, 128 partials\n", q, factor,
                    100.0 * sec / 10.0, 10.0 / sec);
    }

    std::printf("%s (%d failure(s))\n", failures ? "FAILED" : "OK", failures);
    return failures ? 1 : 0;
}
