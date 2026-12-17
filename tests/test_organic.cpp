// Penombre — the organic layer (organic/Organic.h): per-note variation, per-key individuality, slow drift.
#include <cmath>
#include <complex>
#include <cstdio>
#include <vector>

#include "organic/Organic.h"

using namespace pnb;
static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; std::printf("FAIL: " __VA_ARGS__); std::printf("\n"); } } while (0)

struct Stat {
    double s = 0, s2 = 0, mn = 1e30, mx = -1e30;
    int n = 0;
    void add(double x) { s += x; s2 += x * x; mn = std::min(mn, x); mx = std::max(mx, x); ++n; }
    double mean() const { return s / n; }
    double sd() const { return std::sqrt(std::max(0.0, s2 / n - mean() * mean())); }
};
static double corr(const std::vector<double>& a, const std::vector<double>& b) {
    double ma = 0, mb = 0;
    for (size_t i = 0; i < a.size(); ++i) { ma += a[i]; mb += b[i]; }
    ma /= a.size(); mb /= b.size();
    double ab = 0, aa = 0, bb = 0;
    for (size_t i = 0; i < a.size(); ++i) { ab += (a[i] - ma) * (b[i] - mb); aa += (a[i] - ma) * (a[i] - ma); bb += (b[i] - mb) * (b[i] - mb); }
    return ab / std::sqrt(aa * bb);
}

