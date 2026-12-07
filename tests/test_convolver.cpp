// Penombre — tests of the convolution engine (FFT, partitioned convolution, kernel changes, shaping, Espace,
// Corps). Built by tools/CMakeLists.txt as penombre_test_convolver; returns non-zero on failure.
//   penombre_test_convolver [--bench | --quick]   (--quick: shorter cases, no benchmark, e.g. under valgrind)
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "Engine.h"
#include "IrFiles.h"
#include "dsp/Fft.h"
#include "fx/Convolver.h"
#include "fx/Espace.h"
#include "fx/ImpulseShaper.h"

using namespace pnb;

namespace {
int g_fail = 0;
bool g_quick = false;
void check(bool ok, const char* what, double value = 0.0) {
    std::printf("  [%s] %s %s\n", ok ? " ok " : "FAIL", what, value != 0.0 ? std::to_string(value).c_str() : "");
    if (!ok) ++g_fail;
}
using Clock = std::chrono::steady_clock;
double since(Clock::time_point t0) { return std::chrono::duration<double>(Clock::now() - t0).count(); }

std::vector<float> noise(int n, unsigned seed, float amp = 1.f) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> U(-amp, amp);
    std::vector<float> v((size_t)n);
    for (auto& x : v) x = U(rng);
    return v;
}
std::vector<float> decayingNoise(int n, unsigned seed, float t60Samples) {
    std::vector<float> v = noise(n, seed);
    for (int i = 0; i < n; ++i) v[(size_t)i] *= std::exp(-6.9078f * (float)i / t60Samples);
    return v;
}

struct Built {
    ConvPlan plan;
    ConvKernel kernel;
};
void build(Built& b, int B, int taps, bool zl, int maxP, const float* const* h, int numOut, int capacity = 0) {
    b.plan = ConvPlan::make(B, capacity > 0 ? capacity : taps, zl, maxP);
    b.kernel.allocate(b.plan, numOut);
    KernelBuilder kb;
    kb.prepare(b.plan);
    kb.begin(&b.kernel, h, numOut, taps);
    kb.runToEnd();
}

// out[c][t] = sum_u h[c][u] x[t - lat - u]  (double precision)
double directError(const std::vector<std::vector<float>>& h, const std::vector<float>& x,
                   const std::vector<std::vector<float>>& y, int lat, int numOut) {
    double err = 0.0, ref = 0.0;
    for (int c = 0; c < numOut; ++c)
        for (size_t t = 0; t < x.size(); ++t) {
            double s = 0.0;
            const long tt = (long)t - lat;
            for (long u = 0; u < (long)h[(size_t)c].size() && u <= tt; ++u) s += (double)h[(size_t)c][(size_t)u] * x[(size_t)(tt - u)];
            err = std::max(err, std::fabs(s - y[(size_t)c][t]));
            ref = std::max(ref, std::fabs(s));
        }
    return 20.0 * std::log10(err / std::max(ref, 1e-30) + 1e-30);
}

void testFft() {
    std::printf("FFT\n");
    double worst = -300.0;
    for (int n = 16; n <= 32768; n *= 2) {
        RealFft f;
        f.init(n);
        std::vector<float> x = noise(n, 7u + (unsigned)n), re((size_t)n / 2), im((size_t)n / 2), w((size_t)(2 * n)), y((size_t)n);
        f.forward(x.data(), re.data(), im.data(), w.data());
        // compare a few bins with the DFT, and the round trip
        double e = 0.0, r = 0.0;
        for (int k : {0, 1, 3, n / 4, n / 2 - 1, n / 2}) {
            double sr = 0.0, si = 0.0;
            for (int t = 0; t < n; ++t) {
                const double a = -2.0 * 3.14159265358979323846 * (double)k * t / n;
                sr += x[(size_t)t] * std::cos(a);
                si += x[(size_t)t] * std::sin(a);
            }
            const double gr = k == 0 ? re[0] : (k == n / 2 ? im[0] : re[(size_t)k]);
            const double gi = (k == 0 || k == n / 2) ? 0.0 : im[(size_t)k];
            e = std::max(e, std::hypot(gr - sr, gi - si));
            r = std::max(r, std::hypot(sr, si));
        }
        f.inverse(re.data(), im.data(), y.data(), w.data());
        for (int t = 0; t < n; ++t) e = std::max(e, std::fabs((double)y[(size_t)t] / (n / 2) - x[(size_t)t]) * r);
        worst = std::max(worst, 20.0 * std::log10(e / r));
    }
    check(worst < -110.0, "forward / inverse vs DFT, sizes 16..32768: worst relative error (dB)", worst);
}

