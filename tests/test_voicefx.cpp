// Penombre — voice effects (tN.vfx.*): measurements of the reverberations, chorus and colours, robustness.
// docs/VOICE_FX.md quotes the figures this test prints.
//   penombre_test_voicefx [quick]   (quick: fewer decays, no long tails)
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <random>
#include <string>
#include <vector>

#include "Engine.h"
#include "fx/voice/VoiceFx.h"
#include "vfx/Measure.h"
#include "vfx/RevProbe.h"

using namespace pnb;
using namespace pnbm;

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; std::printf("  FAIL: " __VA_ARGS__); std::printf("\n"); } } while (0)

static const char* kRev[] = {"Off", "Plate", "Hall", "Chamber", "Wood Room", "Cloud", "Shimmer", "Spring"};
static const char* kCh[] = {"Off", "Chorus I", "Chorus II", "Ensemble", "Dimension", "Vibrato"};
static const char* kCol[] = {"Off", "Tape", "Dust", "Rotary", "Tremolo", "Halo", "Swell"};
static const float SR = 48000.f;

static double cpuNow() {
    timespec t;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return t.tv_sec + 1e-9 * t.tv_nsec;
}
static std::vector<float> mono(const std::vector<float>& L, const std::vector<float>& R) {
    std::vector<float> m(L.size());
    for (size_t i = 0; i < L.size(); ++i) m[i] = 0.5f * (L[i] + R[i]);
    return m;
}
static double rmsDb(const std::vector<float>& x, size_t a, size_t b) {
    double s = 0;
    for (size_t i = a; i < std::min(b, x.size()); ++i) s += (double)x[i] * x[i];
    return 10 * std::log10(s / std::max<size_t>(1, std::min(b, x.size()) - a) + 1e-30);
}
static double centsStd(const std::vector<double>& f, double f0) {
    double m = 0, s = 0;
    for (double v : f) m += 1200 * std::log2(v / f0);
    m /= f.size();
    for (double v : f) { const double c = 1200 * std::log2(v / f0) - m; s += c * c; }
    return std::sqrt(s / f.size());
}

