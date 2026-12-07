// Penombre — tests, measurements and renders for the "Friction" engine (modal bowed string: milestones M1, M2, M4).
//   g++ -std=c++17 -O2 -Wall -Wextra -I/home/user/Penombre -I/home/user/Penombre/core/src
//       tests/engines/test_friction.cpp core/src/engines/Friction.cpp core/src/engines/friction/*.cpp
//       core/src/engines/BowedString.cpp -o test_friction && ./test_friction [quick|valgrind]
// Writes renders/friction_*.wav, renders/ab_archet_*.wav / ab_friction_*.wav (48 kHz) and the measurement tables
// docs/friction/*.csv; the figures are drawn from those by tests/engines/plot_friction.py.
#include <algorithm>
#include <array>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#include "../../core/src/dsp/Oversampler.h"
#include "../../core/src/engines/BowedString.h"
#include "../../core/src/engines/Friction.h"
#include "../TestUtil.h"

namespace {

using namespace pnb;
using FR = Friction;
using friction::ModalBowedString;

const std::string kOut = "/home/user/Penombre/renders/";
const std::string kDoc = "/home/user/Penombre/docs/friction/";
int gFail = 0;
bool gQuick = false, gValgrind = false, gVerbose = std::getenv("FRICTION_VERBOSE") != nullptr;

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

// ---------------------------------------------------------------------------
/// Host simulation: 32-sample host blocks, events, automation, oversampled engine + decimation to 48 kHz.
template <class E>
struct RigT {
    ParamLayout layout;
    std::vector<float> P;
    E eng;
    int os = 1;
    double host = 48000.0;
    Oversampler dL, dR;
    std::vector<float> iL, iR;
    struct Ev { double t; int type; float a, b; };
    std::vector<Ev> ev;
    std::function<void(double, std::vector<float>&)> automation;
    std::function<void(double, E&)> hook;  // per host block, after the note events (expression, gesture, harmony)

    explicit RigT(int quality = 1, double hostRate = 48000.0) : host(hostRate) {
        P = pnbtest::defaultParams(E::addParams, layout, "t1.x.");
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
            for (size_t k = e0; k < e; ++k) {
                if (ev[k].type == 0) eng.noteOn(ev[k].a, ev[k].b);
                else if (ev[k].type == 1) eng.noteOff(ev[k].a);
            }
            if (hook) hook(t, eng);
            std::fill(iL.begin(), iL.end(), 0.f);
            std::fill(iR.begin(), iR.end(), 0.f);
            eng.process(iL.data(), iR.data(), 32 * os);
            dL.downsample(iL.data(), &L[(size_t)b * 32], 32);
            dR.downsample(iR.data(), &R[(size_t)b * 32], 32);
        }
        ev.clear();
    }
};
using Rig = RigT<FR>;
using ArchetRig = RigT<BowedString>;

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
float peakOf(const std::vector<float>& L, const std::vector<float>& R) {
    float p = 0.f;
    for (size_t i = 0; i < L.size(); ++i) p = std::max(p, std::max(std::fabs(L[i]), std::fabs(R[i])));
    return p;
}
double rmsDb(const std::vector<float>& L, const std::vector<float>& R) {
    double s = 0.0;
    for (size_t i = 0; i < L.size(); ++i) s += 0.5 * ((double)L[i] * L[i] + (double)R[i] * R[i]);
    return 10.0 * std::log10(std::max(s / (double)std::max<size_t>(L.size(), 1), 1e-20));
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
    return std::abs(acc) * 4.0 / (double)n;
}
/// Harmonic-sum maximisation around f0 (+-80 cents), returns the measured frequency.
double estimateFreq(const std::vector<float>& x, size_t a, size_t n, double f0, double sr) {
    auto score = [&](double c) {
        const double f = f0 * std::pow(2.0, c / 1200.0);
        double s = 0.0;
        for (int h = 1; h <= 3; ++h) {
            if (h * f < sr * 0.45) s += dftMag(x, a, n, h * f, sr) / h;
        }
        return s;
    };
    double best = -1.0, bc = 0.0;
    for (double c = -80.0; c <= 80.0; c += 3.0) {
        const double s = score(c);
        if (s > best) { best = s; bc = c; }
    }
    double step = 1.5;
    for (int it = 0; it < 18; ++it) {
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

/// Click detector: energy above 15 kHz in 1 ms frames relative to the median of the surrounding sounding frames
/// (dB). Silent frames (< -70 dBFS) are left out of the median, so the first slip of a note after silence is compared
/// with the note itself, not with the silence before it; a discontinuity inside sound stands out by 25 dB and more.
/// Frames whose content above 15 kHz stays under -60 dBFS rms are not candidates (heavily low-passed sounds such as
/// the cello's would otherwise turn any faint broadband slip into a huge ratio).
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
        if (e[i] < (double)F * 1e-6) continue;  // HF content below -60 dBFS rms: inaudible whatever the ratio
        std::vector<double> w;
        for (size_t k = i - 10; k < i + 10; ++k)
            if (lv[k] >= 3e-4) w.push_back(e[k]);
        if (w.size() < 8) continue;
        std::nth_element(w.begin(), w.begin() + (long)(w.size() / 2), w.end());
        best = std::max(best, e[i] / (w[w.size() / 2] + 1e-14));
    }
    return 10.0 * std::log10(best);
}

// ===========================================================================
// Bare-string experiments (the core exactly as the engine configures it, without the player)
// ===========================================================================
struct CoreCfg {
    float fs = 96000.f;
    int model = FR::kViolin, material = FR::kSynthetic;
    float f0 = 293.66f;          // violin D string, open
    float stiff = 0.3f, damp = 0.4f, hf = 0.4f;
    int modes = 64;
    float beta = 0.0866f, width = 0.4f;
    float vB = 0.15f;            // sustain bow speed (m/s)
    float F = 0.3f;              // bow force (N)
    float Fatt = 0.f;            // > 0: the player's attack force, then a glide to F (as the engine does)
    float accel = 0.f;           // > 0: constant bow acceleration from rest (Guettler), else a 50 ms ramp
    float rosin = 0.5f, thermal = 0.5f, grain = 0.f;  // engine defaults
    float secs = 1.0f, from = 0.6f;  // analysis window [from, secs]
    bool torsion = true;
    uint32_t seed = 0x1234u;     // rosin-noise realisation
    int points = 1;              // bow contact points (engine: 1, Ultra: 3)
    float body = 0.6f;           // Corps (two-way bridge coupling, as in the engine); < 0: rigid bridge
};
struct CoreRes {
    double slipsPerPeriod = 0, stickFrac = 0, meanIv = 0, ivSpread = 1, freq = 0;
    double firstSlip = -1;              // s
    std::vector<double> onsets;         // slip onsets (s), analysis window
    std::vector<double> allIv;          // every slip interval (samples) since the first slip
    float Y = 0.f, f1 = 0.f;           // bow-point admittance, first partial (Hz)
};

ModalBowedString& setupCore(ModalBowedString& s, const CoreCfg& c) {
    s.prepare(c.fs);
    const int str = FR::stringFor(c.model, c.f0);
    friction::StringDesign d = FR::stringDesignFor(c.model, c.material, str, c.f0, c.stiff, c.damp, c.hf, c.modes, c.fs);
    if (!c.torsion) d.torsion = 0.f;
    s.design(d);
    s.setPickup(0.11f);
    if (c.body >= 0.f) s.setBridge(friction::bridgeCouplingFor(friction::modelSpec(c.model).body, c.body));
    s.setBow(c.beta, FR::widthFor(c.model, str, c.f0, c.width), c.points);
    s.setFriction(FR::frictionDesignFor(c.material, c.rosin, c.thermal, d.Z0, c.points));
    return s;
}

CoreRes runCore(const CoreCfg& c, std::vector<float>* bridge = nullptr, std::vector<float>* vrel = nullptr,
                std::vector<float>* mu = nullptr, std::vector<float>* temp = nullptr) {
    ModalBowedString s;
    setupCore(s, c);
    CoreRes r;
    r.Y = s.admittance();
    r.f1 = s.modeFrequency(0);
    const int N = (int)(c.secs * c.fs);
    const int from = (int)(c.from * c.fs);
    const int B = 16;
    float vb[B], fb[B], nz[B], br[B], pk[B];
    Rng rng(c.seed);
    float lp = 0.f, hp = 0.f;
    const float aLp = 1.f - std::exp(-kTwoPi * 5000.f / c.fs), aHp = 1.f - std::exp(-kTwoPi * 300.f / c.fs);
    unsigned seen = 0;
    int stick = 0, counted = 0;
    unsigned slipsAtFrom = 0;
    bool fromSet = false;
    if (bridge) bridge->assign((size_t)N, 0.f);
    const bool perSample = vrel || mu || temp;
    if (vrel) vrel->assign((size_t)N, 0.f);
    if (mu) mu->assign((size_t)N, 0.f);
    if (temp) temp->assign((size_t)N, 0.f);
    for (int off = 0; off < N; off += B) {
        const int m = std::min(B, N - off);
        for (int j = 0; j < m; ++j) {
            const float t = (float)(off + j) / c.fs;
            vb[j] = c.accel > 0.f ? std::min(c.vB, c.accel * t) : c.vB * std::min(1.f, t / 0.05f);
            if (c.accel > 0.f) {
                fb[j] = c.F;
            } else if (c.Fatt > 0.f) {
                float g = clampf((t - 0.04f) / 0.33f, 0.f, 1.f);
                g = g * g * (3.f - 2.f * g);
                fb[j] = (c.Fatt + (c.F - c.Fatt) * g) * std::min(1.f, t / 0.02f);
            } else {
                fb[j] = c.F * std::min(1.f, t / 0.02f);
            }
            lp += aLp * (rng.bi() - lp);
            hp += aHp * (lp - hp);
            nz[j] = 0.08f * c.grain * 3.f * (lp - hp);
        }
        if (!fromSet && off >= from) { slipsAtFrom = s.slipCount(); fromSet = true; }
        if (perSample) {
            for (int j = 0; j < m; ++j) {
                s.process(&vb[j], &fb[j], &nz[j], &br[j], &pk[j], 1);
                const size_t i = (size_t)(off + j);
                if (vrel) (*vrel)[i] = s.relativeVelocity();
                if (mu) (*mu)[i] = fb[j] > 0.f ? s.frictionForce() / fb[j] : 0.f;
                if (temp) (*temp)[i] = s.temperature();
                if (off + j >= from) { stick += s.sticking() ? 1 : 0; ++counted; }
            }
        } else {
            s.process(vb, fb, nz, br, pk, m);
            if (off >= from) { stick += s.sticking() ? m : 0; counted += m; }
        }
        if (bridge) std::copy(br, br + m, bridge->begin() + off);
        const unsigned cnt = s.slipCount();
        if (cnt != seen) {
            if (seen == 0) r.firstSlip = (double)off / c.fs;
            const unsigned fresh = std::min(cnt - seen, (unsigned)ModalBowedString::kSlipRing - 1u);
            for (int i = (int)fresh - 1; i >= 0; --i) {
                const double iv = s.slipInterval(i);
                if (cnt - (unsigned)i >= 2 && iv > 0.0) r.allIv.push_back(iv);
            }
            seen = cnt;
        }
    }
    if (!fromSet) slipsAtFrom = s.slipCount();
    const double secsA = (double)(N - from) / c.fs;
    r.slipsPerPeriod = (double)(s.slipCount() - slipsAtFrom) / (secsA * r.f1);
    r.stickFrac = counted > 0 ? (double)stick / counted : 0.0;
    // regularity of the intervals in the analysis window (robust: median period, share of periods off the median by
    // more than the tolerance; the tolerance grows with the rosin noise, whose slip-instant jitter is still Helmholtz)
    const int nA = (int)std::min<double>((double)r.allIv.size(), std::max(1.0, secsA * r.f1 * std::max(1.0, r.slipsPerPeriod)));
    if (nA >= 3) {
        std::vector<double> w(r.allIv.end() - nA, r.allIv.end());
        std::nth_element(w.begin(), w.begin() + nA / 2, w.end());
        const double med = w[(size_t)nA / 2], tol = (0.03 + 0.15 * c.grain) * med;
        double sum = 0;
        int good = 0;
        for (double iv : w) if (std::fabs(iv - med) <= tol) { sum += iv; ++good; }
        r.meanIv = good > 0 ? sum / good : med;
        r.ivSpread = 1.0 - (double)good / nA;  // share of irregular periods
        r.freq = c.fs / r.meanIv;
    }
    return r;
}

enum Regime { kHelmholtz = 0, kMultiple, kRaucous };
const char* kRegimeName[3] = {"Helmholtz", "multiple slip / surface", "raucous / aperiodic"};
Regime classify(const CoreRes& r, const CoreCfg& c) {
    const double P = c.fs / r.f1;
    // no stick-slip: continuous sliding (too little force: surface sound) or a choked, stuck string (too much)
    if (r.slipsPerPeriod < 0.3) return r.stickFrac < 0.5 ? kMultiple : kRaucous;
    // one slip per period, at least 95 % of the periods regular, at the right period (flattening up to 3 %)
    if (std::fabs(r.slipsPerPeriod - 1.0) < 0.04 && r.ivSpread < 0.05 && std::fabs(r.meanIv / P - 1.0) < 0.03)
        return kHelmholtz;
    if (r.slipsPerPeriod > 1.04) return kMultiple;
    return kRaucous;
}
/// Bow force (N) for a force number Phi = F Y dmu beta / v on the configured string.
float forceFromPhi(const CoreCfg& c, float phi) {
    ModalBowedString s;
    setupCore(s, c);
    return phi * c.vB / (s.admittance() * 0.45f * c.beta);
}
/// Sustain bow force the engine uses at Force = 0.5, velocity 0.8 (without humanisation).
float defaultForce(const CoreCfg& c, float force = 0.5f) {
    return forceFromPhi(c, friction::forceNumber(friction::modelSpec(c.model), force, c.beta, c.f0));
}
/// Attack force of the engine's player (centre of the cold-start band) at Force = 0.5, velocity 0.8.
float defaultAttack(const CoreCfg& c) {
    return forceFromPhi(c, friction::attackNumber(friction::modelSpec(c.model), c.beta, c.f0));
}
/// The engine's stroke at Force = 0.5: attack force, then the sustain force.
void playerForce(CoreCfg& c) {
    c.F = defaultForce(c);
    c.Fatt = defaultAttack(c);
}

FILE* csv(const std::string& name) {
    FILE* f = std::fopen((kDoc + name).c_str(), "w");
    if (!f) std::printf("  (cannot write %s%s)\n", kDoc.c_str(), name.c_str());
    return f;
}

// ---------------------------------------------------------------------------
void testParams() {
    std::printf("\n== Parameters\n");
    ParamLayout lay;
    ParamBuilder b(lay, "t8.friction.", "T8", "Friction");
    FR::addParams(b);
    CHECK(b.count() == FR::kNumParams, "param count %d != %d", b.count(), (int)FR::kNumParams);
    static const char* ids[] = {"model", "exciter", "force", "speed", "position", "width", "attack", "release", "rosin",
                                "thermal", "grain", "hardness", "material", "stiffness", "damping", "hfdamping", "modes", "body", "pickup",
                                "sympathy", "halo", "vibrato", "glide", "harmonic", "mode", "voices"};
    for (int i = 0; i < lay.size(); ++i) {
        const ParamDef& d = lay.def(i);
        const std::string want = std::string("t8.friction.") + ids[i];
        CHECK(d.id == want, "param %d id %s (expected %s)", i, d.id.c_str(), want.c_str());
        int chars = 0;
        for (unsigned char ch : d.name) chars += ((ch & 0xC0) != 0x80) ? 1 : 0;
        CHECK(chars <= 12, "name too long: %s", d.name.c_str());
        CHECK(d.def >= d.min && d.def <= d.max, "default out of range: %s", d.id.c_str());
        const char* type = d.type == ParamType::Choice ? "choice" : d.type == ParamType::Int ? "int" : "float";
        std::printf("  %2d %-24s %-13s %-10s %-6s %7.2f .. %7.2f  def %7.2f %s\n", i, d.id.c_str(), d.name.c_str(),
                    d.section.c_str(), type, d.min, d.max, d.def, d.unit.c_str());
    }
}

