// Penombre — tests and renders for the "Archet" bowed-string engine.
//   g++ -std=c++17 -O2 -Wall -Wextra -I/home/user/Penombre tests/engines/test_archet.cpp
//       core/src/engines/BowedString.cpp -o test_archet && ./test_archet [quick]
#include <algorithm>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#include "../../core/src/dsp/Oversampler.h"
#include "../../core/src/engines/BowedString.h"
#include "../TestUtil.h"

namespace {

using namespace pnb;
using BS = BowedString;

const std::string kOut = "/home/user/Penombre/renders/";
int gFail = 0;
bool gQuick = false;

#define CHECK(cond, ...)                         \
    do {                                         \
        if (!(cond)) {                           \
            std::printf("  ** FAIL: ");          \
            std::printf(__VA_ARGS__);            \
            std::printf("\n");                   \
            ++gFail;                             \
        }                                        \
    } while (0)

double db(double x) { return 20.0 * std::log10(std::max(x, 1e-12)); }

// ---------------------------------------------------------------------------
/// Host simulation: 32-sample host blocks, events, automation, oversampled engine + decimation to 48 kHz.
struct Rig {
    ParamLayout layout;
    std::vector<float> P;
    BS eng;
    int os = 1;
    double host = 48000.0;
    Oversampler dL, dR;
    std::vector<float> iL, iR;
    struct Ev { double t; int type; float a, b; };
    std::vector<Ev> ev;
    std::function<void(double, std::vector<float>&)> automation;

