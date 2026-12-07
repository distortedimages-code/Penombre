// Penombre — tests, measurements and renders for the "Lames" engine (uncommon tuned percussion and toys).
//   g++ -std=c++17 -O2 -Wall -Wextra -I. -Icore/src tests/engines/test_lames.cpp core/src/engines/Lames.cpp
//       core/src/engines/lames/*.cpp -o test_lames && ./test_lames [quick|valgrind|only <test>...]
// Run from the repository root: writes renders/lames_*.wav (48 kHz) and the measurement tables docs/lames/*.csv; the
// figures are drawn from those by tests/engines/plot_lames.py (the modal tables come from tests/engines/lames_modes.py).
#include <algorithm>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#include "../../core/src/dsp/Oversampler.h"
#include "../../core/src/engines/Lames.h"
#include "../TestUtil.h"

namespace {

using namespace pnb;
using namespace pnb::lames;
using LA = Lames;

const std::string kOut = "renders/";
const std::string kDoc = "docs/lames/";
int gFail = 0;
bool gQuick = false, gValgrind = false;

#define CHECK(cond, ...)                \
    do {                                \
        if (!(cond)) {                  \
            std::printf("  ** FAIL: "); \
            std::printf(__VA_ARGS__);   \
            std::printf("\n");          \
            ++gFail;                    \
        }                               \
    } while (0)

double db(double x) { return 20.0 * std::log10(std::max(x, 1e-12)); }
FILE* csv(const char* name, const char* header) {
    FILE* f = std::fopen((kDoc + name).c_str(), "w");
    if (f) std::fprintf(f, "%s\n", header);
    return f;
}

// ---------------------------------------------------------------------------
/// Host simulation: 32-sample host blocks, events, oversampled engine + decimation to 48 kHz.
struct Rig {
    ParamLayout layout;
    std::vector<float> P;
    LA eng;
    int os = 1;
    double host = 48000.0;
    Oversampler dL, dR;
    std::vector<float> iL, iR;
    struct Ev { double t; int type; float a, b; };
    std::vector<Ev> ev;
    std::function<void(double, LA&)> hook;

    explicit Rig(int quality = 1, double hostRate = 48000.0) : host(hostRate) {
        P = pnbtest::defaultParams(LA::addParams, layout, "t1.lames.");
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
            const size_t e0 = e;
            while (e < ev.size() && ev[e].t <= t) ++e;
            for (size_t k = e0; k < e; ++k)
                if (ev[k].type == 2) P[(size_t)ev[k].a] = ev[k].b;
            eng.setParams(P.data());
            for (size_t k = e0; k < e; ++k) {
                if (ev[k].type == 0) eng.noteOn(ev[k].a, ev[k].b);
                else if (ev[k].type == 1) eng.noteOff(ev[k].a);
            }
            if (hook) hook(t, eng);
            std::fill(iL.begin(), iL.end(), 0.f);
            std::fill(iR.begin(), iR.end(), 0.f);
            if (!eng.isSilent()) eng.process(iL.data(), iR.data(), 32 * os);
            dL.downsample(iL.data(), &L[(size_t)b * 32], 32);
            dR.downsample(iR.data(), &R[(size_t)b * 32], 32);
        }
        ev.clear();
    }
};

void save(const std::string& name, const std::vector<float>& L, const std::vector<float>& R) {
    if (gValgrind) return;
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
    for (size_t i = 0; i < n && a + i < x.size(); ++i) {
        const double h = 0.5 - 0.5 * std::cos(2.0 * kPiD * (double)i / (double)(n - 1));
        acc += h * (double)x[a + i] * ph;
        ph *= rot;
        if ((i & 1023) == 1023) ph /= std::abs(ph);
    }
    return std::abs(acc) * 4.0 / (double)n;
}
/// Frequency of the strongest spectral peak within +-range cents of f0 (Hann window, golden-section refinement).
double peakFreq(const std::vector<float>& x, size_t a, size_t n, double f0, double sr, double range = 60.0) {
    double best = -1.0, bc = 0.0;
    for (double c = -range; c <= range; c += 1.0) {
        const double m = dftMag(x, a, n, f0 * std::pow(2.0, c / 1200.0), sr);
        if (m > best) { best = m; bc = c; }
    }
    double lo = bc - 1.0, hi = bc + 1.0;
    for (int it = 0; it < 30; ++it) {
        const double m1 = lo + (hi - lo) * 0.382, m2 = lo + (hi - lo) * 0.618;
        if (dftMag(x, a, n, f0 * std::pow(2.0, m1 / 1200.0), sr) > dftMag(x, a, n, f0 * std::pow(2.0, m2 / 1200.0), sr)) hi = m2;
        else lo = m1;
    }
    return f0 * std::pow(2.0, 0.5 * (lo + hi) / 1200.0);
}
double cents(double f, double ref) { return 1200.0 * std::log2(f / ref); }

/// Power-weighted mean frequency of the spectrum within +-range cents of f0: the pitch of a partial that is a beating
/// doublet (split degenerate modes of discs and glasses, paired keys), which the ear does not resolve.
double centroidFreq(const std::vector<float>& x, size_t a, size_t n, double f0, double sr, double range = 25.0) {
    double sw = 0.0, sf = 0.0;
    for (double c = -range; c <= range; c += 0.25) {
        const double f = f0 * std::pow(2.0, c / 1200.0);
        const double m = dftMag(x, a, n, f, sr);
        sw += m * m;
        sf += m * m * c;
    }
    return f0 * std::pow(2.0, (sw > 0.0 ? sf / sw : 0.0) / 1200.0);
}

/// Perceived pitch by subharmonic summation (Hermes 1988): the candidate f maximising sum_h 0.84^(h-1) |X(h f)|, searched
/// within +-1 semitone of the target, over the partials actually present (inharmonic partials add nothing).
double perceivedPitch(const std::vector<float>& x, size_t a, size_t n, double f0, double sr) {
    auto score = [&](double c) {
        const double f = f0 * std::pow(2.0, c / 1200.0);
        double s = 0.0, w = 1.0;
        for (int h = 1; h <= 6; ++h, w *= 0.84)
            if (h * f < 0.45 * sr) s += w * dftMag(x, a, n, h * f, sr);
        return s;
    };
    double best = -1.0, bc = 0.0;
    for (double c = -100.0; c <= 100.0; c += 2.0) {
        const double s = score(c);
        if (s > best) { best = s; bc = c; }
    }
    double lo = bc - 2.0, hi = bc + 2.0;
    for (int it = 0; it < 30; ++it) {
        const double m1 = lo + (hi - lo) * 0.382, m2 = lo + (hi - lo) * 0.618;
        if (score(m1) > score(m2)) hi = m2;
        else lo = m1;
    }
    return f0 * std::pow(2.0, 0.5 * (lo + hi) / 1200.0);
}

/// Click detector (see test_friction.cpp): energy above 15 kHz in 1 ms frames relative to the median of the surrounding
/// sounding frames (dB).
double clickIndexDb(const std::vector<float>& x, double fromSec = 0.0) {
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
    for (size_t i = std::max<size_t>(10, (size_t)(fromSec * 1000.0)); i + 10 < e.size(); ++i) {
        if (lv[i] < 3e-4) continue;
        if (e[i] < (double)F * 1e-6) continue;
        std::vector<double> w;
        for (size_t k = i - 10; k < i + 10; ++k)
            if (lv[k] >= 3e-4) w.push_back(e[k]);
        if (w.size() < 8) continue;
        std::nth_element(w.begin(), w.begin() + (long)(w.size() / 2), w.end());
        best = std::max(best, e[i] / (w[w.size() / 2] + 1e-14));
    }
    return 10.0 * std::log10(best);
}

const char* kShort[kNumModels] = {"pianojouet", "glockenspiel", "celesta", "boite", "kalimba", "handpan",
                                  "langues", "gender", "crotales", "verres"};
// a representative range per model (MIDI): low, middle, high
const int kRange[kNumModels][3] = {{60, 72, 89}, {79, 91, 108}, {60, 79, 103}, {72, 86, 100}, {60, 71, 88},
                                   {50, 62, 77}, {55, 67, 81}, {55, 64, 76}, {84, 96, 108}, {67, 76, 88}};

// ===========================================================================
void testParams() {
    std::printf("\n== Parameters\n");
    ParamLayout lay;
    auto P = pnbtest::defaultParams(LA::addParams, lay, "t1.lames.");
    CHECK((int)P.size() == LA::kNumParams, "param count %zu vs enum %d", P.size(), LA::kNumParams);
    const char* ids[LA::kNumParams] = {"model", "modelb", "blend", "blendmode", "exciter", "hardness", "position", "dynamics",
                                       "variation", "damper", "shape", "decay", "hfdamp", "detune", "beat", "nonlin", "modes",
                                       "body", "resonator", "resotune", "buzz", "mech", "sympathy", "width", "proximity",
                                       "voices"};
    for (int i = 0; i < LA::kNumParams && i < lay.size(); ++i) {
        const std::string want = std::string("t1.lames.") + ids[i];
        CHECK(lay.def(i).id == want, "param %d is %s, enum expects %s", i, lay.def(i).id.c_str(), want.c_str());
        size_t chars = 0;  // UTF-8 characters
        for (unsigned char ch : lay.def(i).name) chars += (ch & 0xC0) != 0x80;
        CHECK(chars <= 12, "display name too long: %s", lay.def(i).name.c_str());
    }
    CHECK(lay.def(LA::kModel).choices.size() == (size_t)kNumModels, "model choices");
    CHECK(lay.def(LA::kModelB).choices.size() == (size_t)kNumModels + 1, "model B choices");
    std::printf("  %d parameters, %d models, %d exciters\n", (int)P.size(), kNumModels, (int)kNumExciters);
}