void testAccuracy() {
    std::printf("Partitioned convolution vs direct convolution (random chunk sizes)\n");
    struct Case { int B, taps, maxP, numOut; bool zl; };
    const Case cases[] = {{32, 7, 2048, 1, true},      {32, 600, 2048, 2, true},    {32, 9000, 2048, 2, true},
                          {32, 23000, 2048, 2, true},  {128, 1500, 8192, 2, false}, {128, 70000, 8192, 2, false},
                          {64, 30000, 4096, 1, false}, {256, 40000, 16384, 2, false}};
    std::mt19937 rng(3);
    for (const Case& c : cases) {
        if (g_quick && c.taps > 10000) continue;
        std::vector<std::vector<float>> h = {decayingNoise(c.taps, 11u + (unsigned)c.taps, (float)c.taps),
                                             decayingNoise(c.taps, 12u + (unsigned)c.taps, (float)c.taps)};
        const float* hp[2] = {h[0].data(), h[1].data()};
        Built b;
        build(b, c.B, c.taps, c.zl, c.maxP, hp, c.numOut);
        Convolver cv;
        cv.prepare(b.plan, c.numOut);
        cv.setKernel(&b.kernel);
        const int n = std::min(3 * c.taps + 4 * c.maxP, 200000);
        std::vector<float> x = noise(n, 5u + (unsigned)c.taps);
        for (int i = n / 3; i < n / 3 + n / 8; ++i) x[(size_t)i] = 0.f;  // a hole
        std::vector<std::vector<float>> y(2, std::vector<float>((size_t)n));
        std::uniform_int_distribution<int> chunk(1, 700);
        for (int i = 0; i < n;) {
            const int k = std::min(n - i, chunk(rng));
            float* o[2] = {y[0].data() + i, y[1].data() + i};
            cv.process(x.data() + i, o, k);
            i += k;
        }
        const double db = directError(h, x, y, b.plan.latency(), c.numOut);
        char what[160];
        std::snprintf(what, sizeof what, "B=%d taps=%d %s outs=%d levels=%d: error re peak (dB)", c.B, c.taps,
                      c.zl ? "zero-latency" : "latency B", c.numOut, b.plan.numLevels);
        check(db < -100.0, what, db);
    }
}

void testLatency() {
    std::printf("Latency\n");
    for (bool zl : {true, false}) {
        const int B = zl ? 32 : 128;
        std::vector<float> h(20000, 0.f);
        h[0] = 1.f;
        h[15000] = 0.5f;  // a late tap: levels >= 1 too
        const float* hp[1] = {h.data()};
        Built b;
        build(b, B, (int)h.size(), zl, 64 * B, hp, 1);
        Convolver cv;
        cv.prepare(b.plan, 1);
        cv.setKernel(&b.kernel);
        std::vector<float> x(40000, 0.f), y(40000, 0.f);
        x[777] = 1.f;
        float* o[1] = {y.data()};
        cv.process(x.data(), o, (int)x.size());
        int first = -1;
        for (size_t i = 0; i < y.size(); ++i)
            if (std::fabs(y[i]) > 1e-3f) { first = (int)i; break; }
        const int want = 777 + cv.latency();
        char what[128];
        std::snprintf(what, sizeof what, "%s: impulse at 777 -> first output at %d (declared latency %d)",
                      zl ? "zero-latency" : "block latency", first, cv.latency());
        check(first == want && std::fabs(y[(size_t)want] - 1.f) < 1e-5f && std::fabs(y[(size_t)want + 15000] - 0.5f) < 1e-5f, what);
    }
}