// ------------------------------------------------------------------------------------------------ reverb
static void testReverb(bool quick) {
    std::printf("== reverberation (T60 at 1 kHz octave band, T20 fit; mixing time = echo density 0.9)\n");
    std::printf("%-10s %6s %7s %7s %7s %7s %8s %7s %7s %7s %7s\n", "type", "T60", "meas", "err%", "T60@250", "T60@4k",
                "mix ms", "rho", "flutter", "peak dB", "E");
    for (int type = 1; type <= 7; ++type) {
        std::vector<float> decays = quick ? std::vector<float>{2.5f} : std::vector<float>{0.5f, 1.f, 2.5f, 8.f};
        if (!quick && (type == 2 || type == 5 || type == 6)) decays.push_back(20.f);
        for (float dec : decays) {
            RevSetup st;
            st.type = type;
            st.s.t60 = dec;
            std::vector<float> L, R;
            impulseResponse(st, dec * 1.15 + 0.6, L, R, SR);
            const auto M = mono(L, R);
            const double t1k = bandT60(L, R, 1000, SR), t250 = bandT60(L, R, 250, SR), t4k = bandT60(L, R, 4000, SR);
            const double err = 100.0 * (t1k / dec - 1.0);
            const double mixMs = mixingTimeMs(M, SR, 0.9);
            double E = 0;
            for (size_t i = 0; i < L.size(); ++i) E += 0.5 * ((double)L[i] * L[i] + (double)R[i] * R[i]);
            // late tail: decay removed; flutter (whitened autocorrelation) and isolated modes (Welch peaks)
            const double t0 = std::min(0.15, dec * 0.2), t1 = t0 + std::max(1.2, std::min(4.0, dec * 0.6));
            const double rho = correlation(L, R, (size_t)(t0 * SR), (size_t)(t1 * SR));
            const auto tail = flattenedTail(M, SR, t0, std::min(t1, (double)M.size() / SR), t1k > 0 ? t1k : dec);
            const double ac = maxAutocorr(tail, SR), pk = spectralPeakDb(tail, SR);
            std::printf("%-10s %6.1f %7.2f %+6.1f%% %7.2f %7.2f %8.0f %+7.3f %7.3f %7.1f %7.3f\n", kRev[type], dec, t1k, err,
                        t250, t4k, mixMs, rho, ac, pk, E);
            CHECK(std::fabs(err) <= 10.0, "%s: T60 %.2f s for %.2f s (%+.1f %%)", kRev[type], t1k, dec, err);
            CHECK(std::fabs(rho) < 0.3, "%s: inter-channel correlation of the tail %.3f", kRev[type], rho);
            if (dec >= 2.f) {
                CHECK(ac < 0.2, "%s %.1f s: flutter (autocorrelation peak %.3f)", kRev[type], dec, ac);
                // small rooms are meant for short decays: their modal density is checked at 2.5 s with more room
                const double lim = (type == 3 || type == 4) ? 9.5 : 7.0;
                CHECK(pk < lim, "%s %.1f s: isolated mode (%.1f dB over the 1/3-octave level)", kRev[type], dec, pk);
            }
            if (dec == 2.5f) {
                const double lim = type == 2 || type == 6 ? 120.0 : (type == 5 ? 150.0 : 80.0);
                CHECK(mixMs <= lim, "%s: echo density reaches 0.9 at %.0f ms (limit %.0f)", kRev[type], mixMs, lim);
                CHECK(E > 0.15 && E < 0.6, "%s: wet energy %.3f out of the calibrated range", kRev[type], E);
            }
        }
        if (quick) continue;
        // Size scales the room, T60 stays
        for (float size : {0.f, 1.f}) {
            RevSetup st;
            st.type = type;
            st.s.size = size;
            std::vector<float> L, R;
            impulseResponse(st, 3.5, L, R, SR);
            const double t1k = bandT60(L, R, 1000, SR);
            std::printf("%-10s size %3.0f%%: T60 %.2f (%+.1f%%)\n", kRev[type], size * 100, t1k, 100 * (t1k / 2.5 - 1));
            CHECK(std::fabs(t1k / 2.5 - 1) <= 0.1, "%s size %.0f%%: T60 %.2f", kRev[type], size * 100, t1k);
        }
        // frequency-dependent decay
        {
            RevSetup a, b, c, d;
            a.type = b.type = c.type = d.type = type;
            a.s.damp = 0.f; b.s.damp = 0.85f; c.s.low = 0.f; d.s.low = 1.f;
            std::vector<float> L, R;
            impulseResponse(a, 3.5, L, R, SR);
            const double a1 = bandT60(L, R, 1000, SR), a4 = bandT60(L, R, 4000, SR);
            impulseResponse(b, 3.5, L, R, SR);
            const double b1 = bandT60(L, R, 1000, SR), b4 = bandT60(L, R, 4000, SR);
            impulseResponse(c, 3.5, L, R, SR);
            const double c1 = bandT60(L, R, 1000, SR), c2 = bandT60(L, R, 250, SR);
            impulseResponse(d, 6.0, L, R, SR);
            const double d1 = bandT60(L, R, 1000, SR), d2 = bandT60(L, R, 250, SR);
            std::printf("%-10s damping 0%%: 4k/1k %.2f  85%%: %.2f | low decay 0%%: 250/1k %.2f  100%%: %.2f\n", kRev[type],
                        a4 / a1, b4 / b1, c2 / c1, d2 / d1);
            CHECK(b4 / b1 < 0.65 && a4 / a1 > b4 / b1 + 0.2, "%s: damping does not shorten the highs", kRev[type]);
            CHECK(c2 / c1 < 0.85 && d2 / d1 > 1.3, "%s: low decay has no effect", kRev[type]);
        }
    }
    // modulation breaks the ringing without pitch wobble: a sustained sine through the room
    std::printf("== modulation: pitch of a 440 Hz sine through the reverberation (wet only), std over 100 ms windows\n");
    for (int type : {1, 2, 5, 6}) {
        for (float mod : {0.3f, 1.f}) {
            RevSetup st;
            st.type = type;
            st.s.mod = mod;
            std::vector<float> in((size_t)(6 * SR));
            for (size_t i = 0; i < in.size(); ++i) in[i] = 0.3f * std::sin(2 * M_PI * 440.0 * i / SR);
            std::vector<float> L, R;
            runReverb(st, in, 6.0, L, R, SR);
            const auto f = peakTrack(mono(L, R), SR, 440.0, 2.0, 6.0);
            const double c = centsStd(f, 440.0);
            std::printf("%-10s mod %3.0f%%: %.2f cents\n", kRev[type], mod * 100, c);
            if (mod < 0.5f) CHECK(c < 1.0, "%s: pitch wobble %.2f cents at modulation 30 %%", kRev[type], c);
            if (type != 6) CHECK(c < 3.0, "%s: pitch wobble %.2f cents at modulation 100 %%", kRev[type], c);
        }
    }
    // pre-delay is exact (no modulation: the unit is time invariant)
    {
        RevSetup a, b;
        a.type = b.type = 2;
        a.s.mod = b.s.mod = 0.f;
        a.predelayMs = 0.f;
        b.predelayMs = 50.f;
        std::vector<float> La, Ra, Lb, Rb;
        impulseResponse(a, 1.0, La, Ra, SR);
        impulseResponse(b, 1.0, Lb, Rb, SR);
        double md = 0, mx = 0;
        for (size_t i = 0; i + 2400 < La.size(); ++i) {
            md = std::max(md, (double)std::fabs(Lb[i + 2400] - La[i]));
            mx = std::max(mx, (double)std::fabs(La[i]));
        }
        size_t first = 0;
        while (first < Lb.size() && Lb[first] == 0.f) ++first;
        std::printf("pre-delay 50 ms: IR shifted by exactly 2400 samples (max difference %.2e of %.2e)\n", md, mx);
        CHECK(md < 1e-6 * std::max(1.0, mx) && first >= 2400, "pre-delay not exact");
    }
    // width 0 = mono
    {
        RevSetup st;
        st.type = 2;
        st.width = 0.f;
        std::vector<float> L, R;
        impulseResponse(st, 1.5, L, R, SR);
        const double rho = correlation(L, R, 4800, 60000);
        CHECK(rho > 0.99, "width 0: correlation %.3f", rho);
    }
}