// ---------------------------------------------------------------------------
/// The contact solver alone: a striker hitting a single, very low (quasi-free) mode of mass M. Without damping, the
/// collision must be elastic and last T = 2.9432 (5 m* / 4 K)^(2/5) v^(-1/5) (Hertz, p = 3/2, m* = m M / (m + M)).
void testContactCore() {
    std::printf("\n== Contact solver: Hertz collision of two masses (quasi-free single mode)\n");
    FILE* f = csv("hertz.csv", "fs,m,M,K,v,lambda,T_mesure_us,T_hertz_us,restitution,bilan_energie_J,energie_J");
    const float fsList[3] = {48000.f, 96000.f, 192000.f};
    double worst = 0.0;
    for (float fs : fsList) {
        for (int c = 0; c < 4; ++c) {
            const float m = 0.012f, M = c == 3 ? 0.02f : 0.1f, K = c == 0 ? 6e8f : (c == 1 ? 1e10f : 5e6f), v = 1.f;
            const float lam = c == 3 ? 0.3f : 0.f;
            ModalSet s;
            s.n = 1;
            s.f[0] = 2.f;  // 2 Hz: a free mass over the contact time
            s.sSup[0] = 0.f; s.sEta[0] = 0.f; s.sHf[0] = 0.f;
            s.mass[0] = M; s.phiS[0] = 1.f; s.phiD[0] = 0.f; s.rad[0] = 1.f; s.side[0] = 0.f; s.body[0] = 0.f; s.vol[0] = 0.f;
            LamesVoice vo;
            vo.prepare(fs);
            vo.setLosses(1.f, 0.f);
            vo.beginDesign();
            vo.addLayer(s, 1.f, 1.f, 1.f, 0.f, 0.f, 0, 0.f, 0.f);
            vo.endDesign(false);
            ContactDesign cd;
            cd.kind = kStrike; cd.mass = m; cd.K = K; cd.p = 1.5f; cd.lambda = lam; cd.v = v;
            vo.strike(cd, 1.f);
            std::vector<float> L(64), R(64), F(64), V(64);
            Rng rng(1);
            for (int b = 0; b < (int)(0.02f * fs) / 64; ++b) {
                std::fill(L.begin(), L.end(), 0.f);
                vo.render(64, VoiceBus{L.data(), R.data(), F.data(), V.data()}, rng);
            }
            const double mst = (double)m * M / (m + M);
            const double T = 2.9432 * std::pow(1.25 * mst / K, 0.4) * std::pow((double)v, -0.2);
            const double Tm = vo.lastContactTime();
            // restitution from the bar's velocity: elastic impact of masses gives the bar 2 m v / (m + M)
            const double Ebar = vo.energy();
            const double vb = std::sqrt(2.0 * Ebar / M);
            const double e = vb * (m + M) / (m * v) - 1.0;
            std::fprintf(f, "%.0f,%.3f,%.3f,%.3g,%.2f,%.2f,%.2f,%.2f,%.4f,%.3e,%.3e\n", fs, m, M, K, v, lam, Tm * 1e6, T * 1e6, e,
                         vo.contactEnergyBalance(), Ebar);
            std::printf("  fs %6.0f K %.1e lambda %.1f: contact %7.1f us (Hertz %7.1f us), restitution %.3f, contact energy "
                        "balance %+.2e J\n", fs, K, lam, Tm * 1e6, T * 1e6, e, vo.contactEnergyBalance());
            if (lam == 0.f) {
                // the measured time counts whole samples with a force: +-1.5 samples
                const double tol = std::max(0.03, 1.5 / (fs * T));
                if (fs * T > 6.0) worst = std::max(worst, std::fabs(Tm / T - 1.0));
                CHECK(std::fabs(Tm / T - 1.0) < tol, "contact time %.1f us vs Hertz %.1f us (fs %.0f)", Tm * 1e6, T * 1e6, fs);
                // resolved contacts are elastic; a contact of 2 .. 3 samples loses energy (never gains any)
                if (fs * T > 6.0) CHECK(std::fabs(e - 1.0) < 0.02, "elastic collision restitution %.3f", e);
                else CHECK(e > 0.8 && e < 1.0 + 1e-3, "under-resolved collision restitution %.3f", e);
            } else {
                CHECK(e < 0.97 && e > 0.2, "Hunt-Crossley restitution %.3f", e);
            }
            CHECK(vo.contactEnergyBalance() <= 1e-9 * (0.5 * m * v * v) + 1e-12, "contact created energy %.3e",
                  vo.contactEnergyBalance());
        }
    }
    if (f) std::fclose(f);
    std::printf("  worst contact-time error of the resolved elastic contacts (> 6 samples): %.1f %%\n", 100.0 * worst);
}

// ---------------------------------------------------------------------------
void testRatios() {
    std::printf("\n== Mode ratios vs theory / measurements\n");
    FILE* f = csv("ratios.csv", "modele,note,forme,r1,r2,r3,r4,r5,r6");
    for (int m = 0; m < kNumModels; ++m) {
        for (int k = 0; k < 3; ++k) {
            float r[kMaxSet];
            const int n = modeRatios(m, midiToHz((float)kRange[m][k]), 0.f, r, 12);
            std::fprintf(f, "%s,%d,0", kShort[m], kRange[m][k]);
            for (int i = 0; i < 6; ++i) std::fprintf(f, ",%.4f", i < n ? r[i] : 0.f);
            std::fprintf(f, "\n");
            if (k == 1) {
                std::printf("  %-18s note %3d:", modelSpec(m).name, kRange[m][k]);
                for (int i = 0; i < std::min(n, 7); ++i) std::printf(" %.3f", r[i]);
                std::printf("\n");
            }
        }
    }
    if (f) std::fclose(f);
    auto firstBending = [](int m, float note, float shape, int idx) {
        float r[kMaxSet];
        const int n = modeRatios(m, midiToHz(note), shape, r, kMaxSet);
        // skip split pairs (within 1 %) and torsional modes are kept: callers pick bending indices below the torsion
        int k = 0;
        for (int i = 0; i < n; ++i) {
            if (i > 0 && r[i] / r[i - 1] < 1.01f) continue;
            if (k == idx) return r[i];
            ++k;
        }
        return 0.f;
    };
    // toy piano: clamped-free rods, Euler-Bernoulli 6.267 at the bottom (slender), lower at the top (Timoshenko)
    {
        const float lo = firstBending(kToyPiano, 60.f, -1.f, 1), hi = firstBending(kToyPiano, 96.f, -1.f, 1);
        std::printf("  toy piano rod, rigid clamp: f2/f1 %.3f at C4 (EB 6.267), %.3f at C7 (Timoshenko, thick rod)\n", lo, hi);
        CHECK(std::fabs(lo - 6.267f) < 0.08f, "toy piano rod ratio %.3f", lo);
        CHECK(hi < lo - 0.05f, "Timoshenko lowering at the top %.3f vs %.3f", hi, lo);
    }
    // glockenspiel: free-free 2.756 / 5.404 (EB) lowered by thickness at the top
    {
        float r[kMaxSet];
        const int n = modeRatios(kGlock, midiToHz(79.f), 0.f, r, kMaxSet);
        float r2 = 0.f;
        for (int i = 0; i < n; ++i) if (r[i] > 2.5f && r[i] < 2.8f) r2 = r[i];
        const int n2 = modeRatios(kGlock, midiToHz(108.f), 0.f, r, kMaxSet);
        float r2h = 0.f;
        for (int i = 0; i < n2; ++i) if (r[i] > 2.4f && r[i] < 2.8f) r2h = r[i];
        std::printf("  glockenspiel f2/f1: %.3f at G5, %.3f at C8 (EB 2.756; thick bars lower)\n", r2, r2h);
        CHECK(r2 > 2.68f && r2 < 2.76f, "glock ratio G5 %.3f", r2);
        CHECK(r2h < r2 && r2h > 2.5f, "glock ratio C8 %.3f", r2h);
    }
    // undercut bar (Forme -1) reaches the marimba tuning 1 : 4
    {
        const float r = firstBending(kGlock, 72.f, -1.f, 1);
        std::printf("  undercut bar (Forme -1): f2/f1 %.3f (marimba tuning 4.0)\n", r);
        CHECK(std::fabs(r - 4.0f) < 0.2f, "undercut ratio %.3f", r);
    }
    // kalimba: Chapman measured 5.3 .. 6.8
    {
        const float a = firstBending(kKalimba, 67.f, -1.f, 1), b = firstBending(kKalimba, 67.f, 0.f, 1),
                    c = firstBending(kKalimba, 67.f, 1.f, 1);
        std::printf("  kalimba f2/f1: %.2f (Forme -1) .. %.2f (default) .. %.2f (Forme +1); measured 5.3 .. 6.8\n", a, b, c);
        CHECK(a > 5.0f && a < 5.6f && c > 6.2f && c < 6.9f && b > 5.6f && b < 6.1f, "kalimba ratios");
    }
    // music box: lead weights raise the overtone ratio of the low teeth
    {
        const float lo = firstBending(kMusicBox, 60.f, 0.f, 1), hi = firstBending(kMusicBox, 90.f, 0.f, 1);
        std::printf("  music box f2/f1: %.2f (C4, weighted tooth) vs %.2f (F#6, plain tooth)\n", lo, hi);
        CHECK(lo > hi + 2.f && std::fabs(hi - 6.24f) < 0.1f, "music box ratios %.2f %.2f", lo, hi);
    }
    // handpan 1 : 2 : 3 exactly (Désaccord 0)
    {
        float r[kMaxSet];
        modeRatios(kHandpan, midiToHz(62.f), 0.f, r, 4);
        std::printf("  handpan field: %.4f %.4f %.4f (tuned 1 : 2 : 3)\n", r[0], r[1], r[2]);
        CHECK(std::fabs(r[1] - 2.f) < 1e-4f && std::fabs(r[2] - 3.f) < 1e-4f, "handpan tuning");
    }
    // crotales 2.0 / 3.5 (Deutsch, Ramirez & Moore 2004)
    {
        const float a = firstBending(kCrotales, 96.f, 0.f, 1), b = firstBending(kCrotales, 96.f, 0.f, 2);
        std::printf("  crotale (3,0)/(2,0) %.3f, (4,0)/(2,0) %.3f (measured ~2 and ~3.5)\n", a, b);
        CHECK(std::fabs(a - 2.f) < 0.02f && std::fabs(b - 3.5f) < 0.03f, "crotale ratios");
    }
    // gender: crowned bronze keys below the uniform bar (gangsa ~ 2.7, 4.6)
    {
        const float a = firstBending(kGender, 64.f, 0.f, 1), b = firstBending(kGender, 64.f, 0.f, 2);
        std::printf("  gender key f2/f1 %.3f, f3/f1 %.3f (uniform bar 2.756 / 5.404; gangsa measured 2.7 / 4.63)\n", a, b);
        CHECK(a < 2.74f && a > 2.5f && b < 5.3f && b > 4.5f, "gender ratios");
    }
    // glasses: water lowers (2,0) more than (3,0)
    {
        const float a = firstBending(kGlasses, 76.f, -1.f, 1), b = firstBending(kGlasses, 76.f, 1.f, 1);
        std::printf("  wine glass (3,0)/(2,0): %.3f empty, %.3f filled\n", a, b);
        CHECK(b > a + 0.1f, "water loading");
    }
}