// ---------------------------------------------------------------------------
void energyCase(const char* title, int points, int harmonic, bool csvOut) {
    std::printf(" %s\n", title);
    ModalBowedString s;
    CoreCfg c;
    c.thermal = 0.5f;
    c.points = points;
    c.f0 = 293.66f;
    setupCore(s, c);
    if (harmonic > 1) {
        float K, R;
        FR::harmonicFinger(s.stringDesign().Z0, s.stringDesign().f0, K, R);
        s.setFinger(true, 1.f - 1.f / (float)harmonic, K, R);
    }
    const float F = defaultAttack(c);
    float vb, fb, nz = 0.f, br, pk;
    Rng rng(7);
    const int N = (int)(0.5 * c.fs);
    for (int i = 0; i < N; ++i) {
        vb = c.vB * std::min(1.f, (float)i / (0.05f * c.fs));
        fb = F;
        nz = 0.02f * rng.bi();
        s.process(&vb, &fb, &nz, &br, &pk, 1);
    }
    FILE* f = csvOut ? csv("energy.csv") : nullptr;
    if (f) std::fprintf(f, "t,energy,phase\n");
    const double eBow = s.energy();
    struct Phase { const char* name; float vb, fb; };
    const Phase phases[3] = {{"bow resting on the string (v_B = 0, F_B kept)", 0.f, F}, {"bow lifted (F_B = 0)", 0.f, 0.f},
                             {"bow resting with 2x force", 0.f, 2.f * F}};
    double t = 0.0;
    for (int ph = 0; ph < 3; ++ph) {
        if (ph == 2) {  // re-excite first
            for (int i = 0; i < N; ++i) { vb = c.vB; fb = F; nz = 0.02f * rng.bi(); s.process(&vb, &fb, &nz, &br, &pk, 1); }
        }
        double prev = s.energy(), worst = 0.0;
        const double e0 = prev;
        int increases = 0;
        const int M = (int)(0.4 * c.fs);
        for (int i = 0; i < M; ++i) {
            vb = phases[ph].vb;
            fb = phases[ph].fb;
            nz = 0.02f * rng.bi();
            s.process(&vb, &fb, &nz, &br, &pk, 1);
            const double e = s.energy();
            if (e > prev * (1.0 + 2e-6) + 1e-20) { ++increases; worst = std::max(worst, (e - prev) / prev); }
            prev = e;
            if (f && (i % 48) == 0) std::fprintf(f, "%.5f,%.6e,%d\n", t + (double)i / c.fs, e, ph);
        }
        t += (double)M / c.fs;
        std::printf("  %-48s E %.3e -> %.3e J, sample-to-sample increases: %d (worst relative %.1e)\n", phases[ph].name, e0,
                    s.energy(), increases, worst);
        CHECK(increases == 0, "energy increased %d times in phase %d (%s)", increases, ph, title);
    }
    std::printf("  (while bowing the energy was %.3e J: bounded by the bow work, see ModalBowedString.h)\n", eBow);
    if (f) std::fclose(f);
}

void testEnergy() {
    std::printf("\n== Energy (discrete Hamiltonian: string + body modes + hair + finger + bridge spring; violin D, thermal +"
                " rosin noise on)\n");
    energyCase("one contact point, two-way bridge", 1, 1, true);
    if (gValgrind) return;
    energyCase("one contact point, two-way bridge, finger on the node (harmonic 2)", 1, 2, false);
    energyCase("three contact points (Ultra), two-way bridge, finger (harmonic 3)", 3, 3, false);
}

// ---------------------------------------------------------------------------
void testHelmholtz() {
    // Near the edges of the band the steady state can be bistable (Helmholtz or a multiple-slip motion, decided by
    // the transient), so each point is played several times with different rosin-noise realisations.
    const int R = gQuick ? 3 : 6;
    std::printf("\n== Helmholtz motion (bare violin strings at 96 kHz, Force 0.5 / velocity 0.8 bow force, %d realisations"
                " with rosin noise)\n", R);
    FILE* f = csv("helmholtz_beta.csv");
    if (f) std::fprintf(f, "f0,beta,slips_per_period,stick_fraction,ideal,helmholtz_share\n");
    int okAll = 0, nAll = 0;
    for (float f0 : {196.f, 293.66f, 440.f, 659.26f}) {
        for (float beta : {0.046f, 0.0866f, 0.12f, 0.16f}) {
            int ok = 0;
            double stick = 0, slips = 0;
            float F = 0.f;
            for (int k = 0; k < R; ++k) {
                CoreCfg c;
                c.f0 = f0;
                c.beta = beta;
                c.grain = 0.3f;
                c.seed = 0x1234u + 7919u * (uint32_t)k;
                c.F = F = defaultForce(c);
                c.Fatt = defaultAttack(c);
                const CoreRes r = runCore(c);
                if (classify(r, c) == kHelmholtz) { ++ok; stick += r.stickFrac; slips += r.slipsPerPeriod; }
            }
            if (ok) { stick /= ok; slips /= ok; }
            std::printf("  f0 %7.2f beta %.3f: F %.3f N  Helmholtz in %d / %d   slips/period %.3f  stick fraction %.3f"
                        " (1 - beta = %.3f)\n", f0, beta, F, ok, R, slips, stick, 1.0 - beta);
            if (f) std::fprintf(f, "%.2f,%.4f,%.4f,%.4f,%.4f,%.3f\n", f0, beta, slips, stick, 1.0 - beta, (double)ok / R);
            if (beta > 0.08f) {  // beta = 0.046 sits near the apex where the Helmholtz band closes (reported only)
                okAll += ok;
                nAll += R;
                if (ok) CHECK(stick > 1.0 - beta - 0.08 && stick < 1.0 - beta + 0.02, "stick fraction %.3f at beta %.3f", stick, beta);
            }
        }
    }
    std::printf("  -> Force 0.5 gives Helmholtz motion in %d / %d runs for 0.087 <= beta <= 0.16\n", okAll, nAll);
    CHECK(okAll >= (nAll * 3) / 4, "Helmholtz motion in only %d / %d runs at the band centre", okAll, nAll);
    if (f) std::fclose(f);
    // one period of the motion for the figure
    CoreCfg c;
    playerForce(c);
    c.thermal = 0.5f;
    std::vector<float> br, vr, mu, th;
    runCore(c, &br, &vr, &mu, &th);
    FILE* g = csv("helmholtz_wave.csv");
    if (g) {
        std::fprintf(g, "t_ms,bridge_force_N,relative_velocity,mu_eff,temperature\n");
        const size_t a = (size_t)(0.8 * c.fs), n = (size_t)(3.0 * c.fs / c.f0);
        for (size_t i = a; i < a + n; ++i)
            std::fprintf(g, "%.4f,%.5f,%.5f,%.5f,%.5f\n", (double)(i - a) * 1000.0 / c.fs, br[i], vr[i], mu[i], th[i]);
        std::fclose(g);
    }
}

// ---------------------------------------------------------------------------
void testOversampling() {
    // Several rosin-noise realisations per note and rate: single runs near a regime boundary are lottery tickets.
    const int R = gQuick ? 4 : 8;
    std::printf("\n== Internal rate: stick-slip at high pitch, 48 kHz vs 96 kHz (Force 0.5 band centre, %d realisations;"
                " pitch = period vs the first partial, Helmholtz runs only)\n", R);
    int ok48 = 0, ok96 = 0, n = 0;
    double rms48 = 0, rms96 = 0, worst48 = 0, worst96 = 0;
    int cnt48 = 0, cnt96 = 0;
    FILE* f = csv("oversampling.csv");
    if (f) std::fprintf(f, "f0,fs,helmholtz_share,pitch_rms_cents,pitch_worst_cents\n");
    for (float f0 : {659.26f, 830.6f, 987.77f, 1174.7f, 1318.5f, 1568.f, 1760.f}) {
        ++n;
        std::printf("  %7.1f Hz:", f0);
        for (float fs : {48000.f, 96000.f}) {
            int ok = 0;
            double se = 0, worst = 0;
            for (int k = 0; k < R; ++k) {
                CoreCfg c;
                c.fs = fs;
                c.f0 = f0;
                c.grain = 0.3f;
                c.seed = 0x777u + 104729u * (uint32_t)k;
                playerForce(c);
                const CoreRes r = runCore(c);
                if (classify(r, c) != kHelmholtz) {
                    if (gVerbose)
                        std::printf("\n      [%.0f Hz @ %.0f: slips/period %.3f spread %.3f period/P %.4f]", f0, fs, r.slipsPerPeriod,
                                    r.ivSpread, r.meanIv * r.f1 / fs);
                    continue;
                }
                ++ok;
                const double e = cents(r.freq, r.f1);
                se += e * e;
                worst = std::max(worst, std::fabs(e));
            }
            const double rmsE = ok ? std::sqrt(se / ok) : 0.0;
            std::printf("   %2.0f kHz: Helmholtz %d/%d, pitch rms %5.2f ct, worst %6.2f ct", fs / 1000.f, ok, R, rmsE, worst);
            if (f) std::fprintf(f, "%.1f,%.0f,%.3f,%.3f,%.3f\n", f0, fs, (double)ok / R, rmsE, worst);
            if (fs < 50000.f) { ok48 += ok; rms48 += se; cnt48 += ok; worst48 = std::max(worst48, worst); }
            else { ok96 += ok; rms96 += se; cnt96 += ok; worst96 = std::max(worst96, worst); }
        }
        std::printf("\n");
    }
    if (f) std::fclose(f);
    rms48 = cnt48 ? std::sqrt(rms48 / cnt48) : 0.0;
    rms96 = cnt96 ? std::sqrt(rms96 / cnt96) : 0.0;
    std::printf("  -> 48 kHz: Helmholtz in %d / %d runs, pitch rms %.2f ct (worst %.1f);  96 kHz: %d / %d, rms %.2f ct (worst %.1f)\n",
                ok48, n * R, rms48, worst48, ok96, n * R, rms96, worst96);
    CHECK(ok96 >= (n * R * 75) / 100, "2x internal rate: Helmholtz in only %d / %d runs up to A6", ok96, n * R);
    CHECK(ok96 >= ok48 && rms96 <= rms48, "2x internal rate is not better than 1x (%d vs %d runs, %.2f vs %.2f ct)", ok96, ok48,
          rms96, rms48);
}

// ---------------------------------------------------------------------------
struct Boundary { double lo = -1, hi = -1; };
std::vector<Boundary> schelleng(const char* file, float thermal, bool print) {
    const int nb = gQuick ? 8 : 14, nf = gQuick ? 18 : 32;
    std::vector<float> betas, forces;
    for (int i = 0; i < nb; ++i) betas.push_back(0.02f * std::pow(0.3f / 0.02f, (float)i / (float)(nb - 1)));
    for (int i = 0; i < nf; ++i) forces.push_back(0.004f * std::pow(20.f / 0.004f, (float)i / (float)(nf - 1)));
    FILE* f = csv(file);
    if (f) std::fprintf(f, "beta,force,regime,slips_per_period,interval_spread,Y\n");
    std::vector<Boundary> out((size_t)nb);
    for (int ib = 0; ib < nb; ++ib) {
        if (print) std::printf("  beta %.3f: ", betas[(size_t)ib]);
        int bestLen = 0, curLen = 0, curStart = -1, bestStart = -1;
        for (int jf = 0; jf < nf; ++jf) {
            CoreCfg c;
            c.beta = betas[(size_t)ib];
            c.F = forces[(size_t)jf];
            c.vB = 0.15f;
            c.thermal = thermal;
            c.secs = 0.9f;
            c.from = 0.5f;
            const CoreRes r = runCore(c);
            const Regime g = classify(r, c);
            if (print) std::printf("%c", g == kHelmholtz ? 'H' : g == kMultiple ? 'm' : 'r');
            if (f) std::fprintf(f, "%.5f,%.5f,%d,%.4f,%.4f,%.5f\n", c.beta, c.F, (int)g, r.slipsPerPeriod, r.ivSpread, r.Y);
            if (g == kHelmholtz) {
                if (curLen == 0) curStart = jf;
                ++curLen;
                if (curLen > bestLen) { bestLen = curLen; bestStart = curStart; }
            } else {
                curLen = 0;
            }
        }
        if (bestLen > 0) {
            // boundaries at the geometric middle between the last non-Helmholtz and first Helmholtz grid points
            const float step = std::sqrt(forces[1] / forces[0]);
            out[(size_t)ib].lo = forces[(size_t)bestStart] / step;
            out[(size_t)ib].hi = forces[(size_t)(bestStart + bestLen - 1)] * step;
        }
        if (print) std::printf("   F_min %.3f N  F_max %.3f N\n", out[(size_t)ib].lo, out[(size_t)ib].hi);
    }
    if (f) std::fclose(f);
    return out;
}
/// Least-squares exponent of F = A beta^p over the betas in [0.03, 0.17] where the boundary exists.
double fitExponent(const std::vector<float>& betas, const std::vector<double>& F, double& A) {
    double sx = 0, sy = 0, sxx = 0, sxy = 0;
    int n = 0;
    for (size_t i = 0; i < F.size(); ++i) {
        if (F[i] <= 0 || betas[i] < 0.029f || betas[i] > 0.171f) continue;
        const double x = std::log(betas[i]), y = std::log(F[i]);
        sx += x; sy += y; sxx += x * x; sxy += x * y; ++n;
    }
    if (n < 3) { A = 0; return 0; }
    const double p = (n * sxy - sx * sy) / (n * sxx - sx * sx);
    A = std::exp((sy - p * sx) / n);
    return p;
}

/// Existence band: Helmholtz motion established with the bow at F0 (cold-start band centre), then the force swept slowly
/// (x40 over 3 s) down (dir -1) or up (+1). Returns the force where three consecutive periods leave +-3 % of the
/// period (-1: never lost within the sweep, -2: never established).
double existenceSweep(const CoreCfg& base, float F0, int dir) {
    ModalBowedString s;
    setupCore(s, base);
    const float fs = base.fs, P = fs / s.modeFrequency(0);
    unsigned seen = 0;
    int good = 0, bad = 0;
    const int N = (int)(3.6f * fs);
    Rng rng(base.seed);
    float lp = 0.f, hp = 0.f;
    const float aLp = 1.f - std::exp(-kTwoPi * 5000.f / fs), aHp = 1.f - std::exp(-kTwoPi * 300.f / fs);
    const int B = 16;
    float vb[B], fb[B], nz[B], br[B];
    for (int off = 0; off < N; off += B) {
        for (int j = 0; j < B; ++j) {
            const float t = (float)(off + j) / fs;
            vb[j] = base.vB * std::min(1.f, t / 0.05f);
            fb[j] = t < 0.5f ? F0 * std::min(1.f, t / 0.02f) : F0 * std::pow(40.f, (float)dir * (t - 0.5f) / 3.f);
            lp += aLp * (rng.bi() - lp);
            hp += aHp * (lp - hp);
            nz[j] = 0.08f * base.grain * 3.f * (lp - hp);
        }
        s.process(vb, fb, nz, br, nullptr, B);
        const unsigned cnt = s.slipCount();
        if (cnt == seen) continue;
        const unsigned fresh = std::min(cnt - seen, 7u);
        seen = cnt;
        const float t = (float)off / fs;
        for (int i = (int)fresh - 1; i >= 0; --i) {
            const bool ok = std::fabs(s.slipInterval(i) / P - 1.f) < 0.03f;
            if (t < 0.5f) { good = ok ? good + 1 : 0; continue; }
            if (good < 6) return -2.0;
            if (!ok) { if (++bad >= 3) return F0 * std::pow(40.0, (double)dir * (t - 0.5) / 3.0); }
            else bad = 0;
        }
    }
    return -1.0;
}