// ------------------------------------------------------------------------------------------------ voice chain
struct Chain {
    VoiceFx fx;
    std::vector<float> p;
    ParamLayout layout;
    int block = 256;
    Chain() {
        ParamBuilder b(layout, "t1.vfx.", "T1", "Voice FX");
        VoiceFx::addParams(b);
        for (int i = 0; i < layout.size(); ++i) p.push_back(layout.def(i).def);
        fx.prepare(SR, block);
        fx.setParams(p.data());
    }
    void set(int k, float v) { p[(size_t)k] = v; }
    /// processes in place, blocks of `block` (setParams every block)
    void run(std::vector<float>& L, std::vector<float>& R) {
        for (size_t pos = 0; pos < L.size(); pos += (size_t)block) {
            const int n = (int)std::min<size_t>((size_t)block, L.size() - pos);
            fx.setParams(p.data());
            fx.process(&L[pos], &R[pos], n);
        }
    }
};

static std::vector<float> sine(double f, double secs, float amp, double fade = 0.0) {
    std::vector<float> x((size_t)(secs * SR));
    for (size_t i = 0; i < x.size(); ++i) {
        const double t = i / SR;
        double g = amp;
        if (fade > 0) g *= std::min(1.0, std::min(t / fade, (secs - t) / fade));
        x[i] = (float)(g * std::sin(2 * M_PI * f * t));
    }
    return x;
}
/// Largest |second difference| of y in [a, b), relative to the input sine's own (detects clicks).
static double clickRatio(const std::vector<float>& y, size_t a, size_t b, double ref) {
    double m = 0;
    for (size_t i = std::max<size_t>(a, 2); i < std::min(b, y.size()); ++i) m = std::max(m, (double)std::fabs(y[i] - 2 * y[i - 1] + y[i - 2]));
    return m / ref;
}

/// Noise with a musical (pink-like, -3 dB/octave above 500 Hz) spectrum.
static std::vector<float> noise(double secs, float amp, uint32_t seed) {
    std::mt19937 g(seed);
    std::normal_distribution<float> nd(0.f, amp);
    std::vector<float> x((size_t)(secs * SR));
    float b0 = 0, b1 = 0, b2 = 0;
    for (auto& v : x) {  // Kellet's economy pink filter
        const float w = nd(g);
        b0 = 0.99765f * b0 + w * 0.0990460f;
        b1 = 0.96300f * b1 + w * 0.2965164f;
        b2 = 0.57000f * b2 + w * 1.0526913f;
        v = 0.25f * (b0 + b1 + b2 + w * 0.1848f);
    }
    return x;
}