    explicit Rig(int quality = 1, double hostRate = 48000.0) : host(hostRate) {
        P = pnbtest::defaultParams(BS::addParams, layout, "t1.archet.");
        os = eng.oversampling(quality);
        eng.prepare(host * os, 32 * os);
        eng.setParams(P.data());
        dL.prepare(os, 32);
        dR.prepare(os, 32);
        iL.resize((size_t)(32 * os));
        iR.resize((size_t)(32 * os));
    }
    void on(double t, float n, float v) { ev.push_back({t, 0, n, v}); }
    void off(double t, float n) { ev.push_back({t, 1, n, 0.f}); }
    void note(double t, double dur, float n, float v) { on(t, n, v); off(t + dur, n); }
    void param(double t, int i, float v) { ev.push_back({t, 2, (float)i, v}); }
    void render(double secs, std::vector<float>& L, std::vector<float>& R) {
        std::stable_sort(ev.begin(), ev.end(), [](const Ev& a, const Ev& b) { return a.t < b.t; });
        const int nb = (int)(secs * host / 32.0);
        L.assign((size_t)nb * 32, 0.f);
        R.assign((size_t)nb * 32, 0.f);
        size_t e = 0;
        for (int b = 0; b < nb; ++b) {
            const double t = b * 32.0 / host;
            if (automation) automation(t, P);
            const size_t e0 = e;
            while (e < ev.size() && ev[e].t <= t) ++e;
            for (size_t k = e0; k < e; ++k)
                if (ev[k].type == 2) P[(size_t)ev[k].a] = ev[k].b;
            eng.setParams(P.data());
            for (size_t k = e0; k < e; ++k) {  // notes after the params of the same block
                if (ev[k].type == 0) eng.noteOn(ev[k].a, ev[k].b);
                else if (ev[k].type == 1) eng.noteOff(ev[k].a);
            }
            std::fill(iL.begin(), iL.end(), 0.f);
            std::fill(iR.begin(), iR.end(), 0.f);
            eng.process(iL.data(), iR.data(), 32 * os);
            dL.downsample(iL.data(), &L[(size_t)b * 32], 32);
            dR.downsample(iR.data(), &R[(size_t)b * 32], 32);
        }
    }
};

/// Click detector: energy above 15 kHz in 1 ms frames, relative to the median of the surrounding 20 frames
/// (frames above -70 dBFS only), in dB. Bow attacks / bow changes (first-slip + rosin bursts) stay around
/// 10-16 dB; a digital discontinuity inside a sustained note gives 25 dB and more.
double clickIndexDb(const std::vector<float>& x) {
    Biquad h1, h2;
    h1.set(Biquad::HighPass, 15000.f, 0.5412f, 0.f, 48000.f);
    h2.set(Biquad::HighPass, 15000.f, 1.3066f, 0.f, 48000.f);
    const size_t F = 48;
    std::vector<double> e, lv;
    double acc = 0.0, lev = 0.0;
    for (size_t i = 0; i < x.size(); ++i) {
        const double h = h2.tick(h1.tick(x[i]));
        acc += h * h;
        lev = std::max(lev, (double)std::fabs(x[i]));
        if ((i + 1) % F == 0) { e.push_back(acc); lv.push_back(lev); acc = 0.0; lev = 0.0; }
    }
    double best = 1.0;
    for (size_t i = 10; i + 10 < e.size(); ++i) {
        if (lv[i] < 3e-4) continue;
        std::vector<double> w(e.begin() + (long)(i - 10), e.begin() + (long)(i + 10));
        std::nth_element(w.begin(), w.begin() + 10, w.end());
        best = std::max(best, e[i] / (w[10] + 1e-14));
    }
    return 10.0 * std::log10(best);
}

void save(const std::string& name, const std::vector<float>& L, const std::vector<float>& R) {
    pnbtest::writeWav(kOut + name, L, R, 48000);
    pnbtest::printStats(name.c_str(), L, R);
    const auto a = pnbtest::stats(L), b = pnbtest::stats(R);
    CHECK(a.finite && b.finite, "%s not finite", name.c_str());
    CHECK(std::max(a.peak, b.peak) < 0.9f, "%s peak too high (%.2f)", name.c_str(), std::max(a.peak, b.peak));
    CHECK(std::fabs(a.dc) < 2e-3f && std::fabs(b.dc) < 2e-3f, "%s DC", name.c_str());
}

std::vector<float> mono(const std::vector<float>& L, const std::vector<float>& R) {
    std::vector<float> m(L.size());
    for (size_t i = 0; i < L.size(); ++i) m[i] = 0.5f * (L[i] + R[i]);
    return m;
}
float peakOf(const std::vector<float>& L, const std::vector<float>& R, size_t a = 0, size_t b = (size_t)-1) {
    float p = 0.f;
    b = std::min(b, L.size());
    for (size_t i = a; i < b; ++i) p = std::max(p, std::max(std::fabs(L[i]), std::fabs(R[i])));
    return p;
}

// ---------------------------------------------------------------------------
// Spectral helpers
double dftMag(const std::vector<float>& x, size_t a, size_t n, double f, double sr) {
    std::complex<double> acc = 0.0, rot = std::polar(1.0, -2.0 * kPiD * f / sr), ph = 1.0;
    for (size_t i = 0; i < n; ++i) {
        const double h = 0.5 - 0.5 * std::cos(2.0 * kPiD * (double)i / (double)(n - 1));
        acc += h * (double)x[a + i] * ph;
        ph *= rot;
        if ((i & 1023) == 1023) ph /= std::abs(ph);
    }
    return std::abs(acc) * 4.0 / (double)n;  // ~ sinusoid amplitude
}
/// Harmonic-sum maximisation around f0 (+-60 cents), returns the measured frequency.
double estimateFreq(const std::vector<float>& x, size_t a, size_t n, double f0, double sr) {
    auto score = [&](double c) {
        const double f = f0 * std::pow(2.0, c / 1200.0);
        double s = 0.0;
        for (int h = 1; h <= 3; ++h)
            if (h * f < sr * 0.45) s += dftMag(x, a, n, h * f, sr) / h;
        return s;
    };
    double best = -1.0, bc = 0.0;
    for (double c = -60.0; c <= 60.0; c += 3.0) {
        const double s = score(c);
        if (s > best) { best = s; bc = c; }
    }
    double step = 1.5;
    for (int it = 0; it < 16; ++it) {
        const double s1 = score(bc - step), s2 = score(bc + step);
        if (s1 > best) { best = s1; bc -= step; }
        else if (s2 > best) { best = s2; bc += step; }
        else step *= 0.5;
    }
    return f0 * std::pow(2.0, bc / 1200.0);
}
double cents(double f, double ref) { return 1200.0 * std::log2(f / ref); }

/// Time (s, from `onset`) after which consecutive periods correlate > thr for at least 60 ms.
double periodicOnset(const std::vector<float>& x, double sr, double onset, double f0, double thr = 0.97) {
    const int P = (int)std::lround(sr / f0);
    const int W = std::max(3 * P, (int)(0.006 * sr));
    const int hop = (int)(0.002 * sr);
    const size_t start = (size_t)(onset * sr);
    double stableSince = -1.0;
    for (size_t t = start; t + (size_t)(W + 2 * P + 2) < x.size(); t += (size_t)hop) {
        // best lag around P (fractional periods at 48 kHz)
        double best = -1.0;
        for (int lag = P - 1; lag <= P + 1; ++lag) {
            double sxy = 0, sxx = 0, syy = 0;
            for (int i = 0; i < W; ++i) {
                const double a = x[t + (size_t)i], b = x[t + (size_t)(i + lag)];
                sxy += a * b; sxx += a * a; syy += b * b;
            }
            best = std::max(best, sxy / std::sqrt(sxx * syy + 1e-30));
        }
        const double tt = (double)(t - start) / sr;
        if (best > thr) {
            if (stableSince < 0) stableSince = tt;
            if (tt - stableSince > 0.06) return stableSince;
        } else {
            stableSince = -1.0;
        }
    }
    return -1.0;
}

// ---------------------------------------------------------------------------
void testParams() {
    std::printf("\n== Parameters\n");
    ParamLayout lay;
    ParamBuilder b(lay, "t3.archet.", "T3", "Archet");
    BS::addParams(b);
    CHECK(b.count() == BS::kNumParams, "param count %d != %d", b.count(), (int)BS::kNumParams);
    static const char* ids[] = {"model", "pressure", "speed", "position", "rosin", "attack", "release",
                                "vibrato", "vibrate", "vibdelay", "human", "intonation", "glide",
                                "body", "mute", "stiffness", "damping", "proximity", "section", "mode", "voices"};
    for (int i = 0; i < lay.size(); ++i) {
        const ParamDef& d = lay.def(i);
        const std::string want = std::string("t3.archet.") + ids[i];
        CHECK(d.id == want, "param %d id %s (expected %s)", i, d.id.c_str(), want.c_str());
        int chars = 0;
        for (unsigned char c : d.name) chars += ((c & 0xC0) != 0x80) ? 1 : 0;
        CHECK(chars <= 12, "name too long: %s", d.name.c_str());
        CHECK(d.def >= d.min && d.def <= d.max, "default out of range: %s", d.id.c_str());
        const char* type = d.type == ParamType::Choice ? "choice" : d.type == ParamType::Int ? "int" : "float";
        std::printf("  %2d %-22s %-13s %-6s %7.2f .. %7.2f  def %7.2f %s\n", i, d.id.c_str(), d.name.c_str(), type, d.min,
                    d.max, d.def, d.unit.c_str());
    }
}

// ---------------------------------------------------------------------------
struct TuneResult { double maxErr = 0, maxRaw = 0; };

TuneResult tuneScan(int model, int lo, int hi, int step, int quality, bool verbose) {
    TuneResult r;
    for (int note = lo; note <= hi; note += step) {
        Rig rig(quality);
        rig.P[BS::kModel] = (float)model;
        rig.P[BS::kVibrato] = 0.f;
        rig.P[BS::kHuman] = 0.f;
        rig.P[BS::kIntonation] = 1.f;
        rig.on(0.02, (float)note, 0.8f);
        std::vector<float> L, R;
        rig.render(1.9, L, R);
        const auto m = mono(L, R);
        const double f0 = 440.0 * std::pow(2.0, (note - 69) / 12.0);
        const double f = estimateFreq(m, 43200, 43200, f0, 48000.0);
        const double e = cents(f, f0);
        const double raw = rig.eng.earCorrection(0, 0);
        r.maxErr = std::max(r.maxErr, std::fabs(e));
        r.maxRaw = std::max(r.maxRaw, std::fabs(raw));
        if (verbose) std::printf("    note %3d  %8.2f Hz  err %+6.2f ct  (ear correction %+6.2f ct)\n", note, f0, e, raw);
    }
    return r;
}

/// Engine run directly at an arbitrary internal rate (no decimation).
double tuneAtRate(double sr, int model, int note) {
    ParamLayout lay;
    auto P = pnbtest::defaultParams(BS::addParams, lay, "t1.archet.");
    P[BS::kModel] = (float)model;
    P[BS::kVibrato] = 0.f;
    P[BS::kHuman] = 0.f;
    P[BS::kIntonation] = 1.f;
    BS e;
    const int blk = (int)(32 * sr / 48000.0);
    e.prepare(sr, blk);
    e.setParams(P.data());
    e.noteOn((float)note, 0.8f);
    const int n = (int)(1.8 * sr);
    std::vector<float> L((size_t)n, 0.f), R((size_t)n, 0.f);
    for (int off = 0; off + blk <= n; off += blk) {
        e.setParams(P.data());
        e.process(&L[(size_t)off], &R[(size_t)off], blk);
    }
    const auto m = mono(L, R);
    // decimate the analysis cost: use 0.6 s window
    const double f0 = 440.0 * std::pow(2.0, (note - 69) / 12.0);
    const double f = estimateFreq(m, (size_t)(1.1 * sr), (size_t)(0.6 * sr), f0, sr);
    return cents(f, f0);
}

void testTuning() {
    std::printf("\n== Tuning (sustained bowed note, vibrato/humain/drift off, measured on 48 kHz output)\n");
    const int st = gQuick ? 5 : 1;
    for (int q = 0; q <= 1; ++q) {
        std::printf("  violin G3..E7, quality %d (internal %d kHz)\n", q, q == 0 ? 48 : 96);
        TuneResult r = tuneScan(BS::kViolin, 55, 100, st, q, q == 1 && !gQuick);
        std::printf("   -> max |error| %.2f ct   (raw model deviation corrected by the ear: up to %.1f ct)\n", r.maxErr, r.maxRaw);
        CHECK(r.maxErr < 3.0, "violin tuning error %.2f ct", r.maxErr);
        std::printf("  cello C2..A5, quality %d\n", q);
        r = tuneScan(BS::kCello, 36, 81, st, q, false);
        std::printf("   -> max |error| %.2f ct   (raw deviation up to %.1f ct)\n", r.maxErr, r.maxRaw);
        CHECK(r.maxErr < 3.0, "cello tuning error %.2f ct", r.maxErr);
    }
    std::printf("  other internal rates (violin/cello, every 7 semitones):\n");
    for (double sr : {44100.0, 88200.0, 192000.0, 384000.0}) {
        double mx = 0.0;
        for (int note = 55; note <= 100; note += 7) mx = std::max(mx, std::fabs(tuneAtRate(sr, BS::kViolin, note)));
        for (int note = 36; note <= 81; note += 9) mx = std::max(mx, std::fabs(tuneAtRate(sr, BS::kCello, note)));
        std::printf("    %6.1f kHz: max |error| %.2f ct\n", sr / 1000.0, mx);
        CHECK(mx < 3.0, "tuning at %.0f Hz: %.2f ct", sr, mx);
    }
}

// ---------------------------------------------------------------------------
/// Bare string driven exactly like the engine (default violin settings), returns the bridge wave.
struct CoreRun { std::vector<float> x; double slipsPerPeriod = 0, stickFrac = 0; };
CoreRun runCore(float f0, float press, float pos, float fs = 96000.f, float secs = 1.2f) {
    using namespace pnb::archet;
    const ModelDef& md = modelDef(BS::kViolin);
    StringCore s;
    s.init((int)(fs / kMinF0) + 16);
    s.clear();
    const float dispA = designDispersion(stiffnessB(md, 0.3f), f0, fs, fs / f0);
    s.setDispersion(dispA);
    float beta = positionToBeta(pos), Db, Dn;
    configureString(s, md, f0, fs, 0.4f, dispA, beta, Db, Dn);
    const float vs = speedToVelocity(0.5f) * md.speed * (0.22f + 0.78f * std::pow(0.8f, 1.3f));
    const float k = bowForce(md, vs, beta, pressureToRelForce(press) * md.press * (0.85f + 0.3f * 0.8f));
    CoreRun r;
    const int N = (int)(secs * fs), half = N / 2;
    r.x.resize((size_t)N);
    unsigned s0 = 0;
    int stick = 0;
    for (int i = 0; i < N; ++i) {
        const float t = (float)i / fs;
        if (i == half) s0 = s.slipEvents;
        r.x[(size_t)i] = s.tick(vs * std::min(1.f, t / 0.05f), k * std::min(1.f, t / 0.02f), 0.f, Db, Dn);
        if (i >= half && !s.slip) ++stick;
    }
    r.slipsPerPeriod = (double)(s.slipEvents - s0) / ((double)(N - half) / fs * f0);
    r.stickFrac = (double)stick / (double)(N - half);
    return r;
}

void testHelmholtz() {
    std::printf("\n== Helmholtz motion (bare string, engine configuration, 96 kHz)\n");
    using namespace pnb::archet;
    const float fs = 96000.f;
    for (float f0 : {196.f, 293.66f, 440.f, 659.26f, 987.77f}) {
        CoreRun r = runCore(f0, 0.5f, 0.55f, fs);
        float beta = positionToBeta(0.55f);
        const int nullN = (int)std::lround(1.0 / beta);
        // harmonic amplitudes of the bridge force
        const size_t a = (size_t)(0.6 * fs), n = (size_t)(0.5 * fs);
        const double fm = estimateFreq(r.x, a, n, f0, fs);  // the bare string is not ear-corrected
        std::vector<double> A;
        for (int h = 1; h <= 24; ++h) A.push_back(dftMag(r.x, a, n, h * fm, fs));
        // least squares slope of log A vs log n, skipping harmonics near multiples of 1/beta
        double sx = 0, sy = 0, sxx = 0, sxy = 0;
        int cnt = 0, missing = 0;
        for (int h = 1; h <= 24; ++h) {
            const double rel = std::fmod((double)h * beta + 0.5, 1.0) - 0.5;  // distance to a bow-position null
            if (std::fabs(rel) < 0.25 * beta * 2.0 && h >= nullN - 1) continue;
            const double X = std::log((double)h), Y = std::log(A[(size_t)h - 1] + 1e-12);
            sx += X; sy += Y; sxx += X * X; sxy += X * Y; ++cnt;
        }
        const double slope = (cnt * sxy - sx * sy) / (cnt * sxx - sx * sx);
        const double icpt = (sy - slope * sx) / cnt;
        for (int h = 1; h <= 24; ++h) {
            const double rel = std::fmod((double)h * beta + 0.5, 1.0) - 0.5;
            if (std::fabs(rel) < 0.25 * beta * 2.0 && h >= nullN - 1) continue;
            const double pred = std::exp(icpt + slope * std::log((double)h));
            if (A[(size_t)h - 1] < pred * 0.1) ++missing;  // > 20 dB below the trend
        }
        const double nullDepth = db(A[(size_t)nullN - 1]) - 0.5 * (db(A[(size_t)nullN - 2]) + db(A[(size_t)nullN]));
        std::printf("  f0 %7.2f: slips/period %.2f  stick %.2f (1-beta %.2f)  slope %.2f (sawtooth -1)  missing %d  "
                    "null h%d %.1f dB\n", f0, r.slipsPerPeriod, r.stickFrac, 1.0 - beta, slope, missing, nullN, nullDepth);
        CHECK(std::fabs(r.slipsPerPeriod - 1.0) < 0.03, "not Helmholtz at %.1f Hz", f0);
        CHECK(slope < -0.7 && slope > -1.5, "spectral slope %.2f at %.1f Hz", slope, f0);
        CHECK(missing == 0, "missing harmonics at %.1f Hz", f0);
    }
    std::printf("  regimes vs Pression (A4, Position 0.55): slips/period, stick fraction, period correlation\n");
    for (float pr : {0.0f, 0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f, 0.7f, 0.8f, 0.9f, 1.0f}) {
        CoreRun r = runCore(440.f, pr, 0.55f, fs);
        const int P = (int)std::lround(fs / 440.f);
        double sxy = 0, sxx = 0, syy = 0;
        for (size_t i = (size_t)(0.7 * fs); i < (size_t)(1.1 * fs); ++i) {
            sxy += r.x[i] * r.x[i + (size_t)P]; sxx += r.x[i] * r.x[i]; syy += r.x[i + (size_t)P] * r.x[i + (size_t)P];
        }
        const double corr = sxy / std::sqrt(sxx * syy + 1e-30);
        double pk = 0;
        for (size_t i = (size_t)(0.7 * fs); i < r.x.size(); ++i) pk = std::max(pk, (double)std::fabs(r.x[i]));
        const char* label = r.slipsPerPeriod < 0.5 ? "no stick-slip" : (corr < 0.9 ? "raucous / aperiodic"
                            : (r.slipsPerPeriod > 1.05 ? "multiple slip (flautando / flageolet)" : "Helmholtz"));
        std::printf("    Pression %.1f: %5.2f slips  stick %.2f  corr %.3f  amp %.3f  %s\n", pr, r.slipsPerPeriod, r.stickFrac,
                    corr, pk, label);
    }
    std::printf("  regimes vs Position (A4, Pression 0.5):\n");
    for (float po : {0.0f, 0.15f, 0.3f, 0.55f, 0.75f, 1.0f}) {
        CoreRun r = runCore(440.f, 0.5f, po, fs);
        std::printf("    Position %.2f (beta %.3f): %5.2f slips  stick %.2f\n", po, positionToBeta(po), r.slipsPerPeriod,
                    r.stickFrac);
        if (po >= 0.3f) CHECK(std::fabs(r.slipsPerPeriod - 1.0) < 0.05, "default pressure not Helmholtz at position %.2f", po);
    }
}

// ---------------------------------------------------------------------------
const char* kModelIds[] = {"violon", "alto", "violoncelle", "contrebasse", "violon_intime", "viole"};
const int kModelNote[] = {69, 62, 50, 38, 69, 50};

void testLevels() {
    std::printf("\n== Levels (vel 0.8 single note peak; 4-note chord peak)\n");
    for (int m = 0; m < 6; ++m) {
        float lo = 1e9f, hi = -1e9f;
        for (int d = -7; d <= 19; d += 13) {
            Rig rig(1);
            rig.P[BS::kModel] = (float)m;
            rig.note(0.02, 1.6, (float)(kModelNote[m] + d), 0.8f);
            std::vector<float> L, R;
            rig.render(2.0, L, R);
            const float pk = (float)db(peakOf(L, R));
            lo = std::min(lo, pk);
            hi = std::max(hi, pk);
        }
        Rig rig(1);
        rig.P[BS::kModel] = (float)m;
        const int base = kModelNote[m] - 5;
        for (int k : {0, 7, 12, 16}) rig.note(0.02, 1.6, (float)(base + k), 0.8f);
        std::vector<float> L, R;
        rig.render(2.0, L, R);
        const float chord = (float)db(peakOf(L, R));
        std::printf("  %-14s single %6.1f .. %6.1f dBFS   chord %6.1f dBFS\n", kModelIds[m], lo, hi, chord);
        CHECK(lo > -15.5f && hi < -8.5f, "%s single-note level out of -12+-3 dB", kModelIds[m]);
        CHECK(chord < -2.8f, "%s chord too loud", kModelIds[m]);
    }
}

void testAttack() {
    std::printf("\n== Attack transient (time to stable periodicity, A4 violin, humain/vibrato off)\n");
    for (float att : {5.f, 30.f, 90.f, 300.f}) {
        for (float vel : {0.4f, 0.8f, 1.0f}) {
            Rig rig(1);
            rig.P[BS::kVibrato] = 0.f;
            rig.P[BS::kHuman] = 0.f;
            rig.P[BS::kIntonation] = 1.f;
            rig.P[BS::kAttack] = att;
            rig.on(0.1, 69.f, vel);
            std::vector<float> L, R;
            rig.render(1.2, L, R);
            const auto m = mono(L, R);
            const double t = periodicOnset(m, 48000.0, 0.1, 440.0);
            std::printf("  attack %4.0f ms vel %.1f: periodic after %6.1f ms\n", att, vel, t * 1000.0);
            CHECK(t >= 0.0 && t < 0.4 + att * 0.001, "attack never settles (att %.0f vel %.1f)", att, vel);
        }
    }
}

// ---------------------------------------------------------------------------
void renders() {
    std::printf("\n== Renders (48 kHz)\n");
    std::vector<float> L, R;
    {   // slow intimate violin melody, mono legato with glides and vibrato
        Rig rig(1);
        rig.P[BS::kModel] = BS::kIntimate;
        rig.P[BS::kMode] = 1.f;
        rig.P[BS::kVibrato] = 0.55f;
        rig.P[BS::kGlide] = 140.f;
        rig.P[BS::kAttack] = 220.f;
        rig.P[BS::kRelease] = 600.f;
        // D minor: (note, start, duration, velocity); overlaps -> legato slides, gaps -> new bow
        const float mel[][4] = {{69, 0.3f, 1.7f, 0.55f}, {74, 1.9f, 1.3f, 0.6f}, {77, 3.1f, 0.9f, 0.62f},
                                {76, 3.9f, 0.7f, 0.58f}, {74, 4.5f, 1.6f, 0.55f}, {73, 6.3f, 0.8f, 0.5f},
                                {74, 7.0f, 0.6f, 0.52f}, {76, 7.5f, 2.0f, 0.66f}, {81, 9.6f, 1.6f, 0.7f},
                                {79, 11.1f, 0.6f, 0.6f}, {77, 11.6f, 0.6f, 0.58f}, {76, 12.1f, 0.7f, 0.55f},
                                {74, 12.9f, 3.2f, 0.5f}};
        for (auto& n : mel) rig.note(n[1], n[2] + 0.06, n[0], n[3]);
        rig.render(17.5, L, R);
        save("archet_melodie_violon_intime.wav", L, R);
    }
    {   // cello long notes, crescendo via velocity
        Rig rig(1);
        rig.P[BS::kModel] = BS::kCello;
        rig.P[BS::kAttack] = 350.f;
        rig.P[BS::kRelease] = 500.f;
        rig.P[BS::kVibrato] = 0.5f;
        rig.P[BS::kVibRate] = 5.2f;
        const float notes[] = {43, 50, 55, 57, 59, 62};
        for (int i = 0; i < 6; ++i) rig.note(0.2 + 2.6 * i, 2.4, notes[i], 0.2f + 0.16f * (float)i);
        rig.render(17.0, L, R);
        save("archet_violoncelle_crescendo.wav", L, R);
    }
    {   // pressure sweep flautando -> normal -> raucous
        Rig rig(1);
        rig.P[BS::kVibrato] = 0.f;
        rig.automation = [](double t, std::vector<float>& P) { P[BS::kPressure] = (float)std::min(1.0, std::max(0.0, (t - 0.5) / 11.0)); };
        rig.note(0.2, 11.6, 74.f, 0.75f);
        rig.render(13.0, L, R);
        save("archet_balayage_pression.wav", L, R);
    }
    {   // position sweep ponticello -> tasto
        Rig rig(1);
        rig.P[BS::kVibrato] = 0.3f;
        rig.automation = [](double t, std::vector<float>& P) { P[BS::kPosition] = (float)std::min(1.0, std::max(0.0, (t - 0.5) / 9.0)); };
        rig.note(0.2, 9.8, 67.f, 0.75f);
        rig.render(11.0, L, R);
        save("archet_balayage_position.wav", L, R);
    }
    {   // short, pizz-like strokes (fast attack, short bow, free ring)
        Rig rig(1);
        rig.P[BS::kAttack] = 5.f;
        rig.P[BS::kRelease] = 25.f;
        rig.P[BS::kVibrato] = 0.f;
        rig.P[BS::kDamping] = 0.25f;
        const float seq[] = {67, 71, 74, 79, 74, 71, 67, 62, 66, 69, 74, 78, 74, 69, 62, 55};
        for (int i = 0; i < 16; ++i) rig.note(0.2 + 0.32 * i, 0.07, seq[i], 0.65f + 0.3f * (float)(i % 4 == 0));
        rig.render(7.5, L, R);
        save("archet_notes_courtes.wav", L, R);
    }
    {   // 4-player section chords
        Rig rig(1);
        rig.P[BS::kSection] = 4.f;
        rig.P[BS::kAttack] = 250.f;
        rig.P[BS::kRelease] = 700.f;
        const float ch[4][4] = {{55, 62, 70, 74}, {53, 60, 69, 72}, {51, 58, 67, 74}, {50, 57, 66, 74}};
        for (int c = 0; c < 4; ++c)
            for (int k = 0; k < 4; ++k) rig.note(0.2 + 2.8 * c, 2.5, ch[c][k], 0.6f + 0.08f * (float)c);
        rig.render(12.5, L, R);
        save("archet_pupitre_accords.wav", L, R);
        CHECK(db(peakOf(L, R)) < -2.5, "section chord too loud");
    }
    {   // cello section, low
        Rig rig(1);
        rig.P[BS::kModel] = BS::kCello;
        rig.P[BS::kSection] = 4.f;
        rig.P[BS::kAttack] = 300.f;
        rig.note(0.2, 3.0, 36.f, 0.7f);
        rig.note(0.2, 3.0, 43.f, 0.7f);
        rig.note(3.4, 3.0, 41.f, 0.75f);
        rig.note(3.4, 3.0, 48.f, 0.75f);
        rig.render(7.5, L, R);
        save("archet_pupitre_violoncelles.wav", L, R);
    }
    // each model: a short phrase in its own register
    for (int m = 0; m < 6; ++m) {
        Rig rig(1);
        rig.P[BS::kModel] = (float)m;
        rig.P[BS::kMode] = 1.f;
        const int b = kModelNote[m];
        const int phrase[] = {0, 2, 3, 5, 7, 5, 3, 2, 0, -5, 0};
        double t = 0.2;
        for (int i = 0; i < 11; ++i) {
            const double d = (i == 10) ? 2.0 : (i % 3 == 2 ? 0.9 : 0.55);
            rig.note(t, d + (i % 4 == 3 ? -0.08 : 0.05), (float)(b + phrase[i]), 0.55f + 0.04f * (float)(i % 5));
            t += d;
        }
        rig.render(t + 2.0, L, R);
        save(std::string("archet_modele_") + kModelIds[m] + ".wav", L, R);
    }
    {   // proximity & mute comparison: same phrase 4 times
        Rig rig(1);
        const float px[4] = {1.f, 0.f, 0.6f, 0.6f}, mu[4] = {0.f, 0.f, 0.f, 1.f};
        for (int k = 0; k < 4; ++k) {
            const double t0 = 0.2 + 3.2 * k;
            rig.param(t0 - 0.15, BS::kProximity, px[k]);
            rig.param(t0 - 0.15, BS::kMute, mu[k]);
            rig.note(t0, 1.2, 76.f, 0.7f);
            rig.note(t0 + 1.3, 1.5, 72.f, 0.6f);
        }
        rig.render(13.5, L, R);
        save("archet_proximite_sourdine.wav", L, R);
    }
    {   // detache: repeated notes -> bow changes on the ringing string (no clicks expected)
        Rig rig(1);
        rig.P[BS::kAttack] = 40.f;
        rig.P[BS::kRelease] = 60.f;
        const float seq[] = {69, 69, 69, 69, 71, 71, 72, 72, 74, 74, 74, 74, 72, 71, 69, 69};
        for (int i = 0; i < 16; ++i) rig.note(0.2 + 0.3 * i, 0.29, seq[i], 0.6f + 0.15f * (float)((i + 1) % 2));
        rig.render(6.0, L, R);
        save("archet_detache.wav", L, R);
        auto m = mono(L, R);
        const double ci = clickIndexDb(m);
        // detector self-check: an audible single-sample click (-30 dBFS) inside a sustained note must be caught
        m[(size_t)(1.35 * 48000)] += 0.03f;
        const double ciInj = clickIndexDb(m);
        std::printf("    HF-burst index (bow changes): %.1f dB  (with an injected -30 dBFS click: %.1f dB)\n", ci, ciInj);
        CHECK(ci < 20.0, "detache click index %.1f dB", ci);
        CHECK(ciInj > ci + 3.0, "click detector not sensitive (%.1f dB)", ciInj);
    }
    {   // voice stealing: 2 voices, fast arpeggio of 8 notes
        Rig rig(1);
        rig.P[BS::kVoices] = 2.f;
        rig.P[BS::kAttack] = 30.f;
        const float seq[] = {55, 62, 67, 71, 74, 79, 83, 86};
        for (int i = 0; i < 16; ++i) rig.note(0.2 + 0.18 * i, 0.5, seq[i % 8], 0.7f);
        rig.render(4.5, L, R);
        save("archet_vol_de_voix.wav", L, R);
        const double ci = clickIndexDb(mono(L, R));
        std::printf("    HF-burst index (stealing): %.1f dB\n", ci);
        CHECK(ci < 20.0, "stealing click index %.1f dB", ci);
    }
    {   // mono legato without glissando (finger changes only), then with a long glissando
        Rig rig(1);
        rig.P[BS::kMode] = 1.f;
        rig.P[BS::kGlide] = 0.f;
        const float seq[] = {67, 69, 71, 72, 74, 72, 71, 69};
        for (int i = 0; i < 8; ++i) rig.note(0.2 + 0.25 * i, 0.3, seq[i], 0.7f);
        rig.param(2.4, BS::kGlide, 600.f);
        rig.note(2.6, 1.2, 67.f, 0.7f);
        rig.note(3.7, 1.2, 79.f, 0.7f);
        rig.note(4.8, 1.5, 74.f, 0.7f);
        rig.render(7.5, L, R);
        save("archet_legato_glissando.wav", L, R);
        const double ci = clickIndexDb(mono(L, R));
        std::printf("    HF-burst index (legato / glissando): %.1f dB\n", ci);
        CHECK(ci < 20.0, "legato click index %.1f dB", ci);
    }
    {   // eco quality: legato glissandi across the short-loop sub-stepping switch (no render saved)
        Rig rig(0);
        rig.P[BS::kMode] = 1.f;
        rig.P[BS::kGlide] = 400.f;
        rig.P[BS::kVibrato] = 0.f;
        rig.P[BS::kHuman] = 0.f;
        rig.P[BS::kIntonation] = 1.f;
        rig.note(0.2, 1.2, 76.f, 0.7f);
        rig.note(1.3, 1.6, 96.f, 0.7f);
        rig.note(2.8, 1.2, 79.f, 0.7f);
        rig.note(3.9, 1.6, 98.f, 0.7f);
        rig.render(6.0, L, R);
        const auto m = mono(L, R);
        const double ci = clickIndexDb(m);
        const double e96 = cents(estimateFreq(m, (size_t)(2.0 * 48000), 33600, 2093.0, 48000.0), 2093.0);
        const double e98 = cents(estimateFreq(m, (size_t)(4.6 * 48000), 33600, 2349.32, 48000.0), 2349.32);
        std::printf("    eco legato across the 2x string sub-stepping: HF-burst %.1f dB, C7 %+.2f ct, D7 %+.2f ct\n", ci,
                    e96, e98);
        CHECK(ci < 20.0, "eco legato click index %.1f dB", ci);
        CHECK(std::fabs(e96) < 3.0 && std::fabs(e98) < 3.0, "eco legato tuning %.2f / %.2f ct", e96, e98);
    }
    {   // range: violin chromatic-ish across the instrument, poly overlapping
        Rig rig(1);
        rig.P[BS::kAttack] = 60.f;
        for (int i = 0; i < 16; ++i) rig.note(0.2 + 0.5 * i, 0.7, (float)(55 + 3 * i), 0.7f);
        rig.render(9.5, L, R);
        save("archet_tessiture_violon.wav", L, R);
    }
}

// ---------------------------------------------------------------------------
void testFuzz() {
    std::printf("\n== Fuzz: random parameter combinations / notes / rates\n");
    Rng rng(0xC0FFEEu);
    ParamLayout lay;
    auto defs = pnbtest::defaultParams(BS::addParams, lay, "t1.archet.");
    const int trials = gQuick ? 40 : 220;
    int bad = 0;
    float worstPeak = 0.f, worstDc = 0.f;
    const double rates[] = {44100.0, 48000.0, 96000.0, 192000.0};
    for (int tr = 0; tr < trials; ++tr) {
        const double sr = rates[tr % 4];
        BS e;
        const int blk = (int)(sr / 48000.0 * 32.0);
        e.prepare(sr, blk);
        std::vector<float> P = defs;
        auto randomize = [&]() {
            for (int i = 0; i < lay.size(); ++i) {
                const ParamDef& d = lay.def(i);
                float v = d.min + (d.max - d.min) * rng.uni();
                if (rng.chance(0.25f)) v = rng.chance(0.5f) ? d.min : d.max;  // extremes
                if (d.type != ParamType::Float) v = std::round(v);
                P[(size_t)i] = v;
            }
        };
        randomize();
        e.setParams(P.data());
        const int n = (int)(0.9 * sr);
        std::vector<float> L((size_t)n, 0.f), R((size_t)n, 0.f);
        bool finite = true;
        for (int off = 0, b = 0; off + blk <= n; off += blk, ++b) {
            if (rng.chance(0.03f)) e.noteOn(20.f + 95.f * rng.uni(), rng.uni());
            if (rng.chance(0.02f)) e.noteOff(20.f + 95.f * rng.uni());
            if (rng.chance(0.004f)) randomize();
            if (rng.chance(0.002f)) e.allNotesOff(rng.chance(0.5f));
            if (b == 0) for (int k = 0; k < 3; ++k) e.noteOn(20.f + 95.f * rng.uni(), rng.uni());
            e.setParams(P.data());
            e.process(&L[(size_t)off], &R[(size_t)off], blk);
        }
        double dc = 0;
        float pk = 0.f;
        for (int i = 0; i < n; ++i) {
            if (!std::isfinite(L[(size_t)i]) || !std::isfinite(R[(size_t)i])) finite = false;
            pk = std::max(pk, std::max(std::fabs(L[(size_t)i]), std::fabs(R[(size_t)i])));
            dc += L[(size_t)i] + R[(size_t)i];
        }
        dc /= 2.0 * n;
        worstPeak = std::max(worstPeak, pk);
        worstDc = std::max(worstDc, (float)std::fabs(dc));
        // silence after release
        e.allNotesOff(false);
        std::vector<float> zL((size_t)blk), zR((size_t)blk);
        int blocks = 0;
        // worst case: Relâche 3 s (bow lifting ~4 s) then a free ring with Amorti 0 (T60 6 s) from a raucous level
        while (!e.isSilent() && blocks < (int)(20.0 * sr / blk)) {
            std::fill(zL.begin(), zL.end(), 0.f);
            std::fill(zR.begin(), zR.end(), 0.f);
            e.process(zL.data(), zR.data(), blk);
            for (int i = 0; i < blk; ++i) if (!std::isfinite(zL[(size_t)i])) finite = false;
            ++blocks;
        }
        const bool silent = e.isSilent();
        if (!finite || pk > 4.f || std::fabs(dc) > 0.01 || !silent) {
            ++bad;
            std::printf("  trial %d (sr %.0f): finite %d peak %.2f dc %.4f silent %d\n", tr, sr, finite, pk, dc, silent);
        }
    }
    std::printf("  %d trials, %d failures, worst peak %.2f (%.1f dBFS), worst |DC| %.5f\n", trials, bad, worstPeak,
                db(worstPeak), worstDc);
    CHECK(bad == 0, "fuzz failures: %d", bad);
}

// ---------------------------------------------------------------------------
void testCpu() {
    std::printf("\n== CPU (sustained notes; 2x = internal 96 kHz with decimation, eco = internal 48 kHz)\n");
    struct Case { const char* name; int voices; int players; int quality; };
    for (const Case c : {Case{"2x  6 voices x 1 player", 6, 1, 1}, Case{"2x  4 voices x 4 players", 4, 4, 1},
                         Case{"2x  8 voices x 4 players", 8, 4, 1}, Case{"eco 6 voices x 1 player", 6, 1, 0},
                         Case{"eco 4 voices x 4 players", 4, 4, 0}}) {
        Rig rig(c.quality);
        rig.P[BS::kSection] = (float)c.players;
        rig.P[BS::kVoices] = 8.f;
        const float notes[] = {55, 62, 67, 71, 74, 79, 83, 86};
        for (int v = 0; v < c.voices; ++v) rig.on(0.0, notes[v], 0.7f);
        std::vector<float> L, R;
        const double secs = gQuick ? 3.0 : 10.0;
        pnbtest::Timer tm;
        rig.render(secs, L, R);
        const double el = tm.seconds();
        const double rt = secs / el;
        std::printf("  %-25s realtime x%6.1f   %.2f %% of a core (%.2f %% per voice)   active %d\n", c.name, rt,
                    100.0 / rt, 100.0 / rt / c.voices, rig.eng.activeVoices());
    }
}

}  // namespace

int main(int argc, char** argv) {
    pnb::ScopedNoDenormals nd;
    if (argc > 1 && std::strcmp(argv[1], "quick") == 0) gQuick = true;
    testParams();
    testHelmholtz();
    testTuning();
    testLevels();
    testAttack();
    renders();
    testFuzz();
    testCpu();
    std::printf("\n%s (%d failure%s)\n", gFail ? "FAILED" : "ALL PASSED", gFail, gFail == 1 ? "" : "s");
    return gFail ? 1 : 0;
}