void testSilenceAndDenormals() {
    std::printf("Silence and denormals\n");
    const int taps = 48000;
    std::vector<float> h = decayingNoise(taps, 21u, 30000.f);
    const float* hp[1] = {h.data()};
    Built b;
    build(b, 128, taps, false, 8192, hp, 1);
    Convolver cv;
    cv.prepare(b.plan, 1);
    cv.setKernel(&b.kernel);
    const int n = 48000 * 6;
    std::vector<float> x = noise(n, 9u), y((size_t)n);
    const int stop = 48000;
    for (int i = stop; i < n; ++i) x[(size_t)i] = 0.f;
    float* o[1] = {y.data()};
    for (int i = 0; i < n; i += 256) {
        o[0] = y.data() + i;
        cv.process(x.data() + i, o, std::min(256, n - i));
    }
    int lastNz = 0;
    float peak = 0.f, after = 0.f;
    const int end = stop + taps + cv.latency();
    for (int i = 0; i < n; ++i) {
        if (y[(size_t)i] != 0.f) lastNz = i;
        peak = std::max(peak, std::fabs(y[(size_t)i]));
        if (i >= end) after = std::max(after, std::fabs(y[(size_t)i]));
    }
    const int maxP = b.plan.P[b.plan.numLevels - 1];
    char what[200];
    std::snprintf(what, sizeof what, "input stops at %d: after IR + latency (%d) |y| <= %.1f dB re peak (FFT rounding), "
                  "exactly 0 from %d (<= %d)", stop, end, 20 * std::log10(after / peak + 1e-30), lastNz + 1, end + 2 * maxP);
    check(after <= 1e-6f * peak && lastNz < end + 2 * maxP, what);
    check(cv.sleeping(), "state asleep (no FFT) after the whole history is silent");
    // tiny inputs or kernels (denormal range) must not slow the convolver down (no FTZ here, as in WebAssembly)
    std::vector<float> tiny(h);
    for (float& v : tiny) v *= 1e-30f;
    const float* tp[1] = {tiny.data()};
    Built bt;
    build(bt, 128, taps, false, 8192, tp, 1);
    auto timeFor = [&](float amp, const ConvKernel& k) {
        Convolver c2;
        c2.prepare(b.plan, 1);
        c2.setKernel(&k);
        std::vector<float> in = noise(48000 * 2, 4u, amp), out(in.size());
        float* oo[1] = {out.data()};
        const auto t0 = Clock::now();
        for (size_t i = 0; i < in.size(); i += 128) {
            oo[0] = out.data() + i;
            c2.process(in.data() + i, oo, 128);
        }
        const double t = since(t0);
        bool finite = true;
        for (float v : out) finite = finite && std::isfinite(v);
        return finite ? t : 1e9;
    };
    const double tn = timeFor(1.f, b.kernel), td = timeFor(1e-36f, b.kernel), tk = timeFor(1e-3f, bt.kernel);
    std::snprintf(what, sizeof what, "denormal-range input / kernel: finite, time ratio %.2f / %.2f (normal %.3f s)", td / tn,
                  tk / tn, tn);
    check(td / tn < 3.0 && tk / tn < 3.0, what);
}

void testSwap() {
    std::printf("Kernel change (cross-fade, no click)\n");
    const int B = 128, taps = 30000;
    std::vector<float> ha(taps, 0.f), hb(taps, 0.f);
    ha[1000] = 0.7f;
    hb[20000] = 0.9f;  // the new kernel lives in the last level: the cross-fade must wait for it
    const float* pa[1] = {ha.data()};
    const float* pb[1] = {hb.data()};
    Built A, Bk;
    build(A, B, taps, false, 8192, pa, 1);
    build(Bk, B, taps, false, 8192, pb, 1);
    Convolver cv;
    cv.prepare(A.plan, 1);
    cv.setKernel(&A.kernel);
    const int n = 48000 * 3;
    const float w = 2.f * 3.14159265f * 220.f / 48000.f;
    std::vector<float> x((size_t)n), y((size_t)n);
    for (int i = 0; i < n; ++i) x[(size_t)i] = std::sin(w * (float)i);
    int swapAt = -1;
    for (int i = 0; i < n; i += 64) {
        if (i >= 48000 && swapAt < 0 && cv.setKernel(&Bk.kernel, 4096)) swapAt = i;
        float* o[1] = {y.data() + i};
        cv.process(x.data() + i, o, std::min(64, n - i));
        if (const ConvKernel* r = cv.takeRetired()) check(r == &A.kernel, "the old kernel is handed back after the fade");
    }
    // a sum of 220 Hz sines with slowly moving gains: the second difference stays ~ w^2 * amplitude
    double d2 = 0.0;
    for (int i = 30000; i < n; ++i) d2 = std::max(d2, (double)std::fabs(y[(size_t)i] - 2.f * y[(size_t)i - 1] + y[(size_t)i - 2]));
    const double bound = (double)w * w * 1.6 * 1.05;
    char what[160];
    std::snprintf(what, sizeof what, "max |second difference| %.2e <= %.2e (a click would be ~1e-1)", d2, bound);
    check(d2 <= bound, what);
    const float endAmp = *std::max_element(y.end() - 4800, y.end());
    check(std::fabs(endAmp - 0.9f) < 0.01f && cv.active() == &Bk.kernel, "after the fade: only the new kernel (amplitude 0.9)");
}