void testSchelleng() {
    std::printf("\n== Schelleng diagram (violin D string 293.7 Hz, v_B = 0.15 m/s, 96 kHz; H = Helmholtz, m = multiple slip /"
                " surface sound, r = raucous)\n");
    const int nb = gQuick ? 8 : 14;
    std::vector<float> betas;
    for (int i = 0; i < nb; ++i) betas.push_back(0.02f * std::pow(0.3f / 0.02f, (float)i / (float)(nb - 1)));
    FILE* f = csv("schelleng_fit.csv");
    if (f) std::fprintf(f, "thermal,which,exponent,prefactor,theory_exponent,schelleng_prefactor\n");
    for (float thermal : {0.f, 0.5f}) {
        std::printf(" thermal model %s (Thermique %.1f), force axis 0.004 .. 20 N (log)\n", thermal > 0 ? "on" : "off", thermal);
        const auto bnd = schelleng(thermal > 0 ? "schelleng_thermal.csv" : "schelleng.csv", thermal, true);
        std::vector<double> lo, hi;
        int with = 0, inRange = 0;
        for (size_t i = 0; i < bnd.size(); ++i) {
            lo.push_back(bnd[i].lo);
            hi.push_back(bnd[i].hi);
            if (betas[i] >= 0.029f && betas[i] <= 0.171f) { ++inRange; with += bnd[i].lo > 0 ? 1 : 0; }
        }
        double Alo, Ahi;
        const double plo = fitExponent(betas, lo, Alo), phi = fitExponent(betas, hi, Ahi);
        // Schelleng's estimates with the discrete string's own bow-point impedance Z_b = 1/(2Y), the dynamic
        // friction drop dmu and the bridge resistance R = 2 Z_b f0 / sigma_1 deduced from the fundamental's decay
        CoreCfg c;
        ModalBowedString s;
        setupCore(s, c);
        const double Zb = 1.0 / (2.0 * s.admittance()), dmu = s.frictionDesign().muS - s.frictionDesign().muD;
        const double R = 2.0 * Zb * s.modeFrequency(0) / s.modeDecay(0);
        const double AmaxT = 2.0 * Zb * c.vB / dmu, AminT = Zb * Zb * c.vB / (2.0 * R * dmu);
        std::printf("  Helmholtz band found at %d / %d bow positions in 0.03 <= beta <= 0.17 (fit range)\n", with, inRange);
        std::printf("  F_max ~ %.3f beta^%.2f   (Schelleng: %.3f beta^-1)\n", Ahi, phi, AmaxT);
        std::printf("  F_min ~ %.4f beta^%.2f   (Schelleng: %.5f beta^-2 with R = %.1f kg/s from the fundamental's decay)\n", Alo,
                    plo, AminT, R);
        if (f) {
            std::fprintf(f, "%.1f,max,%.4f,%.5f,-1,%.5f\n", thermal, phi, Ahi, AmaxT);
            std::fprintf(f, "%.1f,min,%.4f,%.6f,-2,%.6f\n", thermal, plo, Alo, AminT);
        }
        // the cold-start band closes towards the bridge (Schelleng's apex, here near beta = 0.045): required from
        // beta = 0.05 on
        int withMid = 0, inMid = 0;
        for (size_t i = 0; i < bnd.size(); ++i)
            if (betas[i] >= 0.05f && betas[i] <= 0.171f) { ++inMid; withMid += bnd[i].lo > 0 ? 1 : 0; }
        std::printf("  cold-start band at %d / %d bow positions in 0.05 <= beta <= 0.17\n", withMid, inMid);
        if (thermal > 0) CHECK(withMid == inMid, "Helmholtz band missing at %d bow positions in 0.05 .. 0.17", inMid - withMid);
        if (thermal > 0) {
            // once established, how far can the force move? (existence band, both directions from the cold-band centre)
            std::printf("  existence band (Helmholtz established at the cold-start centre, force swept x40 over 3 s):\n");
            FILE* g = csv("schelleng_existence.csv");
            if (g) std::fprintf(g, "beta,cold_min,cold_max,exist_min,exist_max,points\n");
            int wide = 0, tested = 0;
            for (size_t i = 0; i < bnd.size(); ++i) {
                if (bnd[i].lo <= 0 || betas[i] < 0.029f || betas[i] > 0.21f) continue;
                for (int pts : {1, 3}) {
                    if (pts == 3 && (gQuick || std::fabs(betas[i] - 0.087f) > 0.02f)) continue;
                    CoreCfg ce;
                    ce.beta = betas[i];
                    ce.thermal = thermal;
                    ce.points = pts;
                    // start inside the cold-start band (a start that fails is retried higher / lower in the band)
                    const float cands[3] = {(float)std::sqrt(bnd[i].lo * bnd[i].hi), (float)(bnd[i].hi / 1.25),
                                            (float)(bnd[i].lo * 1.25)};
                    double lo = -2.0, hi = -2.0;
                    float F0 = cands[0];
                    for (float c0 : cands) {
                        F0 = c0;
                        lo = existenceSweep(ce, F0, -1);
                        hi = existenceSweep(ce, F0, 1);
                        if (lo > -2.0 && hi > -2.0) break;
                    }
                    // -1 (never lost within the x40 sweep) is reported as the end of the sweep
                    const double loR = lo == -1.0 ? F0 / 40.0 : lo, hiR = hi == -1.0 ? F0 * 40.0 : hi;
                    const double ratio = (lo > -2.0 && hi > -2.0) ? hiR / loR : 0.0;
                    std::printf("   beta %.3f (%d point%s): cold start %.3f .. %.3f N (x%.1f), existence %s%.3f .. %.3f N (x%.0f)\n",
                                betas[i], pts, pts > 1 ? "s" : "", bnd[i].lo, bnd[i].hi, bnd[i].hi / bnd[i].lo,
                                lo == -1.0 ? "< " : "", loR, hiR, ratio);
                    if (g) std::fprintf(g, "%.5f,%.5f,%.5f,%.5f,%.5f,%d\n", betas[i], bnd[i].lo, bnd[i].hi, loR, hiR, pts);
                    if (pts == 1 && betas[i] >= 0.05f && betas[i] <= 0.17f && ratio > 0.0) { ++tested; wide += ratio >= 10.0 ? 1 : 0; }
                }
            }
            if (g) std::fclose(g);
            std::printf("  -> existence band >= x10 at %d / %d bow positions in 0.05 <= beta <= 0.17\n", wide, tested);
            CHECK(tested >= 3 && wide >= tested - 1, "existence band narrower than x10 at %d / %d positions", tested - wide, tested);
        }
        CHECK(phi < -0.7 && phi > -2.3, "F_max exponent %.2f implausible", phi);
        CHECK(plo < -0.9 && plo > -2.8, "F_min exponent %.2f implausible", plo);
    }
    if (f) std::fclose(f);
}

// ---------------------------------------------------------------------------
void testGuettler() {
    std::printf("\n== Guettler diagram (violin D string, beta = 0.0866, bow starts at rest with constant acceleration and force)\n");
    const int na = gQuick ? 8 : 16, nf = gQuick ? 8 : 16;
    FILE* f = csv("guettler.csv");
    if (f) std::fprintf(f, "accel,force,periods_to_helmholtz,first_slip_ms,thermal\n");
    for (float thermal : {0.f, 0.5f}) {
        std::printf(" thermal %s: rows = force 0.05 .. 3 N (log), columns = acceleration 0.3 .. 30 m/s^2 (log);"
                    " digit = periods before Helmholtz (0-9, + > 9, . never within 0.3 s)\n", thermal > 0 ? "on" : "off");
        int perfect = 0, quick = 0, total = 0;
        for (int jf = nf - 1; jf >= 0; --jf) {
            const float F = 0.05f * std::pow(60.f, (float)jf / (float)(nf - 1));
            std::printf("  F %6.3f N  ", F);
            for (int ia = 0; ia < na; ++ia) {
                const float a = 0.3f * std::pow(100.f, (float)ia / (float)(na - 1));
                CoreCfg c;
                c.accel = a;
                c.vB = 3.f;  // no speed cap within the observed transient (Guettler: constant acceleration)
                c.F = F;
                c.thermal = thermal;
                c.secs = 0.3f;
                c.from = 0.2f;
                const CoreRes r = runCore(c);
                // Helmholtz established: 6 consecutive slip intervals within +-5 % of the period
                const double P = c.fs / r.f1;
                int run = 0;
                double periods = -1;
                double elapsed = 0;
                for (size_t i = 0; i < r.allIv.size(); ++i) {
                    const bool ok = std::fabs(r.allIv[i] / P - 1.0) < 0.05;
                    run = ok ? run + 1 : 0;
                    elapsed += r.allIv[i];
                    if (run >= 6) {
                        double before = elapsed;
                        for (size_t k = i + 1 - 6; k <= i; ++k) before -= r.allIv[k];
                        periods = before / P;
                        break;
                    }
                }
                char ch = '.';
                if (periods >= 0) ch = periods < 9.5 ? (char)('0' + (int)std::lround(periods)) : '+';
                std::printf("%c", ch);
                if (periods >= 0 && periods < 2.5) ++perfect;
                if (periods >= 0 && periods < 10.5) ++quick;
                ++total;
                if (f) std::fprintf(f, "%.4f,%.4f,%.3f,%.3f,%.1f\n", a, F, periods, r.firstSlip * 1000.0, thermal);
            }
            std::printf("\n");
        }
        std::printf("  Helmholtz within 2 periods ('perfect'): %d / %d grid points, within 10 periods: %d\n", perfect, total, quick);
        CHECK(quick >= 2, "no attack reaches Helmholtz motion within 10 periods");
    }
    if (f) std::fclose(f);
}

// ---------------------------------------------------------------------------
void testFlattening() {
    std::printf("\n== Pitch flattening vs bow force (Helmholtz periods only; cents vs the first partial and vs the lightest"
                " Helmholtz stroke)\n");
    FILE* f = csv("flattening.csv");
    if (f) std::fprintf(f, "f0,thermal,force,phi,regime,cents_vs_partial,cents_vs_light\n");
    for (float f0 : {196.f, 293.66f, 440.f}) {
        for (float thermal : {0.f, 0.5f}) {
            CoreCfg c0;
            c0.f0 = f0;
            c0.thermal = thermal;
            // coarse scan for the Helmholtz band, then a fine scan across it
            float lo = 0, hi = 0;
            for (int i = 0; i < 24; ++i) {
                const float phi = 0.01f * std::pow(100.f, (float)i / 23.f);
                CoreCfg c = c0;
                c.F = forceFromPhi(c, phi);
                if (classify(runCore(c), c) == kHelmholtz) { if (lo == 0) lo = phi; hi = phi; }
            }
            std::printf("  %5.0f Hz thermal %s:", f0, thermal > 0 ? "on " : "off");
            if (lo == 0) { std::printf(" no Helmholtz band\n"); CHECK(false, "no Helmholtz band at %.0f Hz", f0); continue; }
            double ref = 0, maxFlat = 0, base = 0;
            const int n = gQuick ? 8 : 16;
            for (int i = 0; i < n; ++i) {
                const float phi = lo / 1.2f * std::pow(hi * 1.4f / (lo / 1.2f), (float)i / (float)(n - 1));
                CoreCfg c = c0;
                c.F = forceFromPhi(c, phi);
                const CoreRes r = runCore(c);
                const Regime g = classify(r, c);
                double cp = 0, cl = 0;
                if (g == kHelmholtz) {
                    cp = cents(r.freq, r.f1);
                    if (ref == 0) { ref = r.freq; base = cp; }
                    cl = cents(r.freq, ref);
                    maxFlat = std::min(maxFlat, cl);
                    std::printf(" %.2fN:%+.1f", c.F, cl);
                }
                if (f) std::fprintf(f, "%.2f,%.1f,%.5f,%.5f,%d,%.3f,%.3f\n", f0, thermal, c.F, phi, (int)g, cp, cl);
            }
            std::printf("\n     -> lightest Helmholtz stroke %+.1f ct vs the first partial; flattening across the band: %.1f ct\n",
                        base, maxFlat);
            CHECK(maxFlat > -60.0, "flattening %.1f ct out of the plausible range", maxFlat);
        }
    }
    if (f) std::fclose(f);
}

// ---------------------------------------------------------------------------
void testThermalLoop() {
    std::printf("\n== Thermal rosin model: friction / velocity hysteresis during Helmholtz motion (violin D)\n");
    for (float thermal : {0.f, 0.5f, 1.f}) {
        CoreCfg c;
        c.thermal = thermal;
        playerForce(c);
        std::vector<float> vr, mu, th;
        const CoreRes r = runCore(c, nullptr, &vr, &mu, &th);
        // during slip: compare mu at the same |v_rel| on the accelerating and decelerating halves of the slip
        const size_t a = (size_t)(0.7 * c.fs), b = (size_t)(0.95 * c.fs);
        double tmin = 1e9, tmax = 0, dmuSum = 0;
        int dmuN = 0;
        for (size_t i = a + 1; i + 1 < b; ++i) {
            tmin = std::min(tmin, (double)th[i]);
            tmax = std::max(tmax, (double)th[i]);
            const float s = std::fabs(vr[i]);
            if (s > 0.3f) {
                // accelerating: |v| rising
                const bool acc = std::fabs(vr[i + 1]) > s;
                // find the matching speed on the other side of the slip (search within one slip)
                for (size_t k = i + 1; k < std::min(b, i + (size_t)(0.3 * c.fs / c.f0)); ++k) {
                    if (std::fabs(vr[k]) < 0.05f) break;
                    if (((std::fabs(vr[k + 1]) > std::fabs(vr[k])) != acc) && std::fabs(std::fabs(vr[k]) - s) < 0.01f) {
                        dmuSum += acc ? (double)(std::fabs(mu[i]) - std::fabs(mu[k])) : (double)(std::fabs(mu[k]) - std::fabs(mu[i]));
                        ++dmuN;
                        break;
                    }
                }
            }
        }
        const double loop = dmuN > 0 ? dmuSum / dmuN : 0.0;
        {
            FILE* g = csv(thermal == 0.f ? "thermal_loop_0.csv" : thermal < 0.9f ? "thermal_loop_05.csv" : "thermal_loop_1.csv");
            if (g) {
                std::fprintf(g, "relative_velocity,mu_eff,temperature\n");
                const size_t n = (size_t)(2.0 * c.fs / c.f0);
                for (size_t i = (size_t)(0.9 * c.fs); i < (size_t)(0.9 * c.fs) + n; ++i)
                    std::fprintf(g, "%.5f,%.5f,%.5f\n", vr[i], std::fabs(mu[i]), th[i]);
                std::fclose(g);
            }
        }
        std::printf("  Thermique %.1f: contact temperature %.3f .. %.3f, mu(accelerating) - mu(decelerating) = %+.4f, %s\n",
                    thermal, tmin, tmax, loop, kRegimeName[classify(r, c)]);
        if (thermal > 0.9f) CHECK(loop > 0.005, "no thermal hysteresis (%.4f)", loop);
        if (thermal == 0.f) CHECK(std::fabs(loop) < 0.01, "hysteresis without the thermal model (%.4f)", loop);
    }
}