static void testChorus() {
    std::printf("== chorus (level: noise at -20 dBFS rms; pitch: 220 Hz sine)\n");
    for (int t = 1; t <= 5; ++t) {
        Chain c;
        c.set(VfxP::Chorus, (float)t);
        auto N = noise(3, 0.1f, 7), NR = N;
        const auto ref = N;
        c.run(N, NR);
        const double inDb = rmsDb(ref, 24000, 144000), outDb = rmsDb(N, 24000, 144000);
        Chain cs;
        cs.set(VfxP::Chorus, (float)t);
        auto L = sine(220, 4, 0.25f), R = L;
        cs.run(L, R);
        const auto f = peakTrack(mono(L, R), SR, 220.0, 1.0, 4.0);
        double fmin = 1e9, fmax = 0;
        for (double v : f) { fmin = std::min(fmin, v); fmax = std::max(fmax, v); }
        const double wob = 1200 * std::log2(fmax / fmin) / 2;
        std::printf("%-10s level %+5.1f dB  pitch range +-%.1f cents (100 ms windows)\n", kCh[t], outDb - inDb, wob);
        CHECK(std::fabs(outDb - inDb) < 3.0, "%s: level change %.1f dB", kCh[t], outDb - inDb);
        if (t == 4) CHECK(wob < 3.0, "Dimension should barely move the pitch (%.1f cents)", wob);
        if (t == 5) CHECK(wob > 5.0 && wob < 60.0, "Vibrato depth %.1f cents", wob);
    }
    // hiss of the bucket brigade: inaudible
    {
        Chain c;
        c.set(VfxP::Chorus, 2);
        std::vector<float> L((size_t)(2 * SR), 0.f), R = L;
        c.run(L, R);
        const double n = rmsDb(L, 24000, 96000);
        std::printf("Chorus II on silence: %.0f dBFS\n", n);
        CHECK(n < -110.0, "chorus hiss %.0f dBFS on silence", n);
        auto S = sine(220, 2, 0.25f), S2 = S;
        Chain d;
        d.set(VfxP::Chorus, 2);
        d.set(VfxP::ChMix, 100);
        d.run(S, S2);
        // noise next to the tone: energy away from the harmonics of 220 Hz (above 4.5 kHz, where the tone has none)
        std::vector<float> hp(S.size());
        Biquad h1, h2;
        h1.set(Biquad::HighPass, 4500, 0.7f, 0, SR);
        h2.set(Biquad::HighPass, 4500, 0.7f, 0, SR);
        for (size_t i = 0; i < S.size(); ++i) hp[i] = h2.tick(h1.tick(S[i]));
        const double hn = rmsDb(hp, 24000, 96000);
        std::printf("Chorus II, 100 %% wet, hiss and distortion above 4.5 kHz with a -12 dB tone: %.0f dBFS\n", hn);
        CHECK(hn < -70.0, "chorus hiss / distortion %.0f dBFS", hn);
    }
}