// ---------------------------------------------------------------------------
struct NoteRes { float peak; double pitch, peakF; };
NoteRes playOne(int model, float note, float vel, double secs, std::vector<float>* outL = nullptr, std::vector<float>* outR = nullptr,
                std::function<void(Rig&)> setup = nullptr) {
    Rig rig(1);
    rig.P[LA::kModel] = (float)model;
    rig.P[LA::kVariation] = 0.f;
    if (setup) setup(rig);
    rig.on(0.0, note, vel);
    std::vector<float> L, R;
    rig.render(secs, L, R);
    NoteRes r{peakOf(L, R), 0.0, 0.0};
    const auto m = mono(L, R);
    const double f0 = midiToHz(note);
    const size_t a = (size_t)(0.15 * 48000), n = (size_t)std::min<double>(0.8 * 48000, (double)m.size() - a);
    // perceived pitch: subharmonic summation, then the centroid of the fundamental region (doublets heard at their mean)
    const double shs = perceivedPitch(m, a, n, f0, 48000.0);
    const size_t nl = (size_t)std::min<double>(1.6 * 48000, (double)m.size() - a);
    r.pitch = centroidFreq(m, a, nl, shs, 48000.0, 20.0);
    // fundamental partial: the strongest peak, refined by the centroid of its +-20 cents (the doublet's mean)
    r.peakF = centroidFreq(m, a, nl, peakFreq(m, a, nl, f0, 48000.0), 48000.0, 20.0);
    if (outL) *outL = L;
    if (outR) *outR = R;
    return r;
}

void testPitch() {
    std::printf("\n== Pitch: perceived pitch (subharmonic summation) and fundamental partial vs target, fractional notes\n");
    FILE* f = csv("justesse.csv", "modele,note,cible_hz,hauteur_percue_hz,ecart_percu_cents,fondamental_hz,ecart_fond_cents");
    const float fracs[3] = {0.f, 0.37f, -0.21f};
    for (int m = 0; m < kNumModels; ++m) {
        double worstP = 0.0, worstF = 0.0;
        for (int k = 0; k < 3; ++k)
            for (int fr = 0; fr < (gQuick ? 1 : 3); ++fr) {
                const float note = (float)kRange[m][k] + fracs[fr];
                const NoteRes r = playOne(m, note, 0.8f, 2.0, nullptr, nullptr, [](Rig& rig) { rig.P[LA::kBeat] = 0.f; });
                const double f0 = midiToHz(note);
                const double cp = cents(r.pitch, f0), cf = cents(r.peakF, f0);
                worstP = std::max(worstP, std::fabs(cp));
                worstF = std::max(worstF, std::fabs(cf));
                std::fprintf(f, "%s,%.2f,%.3f,%.3f,%.2f,%.3f,%.3f\n", kShort[m], note, f0, r.pitch, cp, r.peakF, cf);
            }
        std::printf("  %-18s worst |perceived - target| %5.2f cents, |fundamental - target| %6.3f cents\n", modelSpec(m).name,
                    worstP, worstF);
        CHECK(worstF < 1.5, "%s fundamental off by %.3f cents", modelSpec(m).name, worstF);
        CHECK(worstP < 3.0, "%s perceived pitch off by %.2f cents", modelSpec(m).name, worstP);
    }
    if (f) std::fclose(f);
}

// ---------------------------------------------------------------------------
void testLevels(bool calib) {
    std::printf("\n== Levels: single notes at velocity 0.8 (target -18 .. -6 dBFS, calibrated at -15: a 4-note chord struck at once"
                " adds its onsets coherently, +12 dB)\n");
    if (calib) LA::measureTrim = 0.01f;  // measure below the safety limiter, +40 dB
    FILE* f = csv("niveaux.csv", "modele,note,crete_dbfs");
    for (int m = 0; m < kNumModels; ++m) {
        float pk[3];
        for (int k = 0; k < 3; ++k) {
            pk[k] = playOne(m, (float)kRange[m][k], 0.8f, 1.2).peak / LA::measureTrim;
            std::fprintf(f, "%s,%d,%.2f\n", kShort[m], kRange[m][k], db(pk[k]));
        }
        std::printf("  %-18s %6.1f %6.1f %6.1f dBFS (notes %d %d %d)\n", modelSpec(m).name, db(pk[0]), db(pk[1]), db(pk[2]),
                    kRange[m][0], kRange[m][1], kRange[m][2]);
        if (calib) {
            // suggested gain (centre at -12) and tilt (dB / octave above C5, fitted on the low and high notes)
            // quadratic through the three deviations from -12 dBFS (octaves above C5): d = a + b o + c o^2
            double o[3], d[3];
            for (int k = 0; k < 3; ++k) { o[k] = std::log2(midiToHz((float)kRange[m][k]) / 523.25); d[k] = db(pk[k]) + 15.0; }
            const double c = ((d[2] - d[0]) / (o[2] - o[0]) - (d[1] - d[0]) / (o[1] - o[0])) / (o[2] - o[1]);
            const double b = (d[1] - d[0]) / (o[1] - o[0]) - c * (o[0] + o[1]);
            const double a = d[0] - b * o[0] - c * o[0] * o[0];
            std::printf("      calib: gain %.4g, tilt %.2f dB/oct, curve %.2f (current %.2f %.2f)\n",
                        modelSpec(m).gain * std::pow(10.0, -a / 20.0), modelSpec(m).gainTilt - b, gainCurve(m) - c,
                        modelSpec(m).gainTilt, gainCurve(m));
        }
        for (int k = 0; k < 3; ++k) CHECK(db(pk[k]) > -18.0 && db(pk[k]) < -6.0, "%s note %d peak %.1f dBFS", modelSpec(m).name,
                                          kRange[m][k], db(pk[k]));
    }
    if (f) std::fclose(f);
    LA::measureTrim = 1.f;
    if (calib) return;
    // a 4-note chord struck at once stays under -2 dBFS (measured below the safety limiter)
    std::printf("  4-note chords (velocity 0.8, struck together):");
    LA::measureTrim = 0.01f;
    for (int m = 0; m < kNumModels; ++m) {
        Rig rig(1);
        rig.P[LA::kModel] = (float)m;
        const int c = kRange[m][1];
        for (int iv : {0, 4, 7, 12}) rig.on(0.0, (float)(c + iv), 0.8f);
        std::vector<float> L, R;
        rig.render(1.0, L, R);
        const double pk = db(peakOf(L, R) / LA::measureTrim);
        std::printf(" %.1f", pk);
        CHECK(pk < -2.0, "%s chord peak %.1f dBFS", modelSpec(m).name, pk);
    }
    LA::measureTrim = 1.f;
    std::printf(" dBFS\n");
}