// ===========================================================================
// Engine-level tests
// ===========================================================================
const char* kModelIds[] = {"violon", "alto", "violoncelle", "contrebasse", "corde_nue"};
const int kModelNote[] = {69, 62, 50, 38, 57};

void testTuning() {
    std::printf("\n== Tuning (sustained note, vibrato off, measured on the 48 kHz output; the slow intonation loop is on)\n");
    const int step = gQuick ? 6 : 3;
    for (int m = 0; m < 5; ++m) {
        // from the lowest open string (bare string: two octaves) over three octaves
        const int lo = m == FR::kBare ? kModelNote[m] - 14
                                      : (int)std::lround(69.0 + 12.0 * std::log2(friction::modelSpec(m).str[0].f / 440.0));
        const int hi = lo + 36;
        double worst = 0, worstRaw = 0;
        for (int note = lo; note <= hi; note += step) {
            Rig rig(1);
            rig.P[FR::kModel] = (float)m;
            rig.P[FR::kVibrato] = 0.f;
            rig.note(0.02, 2.0, (float)note, 0.8f);
            std::vector<float> L, R;
            rig.render(1.9, L, R);
            const auto x = mono(L, R);
            const double f0 = 440.0 * std::pow(2.0, (note - 69) / 12.0);
            const double e = cents(estimateFreq(x, 43200, 43200, f0, 48000.0), f0);
            worst = std::max(worst, std::fabs(e));
            worstRaw = std::max(worstRaw, (double)std::fabs(rig.eng.intonationCents(0)));
        }
        std::printf("  %-12s notes %d..%d: max |error| %.2f ct (largest finger correction %.1f ct)\n", kModelIds[m], lo, hi,
                    worst, worstRaw);
        CHECK(worst < 3.0, "%s tuning error %.2f ct", kModelIds[m], worst);
    }
}

void testLevels() {
    std::printf("\n== Levels (velocity 0.8 single note peak, 4-note chord peak)\n");
    for (int m = 0; m < 5; ++m) {
        float lo = 1e9f, hi = -1e9f;
        for (int d = -7; d <= 19; d += 13) {
            Rig rig(1);
            rig.P[FR::kModel] = (float)m;
            rig.note(0.02, 1.6, (float)(kModelNote[m] + d), 0.8f);
            std::vector<float> L, R;
            rig.render(2.0, L, R);
            const float pk = (float)db(peakOf(L, R));
            lo = std::min(lo, pk);
            hi = std::max(hi, pk);
        }
        Rig rig(1);
        rig.P[FR::kModel] = (float)m;
        for (int k : {0, 7, 12, 16}) rig.note(0.02, 1.6, (float)(kModelNote[m] - 5 + k), 0.8f);
        std::vector<float> L, R;
        rig.render(2.0, L, R);
        const float chord = (float)db(peakOf(L, R));
        // magnetic pickup instead of the body
        Rig rp(1);
        rp.P[FR::kModel] = (float)m;
        rp.P[FR::kPickup] = 1.f;
        rp.note(0.02, 1.6, (float)kModelNote[m], 0.8f);
        rp.render(2.0, L, R);
        const float pick = (float)db(peakOf(L, R));
        std::printf("  %-12s single %6.1f .. %6.1f dBFS   chord %6.1f dBFS   pickup %6.1f dBFS\n", kModelIds[m], lo, hi, chord, pick);
        CHECK(lo > -15.5f && hi < -8.5f, "%s single-note level out of -12 +- 3 dB", kModelIds[m]);
        CHECK(chord < -2.8f, "%s chord too loud", kModelIds[m]);
        CHECK(pick > -20.f && pick < -6.f, "%s pickup level %.1f", kModelIds[m], pick);
    }
}

void testRegimes() {
    std::printf("\n== Playable band in the instrument (Force 0 .. 1 by 0.05: H Helmholtz, m multiple slip, r raucous)\n");
    const int notes[5][3] = {{55, 69, 88}, {48, 62, 81}, {36, 50, 69}, {33, 43, 57}, {45, 57, 76}};
    for (int m = 0; m < 5; ++m) {
        for (int k = 0; k < 3; ++k) {
            const int note = notes[m][k];
            const double f0 = 440.0 * std::pow(2.0, (note - 69) / 12.0);
            std::printf("  %-12s %3d: ", kModelIds[m], note);
            int H = 0;
            bool mid = false;
            for (int i = 0; i <= 20; i += gQuick ? 2 : 1) {
                Rig rig(1);
                rig.P[FR::kModel] = (float)m;
                rig.P[FR::kVibrato] = 0.f;
                rig.P[FR::kForce] = 0.05f * (float)i;
                rig.on(0.02, (float)note, 0.8f);
                std::vector<float> L, R;
                rig.render(1.0, L, R);
                const unsigned s0 = rig.eng.voiceString(0).slipCount();
                rig.render(0.5, L, R);
                const double sp = (rig.eng.voiceString(0).slipCount() - s0) /
                                  (0.5 * f0 * std::pow(2.0, rig.eng.intonationCents(0) / 1200.0));
                const bool ok = std::fabs(sp - 1.0) < 0.03 && std::fabs(rig.eng.intonationCents(0)) < 30.f;
                std::printf("%c", ok ? 'H' : (sp > 1.03 ? 'm' : 'r'));
                H += ok;
                if (ok && i >= 9 && i <= 11) mid = true;
            }
            std::printf("\n");
            CHECK(H > 0, "%s %d: no Helmholtz band", kModelIds[m], note);
            if (!(m == 3 && note < 40)) CHECK(mid, "%s %d: Force 0.45..0.55 not in the Helmholtz band", kModelIds[m], note);
        }
    }
}

void testAttack() {
    std::printf("\n== Attack (time to stable periodicity, violin A4, vibrato off)\n");
    for (float att : {5.f, 30.f, 80.f, 300.f}) {
        std::printf("  attack %4.0f ms:", att);
        for (float vel : {0.3f, 0.6f, 0.8f, 1.0f}) {
            Rig rig(1);
            rig.P[FR::kVibrato] = 0.f;
            rig.P[FR::kAttack] = att;
            rig.on(0.1, 69.f, vel);
            std::vector<float> L, R;
            rig.render(1.2, L, R);
            const double t = periodicOnset(mono(L, R), 48000.0, 0.1, 440.0);
            std::printf("  vel %.1f %6.1f ms", vel, t * 1000.0);
            CHECK(t >= 0.0 && t < 0.45 + att * 0.001, "attack never settles (att %.0f vel %.1f)", att, vel);
        }
        std::printf("\n");
    }
}