static void testColour() {
    std::printf("== colours (220 Hz sine, -12 dBFS, amount 50 %%)\n");
    for (int t = 1; t <= 6; ++t) {
        Chain c;
        c.set(VfxP::Color, (float)t);
        float h[3] = {57.f, 60.f, 64.f};
        c.fx.setHarmony(h, 3, 12.f);
        auto L = sine(220, 4, 0.25f, 0.01), R = L;
        const auto ref = L;
        c.run(L, R);
        const double d = rmsDb(mono(L, R), 48000, 180000) - rmsDb(ref, 48000, 180000);
        std::printf("%-8s level %+5.1f dB\n", kCol[t], d);
        CHECK(std::fabs(d) < 6.0, "%s: level change %.1f dB", kCol[t], d);
    }
    // Tape: wow and flutter move the pitch (a little), none at amount 0; the hiss stops after the music
    for (float amt : {0.f, 100.f}) {
        Chain c;
        c.set(VfxP::Color, 1);
        c.set(VfxP::ColorAmt, amt);
        auto L = sine(440, 6, 0.25f), R = L;
        c.run(L, R);
        const auto f = peakTrack(L, SR, 440.0, 2.0, 6.0);
        const double s = centsStd(f, 440.0);
        std::printf("Tape amount %3.0f%%: pitch std %.2f cents\n", amt, s);
        if (amt == 0.f) CHECK(s < 0.2, "tape at 0 %% wobbles (%.2f cents)", s);
        else CHECK(s > 0.8 && s < 8.0, "tape wow %.2f cents", s);
    }
    {
        Chain c;
        c.set(VfxP::Color, 1);
        c.set(VfxP::ColorAmt, 100);
        auto L = sine(440, 1, 0.25f, 0.01);
        L.resize((size_t)(8 * SR), 0.f);
        auto R = L;
        c.run(L, R);
        const double hiss = rmsDb(L, (size_t)(0.5 * SR), (size_t)(0.9 * SR)), after = rmsDb(L, (size_t)(7 * SR), (size_t)(8 * SR));
        std::printf("Tape 100%%: %.0f dBFS during the note, %.0f dBFS 6 s after it (the hiss gate has closed)\n", hiss, after);
        CHECK(after < -140.0, "tape hiss does not stop on silence (%.0f dBFS)", after);
    }
    // Rotary: rotor speeds slow below 50 %, fast above, each with its inertia; the sound is modulated at the horn speed
    {
        Chain c;
        c.set(VfxP::Color, 3);
        c.set(VfxP::ColorAmt, 100);
        c.set(VfxP::ColorRate, 25);
        auto L = sine(2000, 12, 0.25f), R = L;
        double hornAt[12] = {0}, drumAt[12] = {0};
        for (size_t pos = 0; pos < L.size(); pos += 256) {
            if (pos >= (size_t)(5 * SR)) c.set(VfxP::ColorRate, 75);
            const int n = (int)std::min<size_t>(256, L.size() - pos);
            c.fx.setParams(c.p.data());
            c.fx.process(&L[pos], &R[pos], n);
            const size_t sec = pos / 48000;
            hornAt[sec] = c.fx.colour().rotary().hornHz();
            drumAt[sec] = c.fx.colour().rotary().drumHz();
        }
        std::printf("Rotary: horn %.2f Hz / drum %.2f Hz slow; after the switch to fast: horn %.2f %.2f %.2f, drum %.2f %.2f %.2f %.2f Hz (1 s steps)\n",
                    hornAt[4], drumAt[4], hornAt[5], hornAt[6], hornAt[7], drumAt[5], drumAt[6], drumAt[8], drumAt[11]);
        CHECK(hornAt[4] > 0.6 && hornAt[4] < 1.1 && drumAt[4] < hornAt[4], "rotary slow speeds");
        CHECK(hornAt[11] > 6.0 && hornAt[11] < 8.0 && drumAt[11] > 4.5, "rotary fast speeds");
        CHECK(hornAt[6] > 4.0 && drumAt[6] < 0.8 * drumAt[11], "horn accelerates faster than the drum");
        // envelope spectrum of the left microphone (slow part): a peak at the horn's rotation
        std::vector<std::complex<double>> a(8192);
        for (int k = 0; k < 8192 && 4800 + 48 * (size_t)k + 48 < (size_t)(4.9 * SR); ++k) {
            double e = 0;
            for (int j = 0; j < 48; ++j) e += std::fabs(L[(size_t)(4800 + 48 * k + j)]);
            a[(size_t)k] = e;
        }
        double mean = 0;
        int cnt = 0;
        for (int k = 0; k < 8192 && 4800 + 48 * (size_t)k + 48 < (size_t)(4.9 * SR); ++k) { mean += a[(size_t)k].real(); ++cnt; }
        for (int k = 0; k < cnt; ++k) a[(size_t)k] -= mean / cnt;
        for (int k = cnt; k < 8192; ++k) a[(size_t)k] = 0;
        fft(a, false);
        const double df = 1000.0 / 8192.0;
        size_t best = (size_t)(0.3 / df);
        for (size_t k = best; k < (size_t)(3.0 / df); ++k) if (std::abs(a[k]) > std::abs(a[best])) best = k;
        std::printf("Rotary: envelope modulation peak at %.2f Hz (horn at %.2f Hz)\n", best * df, hornAt[4]);
        CHECK(std::fabs(best * df - hornAt[4]) < 0.25 * hornAt[4] || std::fabs(best * df - 2 * hornAt[4]) < 0.25 * hornAt[4],
              "rotary modulation not at the rotor speed");
    }
    // Tremolo: the low band and the high band move in opposite phase at the rate
    {
        Chain c;
        c.set(VfxP::Color, 4);
        c.set(VfxP::ColorAmt, 100);
        c.set(VfxP::ColorRate, 50);
        std::vector<float> L((size_t)(4 * SR)), R;
        for (size_t i = 0; i < L.size(); ++i) L[i] = 0.2f * (float)(std::sin(2 * M_PI * 150 * i / SR) + std::sin(2 * M_PI * 4000 * i / SR));
        R = L;
        c.run(L, R);
        Biquad lp, hp;
        lp.set(Biquad::LowPass, 400, 0.7f, 0, SR);
        hp.set(Biquad::HighPass, 1600, 0.7f, 0, SR);
        std::vector<float> lo(L.size()), hi(L.size());
        for (size_t i = 0; i < L.size(); ++i) { lo[i] = lp.tick(L[i]); hi[i] = hp.tick(L[i]); }
        std::vector<float> el, eh;
        for (size_t i = 24000; i + 480 < L.size(); i += 480) {
            el.push_back((float)std::sqrt(std::pow(10.0, rmsDb(lo, i, i + 480) / 10)));
            eh.push_back((float)std::sqrt(std::pow(10.0, rmsDb(hi, i, i + 480) / 10)));
        }
        double num = 0, a2 = 0, b2 = 0, ma = 0, mb = 0;
        for (size_t k = 0; k < el.size(); ++k) { ma += el[k]; mb += eh[k]; }
        ma /= el.size(); mb /= eh.size();
        for (size_t k = 0; k < el.size(); ++k) { num += (el[k] - ma) * (eh[k] - mb); a2 += (el[k] - ma) * (el[k] - ma); b2 += (eh[k] - mb) * (eh[k] - mb); }
        const double corr = num / std::sqrt(a2 * b2);
        std::printf("Tremolo: correlation of the low and high band envelopes %.2f (opposite phase: about -1)\n", corr);
        CHECK(corr < -0.7, "harmonic tremolo bands not in opposite phase (%.2f)", corr);
    }
    // Halo: sympathetic strings of the chord bloom (the octave of a chord tone rings), then follow a new chord
    {
        Chain c;
        c.set(VfxP::Color, 5);
        c.set(VfxP::ColorAmt, 100);
        float cmaj[3] = {60.f, 64.f, 67.f};
        c.fx.setHarmony(cmaj, 3, 12.f);
        auto L = sine(261.6256, 2, 0.2f, 0.01);
        L.resize((size_t)(3 * SR), 0.f);
        auto R = L;
        c.run(L, R);
        const double ring = rmsDb(L, (size_t)(2.2 * SR), (size_t)(2.6 * SR));
        std::printf("Halo: C4 note on a C major chord, 0.2-0.6 s after the note: %.0f dBFS of sympathetic ringing\n", ring);
        CHECK(ring > -50.0, "halo does not ring (%.0f dBFS)", ring);
        Chain d;
        d.set(VfxP::Color, 5);
        d.set(VfxP::ColorAmt, 100);
        float dmin[3] = {62.f, 65.f, 69.f};
        d.fx.setHarmony(dmin, 3, 12.f);
        auto L2 = sine(261.6256, 2, 0.2f, 0.01);
        L2.resize((size_t)(3 * SR), 0.f);
        auto R2 = L2;
        d.run(L2, R2);
        const double off = rmsDb(L2, (size_t)(2.2 * SR), (size_t)(2.6 * SR));
        std::printf("Halo: the same C4 on a D minor chord: %.0f dBFS (C is not a chord tone)\n", off);
        CHECK(off < ring - 15.0, "halo rings for a note out of the chord (%.0f vs %.0f dBFS)", off, ring);
    }
    // Swell: the tail is ducked by the attack, then swells behind the note
    {
        Chain c;
        c.set(VfxP::Color, 6);
        c.set(VfxP::ColorAmt, 100);
        c.set(VfxP::ColorRate, 50);
        auto L = sine(330, 4, 0.2f, 0.005), R = L;
        const auto dry = L;
        c.run(L, R);
        std::vector<float> wet(L.size());
        for (size_t i = 0; i < L.size(); ++i) wet[i] = L[i] - dry[i];
        const double early = rmsDb(wet, (size_t)(0.02 * SR), (size_t)(0.12 * SR)), later = rmsDb(wet, (size_t)(1.0 * SR), (size_t)(1.5 * SR));
        std::printf("Swell: wet part during the attack %.0f dBFS, one second later %.0f dBFS\n", early, later);
        CHECK(later > early + 10.0, "swell does not bloom after the attack");
    }
}