// ---------------------------------------------------------------------------
/// T60 (s) from Schroeder backward integration of the signal band-passed around f (+-6 %): robust to the beating of
/// doublets and paired keys. Fit between -5 and -25 dB.
double schroederT60(const std::vector<float>& x, double f, double sr) {
    Biquad b1, b2;
    b1.set(Biquad::BandPass, (float)f, 8.f, 0.f, (float)sr);
    b2.set(Biquad::BandPass, (float)f, 8.f, 0.f, (float)sr);
    std::vector<double> e(x.size());
    for (size_t i = 0; i < x.size(); ++i) { const double y = b2.tick(b1.tick(x[i])); e[i] = y * y; }
    for (size_t i = x.size() - 1; i > 0; --i) e[i - 1] += e[i];
    const double e0 = e[0] + 1e-30;
    double t5 = -1.0, t25 = -1.0;
    for (size_t i = 0; i < x.size(); ++i) {
        const double d = 10.0 * std::log10(e[i] / e0 + 1e-30);
        if (t5 < 0.0 && d <= -5.0) t5 = (double)i / sr;
        if (t25 < 0.0 && d <= -25.0) { t25 = (double)i / sr; break; }
    }
    if (t5 < 0.0 || t25 <= t5) return -1.0;
    return 60.0 * (t25 - t5) / 20.0;
}

void testDecay() {
    std::printf("\n== Decay: T60 of the fundamental (object alone, Schroeder) vs the loss law; Résonance 0 / 1 = x1/4 / x4\n");
    FILE* f = csv("decroissance.csv", "modele,note,t60_loi_s,t60_mesure_s,t60_resonance0_s,t60_resonance1_s");
    for (int m = 0; m < kNumModels; ++m) {
        const float note = (float)kRange[m][1];
        const double f0 = midiToHz(note);
        double t[3];
        const float dec[3] = {0.5f, 0.f, 1.f};
        for (int k = 0; k < 3; ++k) {
            std::vector<float> L, R;
            const double secs = std::min(40.0, 2.5 * modelSpec(m).t60 * std::pow(f0 / modelSpec(m).fRef, -modelSpec(m).t60Exp) *
                                                   (k == 2 ? 4.0 : 1.0) + 0.5);
            playOne(m, note, 0.8f, gQuick ? std::min(secs, 8.0) : secs, &L, &R, [&](Rig& r) {
                r.P[LA::kBeat] = 0.f; r.P[LA::kBody] = 0.f; r.P[LA::kResonator] = 0.f; r.P[LA::kSympathy] = 0.f;
                r.P[LA::kNonlin] = 0.f; r.P[LA::kDecay] = dec[k]; r.P[LA::kMech] = 0.f;
            });
            t[k] = schroederT60(mono(L, R), f0, 48000.0);
        }
        const double law = 6.9078 / modeSigma(modelSpec(m), (float)f0, (float)f0, 0.5f, 0.5f);
        std::fprintf(f, "%s,%.0f,%.3f,%.3f,%.3f,%.3f\n", kShort[m], note, law, t[0], t[1], t[2]);
        std::printf("  %-18s T60 law %6.2f s, measured %6.2f s; Résonance 0: %5.2f s, 1: %6.2f s\n", modelSpec(m).name, law, t[0],
                    t[1], t[2]);
        CHECK(std::fabs(t[0] / law - 1.0) < 0.15, "%s T60 %.2f vs law %.2f", modelSpec(m).name, t[0], law);
        CHECK(t[1] < 0.4 * t[0] && (gQuick || t[2] > 2.5 * t[0]), "%s Résonance range %.2f %.2f %.2f", modelSpec(m).name, t[1], t[0],
              t[2]);
    }
    if (f) std::fclose(f);
}

// ---------------------------------------------------------------------------
/// Contact duration and peak force of every exciter vs Dureté and velocity, on a C6 glockenspiel bar (and the handpan
/// for the finger). The ranges reported for real mallets: brass ~0.05-0.15 ms, hard plastic 0.1-0.4 ms, rubber
/// 0.5-1.5 ms, yarn 1-4 ms; felt piano hammers 0.5-4 ms; finger pads 1-5 ms.
float contactOf(int model, int exc, float hard, float vel, float note, float* peakF = nullptr) {
    Rig rig(1);
    rig.P[LA::kModel] = (float)model;
    rig.P[LA::kExciter] = (float)exc;
    rig.P[LA::kHardness] = hard;
    rig.P[LA::kVariation] = 0.f;
    rig.on(0.0, note, vel);
    float ct = 0.f, pf = 0.f;
    rig.hook = [&](double t, LA& e) {
        const int pv = e.poolIndexOf(note);
        if (t > 0.0 && pv >= 0) { ct = e.poolVoice(pv).lastContactTime(); pf = e.poolVoice(pv).lastPeakForce(); }
    };
    std::vector<float> L, R;
    rig.render(0.06, L, R);
    if (peakF) *peakF = pf;
    return ct;
}

void testContactSweep() {
    std::printf("\n== Contact time vs hardness and velocity (glockenspiel C6; finger on a handpan D4)\n");
    FILE* f = csv("contact.csv", "excitateur,modele,durete,velocite,contact_ms,force_crete_N");
    const char* names[kNumExciters] = {"auto", "laiton", "plastique", "caoutchouc", "laine", "feutre", "bois", "doigt", "pouce", "ergot"};
    const float lo[kNumExciters] = {0.f, 0.03f, 0.08f, 0.4f, 1.f, 0.3f, 0.1f, 1.f, 0.f, 0.f};
    const float hi[kNumExciters] = {9.f, 0.2f, 0.45f, 2.f, 4.5f, 3.f, 0.6f, 5.f, 9.f, 9.f};
    for (int e = 1; e < kNumExciters; ++e) {
        if (exciterSpec(e).kind != kStrike) continue;
        const int model = e == kFinger ? kHandpan : kGlock;
        const float note = e == kFinger ? 62.f : 84.f;
        float tH[3], tV[3];
        const float hs[3] = {0.f, 0.5f, 1.f}, vs[3] = {0.3f, 0.8f, 1.f};
        for (int k = 0; k < 3; ++k) {
            float pf;
            tH[k] = contactOf(model, e, hs[k], 0.8f, note, &pf);
            std::fprintf(f, "%s,%s,%.1f,0.8,%.4f,%.2f\n", names[e], kShort[model], hs[k], tH[k] * 1e3, pf);
            tV[k] = contactOf(model, e, 0.5f, vs[k], note, &pf);
            std::fprintf(f, "%s,%s,0.5,%.1f,%.4f,%.2f\n", names[e], kShort[model], vs[k], tV[k] * 1e3, pf);
        }
        std::printf("  %-11s hardness 0/0.5/1: %6.3f %6.3f %6.3f ms; velocity 0.3/0.8/1: %6.3f %6.3f %6.3f ms\n", names[e],
                    tH[0] * 1e3, tH[1] * 1e3, tH[2] * 1e3, tV[0] * 1e3, tV[1] * 1e3, tV[2] * 1e3);
        CHECK(tH[0] > tH[1] && tH[1] > tH[2], "%s: contact must shorten with hardness", names[e]);
        if (exciterSpec(e).p > 1.01f) CHECK(tV[0] >= tV[2], "%s: contact must shorten with velocity (p > 1)", names[e]);
        CHECK(tH[1] * 1e3 > lo[e] && tH[1] * 1e3 < hi[e], "%s: contact %.3f ms outside %.2f..%.2f ms", names[e], tH[1] * 1e3,
              lo[e], hi[e]);
    }
    if (f) std::fclose(f);
}

// ---------------------------------------------------------------------------
void testEnergy() {
    std::printf("\n== Energy: free decay never gains energy; the contact never creates any\n");
    FILE* f = csv("energie.csv", "modele,t_s,energie_J");
    for (int m = 0; m < kNumModels; ++m) {
        Rig rig(1);
        rig.P[LA::kModel] = (float)m;
        rig.P[LA::kBeat] = 0.f;      // twins are driven, not observed: keep the voice a closed system
        rig.P[LA::kNonlin] = 0.f;    // (the quadratic coupling conserves energy only approximately)
        const float note = (float)kRange[m][1];
        rig.on(0.0, note, 1.f);
        double prev = -1.0, worstRise = 0.0, e0 = 0.0, worstBal = 0.0;
        int pv = -1, blocks = 0;
        rig.hook = [&](double t, LA& e) {
            if (pv < 0) pv = e.poolIndexOf(note);
            if (pv < 0) return;
            const LamesVoice& v = e.poolVoice(pv);
            worstBal = std::max(worstBal, (double)v.contactEnergyBalance() / std::max(1e-12, (double)v.strikerEnergyIn()));
            if (v.contactActive()) return;
            const double E = v.energy();
            if (prev > 0.0) worstRise = std::max(worstRise, (E - prev) / prev);
            if (e0 == 0.0) e0 = E;
            prev = E;
            if ((blocks++ % 150) == 0 && f) std::fprintf(f, "%s,%.3f,%.4e\n", kShort[m], t, E);
        };
        std::vector<float> L, R;
        rig.render(gQuick ? 1.0 : 3.0, L, R);
        std::printf("  %-18s energy after the stroke %.3e J (striker brought %.3e J); worst relative rise per block %+.2e;"
                    " contact balance %+.1e of the input\n", modelSpec(m).name, e0, (double)rig.eng.poolVoice(std::max(pv, 0)).strikerEnergyIn(),
                    worstRise, worstBal);
        CHECK(worstRise < 1e-6, "%s energy rose by %.2e in free decay", modelSpec(m).name, worstRise);
        CHECK(worstBal < 1e-6, "%s contact created energy (%.2e of the input)", modelSpec(m).name, worstBal);
    }
    if (f) std::fclose(f);
}