// ---------------------------------------------------------------------------
void renders() {
    std::printf("\n== Renders (48 kHz)\n");
    std::vector<float> L, R;
    {   // slow intimate violin melody, mono legato, glides, vibrato; crescendo / decrescendo through the phrase
        Rig rig(1);
        rig.P[FR::kMode] = 1.f;
        rig.P[FR::kVibrato] = 0.5f;
        rig.P[FR::kGlide] = 140.f;
        rig.P[FR::kAttack] = 220.f;
        rig.P[FR::kRelease] = 600.f;
        const float mel[][4] = {{69, 0.3f, 1.7f, 0.45f}, {74, 1.9f, 1.3f, 0.55f}, {77, 3.1f, 0.9f, 0.62f},
                                {76, 3.9f, 0.7f, 0.66f}, {74, 4.5f, 1.6f, 0.7f}, {73, 6.3f, 0.8f, 0.62f},
                                {74, 7.0f, 0.6f, 0.58f}, {76, 7.5f, 2.0f, 0.7f}, {81, 9.6f, 1.6f, 0.85f},
                                {79, 11.1f, 0.6f, 0.7f}, {77, 11.6f, 0.6f, 0.6f}, {76, 12.1f, 0.7f, 0.5f},
                                {74, 12.9f, 3.2f, 0.4f}};
        for (auto& n : mel) rig.note(n[1], n[2] + 0.06, n[0], n[3]);
        rig.render(17.5, L, R);
        save("friction_melodie_violon.wav", L, R);
    }
    {   // cello long notes, crescendo by velocity
        Rig rig(1);
        rig.P[FR::kModel] = FR::kCello;
        rig.P[FR::kAttack] = 300.f;
        rig.P[FR::kRelease] = 500.f;
        rig.P[FR::kVibrato] = 0.5f;
        const float notes[] = {43, 50, 55, 57, 59, 62};
        for (int i = 0; i < 6; ++i) rig.note(0.2 + 2.6 * i, 2.4, notes[i], 0.2f + 0.16f * (float)i);
        rig.render(17.0, L, R);
        save("friction_violoncelle_crescendo.wav", L, R);
    }
    {   // Schelleng in sound: force sweep (multiple slip -> Helmholtz -> raucous) on one stroke
        Rig rig(1);
        rig.P[FR::kVibrato] = 0.f;
        rig.automation = [](double t, std::vector<float>& P) { P[FR::kForce] = (float)std::min(1.0, std::max(0.0, (t - 0.5) / 11.0)); };
        rig.note(0.2, 11.6, 62.f, 0.75f);
        rig.render(13.0, L, R);
        save("friction_balayage_force.wav", L, R);
    }
    {   // position sweep ponticello -> tasto (the modal state is unaffected by moving the bow)
        Rig rig(1);
        rig.P[FR::kVibrato] = 0.3f;
        rig.automation = [](double t, std::vector<float>& P) { P[FR::kPosition] = (float)std::min(1.0, std::max(0.0, (t - 0.5) / 9.0)); };
        rig.note(0.2, 9.8, 67.f, 0.75f);
        rig.render(11.0, L, R);
        save("friction_balayage_position.wav", L, R);
    }
    {   // thermal model off / mid / full, same phrase
        Rig rig(1);
        const float th[3] = {0.f, 0.5f, 1.f};
        for (int k = 0; k < 3; ++k) {
            const double t0 = 0.2 + 3.4 * k;
            rig.param(t0 - 0.1, FR::kThermal, th[k]);
            rig.note(t0, 1.4, 64.f, 0.75f);
            rig.note(t0 + 1.5, 1.6, 71.f, 0.85f);
        }
        rig.render(10.8, L, R);
        save("friction_thermique.wav", L, R);
    }
    {   // rosin noise (Grain) and Colophane
        Rig rig(1);
        const float gr[3] = {0.f, 0.5f, 1.f}, co[3] = {0.5f, 0.2f, 0.9f};
        for (int k = 0; k < 3; ++k) {
            const double t0 = 0.2 + 3.0 * k;
            rig.param(t0 - 0.1, FR::kGrain, gr[k]);
            rig.param(t0 - 0.1, FR::kRosin, co[k]);
            rig.note(t0, 2.6, 60.f, 0.7f);
        }
        rig.render(9.5, L, R);
        save("friction_grain_colophane.wav", L, R);
    }
    {   // string materials and stiffness
        Rig rig(1);
        for (int k = 0; k < 4; ++k) {
            const double t0 = 0.2 + 2.6 * k;
            rig.param(t0 - 0.1, FR::kMaterial, (float)std::min(k, 2));
            rig.param(t0 - 0.1, FR::kStiffness, k == 3 ? 0.95f : 0.3f);
            rig.note(t0, 1.0, 62.f, 0.75f);
            rig.note(t0 + 1.1, 1.2, 69.f, 0.75f);
        }
        rig.render(11.0, L, R);
        save("friction_materiaux.wav", L, R);
    }
    {   // bare string, low register, magnetic pickup at the end
        Rig rig(1);
        rig.P[FR::kModel] = FR::kBare;
        rig.P[FR::kAttack] = 200.f;
        rig.P[FR::kRelease] = 1200.f;
        rig.note(0.2, 2.2, 45.f, 0.7f);
        rig.note(2.6, 2.2, 52.f, 0.75f);
        rig.param(4.9, FR::kPickup, 1.f);
        rig.note(5.0, 2.4, 57.f, 0.8f);
        rig.render(9.0, L, R);
        save("friction_corde_nue.wav", L, R);
    }
    {   // double bass line
        Rig rig(1);
        rig.P[FR::kModel] = FR::kBass;
        rig.P[FR::kAttack] = 150.f;
        const float bl[] = {33, 38, 40, 36, 31, 33};
        for (int i = 0; i < 6; ++i) rig.note(0.2 + 1.5 * i, 1.35, bl[i], 0.7f);
        rig.render(10.0, L, R);
        save("friction_contrebasse.wav", L, R);
    }
    {   // detache: repeated notes -> bow changes on the ringing string
        Rig rig(1);
        rig.P[FR::kAttack] = 40.f;
        rig.P[FR::kRelease] = 60.f;
        const float seq[] = {69, 69, 69, 69, 71, 71, 72, 72, 74, 74, 74, 74, 72, 71, 69, 69};
        for (int i = 0; i < 16; ++i) rig.note(0.2 + 0.3 * i, 0.29, seq[i], 0.6f + 0.15f * (float)((i + 1) % 2));
        rig.render(6.0, L, R);
        save("friction_detache.wav", L, R);
        auto m = mono(L, R);
        const double ci = clickIndexDb(m);
        // detector self-check: an audible single-sample click (-20 dBFS) inside a sustained note must be caught (the
        // bowed string's own corner pulses keep more energy above 15 kHz than Archet's: -30 dBFS can be masked)
        m[(size_t)(1.35 * 48000)] += 0.1f;
        const double ciInj = clickIndexDb(m);
        std::printf("    HF-burst index (bow changes): %.1f dB  (with an injected -20 dBFS click: %.1f dB)\n", ci, ciInj);
        CHECK(ci < 20.0, "detache click index %.1f dB", ci);
        CHECK(ciInj > ci + 3.0, "click detector not sensitive (%.1f dB)", ciInj);
    }
    {   // chords (poly), viola
        Rig rig(1);
        rig.P[FR::kModel] = FR::kViola;
        rig.P[FR::kAttack] = 250.f;
        rig.P[FR::kRelease] = 700.f;
        const float ch[4][4] = {{48, 55, 62, 67}, {46, 53, 62, 65}, {44, 51, 60, 67}, {43, 50, 59, 67}};
        for (int c = 0; c < 4; ++c)
            for (int k = 0; k < 4; ++k) rig.note(0.2 + 2.8 * c, 2.5, ch[c][k], 0.6f + 0.08f * (float)c);
        rig.render(12.5, L, R);
        save("friction_accords_alto.wav", L, R);
        CHECK(db(peakOf(L, R)) < -2.5, "chords too loud");
    }
    {   // voice stealing: 2 voices, fast arpeggio
        Rig rig(1);
        rig.P[FR::kVoices] = 2.f;
        rig.P[FR::kAttack] = 30.f;
        const float seq[] = {55, 62, 67, 71, 74, 79, 83, 86};
        for (int i = 0; i < 16; ++i) rig.note(0.2 + 0.18 * i, 0.5, seq[i % 8], 0.7f);
        rig.render(4.5, L, R);
        save("friction_vol_de_voix.wav", L, R);
        // the steals start with the third note (0.56 s); the first attack from silence is reported separately
        const double ci = clickIndexDb(mono(L, R), 0.4), ciFirst = clickIndexDb(mono(L, R));
        std::printf("    HF-burst index (stealing, after 0.4 s): %.1f dB   (whole file incl. the first attack: %.1f dB)\n", ci,
                    ciFirst);
        CHECK(ci < 20.0, "stealing click index %.1f dB", ci);
    }
    {   // legato with and without glissando (sympathetic strings off: their quiet halo between the notes would make
        // the click detector compare the attacks with near-silence)
        Rig rig(1);
        rig.P[FR::kMode] = 1.f;
        rig.P[FR::kSympathy] = 0.f;
        rig.P[FR::kGlide] = 0.f;
        const float seq[] = {67, 69, 71, 72, 74, 72, 71, 69};
        for (int i = 0; i < 8; ++i) rig.note(0.2 + 0.25 * i, 0.3, seq[i], 0.7f);
        rig.param(2.4, FR::kGlide, 600.f);
        rig.note(2.6, 1.2, 67.f, 0.7f);
        rig.note(3.7, 1.2, 79.f, 0.7f);
        rig.note(4.8, 1.5, 74.f, 0.7f);
        rig.render(7.5, L, R);
        save("friction_legato_glissando.wav", L, R);
        const double ci = clickIndexDb(mono(L, R));
        std::printf("    HF-burst index (legato / glissando): %.1f dB\n", ci);
        CHECK(ci < 20.0, "legato click index %.1f dB", ci);
    }
    {   // extremes: every continuous parameter swept between its limits on a held chord
        Rig rig(1);
        rig.automation = [](double t, std::vector<float>& P) {
            const float u = (float)(0.5 + 0.5 * std::sin(t * 1.3));
            const float w = (float)(0.5 + 0.5 * std::sin(t * 0.7 + 1.0));
            P[FR::kForce] = u; P[FR::kSpeed] = w; P[FR::kPosition] = 1.f - u; P[FR::kWidth] = w;
            P[FR::kThermal] = u; P[FR::kGrain] = w; P[FR::kStiffness] = u; P[FR::kDamping] = w; P[FR::kHfDamping] = u;
            P[FR::kBody] = w; P[FR::kPickup] = 1.f - w; P[FR::kRosin] = u;
        };
        for (int k : {48, 55, 64, 72}) rig.note(0.2, 9.0, (float)k, 0.9f);
        rig.render(10.5, L, R);
        save("friction_extremes.wav", L, R);
    }
    // ---- M2: harmonics, slides, wolf, sympathetic halo, per-note expression, live bowing gesture
    {   // natural harmonics among stopped notes (Flageolet changed between notes)
        Rig rig(1);
        rig.P[FR::kMode] = 1.f;
        rig.P[FR::kAttack] = 160.f;
        rig.P[FR::kRelease] = 700.f;
        rig.P[FR::kVibrato] = 0.45f;
        const float seq[][4] = {{69, 0.2f, 1.2f, 0}, {74, 1.5f, 1.2f, 0}, {74, 2.9f, 1.6f, 1}, {79, 4.7f, 1.4f, 1},
                                {81, 6.3f, 1.6f, 1}, {88.02f, 8.1f, 1.8f, 2}, {93, 10.1f, 2.2f, 3}, {81, 12.6f, 2.4f, 0}};
        for (auto& n : seq) {
            rig.param(n[1] - 0.05, FR::kHarmonic, n[3]);
            rig.note(n[1], n[2], n[0], 0.7f);
        }
        rig.render(16.0, L, R);
        save("friction_flageolets.wav", L, R);
    }
    {   // slides: cello glissandi (mono legato, Glissando 600 ms) and per-note bends
        Rig rig(1);
        rig.P[FR::kModel] = FR::kCello;
        rig.P[FR::kMode] = 1.f;
        rig.P[FR::kGlide] = 600.f;
        rig.P[FR::kAttack] = 250.f;
        rig.P[FR::kRelease] = 600.f;
        rig.P[FR::kVibrato] = 0.45f;
        const float seq[][3] = {{50, 0.2f, 1.6f}, {57, 1.8f, 1.6f}, {62, 3.4f, 1.3f}, {55, 4.7f, 1.6f}, {67, 6.3f, 1.5f}};
        for (auto& n : seq) rig.note(n[1], n[2] + 0.02f, n[0], 0.7f);
        rig.note(8.2, 3.2, 57.f, 0.75f);
        rig.hook = [](double t, FR& e) {  // the last note bends up a minor third and back, slowly
            if (t > 8.2) {
                const double u = std::min(1.0, std::max(0.0, (t - 8.9) / 2.2));
                e.noteExpression(57.f, 0.65f, 0.5f, (float)(3.0 * std::sin(kPiD * u)));
            }
        };
        rig.render(12.5, L, R);
        save("friction_glissandi.wav", L, R);
    }
    {   // wolf: a slow glide through the cello's B1+ body resonance, Corps 1 (wolf) then Corps 0.6 (no wolf)
        Rig rig(1);
        rig.P[FR::kModel] = FR::kCello;
        rig.P[FR::kMode] = 1.f;
        rig.P[FR::kVibrato] = 0.f;
        rig.P[FR::kGlide] = 2500.f;
        rig.P[FR::kSympathy] = 0.f;
        rig.P[FR::kBody] = 1.f;
        rig.note(0.2, 1.4, 55.f, 0.75f);
        rig.note(1.6, 3.6, 58.f, 0.75f);
        rig.param(5.6, FR::kBody, 0.6f);
        rig.note(5.8, 1.4, 55.f, 0.75f);
        rig.note(7.2, 3.6, 58.f, 0.75f);
        rig.render(11.5, L, R);
        save("friction_loup.wav", L, R);
    }
    {   // sympathetic halo: short notes with rests, the sympathetic strings follow the harmony
        Rig rig(1);
        rig.P[FR::kSympathy] = 0.7f;
        rig.P[FR::kHalo] = 0.8f;
        rig.P[FR::kRelease] = 120.f;
        rig.P[FR::kAttack] = 60.f;
        const int dmaj[3] = {2, 6, 9}, gmaj[3] = {7, 11, 2}, amaj[3] = {9, 1, 4}, scale[7] = {2, 4, 6, 7, 9, 11, 1};
        int last = -1;
        rig.hook = [&](double t, FR& e) {
            const int k = t < 4.0 ? 0 : (t < 8.0 ? 1 : 2);
            if (k != last) {
                e.setHarmony(k == 0 ? dmaj : (k == 1 ? gmaj : amaj), 3, scale, 7);
                last = k;
            }
        };
        const float seq[][3] = {{74, 0.2f, 0.5f}, {78, 1.2f, 0.4f}, {81, 2.1f, 0.9f}, {79, 4.1f, 0.5f}, {83, 5.0f, 0.4f},
                                {74, 5.9f, 1.0f}, {76, 8.1f, 0.4f}, {81, 8.9f, 0.4f}, {85, 9.7f, 1.2f}};
        for (auto& n : seq) rig.note(n[1], n[2], n[0], 0.75f);
        rig.render(14.0, L, R);
        save("friction_halo_sympathique.wav", L, R);
    }
    {   // MPE-like pressure swells: a three-note viola chord, each note swelling on its own, timbre drifting
        Rig rig(1);
        rig.P[FR::kModel] = FR::kViola;
        rig.P[FR::kAttack] = 200.f;
        rig.P[FR::kRelease] = 800.f;
        const float ch[3] = {50.f, 57.f, 65.f};
        for (float n : ch) rig.note(0.2, 11.0, n, 0.6f);
        rig.hook = [&](double t, FR& e) {
            for (int k = 0; k < 3; ++k) {
                const double ph = t * (0.45 + 0.12 * k) + 1.7 * k;
                const float p = (float)(0.25 + 0.7 * std::pow(0.5 + 0.5 * std::sin(ph), 2.0));
                const float tb = (float)(0.5 + 0.4 * std::sin(t * 0.3 + k));
                e.noteExpression(ch[k], p, tb, 0.f);
            }
        };
        rig.render(13.0, L, R);
        save("friction_mpe_pression.wav", L, R);
    }
    {   // live bowing gesture on a held chord: long slow strokes, then short fast strokes, pressure and contact point
        // moving; the hand lets go at 10 s and the player's own stroke takes over again
        Rig rig(1);
        rig.P[FR::kModel] = FR::kCello;
        rig.P[FR::kVibrato] = 0.35f;
        rig.on(0.1, 43.f, 0.6f);
        rig.on(0.1, 50.f, 0.6f);
        rig.on(0.1, 59.f, 0.6f);
        rig.off(12.0, 43.f); rig.off(12.0, 50.f); rig.off(12.0, 59.f);
        rig.hook = [](double t, FR& e) {
            Instrument::LiveGesture g;
            g.active = t > 0.3 && t < 10.0;
            double sp;
            if (t < 5.3) sp = std::pow(std::fabs(std::sin(kPiD * (t - 0.3) / 2.5)), 0.7) * 0.6;  // 2.5 s strokes
            else sp = std::fabs(std::sin(kPiD * (t - 5.3) * 2.0)) * (0.5 + 0.4 * std::sin(t));    // 0.5 s strokes
            g.speed = (float)sp;
            g.pressure = (float)(0.5 + 0.15 * std::sin(t * 0.8));
            g.position = (float)(0.5 + 0.25 * std::sin(t * 0.37 + 0.5));
            e.setLiveGesture(g);
        };
        rig.render(14.0, L, R);
        save("friction_geste_archet.wav", L, R);
        const double ci = clickIndexDb(mono(L, R));
        std::printf("    HF-burst index (gesture): %.1f dB\n", ci);
        CHECK(ci < 20.0, "gesture render click index %.1f dB", ci);
    }
    {   // tessitura: violin chromatic-ish over the range
        Rig rig(1);
        rig.P[FR::kAttack] = 60.f;
        for (int i = 0; i < 16; ++i) rig.note(0.2 + 0.5 * i, 0.7, (float)(55 + 3 * i), 0.7f);
        rig.render(9.5, L, R);
        save("friction_tessiture_violon.wav", L, R);
    }
}

// ---------------------------------------------------------------------------
// A/B: the same phrases on Archet (BowedString) and Friction, levels matched in RMS.
struct Phrase {
    const char* name;
    int archetModel, frictionModel;
    bool mono;
    float vibrato, attack, release, glide;
    std::vector<std::array<float, 4>> notes;  // note, start, duration, velocity
    double secs;
    std::function<float(double)> speed;       // optional Vitesse automation (both engines), nullptr = default
};

void abRenders() {
    std::printf("\n== A/B renders: Archet vs Friction (same notes, velocities and playing parameters; RMS matched)\n");
    std::vector<Phrase> ph;
    {   // slow intimate violin melody with a crescendo / decrescendo (velocities + bow speed)
        Phrase p{"melodie_violon", BowedString::kViolin, FR::kViolin, true, 0.5f, 220.f, 600.f, 140.f, {}, 17.5, nullptr};
        const float mel[][4] = {{69, 0.3f, 1.7f, 0.40f}, {74, 1.9f, 1.3f, 0.5f}, {77, 3.1f, 0.9f, 0.6f},
                                {76, 3.9f, 0.7f, 0.66f}, {74, 4.5f, 1.6f, 0.72f}, {73, 6.3f, 0.8f, 0.68f},
                                {74, 7.0f, 0.6f, 0.62f}, {76, 7.5f, 2.0f, 0.72f}, {81, 9.6f, 1.6f, 0.85f},
                                {79, 11.1f, 0.6f, 0.7f}, {77, 11.6f, 0.6f, 0.58f}, {76, 12.1f, 0.7f, 0.5f},
                                {74, 12.9f, 3.2f, 0.36f}};
        for (auto& n : mel) p.notes.push_back({n[0], n[1], n[2] + 0.06f, n[3]});
        p.speed = [](double t) { return (float)(0.35 + 0.35 * std::sin(kPiD * std::min(1.0, t / 16.0))); };
        ph.push_back(p);
    }
    {   // cello line
        Phrase p{"violoncelle", BowedString::kCello, FR::kCello, true, 0.45f, 160.f, 400.f, 110.f, {}, 13.0, nullptr};
        const float line[][4] = {{43, 0.2f, 1.4f, 0.6f}, {50, 1.6f, 0.9f, 0.65f}, {55, 2.5f, 0.9f, 0.7f},
                                 {59, 3.4f, 1.6f, 0.78f}, {57, 5.0f, 0.8f, 0.7f}, {55, 5.8f, 0.8f, 0.66f},
                                 {54, 6.6f, 0.8f, 0.62f}, {52, 7.4f, 1.2f, 0.6f}, {50, 8.6f, 0.8f, 0.55f},
                                 {43, 9.4f, 2.6f, 0.5f}};
        for (auto& n : line) p.notes.push_back({n[0], n[1], n[2] + 0.05f, n[3]});
        ph.push_back(p);
    }
    {   // detache notes (violin, poly: bow changes on repeated notes)
        Phrase p{"detache", BowedString::kViolin, FR::kViolin, false, 0.25f, 40.f, 60.f, 90.f, {}, 6.0, nullptr};
        const float seq[] = {69, 69, 69, 69, 71, 71, 72, 72, 74, 74, 74, 74, 72, 71, 69, 69};
        for (int i = 0; i < 16; ++i) p.notes.push_back({seq[i], 0.2f + 0.3f * (float)i, 0.29f, 0.6f + 0.15f * (float)((i + 1) % 2)});
        ph.push_back(p);
    }
    {   // a chord progression (poly, violin model: four strings bowed together)
        Phrase p{"accords", BowedString::kViolin, FR::kViolin, false, 0.4f, 250.f, 700.f, 90.f, {}, 12.5, nullptr};
        const float ch[4][4] = {{55, 62, 70, 74}, {53, 60, 69, 72}, {51, 58, 67, 74}, {50, 57, 66, 74}};
        for (int c = 0; c < 4; ++c)
            for (int k = 0; k < 4; ++k) p.notes.push_back({ch[c][k], 0.2f + 2.8f * (float)c, 2.5f, 0.6f + 0.08f * (float)c});
        ph.push_back(p);
    }
    for (const Phrase& p : ph) {
        std::vector<float> aL, aR, fL, fR;
        {
            ArchetRig rig(1);
            rig.P[BowedString::kModel] = (float)p.archetModel;
            rig.P[BowedString::kMode] = p.mono ? 1.f : 0.f;
            rig.P[BowedString::kVibrato] = p.vibrato;
            rig.P[BowedString::kAttack] = p.attack;
            rig.P[BowedString::kRelease] = p.release;
            rig.P[BowedString::kGlide] = p.glide;
            if (p.speed) { auto sp = p.speed; rig.automation = [sp](double t, std::vector<float>& P) { P[BowedString::kSpeed] = sp(t); }; }
            for (const auto& n : p.notes) rig.note(n[1], n[2], n[0], n[3]);
            rig.render(p.secs, aL, aR);
        }
        {
            Rig rig(1);
            rig.P[FR::kModel] = (float)p.frictionModel;
            rig.P[FR::kMode] = p.mono ? 1.f : 0.f;
            rig.P[FR::kVibrato] = p.vibrato;
            rig.P[FR::kAttack] = p.attack;
            rig.P[FR::kRelease] = p.release;
            rig.P[FR::kGlide] = p.glide;
            if (p.speed) { auto sp = p.speed; rig.automation = [sp](double t, std::vector<float>& P) { P[FR::kSpeed] = sp(t); }; }
            for (const auto& n : p.notes) rig.note(n[1], n[2], n[0], n[3]);
            rig.render(p.secs, fL, fR);
        }
        const double ra = rmsDb(aL, aR), rf = rmsDb(fL, fR);
        const float g = (float)std::pow(10.0, (ra - rf) / 20.0);
        for (size_t i = 0; i < fL.size(); ++i) { fL[i] *= g; fR[i] *= g; }
        const double rf2 = rmsDb(fL, fR);
        std::printf("  %-16s Archet rms %6.1f dBFS, Friction raw %6.1f dBFS (trim %+5.1f dB) -> %6.1f dBFS\n", p.name, ra, rf,
                    ra - rf, rf2);
        save(std::string("ab_archet_") + p.name + ".wav", aL, aR);
        save(std::string("ab_friction_") + p.name + ".wav", fL, fR);
        CHECK(std::fabs(ra - rf2) < 1.0, "A/B %s level mismatch %.2f dB", p.name, ra - rf2);
        CHECK(std::fabs(ra - rf) < 6.0, "A/B %s raw level difference %.1f dB (calibration)", p.name, ra - rf);
    }
}