// ------------------------------------------------------------------------------------------------ robustness
static void testSwitchingAndFuzz(bool quick) {
    std::printf("== type changes without clicks (440 Hz sine, a type change every 0.3 s)\n");
    for (int which : {VfxP::Reverb, VfxP::Chorus, VfxP::Color}) {
        Chain c;
        const int count = which == VfxP::Reverb ? 8 : (which == VfxP::Chorus ? 6 : 7);
        c.set(VfxP::RvMix, 40);
        auto L = sine(440, 0.3 * count * 2 + 1, 0.25f), R = L;
        const double ref = 0.25 * std::pow(2 * M_PI * 440 / SR, 2);
        std::vector<size_t> sw;
        int k = 0;
        for (size_t pos = 0; pos < L.size(); pos += 256) {
            if (pos >= (size_t)(0.3 * SR) * (size_t)(k + 1)) { ++k; c.set(which, (float)(k % count)); sw.push_back(pos); }
            const int n = (int)std::min<size_t>(256, L.size() - pos);
            c.fx.setParams(c.p.data());
            c.fx.process(&L[pos], &R[pos], n);
        }
        double worst = 0;
        int at = -1;
        for (size_t q = 0; q < sw.size(); ++q) {
            // Dust crackles on purpose: its changes are not judged
            if (which == VfxP::Color && ((q % count) == 2 || ((q + 1) % count) == 2)) continue;
            // the cross-fades last 20 to 50 ms; the reference is the steady sound of the two types around the change
            // (a reverberation or a colour adds high frequencies of its own)
            const size_t s0 = sw[q], w = 2880;
            const double steady = std::max(clickRatio(L, s0 - 3 * w, s0 - w, ref), clickRatio(L, s0 + 2 * w, s0 + 4 * w, ref));
            const double r = clickRatio(L, s0, s0 + w, ref) / std::max(1.0, steady);
            if (r > worst) { worst = r; at = (int)q; }
        }
        if (at >= 0) std::printf("  (worst at change %d: %d -> %d)\n", at, at % count, (at + 1) % count);
        const double steady = clickRatio(L, (size_t)(0.1 * SR), (size_t)(0.29 * SR), ref);
        std::printf("%-7s: second difference at the changes %.2f x the steady one (%.2f x the tone's own away from them)\n",
                    which == VfxP::Reverb ? "reverb" : which == VfxP::Chorus ? "chorus" : "colour", worst, steady);
        CHECK(worst < 2.0, "click on a type change (%.2f)", worst);
    }
    std::printf("== fuzz: random parameters, types, inputs (impulses, noise, DC, +20 dB)\n");
    std::mt19937 rng(1234);
    std::uniform_real_distribution<float> U(0.f, 1.f);
    const int secs = quick ? 8 : 40;
    for (int run = 0; run < (quick ? 1 : 3); ++run) {
        Chain c;
        float peak = 0;
        bool finite = true;
        std::vector<float> L(256), R(256);
        for (int b = 0; b < secs * 48000 / 256; ++b) {
            if (U(rng) < 0.05f)
                for (int k = 0; k < c.layout.size(); ++k) {
                    const ParamDef& d = c.layout.def(k);
                    float v = d.min + (d.max - d.min) * U(rng);
                    if (U(rng) < 0.2f) v = U(rng) < 0.5f ? d.min : d.max;
                    if (d.type != ParamType::Float) v = std::round(v);
                    c.p[(size_t)k] = v;
                }
            const int mode = (b / 40) % 5;
            for (int i = 0; i < 256; ++i) {
                float x = 0;
                if (mode == 0) x = (i == 0) ? 1.f : 0.f;
                else if (mode == 1) x = (U(rng) * 2 - 1) * 0.5f;
                else if (mode == 2) x = 0.7f;
                else if (mode == 3) x = (U(rng) * 2 - 1) * 10.f;
                L[(size_t)i] = x;
                R[(size_t)i] = mode == 1 ? (U(rng) * 2 - 1) * 0.5f : x;
            }
            c.fx.setParams(c.p.data());
            c.fx.process(L.data(), R.data(), 256);
            for (int i = 0; i < 256; ++i) {
                if (!std::isfinite(L[(size_t)i]) || !std::isfinite(R[(size_t)i])) finite = false;
                peak = std::max(peak, std::max(std::fabs(L[(size_t)i]), std::fabs(R[(size_t)i])));
            }
        }
        std::printf("fuzz run %d: %d s, peak %.1f, %s\n", run, secs, peak, finite ? "finite" : "NAN/INF");
        CHECK(finite && peak < 200.f, "fuzz: non-finite or runaway output (peak %.1f)", peak);
    }
    // silence: tails die, units rest, no denormals on the way
    {
        vfx::VoiceReverb rv;
        rv.prepare(SR, 256);
        vfx::RevSettings s;
        s.t60 = 30.f;
        rv.setParams(5, s, 0, 1, 0.5f);
        std::vector<float> L(256, 0.f), R(256, 0.f);
        L[0] = R[0] = 1.f;
        int restedAt = -1;
        bool denormal = false;
        for (int b = 0; b < 150 * 48000 / 256; ++b) {
            rv.process(L.data(), R.data(), 256);
            for (int i = 0; i < 256; ++i)
                if (L[(size_t)i] != 0.f && std::fabs(L[(size_t)i]) < 1e-30f) denormal = true;
            std::fill(L.begin(), L.end(), 0.f);
            std::fill(R.begin(), R.end(), 0.f);
            if (restedAt < 0 && rv.activeUnits() == 0) restedAt = b;
        }
        std::printf("Cloud, 30 s decay: the tail rests after %.1f s, denormals: %s\n", restedAt * 256.0 / SR, denormal ? "YES" : "none");
        CHECK(restedAt > 0 && restedAt * 256.0 / SR < 120.0, "reverb never rests (%d)", restedAt);
        CHECK(!denormal, "denormal output");
        Chain off;
        CHECK(off.fx.idle(), "voice effects all off should be idle");
    }
}