// ---------------------------------------------------------------------------
void testBlends() {
    std::printf("\n== Blends: parallel (two objects under one striker) and morph (one object between two)\n");
    const float note = 72.f;
    const double f0 = midiToHz(note);
    auto partial = [&](const std::vector<float>& m, double ratio) { return db(dftMag(m, 2400, 19200, f0 * ratio, 48000.0)); };
    auto run = [&](float blend, int mode, float* ct) {
        std::vector<float> L, R;
        Rig rig(1);
        rig.P[LA::kModel] = (float)kToyPiano;
        rig.P[LA::kModelB] = (float)(kGlock + 1);
        rig.P[LA::kBlend] = blend;
        rig.P[LA::kBlendMode] = (float)mode;
        rig.P[LA::kVariation] = 0.f;
        rig.P[LA::kExciter] = (float)kWood;  // the same striker for every case
        rig.on(0.0, note, 0.8f);
        rig.hook = [&](double t, LA& e) {
            const int pv = e.poolIndexOf(note);
            if (t > 0.0 && pv >= 0) *ct = e.poolVoice(pv).lastContactTime();
        };
        rig.render(1.0, L, R);
        return mono(L, R);
    };
    float cA, cB, cP, cM;
    const auto a = run(0.f, 0, &cA), b = run(1.f, 0, &cB), p = run(0.5f, 0, &cP), mo = run(0.5f, 1, &cM);
    float rToy[4], rGl[4];
    modeRatios(kToyPiano, (float)f0, 0.f, rToy, 4);
    modeRatios(kGlock, (float)f0, 0.f, rGl, 4);
    const double toy2 = rToy[2], gl2 = rGl[1];
    std::printf("  toy piano 2nd partial (x%.2f): solo %.0f dB, parallel %.0f dB, glock solo %.0f dB\n", toy2, partial(a, toy2),
                partial(p, toy2), partial(b, toy2));
    std::printf("  glock 2nd partial (x%.2f): solo %.0f dB, parallel %.0f dB, toy solo %.0f dB\n", gl2, partial(b, gl2),
                partial(p, gl2), partial(a, gl2));
    CHECK(partial(p, toy2) > partial(b, toy2) + 15.0 && partial(p, gl2) > partial(a, gl2) + 15.0, "parallel blend has both families");
    std::printf("  wooden stick contact: toy %.0f us, glock %.0f us, parallel %.0f us (the striker feels both), morph %.0f us\n",
                cA * 1e6, cB * 1e6, cP * 1e6, cM * 1e6);
    CHECK(cP >= std::min(cA, cB) * 0.95f && cP <= std::max(cA, cB) * 1.05f, "parallel contact between the two objects'");
    // morph: the second bending mode moves between the two objects' (geometric interpolation)
    ModalSet sa, sb, sm;
    DesignParams dp;
    designSet(kToyPiano, (float)f0, dp, sa);
    designSet(kGlock, (float)f0, dp, sb);
    std::printf("  morph second mode:");
    double prev = 0.0;
    bool mono_ = true;
    for (int k = 0; k <= 4; ++k) {
        morphSets(sa, sb, 0.25f * (float)k, sm);
        std::printf(" %.3f", sm.f[2] / f0);
        if (k > 0 && sm.f[2] / f0 > prev + 1e-6) mono_ = false;
        prev = sm.f[2] / f0;
    }
    std::printf(" (toy %.3f -> glock)\n", sa.f[2] / f0);
    CHECK(mono_, "morph must move the modes monotonically");
    const double mid = std::sqrt(sa.f[2] / f0 * sb.f[2] / f0);
    morphSets(sa, sb, 0.5f, sm);
    CHECK(std::fabs(sm.f[2] / f0 - mid) < 1e-3 * mid, "morph midpoint");
    CHECK(std::fabs(sm.f[0] / f0 - 1.0) < 1e-3, "morph keeps the pitch");
    CHECK(db(peakOf(p, p)) > -20.0 && db(peakOf(mo, mo)) > -20.0, "blend levels");
}

// ---------------------------------------------------------------------------
void testOmbak() {
    std::printf("\n== Ombak: paired gender keys beat at a constant rate across the range\n");
    FILE* f = csv("ombak.csv", "note,battement_reglage_hz,battement_mesure_hz");
    for (float note : {55.f, 64.f, 76.f}) {
        std::vector<float> L, R;
        playOne(kGender, note, 0.8f, 4.0, &L, &R, [](Rig& r) { r.P[LA::kBody] = 0.f; });
        const auto m = mono(L, R);
        // envelope of the fundamental band, then the strongest modulation frequency between 2 and 12 Hz
        Biquad b1, b2;
        b1.set(Biquad::BandPass, midiToHz(note), 12.f, 0.f, 48000.f);
        b2.set(Biquad::BandPass, midiToHz(note), 12.f, 0.f, 48000.f);
        std::vector<float> env;
        float lp = 0.f;
        for (size_t i = 0; i < m.size(); ++i) {
            const float y = std::fabs(b2.tick(b1.tick(m[i])));
            lp += 0.002f * (y - lp);
            if (i % 96 == 0) env.push_back(lp);
        }
        const double esr = 48000.0 / 96.0;
        std::vector<float> e2(env.begin() + (long)(0.3 * esr), env.end());
        double mean = 0.0;
        for (float v : e2) mean += v;
        mean /= (double)e2.size();
        for (float& v : e2) v -= (float)mean;
        double best = 0.0, bf = 0.0;
        for (double fq = 2.0; fq <= 12.0; fq += 0.02) {
            const double mg = dftMag(e2, 0, e2.size(), fq, esr);
            if (mg > best) { best = mg; bf = fq; }
        }
        std::fprintf(f, "%.0f,%.2f,%.3f\n", note, modelSpec(kGender).beatHz, bf);
        std::printf("  note %.0f: beating %.2f Hz (set %.2f Hz)\n", note, bf, modelSpec(kGender).beatHz);
        CHECK(std::fabs(bf - modelSpec(kGender).beatHz) < 0.25, "ombak rate %.2f", bf);
    }
    if (f) std::fclose(f);
}

// ---------------------------------------------------------------------------
void testBuzz() {
    std::printf("\n== Buzzers: they rattle when the body's acceleration exceeds gravity (loud notes), not on soft ones\n");
    FILE* f = csv("buzz.csv", "gresillement,velocite,atterrissages");
    int hits[3][3];
    const float bz[3] = {0.f, 0.5f, 1.f}, vel[3] = {0.15f, 0.5f, 1.f};
    for (int a = 0; a < 3; ++a)
        for (int b = 0; b < 3; ++b) {
            Rig rig(1);
            rig.P[LA::kModel] = (float)kKalimba;
            rig.P[LA::kBuzz] = bz[a];
            rig.on(0.0, 64.f, vel[b]);
            std::vector<float> L, R;
            rig.render(1.0, L, R);
            hits[a][b] = rig.eng.shared(0).capContacts();
            std::fprintf(f, "%.1f,%.2f,%d\n", bz[a], vel[b], hits[a][b]);
        }
    for (int a = 0; a < 3; ++a)
        std::printf("  Grésillement %.1f: landings at velocity 0.15 / 0.5 / 1: %d %d %d\n", bz[a], hits[a][0], hits[a][1], hits[a][2]);
    CHECK(hits[0][2] == 0, "no buzz at Grésillement 0");
    CHECK(hits[1][2] > hits[1][0] + 5, "buzz grows with the strike");
    CHECK(hits[2][1] >= hits[1][1], "Grésillement loosens the parts");
    if (f) std::fclose(f);
}

// ---------------------------------------------------------------------------
void testNonlinear() {
    std::printf("\n== Handpan shell nonlinearity: the fundamental feeds its octave (1:2 internal resonance)\n");
    FILE* f = csv("nonlineaire.csv", "non_linearite,t_s,fondamental_db,octave_db");
    double gain[2];
    for (int k = 0; k < 2; ++k) {
        std::vector<float> L, R;
        const float nl = k == 0 ? 0.f : 1.f;
        playOne(kHandpan, 57.f, 1.f, 2.0, &L, &R, [&](Rig& r) { r.P[LA::kNonlin] = nl; r.P[LA::kBody] = 0.f; r.P[LA::kResonator] = 0.f; });
        const auto m = mono(L, R);
        const double f0 = midiToHz(57.f);
        double o0 = 0.0, o1 = 0.0;
        for (int fr = 0; fr < 18; ++fr) {
            const size_t a = (size_t)(0.02 * 48000) + (size_t)fr * 4800;
            const double a1 = db(dftMag(m, a, 4800, f0, 48000.0)), a2 = db(dftMag(m, a, 4800, 2.0 * f0, 48000.0));
            if (f) std::fprintf(f, "%.0f,%.2f,%.2f,%.2f\n", nl, (double)a / 48000.0, a1, a2);
            if (fr == 0) o0 = a2 - a1;
            if (fr == 12) o1 = a2 - a1;
        }
        gain[k] = o1 - o0;
        std::printf("  Couplage %.0f: octave relative to the fundamental %+.1f dB at 0.02 s, %+.1f dB at 1.22 s\n", nl, o0, o1);
    }
    CHECK(gain[1] > gain[0] + 3.0, "the octave must bloom with the nonlinearity (%.1f vs %.1f dB)", gain[1], gain[0]);
    if (f) std::fclose(f);
}