// ---------------------------------------------------------------------------
// M2: the left hand, the bridge, sympathetic strings, expression
// ---------------------------------------------------------------------------
std::vector<double> frameRms(const std::vector<float>& x, double sr, double frame) {
    const size_t F = (size_t)(frame * sr);
    std::vector<double> r;
    for (size_t a = 0; a + F <= x.size(); a += F) {
        double s = 0;
        for (size_t i = a; i < a + F; ++i) s += (double)x[i] * x[i];
        r.push_back(std::sqrt(s / (double)F));
    }
    return r;
}
double correlation(const std::vector<double>& a, const std::vector<double>& b) {
    const size_t n = std::min(a.size(), b.size());
    double ma = 0, mb = 0;
    for (size_t i = 0; i < n; ++i) { ma += a[i]; mb += b[i]; }
    ma /= (double)n; mb /= (double)n;
    double sab = 0, saa = 0, sbb = 0;
    for (size_t i = 0; i < n; ++i) { sab += (a[i] - ma) * (b[i] - mb); saa += (a[i] - ma) * (a[i] - ma); sbb += (b[i] - mb) * (b[i] - mb); }
    return sab / std::sqrt(saa * sbb + 1e-30);
}
double centroid(const std::vector<float>& x, size_t a, size_t n, double f0, double sr) {
    double num = 0, den = 0;
    for (int h = 1; h * f0 < 0.45 * sr && h <= 40; ++h) {
        const double m = dftMag(x, a, n, h * f0, sr);
        num += h * f0 * m * m;
        den += m * m;
    }
    return num / (den + 1e-30);
}

void testHarmonics() {
    std::printf("\n== Natural harmonics (Flageolet: fingertip resting on the node, bow near the bridge; violin, 48 kHz output)\n");
    struct C { int m; float note; const char* str; };
    const C cs[] = {{2, 81.f, "A"}, {3, 88.02f, "A"}, {4, 93.f, "A"}, {2, 74.f, "D"}, {3, 81.02f, "D"}, {2, 67.f, "G"}};
    for (const C& c : cs) {
        Rig rig(1);
        rig.P[FR::kVibrato] = 0.f;
        rig.P[FR::kHarmonic] = (float)(c.m - 1);
        rig.note(0.05, 1.9, c.note, 0.8f);
        std::vector<float> L, R;
        rig.render(2.0, L, R);
        const auto x = mono(L, R);
        const double fn = 440.0 * std::pow(2.0, (c.note - 69.0) / 12.0);
        const size_t a = 48000, n = 36000;
        const double f = estimateFreq(x, a, n, fn, 48000.0);
        // the string's own partials that the node silences (k f_string, k not a multiple of m) vs the sounding note
        const double top = dftMag(x, a, n, f, 48000.0);
        double sub = 0;
        for (int k = 1; k < c.m; ++k) sub = std::max(sub, dftMag(x, a, n, f * k / c.m, 48000.0));
        const double subDb = db(sub / top);
        std::printf("  harmonic %d on the %s string: note %.1f Hz, measured %+.1f ct, strongest silenced partial %.1f dB\n", c.m,
                    c.str, fn, cents(f, fn), subDb);
        CHECK(std::fabs(cents(f, fn)) < 15.0, "harmonic %d pitch %+.1f ct", c.m, cents(f, fn));
        CHECK(subDb < -20.0, "harmonic %d: partials below the note only %.1f dB down", c.m, subDb);
    }
}

void testSlides() {
    std::printf("\n== Slides: glissando (mono legato) and per-note bend (noteExpression), string pitch per host block\n");
    {
        Rig rig(1);
        rig.P[FR::kMode] = 1.f;
        rig.P[FR::kVibrato] = 0.f;
        rig.P[FR::kGlide] = 500.f;
        rig.note(0.05, 1.2, 69.f, 0.8f);
        rig.note(1.2, 1.3, 76.f, 0.8f);
        std::vector<double> tr;
        rig.hook = [&tr](double t, FR& e) { if (t > 1.15 && t < 2.0) tr.push_back(1200.0 * std::log2(e.voiceString(0).pitch() / 440.0)); };
        std::vector<float> L, R;
        rig.render(2.6, L, R);
        double maxStep = 0, back = 0;
        for (size_t i = 1; i < tr.size(); ++i) {
            maxStep = std::max(maxStep, tr[i] - tr[i - 1]);
            back = std::min(back, tr[i] - tr[i - 1]);
        }
        const double reach = tr.back();
        const auto x = mono(L, R);
        const double f = estimateFreq(x, (size_t)(2.0 * 48000), 19200, 659.26, 48000.0);
        std::printf("  A4 -> E5, 500 ms: largest step %.2f ct per block, largest step back %.2f ct (vibrato off), end %+.1f ct"
                    " (output %+.1f ct)\n", maxStep, back, reach - 700.0, cents(f, 659.26));
        CHECK(maxStep < 12.0, "glide steps %.1f ct per block", maxStep);
        CHECK(back > -3.0, "glide not monotonic (%.1f ct)", back);
        CHECK(std::fabs(cents(f, 659.26)) < 10.0, "glide target %+.1f ct", cents(f, 659.26));
        const double ci = clickIndexDb(x);
        std::printf("  HF-burst index: %.1f dB\n", ci);
        CHECK(ci < 20.0, "glide click index %.1f dB", ci);
    }
    {
        Rig rig(1);
        rig.P[FR::kVibrato] = 0.f;
        rig.P[FR::kModel] = FR::kCello;
        rig.note(0.05, 2.9, 57.f, 0.8f);  // A3 on the cello: bend up a whole tone, then down to a minor third below
        rig.hook = [](double t, FR& e) {
            double b = 0.0;
            if (t > 0.8) b = std::min(1.0, (t - 0.8) / 0.4) * 2.0;
            if (t > 1.8) b = 2.0 - std::min(1.0, (t - 1.8) / 0.5) * 5.0;
            e.noteExpression(57.f, 0.6f, 0.5f, (float)b);
        };
        std::vector<float> L, R;
        rig.render(3.0, L, R);
        const auto x = mono(L, R);
        const double f1 = estimateFreq(x, (size_t)(1.35 * 48000), 19200, 246.94, 48000.0);
        const double f2 = estimateFreq(x, (size_t)(2.45 * 48000), 19200, 185.0, 48000.0);
        std::printf("  cello A3 bend +2 st: %+.1f ct; then -3 st: %+.1f ct (vs B3 / F#3)\n", cents(f1, 246.94), cents(f2, 185.0));
        CHECK(std::fabs(cents(f1, 246.94)) < 12.0 && std::fabs(cents(f2, 185.0)) < 12.0, "bend targets missed");
    }
}

void testWolf() {
    std::printf("\n== Wolf note (cello, two-way bridge coupling to the B1+ body mode at 214 Hz): slips per period and envelope"
                " modulation over 1.0 .. 2.4 s, vibrato off\n");
    FILE* f = csv("wolf.csv");
    if (f) std::fprintf(f, "body,note,f0,envelope_ratio,slips_per_period\n");
    int wolfDefault = 0, wolfLive = 0;
    const float notes[] = {55.f, 56.f, 56.4f, 56.6f, 56.8f, 57.f};
    for (float body : {0.6f, 1.0f}) {
        std::printf("  Corps %.1f:", body);
        for (float note : notes) {
            Rig rig(1);
            rig.P[FR::kModel] = FR::kCello;
            rig.P[FR::kVibrato] = 0.f;
            rig.P[FR::kBody] = body;
            rig.P[FR::kSympathy] = 0.f;
            rig.note(0.05, 2.5, note, 0.8f);
            unsigned s0 = 0, s1 = 0;
            rig.hook = [&](double t, FR& e) {
                if (s0 == 0 && t >= 1.0) s0 = e.voiceString(0).slipCount() + 1;
                if (s1 == 0 && t >= 2.4) s1 = e.voiceString(0).slipCount() + 1;
            };
            std::vector<float> L, R;
            rig.render(2.5, L, R);
            const auto x = mono(L, R);
            const auto e = frameRms(std::vector<float>(x.begin() + 48000, x.begin() + (long)(2.4 * 48000)), 48000.0, 0.01);
            const double mx = *std::max_element(e.begin(), e.end()), mn = *std::min_element(e.begin(), e.end());
            const double f0 = 440.0 * std::pow(2.0, (note - 69.0) / 12.0);
            const double spp = (double)(s1 - s0) / (1.4 * f0);
            const bool wolf = spp > 1.3 || mx / mn > 1.6;
            std::printf("  %.0f Hz: %.2f%s", f0, spp, wolf ? " WOLF" : "");
            if (f) std::fprintf(f, "%.1f,%.2f,%.2f,%.4f,%.4f\n", body, note, f0, mx / mn, spp);
            (body < 0.7f ? wolfDefault : wolfLive) += wolf ? 1 : 0;
        }
        std::printf("\n");
    }
    if (f) std::fclose(f);
    std::printf("  -> wolf at %d / 6 pitches with Corps 0.6 (default), %d / 6 with Corps 1.0 (light, lively body)\n", wolfDefault,
                wolfLive);
    CHECK(wolfDefault == 0, "a wolf at the default body setting");
    CHECK(wolfLive >= 1, "no wolf even with Corps 1");
}

void testSympathetic() {
    std::printf("\n== Sympathetic strings (open strings + strings tuned to the harmony, driven through the bridge)\n");
    // the harmony -> tunings
    {
        const int chord[3] = {0, 4, 7}, scale[7] = {0, 2, 4, 5, 7, 9, 11};
        float hz[12];
        const int n = FR::sympatheticTunings(FR::kViolin, chord, 3, scale, 7, hz);
        std::printf("  violin, C major: %d strings:", n);
        bool ok = true;
        for (int i = 0; i < n; ++i) {
            const double m = 69.0 + 12.0 * std::log2(hz[i] / 440.0);
            std::printf(" %.0f", m);
            const int pc = ((int)std::lround(m) % 12 + 12) % 12;
            if (i >= 4 && !(pc == 0 || pc == 2 || pc == 4 || pc == 5 || pc == 7 || pc == 9 || pc == 11)) ok = false;
        }
        std::printf("\n");
        CHECK(n >= 8 && n <= 12 && ok, "sympathetic tunings");
        const int n0 = FR::sympatheticTunings(FR::kViolin, chord, 0, scale, 0, hz);
        CHECK(n0 == 4, "without harmony: the open strings only (%d)", n0);
    }
    // the halo after a short note: tail level vs the note, for Sympathie / Halo settings
    FILE* f = csv("sympathetic.csv");
    if (f) std::fprintf(f, "sympathy,halo,note,tail_db_0_5s,tail_db_1_5s\n");
    double tailOff = 0, tailOn = 0;
    for (float sym : {0.f, 0.35f, 1.f}) {
        for (float halo : {0.6f, 1.f}) {
            if (sym == 0.f && halo > 0.6f) continue;
            Rig rig(1);
            rig.P[FR::kVibrato] = 0.f;
            rig.P[FR::kSympathy] = sym;
            rig.P[FR::kHalo] = halo;
            rig.P[FR::kRelease] = 80.f;
            const int chord[3] = {2, 6, 9}, scale[7] = {2, 4, 6, 7, 9, 11, 1};  // D major
            bool sent = false;
            rig.hook = [&](double, FR& e) { if (!sent) { e.setHarmony(chord, 3, scale, 7); sent = true; } };
            rig.note(0.05, 0.8, 74.f, 0.8f);  // D5: open D4 / A4 and the D-major strings answer
            std::vector<float> L, R;
            rig.render(3.5, L, R);
            const auto x = mono(L, R);
            auto rmsAt = [&](double t0, double t1) {
                double s2 = 0;
                for (size_t i = (size_t)(t0 * 48000); i < (size_t)(t1 * 48000); ++i) s2 += (double)x[i] * x[i];
                return std::sqrt(s2 / ((t1 - t0) * 48000));
            };
            const double note = rmsAt(0.5, 0.8), t1 = rmsAt(1.3, 1.5), t2 = rmsAt(2.3, 2.5);
            std::printf("  Sympathie %.2f Halo %.1f: tail 0.5 s after the bow %6.1f dB, 1.5 s after %6.1f dB (vs the note)\n", sym,
                        halo, db(t1 / note), db(t2 / note));
            if (f) std::fprintf(f, "%.2f,%.2f,74,%.2f,%.2f\n", sym, halo, db(t1 / note), db(t2 / note));
            if (sym == 0.f) tailOff = db(t1 / note);
            if (sym == 0.35f && halo == 0.6f) tailOn = db(t1 / note);
        }
    }
    if (f) std::fclose(f);
    CHECK(tailOn > tailOff + 3.0, "sympathetic halo not audible (%.1f vs %.1f dB)", tailOn, tailOff);
    CHECK(tailOn < -12.0, "sympathetic halo too loud (%.1f dB)", tailOn);
    // retuning while the strings ring: no click
    {
        Rig rig(1);
        rig.P[FR::kSympathy] = 1.f;
        rig.P[FR::kHalo] = 1.f;
        const int c1[3] = {2, 6, 9}, c2[3] = {7, 11, 2}, sc[7] = {2, 4, 6, 7, 9, 11, 1};
        int state = 0;
        rig.hook = [&](double t, FR& e) {
            if (state == 0) { e.setHarmony(c1, 3, sc, 7); state = 1; }
            if (state == 1 && t > 1.2) { e.setHarmony(c2, 3, sc, 7); state = 2; }
        };
        rig.note(0.05, 0.9, 74.f, 0.9f);
        std::vector<float> L, R;
        rig.render(2.5, L, R);
        const double ci = clickIndexDb(mono(L, R), 1.0);
        std::printf("  retuning the ringing strings (D -> G major at 1.2 s): HF-burst index %.1f dB\n", ci);
        CHECK(ci < 20.0, "retune click %.1f dB", ci);
    }
}