void testBuilderSteps() {
    std::printf("Kernel builder in steps\n");
    std::vector<float> h = decayingNoise(50000, 31u, 30000.f);
    const float* hp[1] = {h.data()};
    ConvPlan plan = ConvPlan::make(128, 50000, false, 8192);
    ConvKernel a, b;
    a.allocate(plan, 1);
    b.allocate(plan, 1);
    KernelBuilder kb;
    kb.prepare(plan);
    kb.begin(&a, hp, 1, 50000);
    kb.runToEnd();
    kb.begin(&b, hp, 1, 50000);
    int steps = 0;
    while (!kb.step(20000.0)) ++steps;
    bool same = true;
    for (int l = 0; l < plan.numLevels; ++l)
        for (int p = 0; p < a.parts(l); ++p)
            same = same && std::memcmp(a.spectrum(0, l, p), b.spectrum(0, l, p), sizeof(float) * 2 * (size_t)plan.P[l]) == 0;
    char what[120];
    std::snprintf(what, sizeof what, "%d small steps give the same kernel as one build", steps);
    check(same && steps > 10, what);
}

void testShaper() {
    std::printf("IR shaping (size, decay, damping)\n");
    const double sr = 48000.0;
    ImpulseBank bank;
    const int n = 96000;
    std::vector<float> L = decayingNoise(n, 41u, (float)(1.6 * sr)), R = decayingNoise(n, 42u, (float)(1.6 * sr));
    bank.set(0, L.data(), R.data(), n, sr);
    const ImpulseData* d = bank.get(0);
    check(d && std::fabs(d->t60[1] - 1.6f) < 0.12f, "measured mid-band T30 of a 1.6 s noise decay", d ? d->t60[1] : 0.0);
    ImpulseShaper sh;
    sh.prepare((int)(6 * sr));
    auto t30 = [&](const float* x, int len) {
        std::vector<float> v(x, x + len);
        float t[3];
        ImpulseBank::analyse(v.data(), v.data(), len, sr, t);
        return t[1];
    };
    ShapeParams p;
    p.envelope = true;
    p.decay = 0.5f;
    sh.begin(d, sr, p);
    sh.runToEnd();
    const float half = t30(sh.channels()[0], sh.taps());
    check(std::fabs(half - 0.8f) < 0.1f, "Déclin 50 %: T30 halves (s)", half);
    p = ShapeParams();
    p.size = 1.25;
    sh.begin(d, sr, p);
    sh.runToEnd();
    check(std::abs(sh.taps() - (int)std::ceil(n * 1.25)) <= 1, "Taille 125 %: 25 % more taps");
    // engine rate != IR rate: 44.1 kHz IR resampled to 48 kHz keeps its duration
    bank.set(1, L.data(), R.data(), n, 44100.0);
    p = ShapeParams();
    sh.begin(bank.get(1), sr, p);
    sh.runToEnd();
    check(std::abs(sh.taps() - (int)std::ceil(n * 48000.0 / 44100.0)) <= 1, "44.1 kHz IR at 48 kHz: same duration");
}