// ---------------------------------------------------------------------------
void testDamper() {
    std::printf("\n== Dampers and hands: note-off with Étouffoir, MPE pressure, kalimba hole\n");
    for (int m : {(int)kCelesta, (int)kGender, (int)kHandpan}) {
        double t[2];
        for (int k = 0; k < 2; ++k) {
            Rig rig(1);
            rig.P[LA::kModel] = (float)m;
            rig.P[LA::kDamper] = k == 0 ? 0.f : 1.f;
            rig.P[LA::kBeat] = 0.f;
            rig.P[LA::kBody] = 0.f;
            rig.P[LA::kResonator] = 0.f;
            rig.P[LA::kSympathy] = 0.f;  // the other fields would keep ringing (as on the real instrument)
            const float note = (float)kRange[m][1];
            rig.note(0.0, 0.2, note, 0.8f);
            std::vector<float> L, R;
            rig.render(4.0, L, R);
            const auto mo = mono(L, R);
            std::vector<float> tail(mo.begin() + (long)(0.25 * 48000), mo.end());
            t[k] = schroederT60(tail, midiToHz(note), 48000.0);
        }
        std::printf("  %-10s T60 after the note-off: Étouffoir 0 %.2f s, 1 %.2f s\n", modelSpec(m).name, t[0], t[1]);
        CHECK(t[1] > 0.0 && t[1] < 0.3 * t[0], "%s damper", modelSpec(m).name);
    }
    // MPE pressure on a held handpan note = a hand resting on the field
    {
        double lv[2];
        for (int k = 0; k < 2; ++k) {
            Rig rig(1);
            rig.P[LA::kModel] = (float)kHandpan;
            rig.P[LA::kSympathy] = 0.f;
            rig.on(0.0, 62.f, 0.8f);
            rig.hook = [&](double t, LA& e) { if (k == 1 && t > 0.3) e.noteExpression(62.f, 0.9f, 0.5f, 0.f); };
            std::vector<float> L, R;
            rig.render(1.5, L, R);
            lv[k] = db(peakOf(L, R, (size_t)(1.2 * 48000)));
        }
        std::printf("  handpan, hand pressure 0.9 after 0.3 s: level at 1.2 s %.1f dB lower\n", lv[0] - lv[1]);
        CHECK(lv[0] - lv[1] > 15.0, "pressure mute");
    }
    // MPE bend
    {
        std::vector<float> L, R;
        Rig rig(1);
        rig.P[LA::kModel] = (float)kGlock;
        rig.on(0.0, 84.f, 0.8f);
        rig.hook = [&](double t, LA& e) { if (t > 0.05) e.noteExpression(84.f, 0.f, 0.5f, 2.f); };
        rig.render(1.0, L, R);
        const auto mo = mono(L, R);
        const double f = peakFreq(mo, 24000, 19200, midiToHz(86.f), 48000.0);
        std::printf("  glockenspiel bent by +2 semitones: %.2f cents from D6\n", cents(f, midiToHz(86.f)));
        CHECK(std::fabs(cents(f, midiToHz(86.f))) < 1.0, "bend");
    }
}

// ---------------------------------------------------------------------------
/// Clicks: the fade of a stolen voice and the damper ramp must not click. Linear superposition: the stolen voice's tail
/// is (render with stealing) - (the new notes alone).
void testClicks() {
    std::printf("\n== Clicks: voice stealing and note-off damping (click index of the stolen / damped tail)\n");
    for (int m : {(int)kGlock, (int)kHandpan, (int)kMusicBox, (int)kCrotales}) {
        auto render = [&](bool withOld, std::vector<float>& out) {
            Rig rig(1);
            rig.P[LA::kModel] = (float)m;
            rig.P[LA::kVoices] = 1.f;
            rig.P[LA::kVariation] = 0.f;
            rig.P[LA::kBuzz] = 0.f;
            rig.P[LA::kSympathy] = 0.f;
            rig.P[LA::kBody] = 0.f;   // shared parts: keep the two renders' notes independent
            rig.P[LA::kMech] = 0.f;
            const int n0 = kRange[m][1];
            if (withOld) rig.on(0.0, (float)n0, 1.f);
            rig.on(0.15, (float)(n0 + 5), 0.8f);  // steals the voice while it still rings loud
            std::vector<float> L, R;
            rig.render(1.0, L, R);
            out = mono(L, R);
        };
        std::vector<float> a, b;
        render(true, a);
        render(false, b);
        std::vector<float> d(a.size());
        for (size_t i = 0; i < a.size(); ++i) d[i] = a[i] - b[i];
        const double ci = clickIndexDb(d, 0.1);
        // control: the same tail cut dead at the steal (what a voice reset would do): the detector must see it
        std::vector<float> cut = d;
        for (size_t i = (size_t)(0.15 * 48000) + 7; i < cut.size(); ++i) cut[i] = 0.f;
        const double cc = clickIndexDb(cut, 0.1);
        std::printf("  %-16s stolen tail click index %.1f dB (the same tail cut dead: %.1f dB)\n", modelSpec(m).name, ci, cc);
        CHECK(ci < 12.0, "%s steal click %.1f dB", modelSpec(m).name, ci);
        CHECK(cc > 20.0, "%s click detector control %.1f dB", modelSpec(m).name, cc);
    }
    for (int m : {(int)kCelesta, (int)kGender}) {
        Rig rig(1);
        rig.P[LA::kModel] = (float)m;
        rig.P[LA::kDamper] = 1.f;
        rig.P[LA::kVariation] = 0.f;
        rig.note(0.0, 0.5, (float)kRange[m][1], 1.f);
        std::vector<float> L, R;
        rig.render(1.2, L, R);
        const double ci = clickIndexDb(mono(L, R), 0.45);
        std::printf("  %-16s damper ramp click index %.1f dB\n", modelSpec(m).name, ci);
        CHECK(ci < 12.0, "%s damper click %.1f dB", modelSpec(m).name, ci);
    }
}