void testExpression() {
    std::printf("\n== Per-note expression (noteExpression: pressure -> bow speed and force, timbre -> contact point)\n");
    {
        Rig rig(1);
        rig.P[FR::kVibrato] = 0.f;
        rig.note(0.05, 4.4, 69.f, 0.7f);
        std::vector<double> path;
        rig.hook = [&path](double t, FR& e) {
            // pressure swell 0.15 -> 1 -> 0.1 (triangle) between 0.5 and 4.0 s
            double p = 0.15;
            if (t > 0.5) p = t < 2.25 ? 0.15 + 0.85 * (t - 0.5) / 1.75 : std::max(0.1, 1.0 - 0.9 * (t - 2.25) / 1.75);
            e.noteExpression(69.f, (float)p, 0.5f, 0.f);
            path.push_back(p);
        };
        unsigned s0 = 0, s1 = 0;
        std::vector<float> L, R;
        rig.render(4.5, L, R);
        (void)s0; (void)s1;
        const auto x = mono(L, R);
        // RMS in 50 ms frames vs the pressure path (dB vs dB of the bow speed law)
        const auto e = frameRms(x, 48000.0, 0.05);
        std::vector<double> a, b;
        for (size_t i = 12; i < 80 && i < e.size(); ++i) {
            a.push_back(db(e[i]));
            const size_t k = std::min(path.size() - 1, (size_t)((double)i * 0.05 * 48000.0 / 32.0));
            b.push_back(db(0.12 + 1.1 * std::pow(path[k], 0.75)));
        }
        const double r = correlation(a, b);
        const double lo = *std::min_element(a.begin(), a.end()), hi = *std::max_element(a.begin(), a.end());
        std::printf("  pressure swell: output range %.1f dB, correlation with the bow-dynamics law %.3f\n", hi - lo, r);
        CHECK(r > 0.85, "pressure swell correlation %.3f", r);
        CHECK(hi - lo > 10.0, "pressure swell range only %.1f dB", hi - lo);
    }
    {
        double c[2];
        for (int k = 0; k < 2; ++k) {
            Rig rig(1);
            rig.P[FR::kVibrato] = 0.f;
            rig.P[FR::kSympathy] = 0.f;
            rig.note(0.05, 2.0, 67.f, 0.8f);
            const float timbre = k == 0 ? 0.05f : 0.95f;
            rig.hook = [timbre](double, FR& e) { e.noteExpression(67.f, 0.7f, timbre, 0.f); };
            std::vector<float> L, R;
            rig.render(2.0, L, R);
            c[k] = centroid(mono(L, R), 60000, 24000, 392.0, 48000.0);
        }
        std::printf("  timbre 0.05 (sul tasto, lighter) vs 0.95 (towards the bridge, heavier): spectral centroid %.0f / %.0f Hz\n",
                    c[0], c[1]);
        CHECK(c[1] > 1.2 * c[0], "timbre has little effect on the brightness (%.0f vs %.0f Hz)", c[0], c[1]);
    }
}

void testGesture() {
    std::printf("\n== Live bowing gesture (setLiveGesture: one hand bowing every held note)\n");
    Rig rig(1);
    rig.P[FR::kVibrato] = 0.3f;
    rig.on(0.05, 62.f, 0.7f);
    rig.on(0.05, 69.f, 0.7f);
    int flips = 0, lastSign = 0;
    std::vector<double> sp;
    rig.hook = [&](double t, FR& e) {
        Instrument::LiveGesture g;
        g.active = t > 0.6 && t < 4.6;
        // four strokes per 2 s: the hand slows to rest between strokes
        g.speed = (float)std::fabs(std::sin(kPiD * (t - 0.6) * 1.0));
        g.position = (float)(0.5 + 0.3 * std::sin(t * 0.9));
        g.pressure = 0.5f;
        e.setLiveGesture(g);
        if (g.active) sp.push_back(g.speed);
        const float v = e.bowVelocity(0);
        const int sgn = v > 0.01f ? 1 : (v < -0.01f ? -1 : 0);
        if (sgn != 0 && lastSign != 0 && sgn != lastSign && t > 0.6 && t < 4.6) ++flips;
        if (sgn != 0) lastSign = sgn;
    };
    std::vector<float> L, R;
    rig.render(6.0, L, R);
    save("friction_test_geste.wav", L, R);
    const auto x = mono(L, R);
    const auto e = frameRms(std::vector<float>(x.begin() + (long)(0.7 * 48000), x.begin() + (long)(4.5 * 48000)), 48000.0, 0.05);
    std::vector<double> a, b;
    for (size_t i = 0; i < e.size(); ++i) {
        a.push_back(e[i]);
        const double t = 0.7 + 0.05 * (double)i + 0.025;
        b.push_back(std::pow(std::fabs(std::sin(kPiD * (t - 0.6))), 1.4));
    }
    const double r = correlation(a, b);
    const double ci = clickIndexDb(x);
    // after the gesture: the player's own stroke takes over again (bow speed back to its sustain value)
    std::printf("  bow changes counted %d (3 expected: the hand comes to rest at 1.6, 2.6, 3.6 s), level vs hand speed"
                " correlation %.2f, HF-burst index %.1f dB\n", flips, r, ci);
    CHECK(flips >= 3 && flips <= 4, "bow changes %d", flips);
    CHECK(r > 0.6, "level does not follow the hand (%.2f)", r);
    CHECK(ci < 20.0, "gesture click index %.1f dB", ci);
    CHECK(std::fabs(rig.eng.bowVelocity(0)) > 0.05f && rig.eng.gestureWeight(0) < 0.01f, "no return to the own stroke");
}

// ---------------------------------------------------------------------------
// M4: the other exciters (pluck, strike, breath, audio input)
// ---------------------------------------------------------------------------
void testHammerCore() {
    std::printf("\n== Hammer (strike exciter) on the bare violin A string: quadratised contact, energy, contact time\n");
    for (float hard : {0.f, 0.5f, 1.f}) {
        ModalBowedString s;
        CoreCfg c;
        c.f0 = 440.f;
        setupCore(s, c);
        const friction::StringDesign& d = s.stringDesign();
        s.setHammer(true, FR::hammerDesignFor(hard, d.Z0, d.f0, 0.12f, 0.01f));
        s.strike(1.5f, 0.3e-3f);
        float vb = 0.f, fb = 0.f, br;
        double prev = s.energy();
        const double e0 = prev;
        int inc = 0, start = -1, end = -1, contacts = 0;
        bool was = false;
        double peakBr = 0.0;
        for (int i = 0; i < (int)(0.3 * c.fs); ++i) {
            s.process(&vb, &fb, nullptr, &br, nullptr, 1);
            const bool on = s.hammerContact();
            if (on && !was) { ++contacts; if (start < 0) start = i; }
            if (!on && was && end < 0) end = i;
            was = on;
            peakBr = std::max(peakBr, (double)std::fabs(br));
            const double e = s.energy();
            if (e > prev * (1.0 + 2e-6) + 1e-20) ++inc;
            prev = e;
        }
        const double ms = (end - start) * 1000.0 / c.fs;
        std::printf("  Dureté %.1f: first contact %.3f ms, %d contact%s, peak bridge force %.2f N, energy %.2e -> %.2e J,"
                    " sample-to-sample increases %d\n", hard, ms, contacts, contacts > 1 ? "s" : "", peakBr, e0, prev, inc);
        CHECK(inc == 0, "hammer: energy increased %d times", inc);
        CHECK(start >= 0 && end > start, "hammer never left the string");
    }
}

void testExciters() {
    std::printf("\n== Exciters (engine, violin A4 unless noted, 48 kHz output)\n");
    std::vector<float> L, R;
    // pluck and strike: release by slip, pitch, brightness with Dureté
    for (int exc : {(int)FR::kPluck, (int)FR::kStrike}) {
        double cen[2] = {0, 0};
        for (int k = 0; k < 2; ++k) {
            Rig rig(1);
            rig.P[FR::kExciter] = (float)exc;
            rig.P[FR::kHardness] = k == 0 ? 0.f : 1.f;
            rig.P[FR::kVibrato] = 0.f;
            rig.P[FR::kSympathy] = 0.f;
            rig.note(0.05, 1.0, 69.f, 0.8f);
            double released = -1.0;
            rig.hook = [&](double t, FR& e) {
                if (released < 0.0 && exc == FR::kPluck && e.voiceActive(0) && e.voiceStage(0) == 3) released = t - 0.05;
            };
            rig.render(1.2, L, R);
            const auto x = mono(L, R);
            const double f = estimateFreq(x, (size_t)(0.15 * 48000), 9600, 440.0, 48000.0);
            // brightness of the attack: partials 2..8 against the fundamental over the first 50 ms
            {
                double up = 0.0;
                for (int h = 2; h <= 8; ++h) up += std::pow(dftMag(x, (size_t)(0.053 * 48000), 2400, f * h, 48000.0), 2.0);
                cen[k] = 10.0 * std::log10(up / std::pow(dftMag(x, (size_t)(0.053 * 48000), 2400, f, 48000.0), 2.0));
            }
            const auto e = frameRms(x, 48000.0, 0.05);
            const double decay = db(e[9] / std::max(e[2], 1e-12));  // 0.1 -> 0.45 s
            std::printf("  %s, Dureté %.0f: pitch %+.1f ct, partials 2-8 vs 1 %+.1f dB, level 0.1 -> 0.45 s %.1f dB", exc == FR::kPluck ? "pluck" : "strike",
                        (double)k, cents(f, 440.0), cen[k], decay);
            if (exc == FR::kPluck) std::printf(", released after %.1f ms", released * 1000.0);
            std::printf("\n");
            CHECK(std::fabs(cents(f, 440.0)) < 10.0, "exciter %d pitch %+.1f ct", exc, cents(f, 440.0));
            if (exc == FR::kPluck) CHECK(released > 0.0 && released < 0.03, "pluck not released by slip (%.1f ms)", released * 1000.0);
            CHECK(decay < -6.0, "exciter %d does not decay (%.1f dB)", exc, decay);
        }
        CHECK(cen[1] > cen[0] + 6.0, "Dureté has little effect on exciter %d (%+.1f vs %+.1f dB)", exc, cen[0], cen[1]);
    }
    // breath: the string filters a noise force: harmonic peaks
    {
        Rig rig(1);
        rig.P[FR::kExciter] = (float)FR::kBreath;
        rig.P[FR::kVibrato] = 0.f;
        rig.note(0.05, 1.6, 69.f, 0.8f);
        rig.render(1.8, L, R);
        const auto x = mono(L, R);
        double on = 0, offv = 0;
        for (int k = 1; k <= 6; ++k) {
            on += dftMag(x, 48000, 24000, 440.0 * k, 48000.0);
            offv += dftMag(x, 48000, 24000, 440.0 * (k + 0.5), 48000.0);
        }
        std::printf("  breath: partials vs between them %.1f dB, peak %.1f dBFS\n", db(on / offv), db(peakOf(L, R)));
        CHECK(db(on / offv) > 15.0, "breath: no harmonic resonance (%.1f dB)", db(on / offv));
    }
    // audio input: a sine on a partial of the string vs between partials (the strings resonate with what they hear)
    {
        double lvl[2];
        for (int k = 0; k < 2; ++k) {
            Rig rig(1);
            rig.P[FR::kExciter] = (float)FR::kInput;
            rig.P[FR::kVibrato] = 0.f;
            rig.P[FR::kSympathy] = 0.f;
            rig.note(0.05, 1.6, 57.f, 0.8f);  // A3: partials 220, 440, 660 ..
            const double fin = k == 0 ? 440.0 : 550.0;
            std::vector<float> buf(32);
            double ph = 0.0;
            rig.hook = [&](double, FR& e) {
                for (auto& v : buf) { v = (float)(0.3 * std::sin(ph)); ph += 2.0 * kPiD * fin / 48000.0; }
                e.setExternalInput(buf.data(), 32);
            };
            rig.render(1.7, L, R);
            lvl[k] = rmsDb(std::vector<float>(L.begin() + 48000, L.begin() + 72000), std::vector<float>(R.begin() + 48000, R.begin() + 72000));
        }
        std::printf("  input: sine on the 2nd partial %.1f dBFS rms, between partials %.1f dBFS (resonance %.1f dB)\n", lvl[0], lvl[1],
                    lvl[0] - lvl[1]);
        CHECK(lvl[0] - lvl[1] > 12.0, "input: no resonance (%.1f dB)", lvl[0] - lvl[1]);
        Rig rig(1);  // no input: silence
        rig.P[FR::kExciter] = (float)FR::kInput;
        rig.note(0.05, 0.5, 57.f, 0.8f);
        rig.render(0.6, L, R);
        CHECK(peakOf(L, R) < 1e-6f, "input exciter without input is not silent");
    }
    // levels of every exciter and model (velocity 0.8)
    for (int exc = 1; exc < FR::kNumExciters; ++exc) {
        std::printf("  %-7s peak:", exc == 1 ? "pluck" : exc == 2 ? "strike" : exc == 3 ? "breath" : "input");
        for (int m = 0; m < 5; ++m) {
            Rig rig(1);
            rig.P[FR::kModel] = (float)m;
            rig.P[FR::kExciter] = (float)exc;
            rig.note(0.05, 1.0, (float)kModelNote[m], 0.8f);
            std::vector<float> buf(32);
            Rng rn(9);
            rig.hook = [&](double, FR& e) { for (auto& v : buf) v = 0.3f * rn.bi(); e.setExternalInput(buf.data(), 32); };
            rig.render(1.3, L, R);
            const float pk = (float)db(peakOf(L, R));
            std::printf(" %s %.1f", kModelIds[m], pk);
            CHECK(pk > (exc == FR::kInput ? -21.f : -18.f) && pk < -5.f, "exciter %d model %d level %.1f dBFS", exc, m, pk);
        }
        std::printf(" dBFS\n");
    }
}