static void testCpu() {
    std::printf("== CPU per instance, 48 kHz, noise input (thread CPU time, best of 3 x 5 s)\n");
    std::mt19937 g(1);
    std::normal_distribution<float> nd(0, 0.1f);
    std::vector<float> N(96000);
    for (auto& x : N) x = nd(g);
    auto bench = [&](int which, int type) {
        Chain c;
        c.set(which, (float)type);
        if (which != VfxP::Reverb) c.set(VfxP::Reverb, 0);
        const float chord[4] = {57.f, 60.f, 64.f, 67.f};  // Halo: 16 resonators
        c.fx.setHarmony(chord, 4, 12.f);
        std::vector<float> L(256), R(256);
        double best = 1e9;
        for (int rep = 0; rep < 3; ++rep) {
            const double t0 = cpuNow();
            for (int b = 0; b < 5 * 48000 / 256; ++b) {
                const size_t o = ((size_t)b * 256) % (N.size() - 512);
                std::memcpy(L.data(), &N[o], 1024);
                std::memcpy(R.data(), &N[o + 256], 1024);
                c.fx.setParams(c.p.data());
                c.fx.process(L.data(), R.data(), 256);
            }
            best = std::min(best, cpuNow() - t0);
        }
        return 100.0 * best / 5.0;
    };
    for (int t = 1; t <= 7; ++t) {
        const double pc = bench(VfxP::Reverb, t);
        std::printf("reverb %-10s %.2f %%\n", kRev[t], pc);
        CHECK(pc < 3.0, "reverb %s: %.2f %% of a core (target 1.5 %%)", kRev[t], pc);
    }
    for (int t = 1; t <= 5; ++t) std::printf("chorus %-10s %.2f %%\n", kCh[t], bench(VfxP::Chorus, t));
    for (int t = 1; t <= 6; ++t) std::printf("colour %-10s %.2f %%\n", kCol[t], bench(VfxP::Color, t));
}