// ---------------------------------------------------------------------------
void testFuzz() {
    std::printf("\n== Fuzz: random parameter combinations / notes / rates\n");
    Rng rng(0xC0FFEEu);
    ParamLayout lay;
    auto defs = pnbtest::defaultParams(LA::addParams, lay, "t1.lames.");
    const int trials = gValgrind ? 3 : (gQuick ? 40 : 200);
    int bad = 0;
    float worstPeak = 0.f, worstDc = 0.f;
    const double rates[] = {44100.0, 48000.0, 96000.0, 192000.0};
    for (int tr = 0; tr < trials; ++tr) {
        const double sr = rates[tr % 4];
        LA e;
        const int blk = (int)(sr / 48000.0 * 32.0);
        e.prepare(sr, blk);
        std::vector<float> P = defs;
        auto randomize = [&]() {
            for (int i = 0; i < lay.size(); ++i) {
                const ParamDef& d = lay.def(i);
                float v = d.min + (d.max - d.min) * rng.uni();
                if (rng.chance(0.25f)) v = rng.chance(0.5f) ? d.min : d.max;
                if (d.type != ParamType::Float) v = std::round(v);
                P[(size_t)i] = v;
            }
        };
        randomize();
        e.setParams(P.data());
        const int n = (int)((gValgrind ? 0.2 : 0.8) * sr);
        std::vector<float> L((size_t)n, 0.f), R((size_t)n, 0.f);
        bool finite = true;
        const int chord[3] = {0, 4, 7}, scale[7] = {0, 2, 4, 5, 7, 9, 11};
        e.setHarmony(chord, 3, scale, 7);
        for (int off = 0, b = 0; off + blk <= n; off += blk, ++b) {
            if (rng.chance(0.05f)) e.noteOn(20.f + 95.f * rng.uni(), rng.uni());
            if (rng.chance(0.03f)) e.noteOff(20.f + 95.f * rng.uni());
            if (rng.chance(0.004f)) randomize();
            if (rng.chance(0.002f)) e.allNotesOff(rng.chance(0.5f));
            if (rng.chance(0.01f)) e.noteExpression(60.f, rng.uni(), rng.uni(), 4.f * rng.bi());
            if (rng.chance(0.01f)) { Instrument::LiveGesture g; g.active = rng.chance(0.5f); g.speed = rng.uni(); e.setLiveGesture(g); }
            if (b == 0) for (int k = 0; k < 4; ++k) e.noteOn(20.f + 95.f * rng.uni(), rng.uni());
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
        e.allNotesOff(false);
        Instrument::LiveGesture g0;
        e.setLiveGesture(g0);
        // the longest tails: Résonance 1 (T60 x 4) on a 20 s law: 80 s, 80 dB in 107 s
        std::vector<float> zL((size_t)blk), zR((size_t)blk);
        int blocks = 0;
        while (!e.isSilent() && blocks < (int)((gValgrind ? 1.0 : 150.0) * sr / blk)) {
            std::fill(zL.begin(), zL.end(), 0.f);
            std::fill(zR.begin(), zR.end(), 0.f);
            e.process(zL.data(), zR.data(), blk);
            for (int i = 0; i < blk; ++i) if (!std::isfinite(zL[(size_t)i])) finite = false;
            ++blocks;
        }
        const bool silent = e.isSilent() || gValgrind;
        if (!finite || pk > 0.85f || std::fabs(dc) > 0.01 || !silent) {
            ++bad;
            std::printf("  trial %d (sr %.0f): finite %d peak %.2f dc %.4f silent %d (A %d B %d, body %.1e) voices %d model %.0f/%.0f"
                        " blend %.2f decay %.2f buzz %.2f sym %.2f\n", tr, sr, finite, pk, dc, silent, (int)e.shared(0).silent(),
                        (int)e.shared(1).silent(), e.shared(0).bodyLevel(), e.activeVoices(), P[LA::kModel], P[LA::kModelB],
                        P[LA::kBlend], P[LA::kDecay], P[LA::kBuzz], P[LA::kSympathy]);
            for (int k = 0; k < 2; ++k) {
                const float* st = e.shared(k).silenceState();
                std::printf("     shared %d: out %.1e motion %.1e activity %.1e click %.1e pending %.0f asleep %.0f\n", k, st[0], st[1],
                            st[2], st[3], st[4], st[5]);
            }
        }
    }
    std::printf("  %d trials, %d failures, worst peak %.2f (%.1f dBFS), worst |DC| %.5f\n", trials, bad, worstPeak, db(worstPeak),
                worstDc);
    CHECK(bad == 0, "fuzz failures: %d", bad);
}

// ---------------------------------------------------------------------------
void testCpu() {
    std::printf("\n== CPU at 48 kHz host: 8 voices ringing (restruck every 0.4 s), best of 3 runs\n");
    FILE* f = csv("cpu.csv", "cas,qualite,pourcent_coeur,pourcent_par_voix");
    struct Case { const char* name; int model, quality, modes; float blend; int bmode; };
    std::vector<Case> cases;
    for (int m = 0; m < kNumModels; ++m) cases.push_back({modelSpec(m).name, m, 1, 28, 0.f, 0});
    cases.push_back({"Gendèr eco (1x)", kGender, 0, 28, 0.f, 0});
    cases.push_back({"Gendèr 48 modes", kGender, 1, 48, 0.f, 0});
    cases.push_back({"Parallèle gendèr x crotales", kGender, 1, 28, 0.5f, 0});
    cases.push_back({"Morphose kalimba x boîte", kKalimba, 1, 28, 0.5f, 1});
    for (const Case& c : cases) {
        double pct = 1e9;
        int active = 0;
        for (int run = 0; run < (gQuick ? 1 : 3); ++run) {
            Rig rig(c.quality);
            rig.P[LA::kModel] = (float)c.model;
            rig.P[LA::kModes] = (float)c.modes;
            rig.P[LA::kBlend] = c.blend;
            rig.P[LA::kBlendMode] = (float)c.bmode;
            rig.P[LA::kDecay] = 0.8f;  // long tails
            const int base = kRange[c.model][0];
            const int iv[8] = {0, 2, 4, 7, 9, 12, 14, 16};
            const double secs = gQuick ? 1.5 : 4.0;
            for (double t = 0.0; t < secs; t += 0.4)
                for (int v = 0; v < 8; ++v) rig.on(t + 0.01 * v, (float)(base + iv[v]), 0.7f);
            std::vector<float> L, R;
            pnbtest::Timer tm;
            rig.render(secs, L, R);
            pct = std::min(pct, 100.0 * tm.seconds() / secs);
            active = rig.eng.activeVoices();
        }
        std::printf("  %-30s q%d: %5.2f %% of a core (%.2f %% per voice), active %d\n", c.name, c.quality, pct, pct / 8.0, active);
        if (f) std::fprintf(f, "%s,%d,%.3f,%.3f\n", c.name, c.quality, pct, pct / 8.0);
        if (c.quality == 1) CHECK(pct / 8.0 < 1.5, "%s: %.2f %% per voice", c.name, pct / 8.0);
    }
    if (f) std::fclose(f);
}

// ---------------------------------------------------------------------------
/// In-place radix-2 FFT (n a power of two).
void fft(std::vector<std::complex<double>>& a) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const std::complex<double> w = std::polar(1.0, -2.0 * kPiD / (double)len);
        for (size_t i = 0; i < n; i += len) {
            std::complex<double> wk = 1.0;
            for (size_t k = 0; k < len / 2; ++k) {
                const auto u = a[i + k], v = a[i + k + len / 2] * wk;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                wk *= w;
            }
        }
    }
}

/// Spectrum of one note per model (middle of its range, velocity 0.8): power averaged over 4096-point Hann frames from
/// 0.02 to 0.5 s, amplitude of the strongest component in each 1/24-octave band (dBFS): docs/lames/spectres.csv.
void testSpectra() {
    std::printf("\n== Spectra (docs/lames/spectres.csv)\n");
    FILE* f = csv("spectres.csv", "modele,note,frequence_hz,niveau_dbfs");
    const size_t N = 4096;
    for (int m = 0; m < kNumModels; ++m) {
        std::vector<float> L, R;
        const float note = (float)kRange[m][1];
        playOne(m, note, 0.8f, 0.6, &L, &R);
        const auto mo = mono(L, R);
        std::vector<double> pw(N / 2, 0.0);
        int frames = 0;
        double wsum = 0.0;
        for (size_t i = 0; i < N; ++i) wsum += 0.5 - 0.5 * std::cos(2.0 * kPiD * (double)i / (double)(N - 1));
        for (size_t a = 960; a + N <= (size_t)(0.5 * 48000); a += N / 2, ++frames) {
            std::vector<std::complex<double>> x(N);
            for (size_t i = 0; i < N; ++i) x[i] = mo[a + i] * (0.5 - 0.5 * std::cos(2.0 * kPiD * (double)i / (double)(N - 1)));
            fft(x);
            for (size_t k = 0; k < N / 2; ++k) pw[k] += std::norm(x[k]);
        }
        double best = -200.0, fb = 0.0;
        for (int band = 0; band < 24 * 9; ++band) {
            const double f0 = 50.0 * std::pow(2.0, band / 24.0), f1 = 50.0 * std::pow(2.0, (band + 1) / 24.0);
            if (f0 > 20000.0) break;
            double mx = 0.0;
            for (size_t k = (size_t)(f0 * N / 48000.0); k <= (size_t)(f1 * N / 48000.0) && k < N / 2; ++k) mx = std::max(mx, pw[k]);
            const double d = db(2.0 * std::sqrt(mx / std::max(frames, 1)) / wsum);
            const double fc = std::sqrt(f0 * f1);
            if (d > best) { best = d; fb = fc; }
            if (f) std::fprintf(f, "%s,%.0f,%.1f,%.2f\n", kShort[m], note, fc, d);
        }
        std::printf("  %-18s strongest component %.0f Hz (%.1f dBFS), fundamental %.0f Hz\n", modelSpec(m).name, fb, best,
                    midiToHz(note));
    }
    if (f) std::fclose(f);
}

// ---------------------------------------------------------------------------
// Renders: a short musical phrase per model (original material: pentatonic / modal figures), and blends.
struct Ph { double t, dur; float note, vel; };
std::vector<Ph> phrase(int kind, int root, double beat) {
    std::vector<Ph> p;
    auto add = [&](double b, double d, int n, float v) { p.push_back({b * beat, d * beat, (float)n, v}); };
    static const int penta[] = {0, 2, 4, 7, 9, 12, 14, 16, 19, 21, 24};
    switch (kind) {
        case 0: {  // lullaby: a slow melody over broken chords
            const int mel[] = {7, 4, 2, 4, 7, 9, 7, 4, 2, 0, 2, 4, 2, 0};
            for (int i = 0; i < 14; ++i) add(i * 1.0, 1.5, root + 12 + mel[i], 0.62f + 0.12f * (float)((i * 5) % 3) / 2.f);
            for (int i = 0; i < 28; ++i) add(i * 0.5, 0.8, root + penta[(i * 3) % 5], 0.4f + 0.1f * (float)(i % 4 == 0));
        } break;
        case 1: {  // interlocking figures (gamelan-like kotekan, original)
            const int a[] = {0, 2, 4, 2, 7, 4, 2, 4};
            for (int r = 0; r < 4; ++r)
                for (int i = 0; i < 8; ++i) {
                    add(r * 4.0 + i * 0.5, 0.45, root + penta[a[i] % 11] + (r == 3 ? 2 : 0), i % 2 ? 0.55f : 0.75f);
                    if (i % 2) add(r * 4.0 + i * 0.5 + 0.25, 0.2, root + penta[(a[i] + 1) % 11], 0.5f);
                }
        } break;
        case 2: {  // groove: a low ding on the beat, ring notes in between (handpan / tongue drum)
            const int ring[] = {7, 9, 12, 14, 16, 14, 12, 9, 7, 12, 16, 19, 16, 12, 9, 7};
            // (long sustain: the notes pile up, played softer)
            for (int i = 0; i < 16; ++i) {
                if (i % 4 == 0) add(i * 1.0, 0.6, root, 0.6f);
                add(i * 1.0 + 0.5, 0.4, root + ring[i], 0.4f + 0.15f * (float)(i % 3 == 0));
                if (i % 2) add(i * 1.0 + 0.75, 0.2, root + ring[(i + 3) % 16], 0.3f);
            }
        } break;
        case 3: {  // music-box arpeggios in the upper register
            const int ch[4][4] = {{0, 4, 7, 12}, {-3, 0, 4, 9}, {-7, -3, 0, 5}, {-5, -1, 2, 7}};
            for (int c = 0; c < 4; ++c)
                for (int i = 0; i < 8; ++i) {
                    const int n = ch[c][i % 4] + (i >= 4 ? 12 : 0);
                    add(c * 4.0 + i * 0.5, 0.4, root + n, 0.7f);
                }
            add(16.0, 2.0, root + 12, 0.7f);
        } break;
        default: {  // slow chords and single bells (crotales, glasses, celesta)
            const int ch[3][3] = {{0, 7, 16}, {5, 12, 21}, {2, 9, 19}};
            for (int c = 0; c < 3; ++c) {
                for (int k = 0; k < 3; ++k) add(c * 4.0 + 0.15 * k, 3.5, root + ch[c][k], 0.6f);
                add(c * 4.0 + 2.0, 1.5, root + ch[c][2] + 2, 0.5f);
            }
        } break;
    }
    return p;
}