int main() {
    const int N = 20000;
    // ---- deterministic for a seed (and two seeds are two instruments)
    {
        Organic a, b, c;
        a.setInstrument(42);
        b.setInstrument(42);
        c.setInstrument(43);
        bool same = true, differ = false;
        for (int k = 0; k < 200; ++k) {
            const float note = 40.f + (float)(k % 40);
            const NoteVariation x = a.note(note, 0.7f), y = b.note(note, 0.7f), z = c.note(note, 0.7f);
            same &= x.pitchCents == y.pitchCents && x.velocity == y.velocity && x.seed == y.seed && x.delay == y.delay;
            differ |= x.pitchCents != z.pitchCents;
            same &= a.keyCents(note) == b.keyCents(note);
        }
        CHECK(same, "same seed, same notes: different variations");
        CHECK(differ, "two seeds give the same instrument");
        Drift d1, d2;
        d1.prepare(48000, 0.2f, 7);
        d2.prepare(48000, 0.2f, 7);
        bool sameD = true;
        for (int k = 0; k < 1000; ++k) sameD &= d1.tick(64) == d2.tick(64);
        CHECK(sameD, "drift not deterministic");
    }
    // ---- life 0: a machine (no per-note deviation); the key errors remain (they belong to the instrument)
    {
        Organic o;
        o.setInstrument(5);
        o.setParams(0.f, 30.f);
        bool flat = true;
        for (int k = 0; k < 500; ++k) {
            const NoteVariation v = o.note(60.f, 0.8f);
            flat &= v.pitchCents == 0.f && v.velocity == 1.f && v.position == 0.f && v.hardness == 0.f && v.brightness == 0.f &&
                    v.decay == 1.f && v.delay == 0.f && v.pan == 0.f && v.spread == 1.f && v.noise == 0.f;
        }
        CHECK(flat, "life 0 still varies the notes");
        CHECK(o.keyCents(61.f) != 0.f, "key errors vanished at life 0");
    }
    // ---- magnitudes at life 50 % (sigma = life x the coefficients of Organic::note, Gaussian clipped at 2.5 sigma)
    {
        Organic o;
        o.setInstrument(11);
        o.setParams(50.f, 30.f);
        Stat pc, ve, hd, br, po, de, dl, pa, sp, no;
        std::vector<double> vv, hh, bb;
        for (int k = 0; k < N; ++k) {
            const NoteVariation v = o.note(48.f + (float)(k % 36), 0.7f);
            pc.add(v.pitchCents); ve.add(v.velocity); hd.add(v.hardness); br.add(v.brightness); po.add(v.position);
            de.add(v.decay); dl.add(v.delay); pa.add(v.pan); sp.add(v.spread); no.add(v.noise);
            vv.push_back(v.velocity); hh.push_back(v.hardness); bb.push_back(v.brightness);
        }
        const double a = 0.5, clip = 0.985;  // a 2.5-sigma clip keeps 98.5 % of the standard deviation
        struct Row { const char* name; const Stat& s; double sigma; double mean; };
        const Row rows[] = {
            {"pitch (cents)", pc, a * 1.0, 0.0},
            {"velocity (x)", ve, a * 0.06, 1.0},
            {"hardness", hd, a * std::hypot(0.04, 0.02), 0.0},
            {"brightness", br, a * std::hypot(0.035, 0.015), 0.0},
            {"position", po, a * 0.015, 0.0},
            {"decay (x)", de, a * 0.045, 1.0},
            {"pan", pa, a * 0.03, 0.0},
            {"spread (x)", sp, a * 0.12, 1.0},
            {"noise", no, a * 0.08, 0.0},
        };
        std::printf("life 50 %%, %d notes:\n", N);
        for (const Row& r : rows) {
            std::printf("  %-14s mean %+8.4f  sd %.4f (expected %.4f)  range %+.4f .. %+.4f\n", r.name, r.s.mean(), r.s.sd(),
                        r.sigma * clip, r.s.mn, r.s.mx);
            CHECK(std::fabs(r.s.sd() / (r.sigma * clip) - 1.0) < 0.06, "%s: sd %.4f, expected %.4f", r.name, r.s.sd(), r.sigma * clip);
            CHECK(std::fabs(r.s.mean() - r.mean) < 0.05 * r.sigma + 1e-9, "%s: mean %.4f", r.name, r.s.mean());
        }
        // delay: |gaussian| x 2.5 ms x life: mean sigma sqrt(2/pi), never negative, at most 2.5 sigma
        const double dMean = a * 0.0025 * std::sqrt(2.0 / M_PI);
        std::printf("  %-14s mean %.5f s (expected %.5f)  max %.5f s\n", "delay", dl.mean(), dMean, dl.mx);
        CHECK(std::fabs(dl.mean() / dMean - 1.0) < 0.06 && dl.mn >= 0.0 && dl.mx <= a * 0.0025 * 2.5 + 1e-9, "delay statistics");
        CHECK(pc.mx <= 2.5 * a + 1e-6 && pc.mn >= -2.5 * a - 1e-6, "pitch deviation beyond 2.5 sigma");
        CHECK(std::fabs(pc.mx) < 2.0, "pitch deviation at life 50 %% reaches %.2f cents (< 2 cents)", pc.mx);
        // a note played harder than meant is also harder and brighter
        const double cvh = corr(vv, hh), cvb = corr(vv, bb);
        std::printf("  correlation velocity / hardness %.3f (expected %.3f), velocity / brightness %.3f (expected %.3f)\n", cvh,
                    0.02 / std::hypot(0.04, 0.02), cvb, 0.015 / std::hypot(0.035, 0.015));
        CHECK(cvh > 0.35 && cvh < 0.55, "velocity / hardness correlation %.3f", cvh);
        CHECK(cvb > 0.28 && cvb < 0.5, "velocity / brightness correlation %.3f", cvb);
        // life 100 %: twice the spread
        Organic o2;
        o2.setInstrument(11);
        o2.setParams(100.f, 30.f);
        Stat p2;
        for (int k = 0; k < N; ++k) p2.add(o2.note(60.f, 0.7f).pitchCents);
        CHECK(std::fabs(p2.sd() / pc.sd() - 2.0) < 0.1, "life 100 %% / 50 %%: %.2f", p2.sd() / pc.sd());
    }
    // ---- the instrument's own key errors grow with wear
    {
        double prev = 0;
        for (float wear : {0.f, 30.f, 100.f}) {
            Stat s, b, d, sp;
            for (int inst = 0; inst < 40; ++inst) {
                Organic o;
                o.setInstrument(1000u + (uint32_t)inst);
                o.setParams(50.f, wear);
                for (int k = 21; k <= 108; ++k) {
                    s.add(o.keyCents((float)k));
                    b.add(o.keyBrightness((float)k));
                    d.add(o.keyDecay((float)k));
                    sp.add(o.keySpread((float)k));
                }
            }
            const double expect = (0.6 + 3.4 * wear / 100.0) * 0.985;
            std::printf("wear %3.0f %%: key tuning sd %.2f cents (expected %.2f), brightness sd %.4f, decay sd %.4f, spread sd %.3f\n",
                        wear, s.sd(), expect, b.sd(), d.sd(), sp.sd());
            CHECK(std::fabs(s.sd() / expect - 1.0) < 0.08, "keyCents sd %.2f at wear %.0f %%", s.sd(), wear);
            CHECK(s.sd() > prev, "keyCents does not grow with wear");
            prev = s.sd();
            if (wear == 0.f) CHECK(b.sd() == 0.0 && d.sd() == 0.0, "a new instrument has no uneven brightness / decay");
        }
        Organic o;
        o.setInstrument(3);
        o.setParams(50.f, 50.f);
        CHECK(o.keyCents(60.4f) == o.keyCents(60.f), "a fractional pitch belongs to its key");
        CHECK(o.keyGauss(60.f, 1u) != o.keyGauss(60.f, 2u), "salts are independent");
    }
    // ---- memory: a repeated, loud note leaves its key "used"; it rests again with time
    {
        Organic o;
        o.setInstrument(9);
        CHECK(o.memory(60.f) == 0.f, "a rested key");
        for (int k = 0; k < 10; ++k) o.note(60.f, 1.f);
        const float m = o.memory(60.f);
        CHECK(m > 1.f && m <= 1.5f, "memory after repeated loud notes %.2f", m);
        o.advance(48000 * 3, 48000.0);
        CHECK(o.memory(60.f) < 0.2f * m && o.memory(61.f) == 0.f, "memory decay %.3f", o.memory(60.f));
    }
    // ---- drift: bounded, smooth, its energy at low frequency
    {
        const double sr = 48000.0;
        const int block = 64;
        const double fs = sr / block;  // one value per block
        const float rate = 0.2f;
        Drift d;
        d.prepare(sr, rate, 99);
        const int M = 1 << 17;  // about 175 s
        std::vector<std::complex<double>> x((size_t)M);
        double mn = 1e9, mx = -1e9, mean = 0;
        for (int k = 0; k < M; ++k) {
            const float v = d.tick(block);
            mn = std::min(mn, (double)v);
            mx = std::max(mx, (double)v);
            x[(size_t)k] = v;
            mean += v;
        }
        mean /= M;
        for (auto& v : x) v -= mean;
        // FFT (radix 2)
        for (size_t i = 1, j = 0; i < (size_t)M; ++i) {
            size_t bit = (size_t)M >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap(x[i], x[j]);
        }
        for (size_t len = 2; len <= (size_t)M; len <<= 1) {
            const std::complex<double> wl = std::polar(1.0, -2 * M_PI / (double)len);
            for (size_t i = 0; i < (size_t)M; i += len) {
                std::complex<double> w(1);
                for (size_t j = 0; j < len / 2; ++j) {
                    const auto u = x[i + j], v = x[i + j + len / 2] * w;
                    x[i + j] = u + v;
                    x[i + j + len / 2] = u - v;
                    w *= wl;
                }
            }
        }
        double total = 0, below1 = 0, above5 = 0;
        for (int k = 1; k < M / 2; ++k) {
            const double f = k * fs / M, p = std::norm(x[(size_t)k]);
            total += p;
            if (f < 1.0) below1 += p;
            if (f > 5.0) above5 += p;
        }
        std::printf("drift (rate %.1f Hz): range %+.2f .. %+.2f, energy below 1 Hz %.1f %%, above 5 Hz %.4f %%\n", rate, mn, mx,
                    100 * below1 / total, 100 * above5 / total);
        CHECK(mn >= -1.0 && mx <= 1.0, "drift out of -1..1");
        CHECK(mx - mn > 0.3, "drift does not move (%.2f)", mx - mn);
        CHECK(below1 / total > 0.9, "drift energy not at low frequency (%.2f below 1 Hz)", below1 / total);
        CHECK(above5 / total < 0.002, "drift has fast components (%.4f above 5 Hz)", above5 / total);
        // the same drift computed with different block sizes stays a slow signal (no step artefacts)
        Drift e;
        e.prepare(sr, rate, 99);
        float prev = e.tick(32), maxStep = 0;
        for (int k = 0; k < 200000; ++k) { const float v = e.tick(32); maxStep = std::max(maxStep, std::fabs(v - prev)); prev = v; }
        std::printf("drift: largest change per 32-sample block %.5f\n", maxStep);
        CHECK(maxStep < 0.01f, "drift jumps (%.4f per block)", maxStep);
    }
    std::printf("%s (%d)\n", fails ? "FAILED" : "ALL PASSED", fails);
    return fails ? 1 : 0;
}