void testEspaceAndCorps() {
    std::printf("Espace (send) and Corps (insert)\n");
    const double sr = 48000.0;
    ImpulseBank bank;
    // room: a click at 0 then a decaying tail; body: a pure impulse
    std::vector<float> room = decayingNoise(48000, 51u, 30000.f);
    room[0] = 1.f;
    bank.set(0, room.data(), room.data(), (int)room.size(), sr);
    std::vector<float> delta(4800, 0.f);
    delta[0] = 1.f;
    bank.set(kNumSpaceImpulses, delta.data(), delta.data(), (int)delta.size(), sr);
    // Espace: pre-delay 10 ms must be exact (the block latency is taken out of it)
    {
        Espace sp(bank);
        sp.prepare(sr, 512);
        ParamLayout lay;
        ParamBuilder b(lay, "fx.space.", "FX", "Espace");
        Espace::addParams(b);
        std::vector<float> p;
        for (int i = 0; i < lay.size(); ++i) p.push_back(lay.def(i).def);
        p[Espace::kIr] = 0.f;
        p[Espace::kPreDelay] = 10.f;
        p[Espace::kDamping] = 0.f;
        p[Espace::kLowCut] = 20.f;
        p[Espace::kHighCut] = 20000.f;
        sp.setParams(p.data());
        sp.finishBuilds();
        check(sp.ready(), "room kernel built");
        std::vector<float> l(9600, 0.f), r(9600, 0.f);
        l[0] = r[0] = 1.f;
        for (int i = 0; i < (int)l.size(); i += 32) {
            sp.setParams(p.data());
            sp.process(l.data() + i, r.data() + i, 32);
        }
        int first = -1;
        for (size_t i = 0; i < l.size(); ++i)
            if (std::fabs(l[i]) > 1e-3f) { first = (int)i; break; }
        char what[120];
        std::snprintf(what, sizeof what, "pre-delay 10 ms -> first reflection at sample %d (480 expected)", first);
        check(first >= 479 && first <= 481, what);
    }
    // Sympathie: the strings ring at the chord's pitches (C E G): the peak near C4 is in tune
    {
        Espace sp(bank);
        sp.prepare(sr, 512);
        ParamLayout lay;
        ParamBuilder b(lay, "fx.space.", "FX", "Espace");
        Espace::addParams(b);
        std::vector<float> p;
        for (int i = 0; i < lay.size(); ++i) p.push_back(lay.def(i).def);
        std::vector<float> dirac(4800, 0.f);  // a transparent room: the spectrum is the strings'
        dirac[0] = 1.f;
        bank.set(1, dirac.data(), dirac.data(), (int)dirac.size(), sr);
        p[Espace::kIr] = 1.f;
        p[Espace::kDamping] = 0.f;
        p[Espace::kSympathy] = 100.f;
        p[Espace::kLowCut] = 20.f;
        p[Espace::kHighCut] = 20000.f;
        sp.setParams(p.data());
        sp.finishBuilds();
        const int chord[3] = {0, 4, 7};
        sp.setHarmony(chord, 3);
        const int n = 1 << 17;
        std::vector<float> l((size_t)n, 0.f), r((size_t)n, 0.f);
        l[0] = r[0] = 1.f;
        for (int i = 0; i < n; i += 32) {
            sp.setParams(p.data());
            sp.process(l.data() + i, r.data() + i, 32);
        }
        // spectrum of the tail (after the room's direct impulse), Hann window
        RealFft f;
        f.init(n);
        std::vector<float> x((size_t)n), re((size_t)n / 2), im((size_t)n / 2), w((size_t)(2 * n));
        for (int i = 0; i < n; ++i) x[(size_t)i] = (i < 4800 ? 0.f : l[(size_t)i]) * (0.5f - 0.5f * std::cos(6.2831853f * i / n));
        f.forward(x.data(), re.data(), im.data(), w.data());
        auto mag = [&](int k) { return std::hypot((double)re[(size_t)k], (double)im[(size_t)k]); };
        const double binHz = sr / n;
        int kb = (int)(250.0 / binHz);
        for (int k = kb; k < (int)(275.0 / binHz); ++k)
            if (mag(k) > mag(kb)) kb = k;
        const double a = std::log(mag(kb - 1)), bb = std::log(mag(kb)), c = std::log(mag(kb + 1));
        const double peak = (kb + 0.5 * (a - c) / (a - 2 * bb + c)) * binHz;
        const double cents = 1200.0 * std::log2(peak / 261.6256);
        char what[120];
        std::snprintf(what, sizeof what, "Sympathie on C-E-G: string near C4 rings at %.2f Hz (%+.1f cents)", peak, cents);
        check(std::fabs(cents) < 3.0, what);
    }
    // Corps: body = impulse, mix 100 % -> output = input, with no delay
    {
        Corps co(bank);
        co.prepare(sr, 512);
        co.setParams(1, 1.f, 1.f);
        co.finishBuilds();
        std::vector<float> l = noise(48000, 61u), r = l, ref = l;
        for (int i = 0; i < (int)l.size(); i += 100) co.process(l.data() + i, r.data() + i, std::min(100, (int)l.size() - i));
        const float g = kImpulses[kNumSpaceImpulses].gain;  // the bank applies the library loudness gain
        double e = 0.0;
        for (size_t i = 24000; i < l.size(); ++i) e = std::max(e, (double)std::fabs(l[i] - g * ref[i]));
        check(e < 1e-4, "body = impulse at 100 %: output = gain x input (zero latency), max error", e);
    }
}