void renders() {
    std::printf("\n== Renders (renders/lames_*.wav, 48 kHz)\n");
    struct Demo { const char* name; int model, kind, root; double beat; std::function<void(Rig&)> setup; double secs; };
    const std::vector<Demo> demos = {
        {"lames_pianojouet.wav", kToyPiano, 0, 67, 0.42, nullptr, 9.0},
        {"lames_glockenspiel.wav", kGlock, 3, 84, 0.3, nullptr, 8.0},
        {"lames_celesta.wav", kCelesta, 4, 72, 0.5, [](Rig& r) { r.P[LA::kDamper] = 0.6f; }, 9.0},
        {"lames_boite.wav", kMusicBox, 3, 79, 0.36, nullptr, 9.0},
        {"lames_kalimba.wav", kKalimba, 0, 60, 0.4, [](Rig& r) { r.P[LA::kBuzz] = 0.45f; }, 9.0},
        {"lames_handpan.wav", kHandpan, 2, 50, 0.42, nullptr, 9.5},
        {"lames_langues.wav", kTongue, 2, 55, 0.5, nullptr, 10.0},
        {"lames_gender.wav", kGender, 1, 62, 0.45, [](Rig& r) { r.P[LA::kDamper] = 0.6f; }, 9.0},
        {"lames_crotales.wav", kCrotales, 4, 84, 0.6, nullptr, 10.0},
        {"lames_verres.wav", kGlasses, 4, 67, 0.6, nullptr, 10.0},
        // blends
        {"lames_melange_pianojouet_glock.wav", kToyPiano, 0, 67, 0.42,
         [](Rig& r) { r.P[LA::kModelB] = (float)(kGlock + 1); r.P[LA::kBlend] = 0.5f; }, 9.0},
        {"lames_melange_kalimba_boite_morph.wav", kKalimba, 3, 72, 0.4,
         [](Rig& r) { r.P[LA::kModelB] = (float)(kMusicBox + 1); r.P[LA::kBlend] = 0.5f; r.P[LA::kBlendMode] = 1.f; }, 9.0},
        {"lames_melange_handpan_langues.wav", kHandpan, 2, 50, 0.42,
         [](Rig& r) { r.P[LA::kModelB] = (float)(kTongue + 1); r.P[LA::kBlend] = 0.4f; }, 9.5},
        {"lames_melange_gender_crotales.wav", kGender, 1, 62, 0.45,
         [](Rig& r) { r.P[LA::kModelB] = (float)(kCrotales + 1); r.P[LA::kBlend] = 0.35f; r.P[LA::kDamper] = 0.5f; }, 9.0},
    };
    for (const Demo& d : demos) {
        Rig rig(1);
        rig.P[LA::kModel] = (float)d.model;
        if (d.setup) d.setup(rig);
        for (const Ph& n : phrase(d.kind, d.root, d.beat)) rig.note(0.05 + n.t, n.dur, n.note, n.vel);
        const int chord[3] = {0, 4, 7}, scale[5] = {0, 2, 4, 7, 9};
        bool sent = false;
        rig.hook = [&](double, LA& e) { if (!sent) { e.setHarmony(chord, 3, scale, 5); sent = true; } };
        std::vector<float> L, R;
        rig.render(d.secs, L, R);
        save(d.name, L, R);
    }
    // the same note through the exciters (glockenspiel C6), and Forme sweeps
    {
        Rig rig(1);
        rig.P[LA::kModel] = (float)kGlock;
        const int ex[] = {kBrass, kPlastic, kRubber, kYarn, kWood};
        for (int i = 0; i < 5; ++i) {
            rig.param(0.01 + 1.2 * i, LA::kExciter, (float)ex[i]);
            rig.note(0.02 + 1.2 * i, 1.0, 84.f, 0.8f);
        }
        std::vector<float> L, R;
        rig.render(6.5, L, R);
        save("lames_glock_maillets.wav", L, R);
    }
    {
        Rig rig(1);
        rig.P[LA::kModel] = (float)kGlock;
        rig.P[LA::kExciter] = (float)kRubber;
        for (int i = 0; i < 5; ++i) {
            rig.param(0.01 + 1.2 * i, LA::kShape, -1.f + 0.5f * (float)i);
            rig.note(0.02 + 1.2 * i, 1.0, 72.f, 0.8f);
        }
        std::vector<float> L, R;
        rig.render(6.5, L, R);
        save("lames_barre_forme.wav", L, R);
    }
}

void valgrindPaths() {
    // short paths through every model, exciter and blend: uninitialised memory is caught on first use
    for (int m = 0; m < kNumModels; ++m)
        for (int e = 0; e < kNumExciters; e += 3) {
            Rig rig(m & 1);
            rig.P[LA::kModel] = (float)m;
            rig.P[LA::kExciter] = (float)e;
            rig.P[LA::kBlend] = (float)(m % 3) * 0.4f;
            rig.P[LA::kBlendMode] = (float)(m & 1);
            rig.P[LA::kBuzz] = 0.8f;
            rig.note(0.0, 0.05, (float)kRange[m][1], 0.9f);
            rig.note(0.02, 0.08, (float)kRange[m][1] + 5.f, 0.6f);
            rig.on(0.09, (float)kRange[m][1], 0.8f);  // re-strike while ringing
            const int chord[3] = {0, 4, 7}, scale[5] = {0, 2, 4, 7, 9};
            rig.hook = [&](double t, LA& eng) {
                if (t < 0.001) eng.setHarmony(chord, 3, scale, 5);
                eng.noteExpression((float)kRange[m][1], 0.5f, 0.3f, 0.5f);
                Instrument::LiveGesture g;
                g.active = t > 0.1 && t < 0.15;
                g.speed = 0.9f;
                eng.setLiveGesture(g);
            };
            std::vector<float> L, R;
            rig.render(0.2, L, R);
            CHECK(pnbtest::stats(L).finite, "model %d exciter %d not finite", m, e);
        }
}

}  // namespace

#ifndef LAMES_TEST_NO_MAIN
int main(int argc, char** argv) {
    pnb::ScopedNoDenormals nd;
    const struct { const char* n; void (*f)(); } tests[] = {
        {"params", testParams}, {"contact", testContactCore}, {"ratios", testRatios}, {"pitch", testPitch},
        {"levels", [] { testLevels(false); }}, {"calib", [] { testLevels(true); }}, {"decay", testDecay},
        {"sweep", testContactSweep}, {"energy", testEnergy}, {"blends", testBlends}, {"ombak", testOmbak}, {"buzz", testBuzz},
        {"nonlinear", testNonlinear}, {"damper", testDamper}, {"clicks", testClicks}, {"fuzz", testFuzz}, {"cpu", testCpu},
        {"renders", renders}, {"spectra", testSpectra}};
    if (argc > 2 && std::strcmp(argv[1], "only") == 0) {  // ./test_lames only <test> [<test>...]
        for (int a = 2; a < argc; ++a)
            for (const auto& t : tests)
                if (!std::strcmp(argv[a], t.n)) t.f();
        std::printf("\n%s (%d failure%s)\n", gFail ? "FAILED" : "ALL PASSED", gFail, gFail == 1 ? "" : "s");
        return gFail ? 1 : 0;
    }
    if (argc > 1 && std::strcmp(argv[1], "quick") == 0) gQuick = true;
    if (argc > 1 && std::strcmp(argv[1], "valgrind") == 0) gValgrind = gQuick = true;
    testParams();
    if (gValgrind) {
        testContactCore();
        valgrindPaths();
        testFuzz();
        std::printf("\n%s (%d failure%s)\n", gFail ? "FAILED" : "ALL PASSED", gFail, gFail == 1 ? "" : "s");
        return gFail ? 1 : 0;
    }
    testContactCore();
    testRatios();
    testPitch();
    testLevels(false);
    testDecay();
    testContactSweep();
    testEnergy();
    testBlends();
    testOmbak();
    testBuzz();
    testNonlinear();
    testDamper();
    testClicks();
    testSpectra();
    renders();
    testFuzz();
    testCpu();
    std::printf("\n%s (%d failure%s)\n", gFail ? "FAILED" : "ALL PASSED", gFail, gFail == 1 ? "" : "s");
    return gFail ? 1 : 0;
}
#endif