// the engine: parameters registered per track as documented
static void testEngineParams() {
    Engine e;
    const auto& L = e.layout();
    const char* ids[] = {"chorus", "chrate", "chdepth", "chmix", "color", "coloramt", "colorrate", "reverb", "rvsize",
                         "rvdecay", "rvpredelay", "rvdamp", "rvlow", "rvmod", "rvwidth", "rvmix"};
    for (int t = 0; t < kNumTracks; ++t)
        for (int k = 0; k < VfxP::Count; ++k) {
            const std::string id = "t" + std::to_string(t + 1) + ".vfx." + ids[k];
            const int i = L.indexOf(id);
            CHECK(i == e.vfxParam(t, k), "%s at %d, expected %d", id.c_str(), i, e.vfxParam(t, k));
            if (i >= 0) CHECK(L.def(i).modulatable == (L.def(i).type != ParamType::Choice), "%s modulatable flag", id.c_str());
        }
    const ParamDef& rv = L.def(e.vfxParam(0, VfxP::Reverb));
    CHECK(rv.choices.size() == 8 && rv.choices[4] == "Wood Room" && rv.def == 0.f, "reverb choices");
    const ParamDef& dec = L.def(e.vfxParam(0, VfxP::RvDecay));
    CHECK(dec.min == 0.2f && dec.max == 30.f && dec.def == 2.5f && dec.name == "Decay", "decay range");
    CHECK(L.def(e.vfxParam(2, VfxP::Chorus)).page == "T3" && L.def(e.vfxParam(2, VfxP::Chorus)).section == "Voice FX", "page/section");
    // the whole engine renders finite audio with every track's voice effects on
    e.prepare(48000, 256);
    for (int t = 0; t < kNumTracks; ++t) {
        e.setParamNorm(e.vfxParam(t, VfxP::Reverb), L.toNorm(e.vfxParam(t, VfxP::Reverb), (float)(1 + t)));
        e.setParamNorm(e.vfxParam(t, VfxP::Chorus), L.toNorm(e.vfxParam(t, VfxP::Chorus), (float)(1 + t % 5)));
        e.setParamNorm(e.vfxParam(t, VfxP::Color), L.toNorm(e.vfxParam(t, VfxP::Color), (float)(1 + t % 6)));
    }
    e.setParamNorm(e.globalParam(GlobP::Play), 1.f);
    std::vector<float> l(256), r(256);
    bool finite = true;
    for (int b = 0; b < 48000 * 6 / 256; ++b) {
        e.process(l.data(), r.data(), 256);
        for (int i = 0; i < 256; ++i) finite &= std::isfinite(l[(size_t)i]) && std::isfinite(r[(size_t)i]);
    }
    CHECK(finite, "engine output not finite with voice effects");
}

int main(int argc, char** argv) {
    const bool quick = argc > 1 && !std::strcmp(argv[1], "quick");
    testEngineParams();
    testReverb(quick);
    testChorus();
    testColour();
    testSwitchingAndFuzz(quick);
    testCpu();
    std::printf("%s (%d)\n", fails ? "FAILED" : "ALL PASSED", fails);
    return fails ? 1 : 0;
}