void testEngine() {
    std::printf("Engine with the shipped impulse responses\n");
    Engine eng;
    const std::string dir = pnbtools::defaultImpulseDir();
    const int loaded = dir.empty() ? 0 : pnbtools::loadImpulses(eng, dir);
    check(loaded == kNumImpulses, "all assets/ir files decoded and loaded", loaded);
    eng.prepare(48000.0, 256);
    const auto& L = eng.layout();
    eng.setParamNorm(eng.paramIndex("g.play"), 1.f);
    for (int t = 1; t <= 6; ++t) {
        const int i = eng.paramIndex("t" + std::to_string(t) + ".mix.body");
        eng.setParamNorm(i, L.toNorm(i, (float)(1 + (t - 1) % kNumBodyImpulses)));
    }
    std::vector<float> l(256), r(256);
    bool finite = true;
    float peak = 0.f;
    for (int ir = 0; ir < kNumSpaceImpulses; ++ir) {
        const int i = eng.paramIndex("fx.space.ir");
        eng.setParamNorm(i, L.toNorm(i, (float)ir));
        for (int k = 0; k < (g_quick ? 48000 / 4 : 48000 * 2) / 256; ++k) {  // per room; kernels rebuilt in the blocks
            eng.process(l.data(), r.data(), 256);
            for (int j = 0; j < 256; ++j) {
                finite = finite && std::isfinite(l[(size_t)j]) && std::isfinite(r[(size_t)j]);
                peak = std::max(peak, std::max(std::fabs(l[(size_t)j]), std::fabs(r[(size_t)j])));
            }
        }
    }
    check(finite && peak > 1e-3f && peak <= 1.f, "every room and body in the song: finite, below the ceiling", peak);
}

void bench() {
    std::printf("CPU (one core, mono in -> stereo out)\n");
    const double sr = 48000.0;
    struct Case { const char* what; double secs; int B, maxP; bool zl; int block; };
    const Case cases[] = {{"Espace, 4 s stereo IR, B=128", 4.0, 128, 8192, false, 128},
                          {"Espace, 4 s stereo IR, B=128", 4.0, 128, 8192, false, 512},
                          {"Espace, 6 s stereo IR, B=128", 6.0, 128, 8192, false, 128},
                          {"Corps, 0.3 s stereo body, zero latency B=32", 0.3, 32, 2048, true, 128}};
    for (const Case& c : cases) {
        const int taps = (int)(c.secs * sr);
        std::vector<float> a = decayingNoise(taps, 1u, (float)taps), b = decayingNoise(taps, 2u, (float)taps);
        const float* hp[2] = {a.data(), b.data()};
        Built k;
        const auto tb = Clock::now();
        build(k, c.B, taps, c.zl, c.maxP, hp, 2);
        const double buildMs = since(tb) * 1e3;
        Convolver cv;
        cv.prepare(k.plan, 2);
        cv.setKernel(&k.kernel);
        std::vector<float> x = noise(c.block, 3u), y0((size_t)c.block), y1((size_t)c.block);
        float* o[2] = {y0.data(), y1.data()};
        const int total = (int)(sr * 20);
        std::vector<double> ts;
        const auto t0 = Clock::now();
        for (int i = 0; i < total; i += c.block) {
            x[0] = (float)(i & 7) * 0.1f;  // never silent
            const auto a0 = Clock::now();
            cv.process(x.data(), o, c.block);
            ts.push_back(since(a0));
        }
        const double cpu = since(t0) / 20.0 * 100.0;
        std::sort(ts.begin(), ts.end());
        std::printf("  %-44s block %3d: %.2f %% of a core, p50 %.1f us, p99 %.1f us (block = %.0f us), build %.1f ms\n",
                    c.what, c.block, cpu, ts[ts.size() / 2] * 1e6, ts[ts.size() * 99 / 100] * 1e6, c.block / sr * 1e6,
                    buildMs);
    }
}
}  // namespace

int main(int argc, char** argv) {
    const bool onlyBench = argc > 1 && !std::strcmp(argv[1], "--bench");
    g_quick = argc > 1 && !std::strcmp(argv[1], "--quick");
    if (!onlyBench) {
        testFft();
        testAccuracy();
        testLatency();
        testSilenceAndDenormals();
        testSwap();
        testBuilderSteps();
        testShaper();
        testEspaceAndCorps();
        testEngine();
    }
    if (!g_quick) bench();
    std::printf(g_fail ? "%d FAILED\n" : "all tests passed\n", g_fail);
    return g_fail ? 1 : 0;
}