void m4Renders() {
    std::printf("\n== Renders, exciters (48 kHz)\n");
    std::vector<float> L, R;
    {   // violin pizzicato (fingertip), then a cello pizzicato walking line
        Rig rig(1);
        rig.P[FR::kExciter] = (float)FR::kPluck;
        rig.P[FR::kHardness] = 0.15f;
        rig.P[FR::kPosition] = 0.75f;
        rig.P[FR::kRelease] = 400.f;
        const float mel[] = {69, 72, 76, 81, 79, 76, 74, 72, 71, 72, 74, 76};
        for (int i = 0; i < 12; ++i) rig.note(0.2 + 0.35 * i, 0.3, mel[i], 0.8f + 0.05f * (float)(i % 4));
        rig.render(5.0, L, R);
        std::vector<float> L2, R2;
        Rig rc(1);
        rc.P[FR::kModel] = FR::kCello;
        rc.P[FR::kExciter] = (float)FR::kPluck;
        rc.P[FR::kHardness] = 0.25f;
        rc.P[FR::kPosition] = 0.7f;
        rc.P[FR::kRelease] = 300.f;
        const float bass[] = {36, 43, 48, 47, 45, 43, 41, 40, 38, 43, 36, 36};
        for (int i = 0; i < 12; ++i) rc.note(0.1 + 0.45 * i, 0.42, bass[i], 0.7f);
        rc.render(6.5, L2, R2);
        L.insert(L.end(), L2.begin(), L2.end());
        R.insert(R.end(), R2.begin(), R2.end());
        save("friction_pizzicato.wav", L, R);
    }
    {   // plectrum on the bare string and the viola: arpeggios, a slur (mono legato: no new pluck)
        Rig rig(1);
        rig.P[FR::kModel] = FR::kViola;
        rig.P[FR::kExciter] = (float)FR::kPluck;
        rig.P[FR::kHardness] = 0.95f;
        rig.P[FR::kPosition] = 0.35f;
        rig.P[FR::kWidth] = 0.05f;
        rig.P[FR::kRelease] = 900.f;
        const float arp[] = {48, 55, 60, 64, 67, 64, 60, 55, 50, 57, 62, 65, 69, 65, 62, 57};
        for (int i = 0; i < 16; ++i) rig.note(0.2 + 0.22 * i, 0.5, arp[i], 0.6f + 0.2f * (float)(i % 2));
        rig.param(4.0, FR::kMode, 1.f);
        rig.param(4.0, FR::kGlide, 120.f);
        rig.note(4.2, 0.6, 60.f, 0.8f);
        rig.note(4.75, 0.6, 62.f, 0.8f);  // slurred: the left hand only
        rig.note(5.3, 1.2, 64.f, 0.8f);
        rig.render(7.5, L, R);
        save("friction_plectre.wav", L, R);
    }
    {   // struck strings (cimbalom-like): felt hammers, then hard ones, with the sympathetic halo
        Rig rig(1);
        rig.P[FR::kModel] = FR::kBare;
        rig.P[FR::kExciter] = (float)FR::kStrike;
        rig.P[FR::kHardness] = 0.15f;
        rig.P[FR::kPosition] = 0.3f;
        rig.P[FR::kRelease] = 1500.f;
        rig.P[FR::kDamping] = 0.25f;
        rig.P[FR::kSympathy] = 0.6f;
        rig.P[FR::kHalo] = 0.7f;
        const int ch[3] = {9, 1, 4}, sc[7] = {9, 11, 1, 2, 4, 6, 8};
        bool sent = false;
        rig.hook = [&](double, FR& e) { if (!sent) { e.setHarmony(ch, 3, sc, 7); sent = true; } };
        const float seq[] = {57, 61, 64, 69, 73, 76, 73, 69, 64, 61};
        for (int i = 0; i < 10; ++i) rig.note(0.2 + 0.25 * i, 1.0, seq[i], 0.35f + 0.03f * (float)i);
        rig.param(3.4, FR::kHardness, 0.9f);
        for (int i = 0; i < 10; ++i) rig.note(3.5 + 0.25 * i, 1.0, seq[i] + 12.f, 0.35f + 0.03f * (float)i);
        rig.render(8.5, L, R);
        save("friction_frappe.wav", L, R);
    }
    {   // breath on the strings (aeolian harp): chord swells, then harmonics
        Rig rig(1);
        rig.P[FR::kModel] = FR::kCello;
        rig.P[FR::kExciter] = (float)FR::kBreath;
        rig.P[FR::kAttack] = 900.f;
        rig.P[FR::kRelease] = 1500.f;
        rig.P[FR::kHardness] = 0.6f;
        for (float n : {38.f, 45.f, 52.f, 57.f}) rig.note(0.2, 4.0, n, 0.7f);
        rig.param(5.0, FR::kHarmonic, 1.f);
        for (float n : {50.f, 57.f, 62.f}) rig.note(5.2, 3.5, n + 12.f, 0.7f);
        rig.render(11.0, L, R);
        save("friction_souffle.wav", L, R);
    }
    {   // audio input: a synthetic rhythmic noise / pulse track drives a held chord of strings (and their halo)
        Rig rig(1);
        rig.P[FR::kModel] = FR::kViola;
        rig.P[FR::kExciter] = (float)FR::kInput;
        rig.P[FR::kAttack] = 30.f;
        rig.P[FR::kRelease] = 800.f;
        rig.P[FR::kSympathy] = 0.5f;
        for (float n : {48.f, 55.f, 62.f, 67.f}) rig.note(0.1, 7.5, n, 0.8f);
        std::vector<float> buf(32), dry;
        Rng rn(21);
        double t = 0.0;
        rig.hook = [&](double, FR& e) {
            for (auto& v : buf) {
                // eighth-note pulses (bursts of noise and clicks) with a slow formant-like sweep
                const double beat = std::fmod(t * 4.0, 1.0);
                const double env = std::exp(-beat * 18.0) + 0.15 * std::exp(-std::fmod(t * 4.0 + 0.5, 1.0) * 30.0);
                v = (float)(0.35 * env * rn.bi() + 0.1 * env * std::sin(2.0 * kPiD * (150.0 + 100.0 * std::sin(t)) * t));
                dry.push_back(v);
                t += 1.0 / 48000.0;
            }
            e.setExternalInput(buf.data(), 32);
        };
        rig.render(9.0, L, R);
        save("friction_entree_audio.wav", L, R);
        std::vector<float> d(L.size(), 0.f);
        for (size_t i = 0; i < d.size() && i < dry.size(); ++i) d[i] = dry[i];
        save("friction_entree_audio_source.wav", d, d);
    }
}

// ---------------------------------------------------------------------------
void testFuzz() {
    std::printf("\n== Fuzz: random parameter combinations / notes / rates\n");
    Rng rng(0xC0FFEEu);
    ParamLayout lay;
    auto defs = pnbtest::defaultParams(FR::addParams, lay, "t1.friction.");
    const int trials = gValgrind ? 4 : (gQuick ? 40 : 200);
    int bad = 0;
    float worstPeak = 0.f, worstDc = 0.f;
    const double rates[] = {44100.0, 48000.0, 96000.0, 192000.0};
    for (int tr = 0; tr < trials; ++tr) {
        const double sr = rates[tr % 4];
        FR e;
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
        const int n = (int)((gValgrind ? 0.25 : 0.9) * sr);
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
        e.allNotesOff(false);
        std::vector<float> zL((size_t)blk), zR((size_t)blk);
        int blocks = 0;
        const char* dbgTrial = std::getenv("FUZZ_DEBUG");
        const bool dbg = dbgTrial && std::atoi(dbgTrial) == tr;
        if (dbg) {
            for (int i = 0; i < lay.size(); ++i) std::printf(" %s=%.2f", lay.def(i).id.c_str(), P[(size_t)i]);
            std::printf("\n");
        }
        while (!e.isSilent() && blocks < (int)((gValgrind ? 2.0 : 30.0) * sr / blk)) {
            std::fill(zL.begin(), zL.end(), 0.f);
            std::fill(zR.begin(), zR.end(), 0.f);
            e.process(zL.data(), zR.data(), blk);
            if (dbg && blocks % (int)(sr / blk) == 0)
                for (int v = 0; v < friction::kMaxVoices; ++v)
                    if (e.voiceActive(v))
                        std::printf("  t %.0f voice %d stage %d level %.2e E %.3e F %.3f V %.3f pitch %.1f decay0 %.2f\n",
                                    blocks * (double)blk / sr, v, e.voiceStage(v), e.voiceOutLevel(v), e.voiceString(v).energy(),
                                    e.bowForce(v), e.bowVelocity(v), e.voiceString(v).pitch(), e.voiceString(v).modeDecay(0));
            for (int i = 0; i < blk; ++i) if (!std::isfinite(zL[(size_t)i])) finite = false;
            ++blocks;
        }
        const bool silent = e.isSilent() || gValgrind;
        if (!finite || pk > 4.f || std::fabs(dc) > 0.01 || !silent) {
            ++bad;
            std::printf("  trial %d (sr %.0f): finite %d peak %.2f dc %.4f silent %d (voices %d, sympathetic silent %d)\n", tr,
                        sr, finite, pk, dc, silent, e.activeVoices(), (int)e.sympathetic().silent());
            for (int v = 0; v < friction::kMaxVoices; ++v)
                if (e.voiceActive(v))
                    std::printf("     voice %d: exciter %d stage %d level %.2e model %.0f mode %.0f\n", v, e.voiceExciter(v),
                                e.voiceStage(v), e.voiceOutLevel(v), P[FR::kModel], P[FR::kMode]);
        }
    }
    std::printf("  %d trials, %d failures, worst peak %.2f (%.1f dBFS), worst |DC| %.5f\n", trials, bad, worstPeak, db(worstPeak),
                worstDc);
    CHECK(bad == 0, "fuzz failures: %d", bad);
}

// ---------------------------------------------------------------------------
void testCpu() {
    // best of 3 runs: timings on a shared / virtual machine vary by +-30 % from run to run
    std::printf("\n== CPU at 48 kHz host (sustained notes, best of 3 runs; default quality = 2x internal 96 kHz)\n");
    struct Case { const char* name; int voices; int quality; int model; int modes; float thermal; bool low; };
    const Case cases[] = {
        {"default: violin, 6 voices", 6, 1, FR::kViolin, 64, 0.5f, false},
        {"default: cello,  6 voices", 6, 1, FR::kCello, 64, 0.5f, false},
        {"worst: cello low, 8 v, 96 modes", 8, 2, FR::kCello, 96, 1.f, true},
        {"worst: bass low, 8 v, 96 modes", 8, 2, FR::kBass, 96, 1.f, true},
        {"eco: violin, 6 voices (48 kHz)", 6, 0, FR::kViolin, 64, 0.5f, false},
        {"ultra: violin, 3 bow points, 6 v", 6, 2, FR::kViolin, 64, 0.5f, false},
    };
    for (const Case& c : cases) {
        double pct = 1e9;
        int active = 0;
        for (int run = 0; run < 3; ++run) {
            Rig rig(c.quality);
            rig.P[FR::kModel] = (float)c.model;
            rig.P[FR::kVoices] = 8.f;
            rig.P[FR::kModes] = (float)c.modes;
            rig.P[FR::kThermal] = c.thermal;
            rig.P[FR::kGrain] = c.low ? 1.f : 0.3f;
            const int base = kModelNote[c.model] - (c.low ? 12 : 0);
            const int iv[8] = {0, 7, 12, 16, 19, 24, 28, 31};
            for (int v = 0; v < c.voices; ++v) rig.on(0.0, (float)(base + iv[v]), 0.7f);
            std::vector<float> L, R;
            const double secs = gQuick ? 2.0 : 4.0;
            pnbtest::Timer tm;
            rig.render(secs, L, R);
            pct = std::min(pct, 100.0 * tm.seconds() / secs);
            active = rig.eng.activeVoices();
        }
        std::printf("  %-34s %.2f %% of a core (%.2f %% per voice)   active %d\n", c.name, pct, pct / c.voices, active);
        if (c.quality == 1) CHECK(pct / c.voices < 1.5, "%s: %.2f %% per voice", c.name, pct / c.voices);
    }
    // the sympathetic strings (one bank per instrument): engine with Sympathie 0 vs 1, and the bank alone
    {
        double pct[2] = {1e9, 1e9};
        for (int run = 0; run < 3; ++run)
            for (int k = 0; k < 2; ++k) {
                Rig rig(1);
                rig.P[FR::kSympathy] = k == 0 ? 0.f : 1.f;
                const int chord[3] = {2, 6, 9}, scale[7] = {2, 4, 6, 7, 9, 11, 1};
                bool sent = false;
                rig.hook = [&](double, FR& e) { if (!sent) { e.setHarmony(chord, 3, scale, 7); sent = true; } };
                rig.on(0.0, 69.f, 0.7f);
                std::vector<float> L, R;
                const double secs = gQuick ? 2.0 : 4.0;
                pnbtest::Timer tm;
                rig.render(secs, L, R);
                pct[k] = std::min(pct[k], 100.0 * tm.seconds() / secs);
            }
        friction::SympatheticBank bank;
        bank.prepare(96000.f);
        float hz[12];
        const int chord[3] = {2, 6, 9}, scale[7] = {2, 4, 6, 7, 9, 11, 1};
        const int n = FR::sympatheticTunings(FR::kViolin, chord, 3, scale, 7, hz);
        bank.setTuning(hz, n);
        std::vector<float> in(64), out(64);
        Rng r(3);
        double best = 1e9;
        for (int run = 0; run < 3; ++run) {
            pnbtest::Timer tm;
            const int blocks = (int)(4.0 * 96000.0 / 64.0);
            for (int b = 0; b < blocks; ++b) {
                for (auto& x : in) x = 0.01f * r.bi();
                bank.process(in.data(), out.data(), 64, 0.5f);
            }
            best = std::min(best, 100.0 * tm.seconds() / 4.0);
        }
        std::printf("  sympathetic strings (%d strings x 16 partials, half rate): engine 1 voice %.2f %% -> %.2f %%,"
                    " the bank alone %.2f %% of a core\n", n, pct[0], pct[1], best);
        CHECK(best < 1.0, "sympathetic bank %.2f %%", best);
    }
}

}  // namespace

int main(int argc, char** argv) {
    pnb::ScopedNoDenormals nd;
    if (argc > 2 && std::strcmp(argv[1], "only") == 0) {  // ./test_friction only <test> [<test>...]
        const struct { const char* n; void (*f)(); } tests[] = {
            {"params", testParams}, {"energy", testEnergy}, {"helmholtz", testHelmholtz}, {"oversampling", testOversampling},
            {"flattening", testFlattening}, {"thermal", testThermalLoop}, {"schelleng", testSchelleng},
            {"guettler", testGuettler}, {"regimes", testRegimes}, {"tuning", testTuning}, {"levels", testLevels},
            {"attack", testAttack}, {"renders", renders}, {"ab", abRenders}, {"fuzz", testFuzz}, {"cpu", testCpu},
            {"harmonics", testHarmonics}, {"slides", testSlides}, {"wolf", testWolf}, {"sympathetic", testSympathetic},
            {"expression", testExpression}, {"gesture", testGesture}, {"hammer", testHammerCore},
            {"exciters", testExciters}, {"m4renders", m4Renders}};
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
        // short paths through every component: uninitialised memory is caught on first use
        testEnergy();
        for (int m = 0; m < 5; ++m) {
            for (int exc = 0; exc < FR::kNumExciters; ++exc) {
                Rig rig(exc == 0 ? 2 : 1);  // the bow at Ultra (three contact points) once
                rig.P[FR::kModel] = (float)m;
                rig.P[FR::kExciter] = (float)exc;
                rig.P[FR::kMode] = (float)(m & 1);
                rig.P[FR::kHarmonic] = (float)((m + exc) % 4);
                rig.note(0.01, 0.15, (float)kModelNote[m], 0.8f);
                rig.note(0.05, 0.12, (float)kModelNote[m] + 7.f, 0.6f);
                const int chord[3] = {0, 4, 7}, scale[7] = {0, 2, 4, 5, 7, 9, 11};
                std::vector<float> in(32, 0.01f);
                rig.hook = [&](double t, FR& e) {
                    if (t < 0.001) e.setHarmony(chord, 3, scale, 7);
                    e.noteExpression((float)kModelNote[m], 0.6f, 0.4f, 0.3f);
                    Instrument::LiveGesture g;
                    g.active = t > 0.08 && t < 0.2;
                    g.speed = 0.5f;
                    e.setLiveGesture(g);
                    e.setExternalInput(in.data(), 32);
                };
                std::vector<float> L, R;
                rig.render(0.3, L, R);
                const auto s = pnbtest::stats(L);
                CHECK(s.finite, "model %d exciter %d not finite", m, exc);
            }
        }
        testHammerCore();
        testFuzz();
        std::printf("\n%s (%d failure%s)\n", gFail ? "FAILED" : "ALL PASSED", gFail, gFail == 1 ? "" : "s");
        return gFail ? 1 : 0;
    }
    testEnergy();
    testHelmholtz();
    testOversampling();
    testFlattening();
    testThermalLoop();
    testSchelleng();
    testGuettler();
    testRegimes();
    testTuning();
    testLevels();
    testAttack();
    testHarmonics();
    testSlides();
    testWolf();
    testSympathetic();
    testExpression();
    testGesture();
    testHammerCore();
    testExciters();
    renders();
    m4Renders();
    abRenders();
    testFuzz();
    testCpu();
    std::printf("\n%s (%d failure%s)\n", gFail ? "FAILED" : "ALL PASSED", gFail, gFail == 1 ? "" : "s");
    return gFail ? 1 : 0;
}
