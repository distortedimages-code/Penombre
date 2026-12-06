// Penombre — offline test / measurement bench for the "Matière" modal object engine.
// Renders archetypal objects to renders/matiere_*.wav (48 kHz) and prints objective measurements:
// tuning, mode ratios vs physics, material decay, brightness vs velocity, friction self-oscillation,
// levels, extremes and CPU.
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "../../core/src/engines/ModalObject.h"
#include "../TestUtil.h"

using pnb::ModalObject;
using MO = pnb::ModalObject;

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
    return pnbtest::defaultParams(&ModalObject::addParams, layout, "t1.matiere.");
}

struct Out {
    std::vector<float> L, R;
    double cpu = 0.0;
};

Out render(std::vector<float> p, std::vector<Ev> evs, double seconds, int sr = kSr, int quality = 1) {
    auto e = std::make_unique<ModalObject>();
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

bool finiteOut(const Out& o) {
    for (size_t i = 0; i < o.L.size(); ++i)
        if (!std::isfinite(o.L[i]) || !std::isfinite(o.R[i])) return false;
    return true;
}

void save(const std::string& name, const Out& o) {
    pnbtest::writeWav(kDir + name, o.L, o.R, kSr);
    pnbtest::printStats(name.c_str(), o.L, o.R);
    if (!finiteOut(o)) { ++gFailures; std::printf("  !! non-finite output\n"); }
}

float peakDb(const Out& o, double t0 = 0.0, double t1 = 1e9) {
    float pk = 0.f;
    const size_t a = (size_t)(t0 * kSr), b = std::min(o.L.size(), (size_t)(t1 * kSr));
    for (size_t i = a; i < b; ++i) pk = std::max(pk, std::max(std::fabs(o.L[i]), std::fabs(o.R[i])));
    return 20.f * std::log10(std::max(pk, 1e-9f));
}
float rmsDb(const Out& o, double t0, double t1) {
    double s = 0; size_t n = 0;
    const size_t a = (size_t)(t0 * kSr), b = std::min(o.L.size(), (size_t)(t1 * kSr));
    for (size_t i = a; i < b; ++i) { s += 0.5 * ((double)o.L[i] * o.L[i] + (double)o.R[i] * o.R[i]); ++n; }
    return 10.f * (float)std::log10(s / std::max<size_t>(n, 1) + 1e-20);
}

std::vector<float> mono(const Out& o) {
    std::vector<float> m(o.L.size());
    for (size_t i = 0; i < m.size(); ++i) m[i] = 0.5f * (o.L[i] + o.R[i]);
    return m;
}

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

void fft(std::vector<double>& re, std::vector<double>& im) {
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
double centroid(const std::vector<float>& x, double t0) {
    const size_t N = 8192;
    std::vector<double> re(N, 0.0), im(N, 0.0);
    const size_t a = (size_t)(t0 * kSr);
    for (size_t i = 0; i < N && a + i < x.size(); ++i) re[i] = x[a + i] * (0.5 - 0.5 * std::cos(2.0 * M_PI * (i + 0.5) / N));
    fft(re, im);
    double num = 0, den = 0;
    for (size_t k = 1; k < N / 2; ++k) {
        const double m = std::sqrt(re[k] * re[k] + im[k] * im[k]);
        num += (double)k * kSr / N * m; den += m;
    }
    return den > 0 ? num / den : 0.0;
}

// ---------------------------------------------------------------- archetypes
struct Preset {
    const char* name;
    std::vector<std::pair<int, float>> set;
};
std::vector<float> make(const Preset& pr) {
    std::vector<float> p = defaults();
    for (auto& kv : pr.set) p[(size_t)kv.first] = kv.second;
    return p;
}
const Preset kMarimba = {"marimba", {{MO::kExciter, MO::kMaillet}, {MO::kHardness, 0.45f}, {MO::kNoise, 0.15f},
    {MO::kResonator, MO::kBarreAccordee}, {MO::kMaterial, 0.08f}, {MO::kDamping, 0.4f}, {MO::kPosition, 0.85f},
    {MO::kPickup, 0.15f}, {MO::kSize, 0.6f}, {MO::kRelease, 10.f}}};
const Preset kVibes = {"vibraphone", {{MO::kExciter, MO::kMaillet}, {MO::kHardness, 0.55f}, {MO::kNoise, 0.1f},
    {MO::kResonator, MO::kBarreAccordee}, {MO::kMaterial, 0.5f}, {MO::kDamping, 0.35f}, {MO::kPosition, 0.9f},
    {MO::kPickup, 0.15f}, {MO::kSize, 0.5f}, {MO::kTremRate, 5.5f}, {MO::kTremDepth, 0.6f}, {MO::kRelease, 1.2f}}};
const Preset kKalimba = {"kalimba", {{MO::kExciter, MO::kPince}, {MO::kHardness, 0.6f}, {MO::kNoise, 0.3f},
    {MO::kResonator, MO::kLame}, {MO::kMaterial, 0.42f}, {MO::kDamping, 0.5f}, {MO::kPosition, 0.95f},
    {MO::kPickup, 0.2f}, {MO::kSize, 0.65f}, {MO::kRelease, 10.f}}};
const Preset kGlassHarmonica = {"glass_harmonica", {{MO::kExciter, MO::kFrotte}, {MO::kPressure, 0.45f},
    {MO::kNoise, 0.15f}, {MO::kAttack, 0.25f}, {MO::kRelease, 0.9f}, {MO::kResonator, MO::kVerre},
    {MO::kMaterial, 1.0f}, {MO::kDamping, 0.3f}, {MO::kPosition, 0.5f}, {MO::kPickup, 0.3f}}};
const Preset kBowlStruck = {"singing_bowl", {{MO::kExciter, MO::kMaillet}, {MO::kHardness, 0.3f}, {MO::kNoise, 0.1f},
    {MO::kResonator, MO::kVerre}, {MO::kMaterial, 0.62f}, {MO::kDamping, 0.12f}, {MO::kPosition, 0.5f},
    {MO::kPickup, 0.35f}, {MO::kRelease, 10.f}}};
const Preset kBowlRubbed = {"singing_bowl_rubbed", {{MO::kExciter, MO::kFrotte}, {MO::kPressure, 0.6f},
    {MO::kNoise, 0.3f}, {MO::kAttack, 1.2f}, {MO::kRelease, 1.5f}, {MO::kResonator, MO::kVerre},
    {MO::kMaterial, 0.62f}, {MO::kDamping, 0.12f}, {MO::kPosition, 0.5f}, {MO::kPickup, 0.35f}}};
const Preset kTubular = {"tubular_bell", {{MO::kExciter, MO::kMarteau}, {MO::kHardness, 0.55f}, {MO::kNoise, 0.15f},
    {MO::kResonator, MO::kBarre}, {MO::kMaterial, 0.5f}, {MO::kDamping, 0.2f}, {MO::kPosition, 0.02f},
    {MO::kPickup, 0.1f}, {MO::kModes, 24}, {MO::kRelease, 10.f}}};
const Preset kGong = {"gong", {{MO::kExciter, MO::kMaillet}, {MO::kHardness, 0.25f}, {MO::kNoise, 0.2f},
    {MO::kDuration, 0.8f}, {MO::kResonator, MO::kPlaque}, {MO::kMaterial, 0.55f}, {MO::kDamping, 0.15f},
    {MO::kInharm, 0.3f}, {MO::kPosition, 0.65f}, {MO::kPickup, 0.4f}, {MO::kModes, 64}, {MO::kSize, 0.8f},
    {MO::kRelease, 10.f}}};
const Preset kSteel = {"steel_plate", {{MO::kExciter, MO::kMarteau}, {MO::kHardness, 0.8f}, {MO::kNoise, 0.3f},
    {MO::kResonator, MO::kPlaque}, {MO::kMaterial, 0.5f}, {MO::kDamping, 0.3f}, {MO::kPosition, 0.3f},
    {MO::kPickup, 0.6f}, {MO::kModes, 64}, {MO::kRelease, 10.f}}};
const Preset kHarp = {"harp", {{MO::kExciter, MO::kPince}, {MO::kHardness, 0.45f}, {MO::kNoise, 0.15f},
    {MO::kResonator, MO::kCorde}, {MO::kMaterial, 0.3f}, {MO::kDamping, 0.3f}, {MO::kInharm, -0.5f},
    {MO::kPosition, 0.45f}, {MO::kPickup, 0.3f}, {MO::kSize, 0.6f}, {MO::kRelease, 10.f}}};
const Preset kWoodblock = {"woodblock", {{MO::kExciter, MO::kMarteau}, {MO::kHardness, 0.75f}, {MO::kNoise, 0.25f},
    {MO::kResonator, MO::kTubeFerme}, {MO::kMaterial, 0.0f}, {MO::kDamping, 0.75f}, {MO::kInharm, 0.5f},
    {MO::kPosition, 0.2f}, {MO::kPickup, 0.3f}, {MO::kSize, 0.35f}, {MO::kModes, 12}}};
const Preset kClave = {"clave", {{MO::kExciter, MO::kImpulsion}, {MO::kHardness, 0.8f}, {MO::kNoise, 0.2f},
    {MO::kResonator, MO::kBarre}, {MO::kMaterial, 0.0f}, {MO::kDamping, 0.55f}, {MO::kPosition, 0.6f},
    {MO::kPickup, 0.1f}, {MO::kModes, 16}}};
const Preset kBreath = {"breath", {{MO::kExciter, MO::kSouffle}, {MO::kHardness, 0.35f}, {MO::kNoise, 0.35f},
    {MO::kPressure, 0.5f}, {MO::kAttack, 0.35f}, {MO::kRelease, 0.8f}, {MO::kResonator, MO::kTubeFerme},
    {MO::kMaterial, 0.3f}, {MO::kDamping, 0.2f}, {MO::kPosition, 0.05f}, {MO::kPickup, 0.1f}}};
const Preset kBreathOpen = {"breath_open", {{MO::kExciter, MO::kSouffle}, {MO::kHardness, 0.5f}, {MO::kNoise, 0.25f},
    {MO::kPressure, 0.6f}, {MO::kAttack, 0.2f}, {MO::kRelease, 0.6f}, {MO::kResonator, MO::kTubeOuvert},
    {MO::kMaterial, 0.3f}, {MO::kDamping, 0.1f}, {MO::kPosition, 0.05f}, {MO::kPickup, 0.05f}}};
const Preset kDrum = {"membrane", {{MO::kExciter, MO::kMaillet}, {MO::kHardness, 0.4f}, {MO::kNoise, 0.3f},
    {MO::kResonator, MO::kMembrane}, {MO::kMaterial, 0.15f}, {MO::kDamping, 0.35f}, {MO::kPosition, 0.3f},
    {MO::kPickup, 0.5f}, {MO::kSize, 0.7f}, {MO::kModes, 48}}};
const Preset kChurchBell = {"church_bell", {{MO::kExciter, MO::kMarteau}, {MO::kHardness, 0.5f}, {MO::kNoise, 0.1f},
    {MO::kResonator, MO::kCloche}, {MO::kMaterial, 0.5f}, {MO::kDamping, 0.15f}, {MO::kPosition, 0.5f},
    {MO::kPickup, 0.3f}, {MO::kModes, 48}, {MO::kRelease, 10.f}}};
const Preset kBowedVibes = {"bowed_vibes", {{MO::kExciter, MO::kFrotte}, {MO::kPressure, 0.5f}, {MO::kNoise, 0.2f},
    {MO::kAttack, 0.4f}, {MO::kRelease, 0.5f}, {MO::kResonator, MO::kBarreAccordee}, {MO::kMaterial, 0.5f},
    {MO::kDamping, 0.35f}, {MO::kPosition, 0.02f}, {MO::kPickup, 0.15f}}};

const char* kResNames[] = {"corde", "barre", "barre_accordee", "lame", "tube_ouvert", "tube_ferme", "membrane",
                           "plaque", "cloche", "verre"};

}  // namespace

int main() {
    pnb::ScopedNoDenormals nd;
    const std::vector<float> def = defaults();
    std::printf("== Matière: %d parameters\n", (int)def.size());
    {
        pnb::ParamLayout layout;
        pnb::ParamBuilder b(layout, "t1.matiere.", "T1", "Test");
        ModalObject::addParams(b);
        for (int i = 0; i < layout.size(); ++i) {
            const auto& d = layout.def(i);
            std::printf("  %2d %-24s %-14s [%g .. %g] def %g %s\n", i, d.id.c_str(), d.name.c_str(), d.min, d.max,
                        d.def, d.unit.c_str());
        }
    }

    // ------------------------------------------------------------------ tuning & mode ratios
    std::printf("\n== Tuning of the reference mode and measured mode ratios (Impulsion, notes 48/72)\n");
    {
        double worst = 0.0;
        for (int r = 0; r < MO::kNumResonators; ++r) {
            std::vector<float> p = defaults();
            p[MO::kExciter] = MO::kImpulsion;
            p[MO::kResonator] = (float)r;
            p[MO::kMaterial] = 0.5f;
            p[MO::kDamping] = 0.2f;
            p[MO::kNoise] = 0.f;
            p[MO::kPosition] = 0.37f;
            p[MO::kPickup] = 0.13f;
            p[MO::kWidth] = 0.f;
            p[MO::kSize] = 0.f;
            ModalObject probe;
            probe.prepare(kSr, 32);
            probe.setParams(p.data());
            for (int note : {48, 72}) {
                float ratios[64];
                const int nr = probe.modeRatios((float)note, ratios, 64);
                Out o = render(p, {on(0.0, (float)note, 0.8f)}, 2.5);
                auto m = mono(o);
                // reference mode = the one with ratio 1 (bells: prime; hum is 0.5)
                const double f0 = pnb::midiToHz((float)note);
                const double fm = findPeak(m, f0, 30.0, 0.02, 2.4);
                const double err = 1200.0 * std::log2(fm / f0);
                worst = std::max(worst, std::fabs(err));
                if (note == 48) {
                    std::printf("  %-15s err %+5.2f ct | ratios:", kResNames[r], err);
                    int shown = 0;
                    for (int k = 0; k < nr && shown < 7; ++k) {
                        const double ft = f0 * ratios[k];
                        if (ft > 0.4 * kSr) break;
                        double mag = 0;
                        const double fk = findPeak(m, ft, 8.0, 0.02, 1.0, &mag);
                        if (mag < 1e-6) continue;
                        std::printf(" %.3f", fk / fm);
                        ++shown;
                    }
                    std::printf("\n");
                } else {
                    std::printf("  %-15s (note 72) err %+5.2f ct\n", kResNames[r], err);
                }
            }
        }
        std::printf("  theory: bar 1 2.756 5.404 8.933 | marimba 1 3.99 9.95 | tine 1 6.267 17.55 | membrane 1 1.594 2.136 2.296\n");
        std::printf("          bell 0.5 1 1.183 1.506 2.0 | glass/bowl 1 2.83 5.42 8.77 (doublets)\n");
        std::printf("  worst tuning error %.2f ct\n", worst);
        if (worst > 3.0) { ++gFailures; std::printf("  !! tuning error above 3 cents\n"); }
    }

    // ------------------------------------------------------------------ material decay
    std::printf("\n== Material decay: fundamental T60 measured vs model (Impulsion on Barre, C4)\n");
    for (float mat : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}) {
        std::vector<float> p = defaults();
        p[MO::kExciter] = MO::kImpulsion; p[MO::kResonator] = MO::kBarre; p[MO::kMaterial] = mat;
        p[MO::kNoise] = 0.f; p[MO::kSize] = 0.5f; p[MO::kRelease] = 10.f;
        ModalObject probe;
        probe.prepare(kSr, 32);
        probe.setParams(p.data());
        const double tModel = probe.materialT60(261.63f);
        const double dur = std::min(20.0, std::max(2.0, tModel * 0.8));
        Out o = render(p, {on(0.0, 60, 0.8f)}, dur);
        auto m = mono(o);
        const double a0 = dftMag(m, 261.63, 0.05, 0.05 + 0.2), a1 = dftMag(m, 261.63, dur * 0.6, dur * 0.6 + 0.2);
        const double slope = 20 * std::log10(a1 / a0) / (dur * 0.6 - 0.05);
        std::printf("  material %.2f: model T60 %6.2f s  measured %6.2f s   (5th mode model T60 %.2f s)\n", mat, tModel,
                    -60.0 / slope, probe.materialT60(261.63f * 13.344f));
    }

    // ------------------------------------------------------------------ velocity -> brightness
    std::printf("\n== Attack spectral centroid vs velocity (Maillet)\n");
    for (const Preset* pr : {&kMarimba, &kVibes, &kDrum}) {
        std::vector<float> p = make(*pr);
        p[MO::kNoise] = 0.f;
        std::printf("  %-12s", pr->name);
        double prev = 0; bool ok = true;
        for (float v : {0.1f, 0.3f, 0.5f, 0.7f, 0.9f, 1.0f}) {
            Out o = render(p, {on(0.0, 60, v)}, 0.25);
            const double c = centroid(mono(o), 0.0);
            std::printf("  v%.1f %6.0f Hz", v, c);
            if (c <= prev) ok = false;
            prev = c;
        }
        std::printf("  %s\n", ok ? "rising" : "!! NOT rising");
        if (!ok) ++gFailures;
    }

    // ------------------------------------------------------------------ levels
    std::printf("\n== Levels at velocity 0.8 (target single note ~ -12 dBFS, 4-note chord <= -3 dBFS)\n");
    {
        const Preset* all[] = {&kMarimba, &kVibes, &kKalimba, &kGlassHarmonica, &kBowlStruck, &kBowlRubbed, &kTubular,
                               &kGong, &kSteel, &kHarp, &kWoodblock, &kClave, &kBreath, &kBreathOpen, &kDrum,
                               &kChurchBell, &kBowedVibes};
        for (const Preset* pr : all) {
            std::vector<float> p = make(*pr);
            std::printf("  %-20s", pr->name);
            float lo = 0, hi = -200;
            for (int note : {36, 48, 60, 72, 84}) {
                Out o = render(p, {on(0.0, (float)note, 0.8f), off(1.5, (float)note)}, 2.0);
                const float pk = peakDb(o);
                lo = std::min(lo, pk); hi = std::max(hi, pk);
                std::printf(" %d:%5.1f", note, pk);
            }
            Out c = render(p, {on(0.0, 55, 0.8f), on(0.0, 60, 0.8f), on(0.0, 64, 0.8f), on(0.0, 67, 0.8f)}, 2.0);
            std::printf(" | chord %5.1f\n", peakDb(c));
            if (lo < -16.f || hi > -8.f) { std::printf("    !! single-note peak outside -12 +-4 dB\n"); ++gFailures; }
            if (peakDb(c) > -2.f) { std::printf("    !! chord too loud\n"); ++gFailures; }
        }
    }

    // ------------------------------------------------------------------ friction loop
    std::printf("\n== Friction (Frotté) self-oscillation: steady pitch & level across pressure/velocity\n");
    for (int r : {MO::kVerre, MO::kBarreAccordee, MO::kCorde, MO::kCloche, MO::kTubeOuvert, MO::kPlaque}) {
        for (float pres : {0.1f, 0.5f, 1.0f}) {
            std::vector<float> p = make(kGlassHarmonica);
            p[MO::kResonator] = (float)r;
            p[MO::kPressure] = pres;
            if (r == MO::kBarreAccordee) { p[MO::kPosition] = 0.02f; p[MO::kMaterial] = 0.5f; }
            std::printf("  %-15s pres %.1f:", kResNames[r], pres);
            for (float v : {0.2f, 0.8f}) {
                Out o = render(p, {on(0.0, 64, v), off(2.5, 64)}, 3.5);
                auto m = mono(o);
                double mag = 0;
                const double f = findPeak(m, pnb::midiToHz(64), 60.0, 1.0, 2.4, &mag);
                const bool fin = finiteOut(o);
                std::printf("  v%.1f rms %6.1f dB pk %6.1f f %+6.1f ct%s", v, rmsDb(o, 1.0, 2.4), peakDb(o),
                            1200 * std::log2(f / pnb::midiToHz(64)), fin ? "" : " NaN!");
                if (!fin || peakDb(o) > 0.f) ++gFailures;
            }
            std::printf("\n");
        }
    }

    // ------------------------------------------------------------------ renders
    std::printf("\n== Renders\n");
    auto phrase = [](const std::vector<int>& notes, double step, double hold, float v0, float vspan) {
        std::vector<Ev> ev;
        double t = 0.15;
        for (size_t i = 0; i < notes.size(); ++i) {
            const float v = v0 + vspan * (float)((i * 7) % 5) / 4.f;
            ev.push_back(on(t, (float)notes[i], v));
            ev.push_back(off(t + hold, (float)notes[i]));
            t += step;
        }
        return std::make_pair(ev, t);
    };
    {
        auto ph = phrase({48, 52, 55, 60, 64, 67, 72, 76, 79, 84, 79, 76, 72, 67, 64, 60}, 0.22, 0.2, 0.45f, 0.4f);
        auto ev = ph.first;
        double t = ph.second + 0.4;
        for (int n : {45, 52, 57, 60, 64}) { ev.push_back(on(t, (float)n, 0.7f)); ev.push_back(off(t + 1.5, (float)n)); }
        t += 2.0;
        for (int k = 0; k < 24; ++k) { ev.push_back(on(t + k * 0.07, 72.f + (k % 2) * 0.f, 0.35f + 0.25f * (k % 3))); }  // roll
        save("matiere_marimba.wav", render(make(kMarimba), ev, t + 3.0));
    }
    {
        auto ph = phrase({53, 57, 60, 64, 65, 69, 72, 76}, 0.45, 0.4, 0.5f, 0.3f);
        auto ev = ph.first;
        double t = ph.second;
        for (int n : {53, 60, 64, 69}) { ev.push_back(on(t, (float)n, 0.65f)); ev.push_back(off(t + 3.5, (float)n)); }
        std::vector<float> p = make(kVibes);
        save("matiere_vibraphone.wav", render(p, ev, t + 5.0));
        p[MO::kTremRate] = 0.f;
        save("matiere_vibraphone_motor_off.wav", render(p, ev, t + 5.0));
    }
    {
        auto ph = phrase({60, 64, 67, 72, 62, 65, 69, 74, 67, 71, 74, 79, 72}, 0.28, 0.25, 0.45f, 0.4f);
        save("matiere_kalimba.wav", render(make(kKalimba), ph.first, ph.second + 3.0));
    }
    {
        std::vector<Ev> ev;
        const int ns[] = {72, 76, 79, 84, 81, 77};
        double t = 0.2;
        for (int i = 0; i < 6; ++i) { ev.push_back(on(t, (float)ns[i], 0.6f)); ev.push_back(off(t + 1.6, (float)ns[i])); t += 1.2; }
        ev.push_back(on(t, 72, 0.7f)); ev.push_back(on(t, 76, 0.6f)); ev.push_back(on(t, 79, 0.6f));
        ev.push_back(off(t + 3.0, 72)); ev.push_back(off(t + 3.0, 76)); ev.push_back(off(t + 3.0, 79));
        save("matiere_glass_harmonica.wav", render(make(kGlassHarmonica), ev, t + 5.0));
    }
    {
        std::vector<Ev> ev = {on(0.1, 57, 0.7f), on(6.0, 64, 0.5f)};
        save("matiere_singing_bowl.wav", render(make(kBowlStruck), ev, 16.0));
        std::vector<Ev> ev2 = {on(0.1, 57, 0.7f), off(7.0, 57)};
        save("matiere_singing_bowl_rubbed.wav", render(make(kBowlRubbed), ev2, 14.0));
    }
    {
        std::vector<Ev> ev = {on(0.1, 72, 0.8f), on(2.5, 67, 0.7f), on(5.0, 64, 0.75f), on(7.5, 60, 0.9f)};
        save("matiere_tubular_bell.wav", render(make(kTubular), ev, 13.0));
    }
    {
        std::vector<Ev> ev = {on(0.1, 41, 0.5f), on(5.0, 41, 0.95f)};
        save("matiere_gong.wav", render(make(kGong), ev, 14.0));
        std::vector<Ev> ev2 = {on(0.1, 60, 0.6f), on(1.2, 67, 0.8f), on(2.4, 55, 0.9f)};
        save("matiere_steel_plate.wav", render(make(kSteel), ev2, 6.0));
    }
    {
        auto ph = phrase({43, 50, 55, 59, 62, 67, 71, 74, 79, 74, 71, 67, 62, 59, 55, 50}, 0.18, 2.0, 0.45f, 0.35f);
        save("matiere_harp.wav", render(make(kHarp), ph.first, ph.second + 4.0));
    }
    {
        std::vector<Ev> ev;
        double t = 0.1;
        for (int k = 0; k < 16; ++k) { const float n = (k % 4 == 3) ? 79.f : 72.f; ev.push_back(on(t, n, 0.5f + 0.4f * (k % 2))); ev.push_back(off(t + 0.1, n)); t += 0.2; }
        save("matiere_woodblock.wav", render(make(kWoodblock), ev, t + 1.0));
        save("matiere_clave.wav", render(make(kClave), ev, t + 1.0));
    }
    {
        std::vector<Ev> ev;
        const int ns[] = {48, 55, 60, 52, 57};
        double t = 0.2;
        for (int i = 0; i < 5; ++i) { ev.push_back(on(t, (float)ns[i], 0.4f + 0.1f * i)); ev.push_back(off(t + 1.8, (float)ns[i])); t += 1.6; }
        save("matiere_breath.wav", render(make(kBreath), ev, t + 2.0));
        save("matiere_breath_open.wav", render(make(kBreathOpen), ev, t + 2.0));
    }
    {
        std::vector<Ev> ev;
        const int ns[] = {41, 45, 48, 41, 36};
        double t = 0.1;
        for (int i = 0; i < 5; ++i) { ev.push_back(on(t, (float)ns[i], 0.5f + 0.1f * i)); t += 0.7; }
        save("matiere_membrane.wav", render(make(kDrum), ev, t + 2.0));
        std::vector<Ev> ev2 = {on(0.1, 55, 0.85f), on(6.0, 50, 0.7f)};
        save("matiere_church_bell.wav", render(make(kChurchBell), ev2, 14.0));
        std::vector<Ev> ev3 = {on(0.1, 65, 0.7f), off(3.0, 65), on(3.3, 72, 0.6f), on(3.3, 76, 0.6f), off(6.5, 72), off(6.5, 76)};
        save("matiere_bowed_vibes.wav", render(make(kBowedVibes), ev3, 9.0));
    }
    {
        // every exciter on every resonator: short phrase each
        std::vector<Ev> ev;
        double t = 0.1;
        std::vector<float> p = defaults();
        p[MO::kRelease] = 1.0f;
        p[MO::kAttack] = 0.1f;
        for (int e = 0; e < MO::kNumExciters; ++e)
            for (int r = 0; r < MO::kNumResonators; ++r) {
                ev.push_back(par(t - 0.01, MO::kExciter, (float)e));
                ev.push_back(par(t - 0.01, MO::kResonator, (float)r));
                ev.push_back(on(t, 60, 0.7f)); ev.push_back(off(t + 0.6, 60));
                ev.push_back(on(t + 0.3, 67, 0.5f)); ev.push_back(off(t + 0.7, 67));
                t += 1.0;
            }
        save("matiere_grid.wav", render(p, ev, t + 1.0));
    }
    {
        // extremes: parameter sweeps on held notes, extreme pitches, stealing, fast re-strikes
        std::vector<float> p = defaults();
        std::vector<Ev> ev;
        double t = 0.1;
        ev.push_back(par(0, MO::kVoices, 2));
        for (int i = 0; i < 30; ++i) { ev.push_back(on(t, (float)(48 + (i * 5) % 30), 1.f)); t += 0.04; }
        ev.push_back(par(t, MO::kVoices, 12));
        for (int e = 0; e < MO::kNumExciters; ++e) {
            ev.push_back(par(t, MO::kExciter, (float)e));
            for (int r = 0; r < MO::kNumResonators; ++r) {
                ev.push_back(par(t, MO::kResonator, (float)r));
                for (float x : {0.f, 1.f}) {
                    for (int prm : {MO::kHardness, MO::kNoise, MO::kDuration, MO::kPressure, MO::kMaterial, MO::kDamping,
                                    MO::kInharm, MO::kPosition, MO::kPickup, MO::kSize, MO::kBright}) {
                        float val = x;
                        if (prm == MO::kInharm || prm == MO::kBright) val = x * 2.f - 1.f;
                        ev.push_back(par(t, prm, val));
                    }
                    ev.push_back(on(t, 0.f, 1.f)); ev.push_back(on(t, 127.f, 1.f)); ev.push_back(on(t, 64.f, 1.f));
                    ev.push_back(off(t + 0.08, 0.f)); ev.push_back(off(t + 0.08, 127.f)); ev.push_back(off(t + 0.08, 64.f));
                    t += 0.1;
                }
            }
        }
        for (int prm : {MO::kHardness, MO::kNoise, MO::kDuration, MO::kPressure, MO::kMaterial, MO::kDamping,
                        MO::kInharm, MO::kPosition, MO::kPickup, MO::kSize, MO::kBright})
            ev.push_back(par(t, prm, def[(size_t)prm]));
        ev.push_back(par(t, MO::kExciter, MO::kFrotte));
        ev.push_back(par(t, MO::kResonator, MO::kVerre));
        ev.push_back(par(t, MO::kAttack, 0.001f));
        ev.push_back(par(t, MO::kPressure, 1.f));
        ev.push_back(par(t, MO::kTremRate, 12.f));
        ev.push_back(par(t, MO::kTremDepth, 1.f));
        for (int k = 0; k < 12; ++k) ev.push_back(on(t + 0.01 * k, 40.f + 5.f * k, 1.f));
        for (int k = 0; k < 12; ++k) ev.push_back(off(t + 2.0, 40.f + 5.f * k));
        ev.push_back(par(t + 2.5, MO::kExciter, MO::kMarteau));
        for (int k = 0; k < 40; ++k) ev.push_back(on(t + 2.5 + k * 0.025, 66.f, (float)((k % 4) + 1) / 4.f));
        save("matiere_extremes.wav", render(p, ev, t + 5.5));
    }

    // ------------------------------------------------------------------ other rates
    std::printf("\n== Other internal rates (marimba C4 / glass harmonica A4): tuning, level\n");
    for (int sr : {44100, 96000, 192000}) {
        std::printf("  %6d Hz:", sr);
        for (const Preset* pr : {&kMarimba, &kGlassHarmonica}) {
            std::vector<float> p = make(*pr);
            const float note = pr == &kMarimba ? 60.f : 69.f;
            Out o = render(p, {on(0.0, note, 0.8f), off(1.5, note)}, 2.0, sr);
            std::vector<float> m = mono(o);
            const double fe = pnb::midiToHz(note);
            double best = fe, bestM = -1;
            for (double c = -40; c <= 40; c += 0.25) {
                const double f = fe * std::pow(2.0, c / 1200.0);
                const double mg = dftMag(m, f, 0.3, 1.4, sr);
                if (mg > bestM) { bestM = mg; best = f; }
            }
            float pk = 0; for (size_t i = 0; i < o.L.size(); ++i) pk = std::max(pk, std::fabs(o.L[i]));
            std::printf("  %s %+5.1f ct pk %5.1f dB %s", pr->name, 1200 * std::log2(best / fe), 20 * std::log10(pk + 1e-9f),
                        finiteOut(o) ? "" : "NaN!");
            if (!finiteOut(o)) ++gFailures;
        }
        std::printf("\n");
    }

    // ------------------------------------------------------------------ CPU
    std::printf("\n== CPU\n");
    {
        struct Case { const Preset* pr; int voices; };
        for (Case c : {Case{&kGong, 12}, Case{&kVibes, 8}, Case{&kGlassHarmonica, 8}, Case{&kBreath, 8}}) {
            std::vector<float> p = make(*c.pr);
            p[MO::kModes] = 64;
            p[MO::kVoices] = (float)c.voices;
            p[MO::kRelease] = 10.f;
            p[MO::kDamping] = 0.1f;
            std::vector<Ev> ev;
            for (int i = 0; i < c.voices; ++i) ev.push_back(on(0.01 * i, 48.f + 3.f * i, 0.8f));
            for (int r = 1; r < 5; ++r)
                for (int i = 0; i < c.voices; ++i) ev.push_back(on(r * 2.0 + 0.01 * i, 48.f + 3.f * i, 0.7f));
            const double secs = 10.0;
            Out o = render(p, ev, secs);
            std::printf("  %-16s %2d voices x 64 modes: %.2f %% of one core\n", c.pr->name, c.voices, 100.0 * o.cpu / secs);
        }
    }

    std::printf("\n%s (%d issue%s)\n", gFailures ? "FAILURES" : "ALL OK", gFailures, gFailures == 1 ? "" : "s");
    return gFailures ? 1 : 0;
}
