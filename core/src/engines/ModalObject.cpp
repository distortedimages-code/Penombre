// Penombre — "Matière" : objets physiques (excitateur -> résonateur modal). See ModalObject.h.
#include "ModalObject.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace pnb {
namespace matiere {
namespace {

constexpr float kLn1000 = 6.907755f;

inline uint32_t hash32(uint32_t x) {
    x ^= x >> 16; x *= 0x7feb352du;
    x ^= x >> 15; x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}
inline float hashUni(uint32_t x) { return (float)(hash32(x) >> 8) * (1.f / 16777216.f); }

/// Smoothed magnitude envelope of a unit-area raised-cosine contact pulse (u = f * Tc), no nulls.
inline float rcEnv(float u) {
    const float u2 = u * u;
    return 1.f / std::sqrt(1.f + 1.29f * u2 + 2.2f * u2 * u2 * u2);
}

// --- beam mode shapes (numerically stable forms, normalised to +-1 at the free end) ---------------
// free-free beam, x in [0, 1]
double freeFreeShape(double b, double x) {
    const double y = b * x;
    const double eb = std::exp(-b);
    const double oms = -eb - std::sin(b) + std::cos(b);                       // (1 - sigma) * (sinh b - sin b)
    const double t1 = oms * std::exp(y - b) * 2.0 / (1.0 - eb * eb - 2.0 * std::sin(b) * eb);
    const double sinhb = 0.5 * (1.0 / eb - eb);
    const double sigma = 1.0 - oms / (sinhb - std::sin(b));
    const double phi = 0.5 * (t1 + (1.0 + sigma) * std::exp(-y)) + std::cos(y) - sigma * std::sin(y);
    return 0.5 * phi;
}
// clamped (x = 0) - free (x = 1) beam
double clampedFreeShape(double b, double x) {
    const double y = b * x;
    const double eb = std::exp(-b);
    const double oms = -eb + std::sin(b) - std::cos(b);
    const double t1 = oms * std::exp(y - b) * 2.0 / (1.0 - eb * eb + 2.0 * std::sin(b) * eb);
    const double sinhb = 0.5 * (1.0 / eb - eb);
    const double sigma = 1.0 - oms / (sinhb + std::sin(b));
    const double phi = 0.5 * (t1 + (1.0 + sigma) * std::exp(-y)) - std::cos(y) + sigma * std::sin(y);
    return 0.5 * phi;
}
double betaFreeFree(int k) {  // k = 0..
    static const double t[5] = {4.730041, 7.853205, 10.995608, 14.137165, 17.278760};
    return k < 5 ? t[k] : (2.0 * k + 3.0) * kPiD * 0.5;
}
double betaClampedFree(int k) {
    static const double t[5] = {1.875104, 4.694091, 7.854757, 10.995541, 14.137168};
    return k < 5 ? t[k] : (2.0 * k + 1.0) * kPiD * 0.5;
}

// --- circular membrane ---------------------------------------------------------------------------
double besselJ(int m, double x) {
    // power series, adequate in double precision for x < ~25
    const double h = 0.5 * x;
    double term = 1.0;
    for (int i = 1; i <= m; ++i) term *= h / (double)i;
    double sum = term;
    const double h2 = h * h;
    for (int k = 1; k < 80; ++k) {
        term *= -h2 / ((double)k * (double)(k + m));
        sum += term;
        if (std::fabs(term) < 1e-17 * std::fabs(sum) && k > 4) break;
    }
    return sum;
}
struct BesselZero { int m; double j; };
// zeros j_{m,n} of J_m, sorted ascending (ideal circular membrane modes)
const BesselZero kBesselZeros[] = {
    {0, 2.4048}, {1, 3.8317}, {2, 5.1356}, {0, 5.5201}, {3, 6.3802}, {1, 7.0156}, {4, 7.5883}, {2, 8.4172},
    {0, 8.6537}, {5, 8.7715}, {3, 9.7610}, {6, 9.9361}, {1, 10.1735}, {4, 11.0647}, {7, 11.0864}, {2, 11.6198},
    {0, 11.7915}, {8, 12.2251}, {5, 12.3386}, {3, 13.0152}, {1, 13.3237}, {9, 13.3543}, {6, 13.5893}, {4, 14.3725},
    {10, 14.4755}, {2, 14.7960}, {7, 14.8213}, {0, 14.9309}, {11, 15.5898}, {5, 15.7002}, {8, 16.0378}, {3, 16.2235},
    {1, 16.4706}, {12, 16.6983}, {6, 17.0038}, {9, 17.2412}, {4, 17.6160}, {13, 17.8014}, {2, 17.9598}, {0, 18.0711},
    {7, 18.2876}, {10, 18.4335}, {14, 18.9000}, {5, 19.1960}, {3, 19.4094}, {8, 19.5545}, {1, 19.6159}, {11, 19.6160},
    {15, 19.9944}, {6, 20.3208}, {9, 20.8070}, {4, 20.8269}, {12, 20.7899}, {2, 21.1170}, {0, 21.2116}, {16, 21.0851},
    {7, 21.6415}, {13, 21.9562}, {10, 22.0470}, {5, 22.2178}, {17, 22.1725}, {3, 22.5827}, {1, 22.7601}, {8, 22.9452}};
constexpr int kNumMembrane = (int)(sizeof(kBesselZeros) / sizeof(kBesselZeros[0]));

// --- church bell partials relative to the prime (hum, prime, tierce, quint, nominal, ...) --------
struct BellPartial { float r, a, d; int m; };
const BellPartial kBell[] = {
    {0.500f, 0.55f, 0.22f, 2}, {1.000f, 0.70f, 0.45f, 2}, {1.183f, 0.85f, 0.55f, 2}, {1.506f, 0.30f, 0.75f, 3},
    {2.000f, 1.00f, 0.80f, 3}, {2.514f, 0.50f, 0.95f, 3}, {2.662f, 0.30f, 1.00f, 4}, {3.011f, 0.36f, 1.05f, 4},
    {3.360f, 0.22f, 1.10f, 4}, {4.000f, 0.26f, 1.15f, 5}, {4.240f, 0.18f, 1.20f, 5}, {4.840f, 0.16f, 1.25f, 5},
    {5.330f, 0.15f, 1.30f, 6}, {5.700f, 0.11f, 1.35f, 6}, {6.660f, 0.10f, 1.40f, 6}, {7.250f, 0.08f, 1.45f, 7},
    {8.000f, 0.08f, 1.50f, 7}, {8.520f, 0.06f, 1.55f, 7}, {9.330f, 0.05f, 1.60f, 8}, {10.06f, 0.05f, 1.65f, 8},
    {10.90f, 0.04f, 1.70f, 8}, {12.03f, 0.04f, 1.75f, 9}, {13.12f, 0.03f, 1.80f, 9}, {14.30f, 0.03f, 1.85f, 9}};
constexpr int kNumBell = (int)(sizeof(kBell) / sizeof(kBell[0]));

// tuned (undercut) marimba / vibraphone bar: 1 : 4 : 10 then the untuned upper bending modes
const float kTunedBar[] = {1.f, 3.99f, 9.95f, 17.4f, 25.8f, 35.6f, 46.6f, 59.0f, 72.9f, 88.1f, 104.8f, 122.9f};

struct Mat { float t60, q, fh; };
const Mat kWood = {0.9f, 1.0f, 2500.f};
const Mat kMetal = {7.0f, 0.35f, 4000.f};
const Mat kGlass = {5.0f, 0.25f, 9000.f};

constexpr float kFrictionCal = 1.0f;  // friction output calibration
constexpr float kImpulseCal = 1.45f;  // struck / plucked output calibration
constexpr float kSustainCeil = 0.3f;  // leveller ceiling of the sustained exciters at velocity 0.8
constexpr float kBowSpeed = 0.15f;     // bow / finger speed at full velocity (model units)
constexpr float kBowY = 1.5f;          // friction: admittance at resonance of the best-coupled mode ...
constexpr float kBowK0 = 30.0f;        // ... plus this gain-bandwidth term (1/s)

}  // namespace
}  // namespace matiere

using namespace matiere;

struct ModalObject::ModeSet {
    int count = 0;
    float ratio[kMaxRes];  // frequency ratio to the played pitch
    float ws[kMaxRes];     // excitation-point mode shape
    float wp[kMaxRes];     // pickup weight
    float wb[kMaxRes];     // base amplitude / radiation weight
    float dk[kMaxRes];     // decay factor relative to the material law
    float tr[kMaxRes];     // tremolo (resonator tube) weight
};

// ---------------------------------------------------------------------------------------------
void ModalObject::addParams(ParamBuilder& b) {
    b.setSection("Excitateur");
    const int ex = b.choice("exciter", "Excitateur", {"Maillet", "Marteau", "Pincé", "Souffle", "Frotté", "Impulsion"}, 0);
    const int ha = b.f("hardness", "Dureté", 0.f, 1.f, 0.5f);
    const int no = b.f("noise", "Bruit", 0.f, 1.f, 0.2f);
    const int du = b.f("duration", "Durée", 0.f, 1.f, 0.5f);
    const int pr = b.f("pressure", "Pression", 0.f, 1.f, 0.5f);
    const int at = b.f("attack", "Attaque", 0.001f, 4.f, 0.08f, 0.3f, "s");
    const int re = b.f("release", "Relâche", 0.01f, 10.f, 3.f, 0.4f, "s");
    const int vt = b.f("velotimbre", "Vélo→timbre", 0.f, 1.f, 0.5f);
    b.setSection("Résonateur");
    const int rs = b.choice("resonator", "Résonateur",
                            {"Corde", "Barre", "Barre accordée", "Lame", "Tube ouvert", "Tube fermé", "Membrane",
                             "Plaque", "Cloche", "Verre"},
                            2);
    const int ma = b.f("material", "Matériau", 0.f, 1.f, 0.2f);
    const int da = b.f("damping", "Amorti", 0.f, 1.f, 0.4f);
    const int in = b.f("inharm", "Inharmonie", -1.f, 1.f, 0.f);
    const int po = b.f("position", "Position", 0.f, 1.f, 0.7f);
    const int pk = b.f("pickup", "Micro", 0.f, 1.f, 0.2f);
    const int si = b.f("size", "Taille", 0.f, 1.f, 0.5f);
    const int mo = b.i("modes", "Modes", 8, kMaxRes, 40);
    const int br = b.f("bright", "Brillance", -1.f, 1.f, 0.f);
    b.setSection("Mouvement");
    const int tr = b.f("tremrate", "Trémolo", 0.f, 12.f, 0.f, 0.6f, "Hz");
    const int td = b.f("tremdepth", "Profondeur", 0.f, 1.f, 0.5f);
    const int wi = b.f("width", "Largeur", 0.f, 1.f, 0.6f);
    const int vo = b.i("voices", "Voix", 1, kMaxVoices, 8);
    (void)ex; (void)ha; (void)no; (void)du; (void)pr; (void)at; (void)re; (void)vt; (void)rs; (void)ma; (void)da;
    (void)in; (void)po; (void)pk; (void)si; (void)mo; (void)br; (void)tr; (void)td; (void)wi; (void)vo;
}
static_assert(ModalObject::kNumParams == 21, "parameter count");

ModalObject::ModalObject() {
    std::memset(bRe_, 0, sizeof(bRe_)); std::memset(bIm_, 0, sizeof(bIm_));
    std::memset(bCr_, 0, sizeof(bCr_)); std::memset(bCi_, 0, sizeof(bCi_)); std::memset(bIn_, 0, sizeof(bIn_));
}

void ModalObject::prepare(double sampleRate, int maxBlock) {
    (void)maxBlock;
    sr_ = (float)sampleRate;
    agcRel_ = 1.f / (0.4f * sr_);
    voices_.assign(kPool, Voice());
    for (auto& v : voices_) v.env.prepare(sr_);
    tremDepthS_.setTime(0.05f, sr_);
    widthS_.setTime(0.05f, sr_);
    bodyS_.setTime(0.05f, sr_);
    dcL_.prepare(sr_, 8.f);
    dcR_.prepare(sr_, 8.f);
    bodySize_ = -1.f;
    rebuildBody();
    reset();
}

void ModalObject::reset() {
    for (auto& v : voices_) {
        v.active = v.held = v.fading = false;
        v.nRes = v.nPad = 0;
        v.excPos = v.excLen = 0;
        v.nbEnv = 0.f;
        v.env.kill();
    }
    std::memset(bRe_, 0, sizeof(bRe_));
    std::memset(bIm_, 0, sizeof(bIm_));
    lowL_.reset(); lowR_.reset();
    dcL_.reset(); dcR_.reset();
    tremPhase_ = 0.f;
}

void ModalObject::setParams(const float* p) {
    exciter_ = (int)clampf(p[kExciter], 0.f, (float)(kNumExciters - 1));
    hardness_ = clampf(p[kHardness], 0.f, 1.f);
    noise_ = clampf(p[kNoise], 0.f, 1.f);
    duration_ = clampf(p[kDuration], 0.f, 1.f);
    pressure_ = clampf(p[kPressure], 0.f, 1.f);
    attack_ = clampf(p[kAttack], 0.001f, 4.f);
    release_ = clampf(p[kRelease], 0.01f, 10.f);
    veloTimbre_ = clampf(p[kVeloTimbre], 0.f, 1.f);
    resonator_ = (int)clampf(p[kResonator], 0.f, (float)(kNumResonators - 1));
    material_ = clampf(p[kMaterial], 0.f, 1.f);
    damping_ = clampf(p[kDamping], 0.f, 1.f);
    inharm_ = clampf(p[kInharm], -1.f, 1.f);
    position_ = clampf(p[kPosition], 0.f, 1.f);
    pickup_ = clampf(p[kPickup], 0.f, 1.f);
    size_ = clampf(p[kSize], 0.f, 1.f);
    modes_ = (int)clampf(p[kModes], 8.f, (float)kMaxRes);
    bright_ = clampf(p[kBright], -1.f, 1.f);
    tremRate_ = clampf(p[kTremRate], 0.f, 12.f);
    tremDepth_ = clampf(p[kTremDepth], 0.f, 1.f);
    width_ = clampf(p[kWidth], 0.f, 1.f);
    numVoices_ = (int)clampf(p[kVoices], 1.f, (float)kMaxVoices);
    if (std::fabs(size_ - bodySize_) > 0.002f) rebuildBody();
    // envelopes of held sustained voices follow attack / release changes
    for (auto& v : voices_)
        if (v.active && (v.exciter == kSouffle || v.exciter == kFrotte)) {
            if (v.env.att != std::max(attack_, 0.0005f) || v.env.rel != std::max(release_, 0.001f))
                v.env.set(attack_, 0.3f, 1.f, release_);
        }
}

void ModalObject::rebuildBody() {
    static const float kF[kBodyModes] = {82.f, 117.f, 163.f, 228.f, 305.f, 412.f, 548.f, 730.f};
    static const float kQ[kBodyModes] = {6.f, 8.f, 9.f, 10.f, 11.f, 12.f, 13.f, 14.f};
    static const float kG[kBodyModes] = {1.f, 0.9f, 0.8f, 0.7f, 0.55f, 0.45f, 0.35f, 0.3f};
    const float scale = std::exp2((0.5f - size_) * 1.2f);
    for (int i = 0; i < kBodyModes; ++i) {
        const float f = std::min(kF[i] * scale, 0.45f * sr_);
        const float a = kPi * f / kQ[i];
        const float rad = std::exp(-a / sr_);
        const float w = kTwoPi * f / sr_;
        bCr_[i] = rad * std::cos(w);
        bCi_[i] = rad * std::sin(w);
        bIn_[i] = 2.f * (1.f - rad) * kG[i];
    }
    const float shelfDb = (size_ - 0.5f) * 8.f;
    lowL_.set(Biquad::LowShelf, 220.f, 0.6f, shelfDb, sr_);
    lowR_.set(Biquad::LowShelf, 220.f, 0.6f, shelfDb, sr_);
    bodySize_ = size_;
}

// ---------------------------------------------------------------------------------------------
float ModalObject::materialAlpha(float hz) const {
    // interpolate wood (0) -> metal (0.5) -> glass (1)
    const float m = material_;
    const Mat& a = m < 0.5f ? kWood : kMetal;
    const Mat& b = m < 0.5f ? kMetal : kGlass;
    const float u = m < 0.5f ? m * 2.f : (m - 0.5f) * 2.f;
    const float t60 = std::exp(lerpf(std::log(a.t60), std::log(b.t60), u));
    const float q = lerpf(a.q, b.q, u);
    const float fh = std::exp(lerpf(std::log(a.fh), std::log(b.fh), u));
    const float f = std::max(hz, 10.f);
    const float shape = (std::pow(f / 440.f, q) + (f / fh) * (f / fh)) / (1.f + (440.f / fh) * (440.f / fh));
    const float dampScale = std::exp2((damping_ - 0.4f) * 6.f);
    const float sizeScale = std::exp2(-(size_ - 0.5f) * 1.5f);
    return kLn1000 / t60 * shape * dampScale * sizeScale;
}

float ModalObject::materialT60(float hz) const { return kLn1000 / materialAlpha(hz); }

void ModalObject::buildModes(float note, ModeSet& ms) const {
    const int capQ = quality_ <= 0 ? 32 : kMaxRes;
    const int N = std::min(modes_, capQ);
    const float stretch = 1.f + 0.08f * inharm_;
    const uint32_t key = (uint32_t)(std::lround(note * 8.f) + 977) * 2654435761u;
    int c = 0;
    auto blendPick = [](float shape) { return 0.4f + 0.6f * shape; };
    auto push = [&](float r, float ws, float wp, float wb, float dk, float tr) {
        if (c >= N) return;
        ms.ratio[c] = r; ms.ws[c] = ws; ms.wp[c] = wp; ms.wb[c] = wb; ms.dk[c] = dk; ms.tr[c] = tr;
        ++c;
    };
    const float pos = position_, pick = pickup_;
    switch (resonator_) {
        case kCorde: {
            const float B = 2e-4f * std::pow(50.f, inharm_);
            const float xs = 0.03f + 0.47f * pos, xp = 0.03f + 0.47f * (1.f - pick);
            for (int n = 1; c < N && n <= kMaxRes; ++n) {
                const float nf = (float)n;
                const float r = nf * std::sqrt((1.f + B * nf * nf) / (1.f + B));
                push(r, std::sin(kPi * nf * xs), 0.25f + 0.75f * std::sin(kPi * nf * xp), 1.f, 1.f, n == 1 ? 1.f : 0.2f);
            }
        } break;
        case kBarre:
        case kBarreAccordee: {
            const double xs = 0.5 * pos, xp = 0.5 * pick;
            const double b1 = betaFreeFree(0);
            const bool tuned = resonator_ == kBarreAccordee;
            for (int k = 0; c < N && k < kMaxRes; ++k) {
                const double bk = betaFreeFree(k);
                float r;
                if (!tuned) r = (float)((bk / b1) * (bk / b1));
                else if (k < 12) r = kTunedBar[k];
                else r = kTunedBar[11] * std::pow((float)(k + 1) / 12.f, 2.f);
                r = std::pow(r, stretch);
                const float ws = (float)freeFreeShape(bk, xs);
                const float wp = blendPick((float)freeFreeShape(bk, xp));
                float wb = 1.f, dk = 1.f;
                if (tuned && k == 0) { wb = 1.6f; dk = 1.25f; }  // resonator tube under the bar
                push(r, ws, wp, wb, dk, k == 0 ? 1.f : (k == 1 ? 0.3f : 0.1f));
            }
        } break;
        case kLame: {
            const double xs = 0.25 + 0.75 * pos, xp = 0.25 + 0.75 * (1.0 - pick);
            const double b1 = betaClampedFree(0);
            for (int k = 0; c < N && k < kMaxRes; ++k) {
                const double bk = betaClampedFree(k);
                const float r = std::pow((float)((bk / b1) * (bk / b1)), stretch);
                push(r, (float)clampedFreeShape(bk, xs), blendPick((float)clampedFreeShape(bk, xp)), 1.f, 1.f,
                     k == 0 ? 1.f : 0.15f);
            }
        } break;
        case kTubeOuvert:
        case kTubeFerme: {
            const bool closed = resonator_ == kTubeFerme;
            const float xs = 0.45f * pos, xp = 0.45f * pick;
            for (int n = 1; c < N && n <= kMaxRes; ++n) {
                const float h = closed ? (float)(2 * n - 1) : (float)n;
                const float r = std::pow(h / (1.f + 0.003f * (float)(n - 1)), stretch);
                const float arg = closed ? kPi * h * xs * 0.5f : kPi * h * xs;
                const float argp = closed ? kPi * h * xp * 0.5f : kPi * h * xp;
                push(r, std::cos(arg), blendPick(std::cos(argp)), 1.f / std::sqrt(h), 1.f, n == 1 ? 1.f : 0.2f);
            }
        } break;
        case kMembrane: {
            const double rs = 0.92 * (1.0 - pos), rp = 0.92 * pick;
            const double j01 = kBesselZeros[0].j;
            const double thp = 0.6;  // pickup angle
            for (int k = 0; c < N && k < kNumMembrane; ++k) {
                const int m = kBesselZeros[k].m;
                const double j = kBesselZeros[k].j;
                double mx = 0.0;
                for (int s = 0; s <= 24; ++s) mx = std::max(mx, std::fabs(besselJ(m, j * s / 24.0)));
                const float ws = (float)(besselJ(m, j * rs) / mx);
                const float wp = blendPick((float)(besselJ(m, j * rp) / mx * std::cos(m * thp)));
                const float r = std::pow((float)(j / j01), stretch);
                push(r, ws, wp, 1.f, k == 0 ? 2.5f : 1.f, k == 0 ? 1.f : 0.2f);
            }
        } break;
        case kPlaque: {
            // simply supported rectangular plate, aspect 1.37 : f ~ m^2 + (n/a)^2
            const float a = 1.37f;
            float rr[144]; int mm[144], nn[144]; int cnt = 0;
            for (int m = 1; m <= 12; ++m)
                for (int n = 1; n <= 12; ++n) {
                    rr[cnt] = ((float)(m * m) + (float)(n * n) / (a * a)) / (1.f + 1.f / (a * a));
                    mm[cnt] = m; nn[cnt] = n; ++cnt;
                }
            // selection sort of the lowest N modes
            const float xs = 0.08f + 0.40f * pos, ys = 0.11f + 0.35f * pos;
            const float xp = 0.12f + 0.33f * pick, yp = 0.17f + 0.29f * pick;
            for (int i = 0; i < cnt && c < N; ++i) {
                int best = i;
                for (int j = i + 1; j < cnt; ++j) if (rr[j] < rr[best]) best = j;
                std::swap(rr[i], rr[best]); std::swap(mm[i], mm[best]); std::swap(nn[i], nn[best]);
                const float m = (float)mm[i], n = (float)nn[i];
                const float ws = std::sin(kPi * m * xs) * std::sin(kPi * n * ys);
                const float wp = blendPick(std::sin(kPi * m * xp) * std::sin(kPi * n * yp));
                push(std::pow(rr[i], stretch), ws, wp, 1.f, 1.f, i == 0 ? 1.f : 0.2f);
            }
        } break;
        case kCloche:
        case kVerre: {
            // axisymmetric shells: every mode is a degenerate pair split by small asymmetries -> beating
            const bool glass = resonator_ == kVerre;
            const float th0 = hashUni(key + 11u) * kPi;     // asymmetry orientation (per key)
            const float ths = 0.f, thp = pick * kPi * 0.5f; // strike / pickup angles
            const float pw = (pos - 0.5f) * 1.2f;           // strike height: tilts the partial balance
            for (int k = 0; c + 1 < N; ++k) {
                float r, amp, dk; int m;
                if (glass) {
                    const float n = (float)(k + 2);
                    const float R = n * (n * n - 1.f) / std::sqrt(n * n + 1.f);
                    r = R / 2.683282f;
                    amp = std::pow(r, -0.35f);
                    dk = 1.f + 0.04f * (float)k;
                    m = k + 2;
                } else {
                    if (k < kNumBell) { r = kBell[k].r; amp = kBell[k].a; dk = kBell[k].d; m = kBell[k].m; }
                    else {
                        r = kBell[kNumBell - 1].r * std::pow((float)(k + 1) / (float)kNumBell, 1.3f);
                        amp = 0.03f * (float)kNumBell / (float)(k + 1); dk = 1.9f; m = 9 + (k - kNumBell) / 3;
                    }
                }
                if (r > 400.f) break;
                r = std::pow(r, stretch);
                amp *= std::pow(std::max(r, 0.25f), pw * 0.5f);
                // split of the degenerate pair (Hz-ish relative): a few tenths of a percent
                const float split = (glass ? 0.0007f : 0.0012f) * (0.3f + hashUni(key + 31u * (uint32_t)k)) ;
                const float mf = (float)m;
                const float sc = std::cos(mf * (ths - th0)), ss = std::sin(mf * (ths - th0));
                const float pc = std::cos(mf * (thp - th0)), psn = std::sin(mf * (thp - th0));
                const float trw = k <= (glass ? 0 : 1) ? 1.f : 0.2f;
                push(r * (1.f - split), sc, 0.3f + 0.7f * pc, amp, dk, trw);
                push(r * (1.f + split), ss, 0.3f * (ss >= 0.f ? 1.f : -1.f) + 0.7f * psn, amp, dk * 1.05f, trw);
            }
        } break;
        default: break;
    }
    ms.count = c;
}

int ModalObject::modeRatios(float note, float* ratios, int maxCount) const {
    ModeSet ms;
    buildModes(note, ms);
    const int n = std::min(ms.count, maxCount);
    for (int i = 0; i < n; ++i) ratios[i] = ms.ratio[i];
    return n;
}

int ModalObject::activeVoices() const {
    int n = 0;
    for (const auto& v : voices_) n += v.active ? 1 : 0;
    return n;
}
int ModalObject::activeResonators() const {
    int n = 0;
    for (const auto& v : voices_) if (v.active) n += v.nRes;
    return n;
}

// ---------------------------------------------------------------------------------------------
void ModalObject::setupVoice(Voice& v, float note, float vel, bool keepState) {
    float oldRe[kMaxRes], oldIm[kMaxRes], oldCm[kMaxRes];
    short slotOf[kMaxRes];
    for (int i = 0; i < kMaxRes; ++i) slotOf[i] = -1;
    if (keepState)
        for (int i = 0; i < v.nRes; ++i) {
            slotOf[v.rid[i]] = (short)i;
            oldRe[i] = v.re[i]; oldIm[i] = v.im[i]; oldCm[i] = v.cm[i];
        }

    ModeSet ms;
    buildModes(note, ms);
    const float f1 = midiToHz(note);
    const int ex = exciter_;
    const float vt = veloTimbre_;
    const float v8 = std::max(vel, 0.02f);

    // contact time (ms) and sharp-peak share of the force pulse
    auto contact = [&](float vv, float& tcMs, float& h) {
        const float dur = std::exp2((duration_ - 0.5f) * 2.f);
        h = 0.f;
        switch (ex) {
            case kMaillet:  // yarn / rubber / hard plastic mallet: 6 ms .. 0.36 ms
                tcMs = 6.f * std::pow(0.06f, hardness_) * dur * std::pow(vv / 0.6f, -0.7f * vt);
                h = 0.25f * vt * vv * vv * (0.3f + hardness_);
                break;
            case kMarteau:  // metal / hard wood hammer: 1.2 ms .. 0.06 ms, sharp force peak
                tcMs = 1.2f * std::pow(0.05f, hardness_) * dur * std::pow(vv / 0.6f, -0.4f * vt);
                h = 0.12f + 0.2f * vt * vv * vv;
                break;
            case kPince:  // finger flesh .. nail / plectrum
                tcMs = 2.5f * std::pow(0.03f, hardness_) * std::exp2((duration_ - 0.5f) * 1.5f) *
                       std::pow(vv / 0.6f, -0.3f * vt);
                break;
            case kImpulsion:
            default:
                tcMs = lerpf(0.8f, 0.0f, hardness_) * dur;
                break;
        }
        tcMs = clampf(tcMs, 0.f, 30.f);
    };
    const bool impulsive = (ex == kMaillet || ex == kMarteau || ex == kPince || ex == kImpulsion);
    float tc = 0.f, h = 0.f, tcR = 0.f, hR = 0.f;
    if (impulsive) { contact(v8, tc, h); contact(0.8f, tcR, hR); }
    const float T1 = tc * 0.001f, T2 = T1 * 0.28f, T1r = tcR * 0.001f, T2r = T1r * 0.28f;
    const float tauS = std::max(0.3f, T1 / 8.2f * sr_);
    const float rDrv = std::exp(-1.f / tauS);

    const float nyq = 0.45f * sr_;
    const float tiltExp = 0.5f * bright_;
    // contact noise colour (a soft mallet also makes a soft noise)
    float fcN = 1500.f * std::pow(8.f, hardness_);
    if (ex == kMaillet && T1 > 0.f) fcN = std::min(fcN, 1.5f / T1);
    if (ex == kMarteau && T1 > 0.f) fcN = std::min(fcN, 4.f / T1);
    if (ex == kImpulsion) fcN = 20000.f;
    const float fcBreath = 250.f * std::pow(48.f, hardness_);
    float E[kMaxRes], outw[kMaxRes], Nc[kMaxRes];
    double sumA = 0.0, sumA2 = 0.0, sumRms2 = 0.0, maxF = 0.0, sumS = 0.0, sumN2 = 0.0;
    // near-degenerate modes (bell / glass doublets) beat: their joint amplitude is the maximum of their
    // decaying beat envelope over the first second
    float gA[4], gW[4], gAl[4];
    int gN = 0;
    auto flushGroup = [&]() {
        if (gN == 0) return;
        double G = std::fabs(gA[0]), s0 = gA[0];
        if (gN > 1) {
            float dwMax = 0.f;
            for (int m = 1; m < gN; ++m) { s0 += gA[m]; dwMax = std::max(dwMax, std::fabs(gW[m] - gW[0])); }
            const float T = std::min(1.f, kPi / std::max(dwMax, 1e-3f));
            G = 0.0;
            for (int j = 0; j <= 16; ++j) {
                const float t = T * (float)j / 16.f;
                double re = 0.0, im = 0.0;
                for (int m = 0; m < gN; ++m) {
                    const float d = gA[m] * std::exp(-gAl[m] * t), ph = (gW[m] - gW[0]) * t;
                    re += d * std::cos(ph);
                    im += d * std::sin(ph);
                }
                G = std::max(G, std::sqrt(re * re + im * im));
            }
        }
        sumA += G;
        sumA2 += G * G;
        sumS += s0;
        gN = 0;
    };
    for (int k = 0; k < ms.count; ++k) {
        const float f = f1 * ms.ratio[k];
        if (f >= nyq) continue;
        if (f < 8.f) continue;
        float e = 1.f, er = 1.f;
        if (impulsive) {
            e = (1.f - h) * rcEnv(f * T1) + h * rcEnv(f * T2);
            er = (1.f - hR) * rcEnv(f * T1r) + hR * rcEnv(f * T2r);
            if (ex == kPince) { const float ir = 1.f / std::max(ms.ratio[k], 0.25f); e *= ir; er *= ir; }
        }
        const float tilt = clampf(std::pow(std::max(ms.ratio[k], 0.1f), tiltExp), 0.1f, 6.f);
        const float ow = ms.wp[k] * ms.wb[k] * tilt;
        const float a = ms.ws[k] * er * ow;
        const float nc = 1.f / std::sqrt(1.f + (f / fcN) * (f / fcN));
        const float an = 0.5f * noise_ * ms.ws[k] * nc * ow;  // contact-noise share (random phase)
        if (gN > 0 && (gN == 4 || std::fabs(f / (gW[0] / kTwoPi) - 1.f) >= 0.012f)) flushGroup();
        gA[gN] = a; gW[gN] = kTwoPi * f; gAl[gN] = materialAlpha(f) * ms.dk[k];
        ++gN;
        sumA2 += (double)an * an;
        sumN2 += (double)an * an;
        const float af = ms.ws[k] * ow * (ex == kPince ? 1.f / std::max(ms.ratio[k], 0.25f) : 1.f);
        maxF = std::max(maxF, (double)std::fabs(af));
        const float cb = 1.f / std::sqrt(1.f + (f / fcBreath) * (f / fcBreath));
        sumRms2 += (double)(ms.ws[k] * ow * cb) * (ms.ws[k] * ow * cb);
        E[k] = e; outw[k] = ow; Nc[k] = nc;
    }
    flushGroup();

    // level normalisation (peak about -12 dBFS at velocity 0.8)
    float norm = 1.f;
    const float trim[kNumResonators] = {0.9f, 1.f, 1.f, 0.9f, 1.f, 1.f, 1.f, 0.85f, 0.9f, 1.f};
    if (impulsive) {
        // between the coherent sum and an incoherent one; at least the signed sum (all modes start as
        // cosines after a short strike: a pluck of a many-mode low note really peaks at |sum a|)
        double est = std::sqrt(std::max(1e-12, sumA * 1.8 * std::sqrt(sumA2)));
        est = std::max(est, 0.85 * std::fabs(sumS));
        est = std::max(est, 2.2 * std::sqrt(sumN2));  // a loud contact noise alone (random phases)
        // a mallet far too soft for this pitch just sounds soft: when even the strongest mode is reduced
        // by more than 18 dB by the contact spectrum, stop compensating
#ifdef MO_DEBUG
        std::fprintf(stderr, "sumA %.4g rms %.4g sumS %.4g sqrtN2 %.4g maxF %.4g est %.4g ", sumA, std::sqrt(sumA2), sumS, std::sqrt(sumN2), maxF, est);
#endif
        est = std::max(est, 0.125 * maxF);
        // measured: centre-panned peak ~3 dB under the estimate, ~0.6 dB/octave droop towards the treble
        const float tiltDb = clampf(0.6f * (note - 60.f) / 12.f, -3.f, 3.f);
        norm = (float)(0.25 * kImpulseCal / est) * dbToGain(tiltDb) * (ex == kMarteau ? 0.9f : 1.f);
    } else if (ex == kSouffle) {
        norm = (float)(0.13 / std::max(1e-6, std::sqrt(sumRms2 * 0.5)));
    }
    norm *= trim[resonator_];

    // friction: the loop locks on the mode nearest the played pitch (if the bow point couples to it),
    // else on the best coupled low mode; only that mode and its near-harmonics feed the friction back,
    // the other modes are driven by the force but cannot win the competition (no screeching partials)
    float bwMax = 0.f, alphaBest = 1.f, bowK0 = kBowK0;
    int jBest = -1;
    if (ex == kFrotte) {
        float bestScore = 0.f;
        for (int k = 0; k < ms.count && k < 8; ++k) {
            const float f = f1 * ms.ratio[k];
            if (f >= nyq || f < 8.f) continue;
            bwMax = std::max(bwMax, std::fabs(ms.ws[k]));
        }
        float bestDist = 1e9f;
        for (int k = 0; k < ms.count && k < 8; ++k) {
            const float f = f1 * ms.ratio[k];
            if (f >= nyq || f < 8.f || std::fabs(ms.ws[k]) < 0.2f * bwMax) continue;
            const float dist = std::fabs(std::log(ms.ratio[k]));
            if (dist < bestDist - 0.01f) { bestDist = dist; jBest = k; }
        }
        if (jBest < 0 || bestDist > 0.12f) {
            jBest = -1;
            for (int k = 0; k < ms.count && k < 8; ++k) {
                const float f = f1 * ms.ratio[k];
                if (f >= nyq || f < 8.f) continue;
                const float sc = ms.ws[k] * ms.ws[k] / (materialAlpha(f) * ms.dk[k]);
                if (sc > bestScore) { bestScore = sc; jBest = k; }
            }
        }
        if (jBest >= 0) {
            const float fb = f1 * ms.ratio[jBest];
            alphaBest = materialAlpha(fb) * ms.dk[jBest];
            // the friction pulls the pitch by ~ K / omega: less gain-bandwidth in the bass (slower speaking)
            bowK0 = kBowK0 * std::min(1.f, std::pow(fb / 262.f, 0.75f));
        }
        // stick-slip limit: modal velocity at the friction point ~ bow velocity
        const float vRef = kBowSpeed * (0.35f + 0.65f * 0.8f);
        // the locked mode and its doublet partner(s) move together, a_k ~ ws_k: friction-point velocity
        // U = A sum ws^2 / bwMax and output = A sum outw ws (bounded against pickup cancellation)
        if (jBest >= 0) {
            double sw2 = 0.0, swo = 0.0, swoAbs = 0.0;
            for (int k = 0; k < ms.count; ++k) {
                const float f = f1 * ms.ratio[k];
                if (f >= nyq || f < 8.f || std::fabs(ms.ratio[k] / ms.ratio[jBest] - 1.f) >= 0.012f) continue;
                sw2 += (double)ms.ws[k] * ms.ws[k];
                swo += (double)ms.ws[k] * outw[k];
                swoAbs += std::fabs((double)ms.ws[k] * outw[k]);
            }
            const double den = std::max({std::fabs(swo), 0.25 * swoAbs, 1e-9}) * vRef * std::max(bwMax, 1e-3f);
            norm = (float)(kFrictionCal * 0.25 * sw2 / den);
        }
        norm *= trim[resonator_];
    }

    const uint32_t key = (uint32_t)(std::lround(note * 8.f) + 4099);
    int count = 0;
    for (int k = 0; k < ms.count; ++k) {
        const float f = f1 * ms.ratio[k];
        if (f >= nyq || f < 8.f) continue;
        const bool hasOld = keepState && slotOf[k] >= 0;
        const float om = kTwoPi * f / sr_;
        const float alpha = materialAlpha(f) * ms.dk[k];
        const float rad = std::exp(-alpha / sr_);
        float g;  // drive gain magnitude
        if (impulsive) {
            const float den = std::sqrt(std::max(1e-12f, 1.f - 2.f * rDrv * std::cos(om) + rDrv * rDrv));
            const float xd1 = (1.f - rDrv) / den;
            g = ms.ws[k] * E[k] / std::max(xd1 * xd1 * xd1, 1e-9f);
            if (!hasOld && std::fabs(ms.ws[k] * E[k] * outw[k] * norm) < 1e-7f) continue;
        } else if (ex == kSouffle) {
            g = ms.ws[k] * std::sqrt(std::max(0.f, 1.f - rad * rad));
        } else {
            // friction drive: admittance kBowY of the best-coupled mode at resonance plus a gain-bandwidth
            // term, so that a note speaks in a similar time in every register (growth ~ slope K / 2 - alpha)
            g = ms.ws[k] / std::max(bwMax, 1e-3f) * (2.f * alphaBest * kBowY + bowK0) / sr_;
        }
        const int s = count++;
        v.cw[s] = std::cos(om);
        v.sw[s] = std::sin(om);
        v.aNat[s] = alpha;
        v.aRel[s] = kLn1000 / std::max(0.01f, release_) * (1.f + 0.15f * std::sqrt(f / 500.f));
        v.br[s] = g * std::cos(0.5f * om);
        v.bi[s] = g * std::sin(0.5f * om);
        v.cm[s] = outw[k] * norm;
        v.cs[s] = v.cm[s] * (2.f * hashUni(key * 97u + (uint32_t)k * 13u) - 1.f);
        v.ct[s] = v.cm[s] * ms.tr[k];
        v.bw[s] = 0.f;
        if (ex == kFrotte && jBest >= 0 && om < 0.6f) {
            const float q = ms.ratio[k] / ms.ratio[jBest];
            const float h = std::round(q);
            if (h >= 1.f && h <= 4.f && std::fabs(q - h) < 0.012f * h)
                v.bw[s] = ms.ws[k] / std::max(bwMax, 1e-3f) / h;
        }
        const float gn = impulsive ? ms.ws[k] * Nc[k] : 0.f;
        v.nr[s] = gn * std::cos(0.5f * om);
        v.ni[s] = gn * std::sin(0.5f * om);
        v.rid[s] = (short)k;
        if (hasOld) {
            // keep the vibration, rescaled so that its output is continuous (the normalisation may have changed)
            const int o = slotOf[k];
            float ratio = std::fabs(v.cm[s]) > 1e-12f ? oldCm[o] / v.cm[s] : 0.f;
            ratio = clampf(ratio, -2.f, 2.f);
            v.re[s] = oldRe[o] * ratio;
            v.im[s] = oldIm[o] * ratio;
        } else { v.re[s] = 0.f; v.im[s] = 0.f; }
    }
    v.nRes = count;
    v.nPad = (count + 7) & ~7;
    for (int k = count; k < v.nPad; ++k) {
        v.re[k] = v.im[k] = v.cr[k] = v.ci[k] = v.br[k] = v.bi[k] = v.cm[k] = v.cs[k] = v.ct[k] = v.bw[k] = 0.f;
        v.nr[k] = v.ni[k] = 0.f;
        v.cw[k] = 1.f; v.sw[k] = 0.f; v.aNat[k] = v.aRel[k] = 0.f; v.rid[k] = 0;
    }

    // drives
    v.exciter = ex;
    const float velGain = std::pow(v8 / 0.8f, 1.3f);
    v.excPos = 0; v.excLen = 0; v.rebound = -1; v.nbEnv = 0.f;
    if (impulsive) {
        v.excPos = -(int)(rng_.uni() * 0.0015f * sr_);
        v.excR = rDrv;
        v.excLen = (int)std::ceil(26.f * tauS) + 2;
        const float omr = 1.f - rDrv;
        v.excAmp = velGain * omr * omr * omr;
        v.y1 = v.y2 = v.y3 = 0.f;
        if (ex == kMarteau) {
            v.rebound = (int)((0.0015f + 0.004f * (1.f - hardness_)) * sr_ * (0.8f + 0.4f * rng_.uni()));
            v.reboundAmp = 0.22f + 0.1f * rng_.uni();
            v.excLen += v.rebound;
        }
        // contact / friction noise burst
        if (noise_ > 0.f) {
            const float tauNb = (0.0015f + 1.5f * T1) * (0.5f + duration_) * (ex == kPince ? 2.f : 1.f);
            v.nbEnv = 1.f;
            v.nbDec = std::exp(-1.f / (tauNb * sr_));
            v.nbAmp = velGain * noise_ * 0.5f / (0.577f * std::sqrt(0.5f * tauNb * sr_));
            v.nbLp.setCutoff(1500.f * std::pow(8.f, hardness_), sr_);
            v.nbHp.setCutoff(ex == kPince ? 600.f : 200.f, sr_);
            v.nbLp.reset(); v.nbHp.reset();
            v.nbDirect = velGain * noise_ * 0.25f * std::sqrt(sr_ / 48000.f);
            v.excLen = std::max(v.excLen, (int)(8.f * tauNb * sr_));
        }
    } else {
        // sustained exciters: envelope (re-gated on a re-strike)
        v.env.set(attack_, 0.3f, 1.f, release_);
        v.env.gateOn(!keepState);
        v.sLp.setCutoff(250.f * std::pow(48.f, hardness_), sr_);
        v.sHp.setCutoff(60.f, sr_);
        v.flutLp.setCutoff(5.f, sr_);
        if (!keepState) {
            v.sLp.reset(); v.sHp.reset(); v.flutLp.reset(); v.bowNoiseLp.reset();
            v.uPrev = 0.f;
            v.agc = 1.f;
        }
        v.agcCeil = kSustainCeil * velGain;
        if (ex == kSouffle) {
            v.susGain = (0.25f + 0.75f * vel) / 1.f * (0.5f + pressure_);
            v.noiseDirect = noise_ * 0.06f * (0.25f + 0.75f * vel) * std::sqrt(sr_ / 48000.f);
        } else {
            // friction curve F = Fn s(dv) [mud + (mus - mud) / (1 + |dv| / vc)], scaled on the bow speed
            v.vBow = kBowSpeed * (0.35f + 0.65f * vel);
            v.fn = (1.5f + 20.f * pressure_ * pressure_) * v.vBow;
            v.mus = 1.f;
            v.mud = 0.35f;
            v.invVc = 1.f / (0.25f * v.vBow);
            double y0 = 0.0;  // instantaneous admittance of the one-sample-delayed loop
            for (int k = 0; k < count; ++k) y0 += (double)v.bw[k] * v.br[k];
            const float eps = std::max(0.02f * v.vBow, 3.f * v.fn * v.mus * (float)std::fabs(y0));
            v.eps2 = eps * eps;
            v.bowNoiseLp.setCutoff(900.f, sr_);
            v.noiseDirect = noise_ * 0.02f * (0.25f + 0.75f * vel) * std::sqrt(sr_ / 48000.f);
        }
    }

    v.note = note;
    v.vel = vel;
    v.active = true;
    v.held = true;
    v.fading = false;
    v.fadeAlpha = 0.f;
    v.damp = 0.f;
    v.dampTarget = 0.f;
    v.dampStep = 1.f / (0.012f * sr_);
    v.dampApplied = -1.f;
    v.pan = clampf((note - 64.f) / 40.f, -1.f, 1.f);
    v.cullTick = 0;
    v.level = 0.25f * velGain;
    updateVoiceCoefs(v);
}

void ModalObject::updateVoiceCoefs(Voice& v) {
    const float inv = 1.f / sr_;
    const float d = v.damp, fa = v.fadeAlpha;
    for (int k = 0; k < v.nRes; ++k) {
        const float rad = std::exp(-(v.aNat[k] + d * v.aRel[k] + fa) * inv);
        v.cr[k] = rad * v.cw[k];
        v.ci[k] = rad * v.sw[k];
    }
    v.dampApplied = d;
}

void ModalObject::cullVoice(Voice& v) {
    const bool exciting = v.excPos < v.excLen || v.env.active();
    float energy = 0.f;
    int n = v.nRes;
    if (!exciting) {
        int k = 0;
        while (k < n) {
            const float e = (v.re[k] * v.re[k] + v.im[k] * v.im[k]) * v.cm[k] * v.cm[k];
            if (e < 1.0e-10f) {
                const int last = n - 1;
                if (k != last) {
                    v.re[k] = v.re[last]; v.im[k] = v.im[last]; v.cr[k] = v.cr[last]; v.ci[k] = v.ci[last];
                    v.br[k] = v.br[last]; v.bi[k] = v.bi[last]; v.cm[k] = v.cm[last]; v.cs[k] = v.cs[last];
                    v.ct[k] = v.ct[last]; v.bw[k] = v.bw[last]; v.cw[k] = v.cw[last]; v.sw[k] = v.sw[last];
                    v.aNat[k] = v.aNat[last]; v.aRel[k] = v.aRel[last]; v.rid[k] = v.rid[last];
                    v.nr[k] = v.nr[last]; v.ni[k] = v.ni[last];
                }
                v.re[last] = v.im[last] = v.cr[last] = v.ci[last] = v.br[last] = v.bi[last] = 0.f;
                v.cm[last] = v.cs[last] = v.ct[last] = v.bw[last] = v.nr[last] = v.ni[last] = 0.f;
                --n;
            } else {
                energy += e;
                ++k;
            }
        }
        v.nRes = n;
        v.nPad = (n + 7) & ~7;
    } else {
        for (int k = 0; k < n; ++k) {
            v.re[k] = flushDenorm(v.re[k]);
            v.im[k] = flushDenorm(v.im[k]);
            energy += (v.re[k] * v.re[k] + v.im[k] * v.im[k]) * v.cm[k] * v.cm[k];
        }
    }
    v.level = std::sqrt(energy);
    if (n == 0 && !exciting) { v.active = false; v.fading = false; }
}

int ModalObject::pickVoice(float note) {
    for (int i = 0; i < kPool; ++i) {
        const Voice& v = voices_[(size_t)i];
        if (v.active && !v.fading && v.note == note) return i;
    }
    int used = 0;
    for (const auto& v : voices_) used += (v.active && !v.fading) ? 1 : 0;
    if (used >= numVoices_) {
        int best = -1;
        float bestL = 1e30f;
        for (int i = 0; i < kPool; ++i) {
            const Voice& v = voices_[(size_t)i];
            if (v.active && !v.fading && !v.held && v.level < bestL) { bestL = v.level; best = i; }
        }
        if (best < 0) {
            unsigned oldest = ~0u;
            for (int i = 0; i < kPool; ++i) {
                const Voice& v = voices_[(size_t)i];
                if (v.active && !v.fading && v.age < oldest) { oldest = v.age; best = i; }
            }
        }
        if (best >= 0) {
            Voice& v = voices_[(size_t)best];
            v.fading = true;
            v.held = false;
            v.fadeAlpha = kLn1000 / 0.025f;
            v.env.kill();
            v.excLen = 0;
            v.nbEnv = 0.f;
            updateVoiceCoefs(v);
        }
    }
    for (int i = 0; i < kPool; ++i)
        if (!voices_[(size_t)i].active) return i;
    int best = 0;
    float bestL = 1e30f;
    for (int i = 0; i < kPool; ++i)
        if (voices_[(size_t)i].level < bestL) { bestL = voices_[(size_t)i].level; best = i; }
    voices_[(size_t)best].active = false;
    voices_[(size_t)best].nRes = voices_[(size_t)best].nPad = 0;
    return best;
}

void ModalObject::noteOn(float note, float velocity) {
    if (voices_.empty()) return;
    const float vel = clampf(velocity, 0.001f, 1.f);
    const int idx = pickVoice(note);
    Voice& v = voices_[(size_t)idx];
    const bool keep = v.active && !v.fading && v.note == note && v.exciter == exciter_;
    if (!keep) { v.nRes = v.nPad = 0; v.env.kill(); }
    setupVoice(v, note, vel, keep);
    v.age = ++ageCounter_;
}

void ModalObject::noteOff(float note) {
    for (auto& v : voices_) {
        if (!v.held || v.note != note || v.fading) continue;
        v.held = false;
        if (v.exciter == kSouffle || v.exciter == kFrotte) v.env.gateOff();
        else if (release_ < 9.9f) v.dampTarget = 1.f;  // Relâche at max = let it ring
    }
}

void ModalObject::allNotesOff(bool hard) {
    if (hard) { reset(); return; }
    for (auto& v : voices_)
        if (v.held) {
            v.held = false;
            if (v.exciter == kSouffle || v.exciter == kFrotte) v.env.gateOff();
            else v.dampTarget = 1.f;
        }
}

bool ModalObject::isSilent() const {
    for (const auto& v : voices_) if (v.active) return false;
    return true;
}

// ---------------------------------------------------------------------------------------------
namespace {
/// The resonator bank: y_k <- p_k y_k + b_k x ; outputs M = sum cm Re y, S = sum cs Re y, T = sum ct Re y.
/// With kBow, x is the friction force computed each sample from U = sum bw Re y (previous sample).
template <bool kExc, bool kTrem, bool kBow>
void runBank(Voice& v, const float* __restrict x, const float* __restrict xn, float* __restrict M,
             float* __restrict S, float* __restrict T, const float* __restrict vbow, int n) {
    float* __restrict re = v.re;
    float* __restrict im = v.im;
    const float* __restrict cr = v.cr;
    const float* __restrict ci = v.ci;
    const float* __restrict br = v.br;
    const float* __restrict bi = v.bi;
    const float* __restrict cm = v.cm;
    const float* __restrict cs = v.cs;
    const float* __restrict ct = v.ct;
    const float* __restrict bw = v.bw;
    const float* __restrict nr = v.nr;
    const float* __restrict ni = v.ni;
    const int np = v.nPad;
    float u = v.uPrev;
    for (int t = 0; t < n; ++t) {
        float xt = kExc ? x[t] : 0.f;
        const float xnt = kExc ? xn[t] : 0.f;
        if (kBow) {
            // stick-slip friction: steep (sticking) around dv = 0, then decreasing with the sliding speed
            const float dv = vbow[t] - u;
            const float sgn = dv / std::sqrt(dv * dv + v.eps2);
            xt = v.fn * sgn * (v.mud + (v.mus - v.mud) / (1.f + std::fabs(dv) * v.invVc));
        }
        float am[8] = {0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f};
        float as[8] = {0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f};
        float at[8] = {0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f};
        float au[8] = {0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f};
        for (int g = 0; g < np; g += 8) {
            for (int j = 0; j < 8; ++j) {
                const int k = g + j;
                const float r0 = re[k], i0 = im[k];
                float r1 = r0 * cr[k] - i0 * ci[k];
                float i1 = r0 * ci[k] + i0 * cr[k];
                if (kExc || kBow) { r1 += br[k] * xt; i1 += bi[k] * xt; }
                if (kExc) { r1 += nr[k] * xnt; i1 += ni[k] * xnt; }
                re[k] = r1;
                im[k] = i1;
                am[j] += r1 * cm[k];
                as[j] += r1 * cs[k];
                if (kTrem) at[j] += r1 * ct[k];
                if (kBow) au[j] += r1 * bw[k];
            }
        }
        M[t] += ((am[0] + am[1]) + (am[2] + am[3])) + ((am[4] + am[5]) + (am[6] + am[7]));
        S[t] += ((as[0] + as[1]) + (as[2] + as[3])) + ((as[4] + as[5]) + (as[6] + as[7]));
        if (kTrem) T[t] += ((at[0] + at[1]) + (at[2] + at[3])) + ((at[4] + at[5]) + (at[6] + at[7]));
        if (kBow) u = ((au[0] + au[1]) + (au[2] + au[3])) + ((au[4] + au[5]) + (au[6] + au[7]));
    }
    v.uPrev = u;
}
}  // namespace

void ModalObject::renderVoice(Voice& v, float* M, float* S, float* T, float* D, int n) {
    if (v.damp != v.dampTarget) {
        const float step = v.dampStep * (float)n;
        v.damp = v.damp < v.dampTarget ? std::min(v.dampTarget, v.damp + step) : std::max(v.dampTarget, v.damp - step);
    }
    if (v.damp != v.dampApplied) updateVoiceCoefs(v);

    const bool trem = tremDepth_ > 0.f && tremRate_ > 0.f;
    float x[kChunk], xn[kChunk];
    float vb[kChunk];
    bool exc = false, bow = false;
    std::fill(xn, xn + n, 0.f);
    if (v.exciter == kSouffle || v.exciter == kFrotte) {
        if (v.env.active()) {
            if (v.exciter == kSouffle) {
                exc = true;
                for (int t = 0; t < n; ++t) {
                    const float e = v.env.tick();
                    const float wn = noiseRng_.bi();
                    const float colored = v.sLp.lp(v.sHp.hp(wn));
                    const float fl = v.flutLp.lp(noiseRng_.bi());
                    const float amp = e * v.susGain * (1.f + 6.f * fl);
                    x[t] = colored * amp * 1.732f;  // unit-variance noise
                    D[t] += colored * e * v.noiseDirect;
                }
            } else {
                bow = true;
                for (int t = 0; t < n; ++t) {
                    const float e = v.env.tick();
                    const float jn = v.bowNoiseLp.lp(noiseRng_.bi());
                    vb[t] = v.vBow * e * (1.f + 1.6f * noise_ * jn);
                    D[t] += jn * e * v.noiseDirect;
                    x[t] = 0.f;
                }
            }
        }
    } else if (v.excPos < v.excLen) {
        exc = true;
        const float r = v.excR;
        float y1 = v.y1, y2 = v.y2, y3 = v.y3;
        for (int t = 0; t < n; ++t) {
            const int p = v.excPos + t;
            float in = (p == 0) ? 1.f : 0.f;
            if (p == v.rebound) in += v.reboundAmp;
            y1 = r * y1 + in;
            y2 = r * y2 + y1;
            y3 = r * y3 + y2;
            x[t] = v.excAmp * y3;
            xn[t] = 0.f;
            if (v.nbEnv > 1e-5f && p >= 0) {
                const float w = noiseRng_.bi() * v.nbEnv;
                v.nbEnv *= v.nbDec;
                xn[t] = w * v.nbAmp;
                D[t] += v.nbLp.lp(v.nbHp.hp(w)) * v.nbDirect;
            }
        }
        v.y1 = y1; v.y2 = y2; v.y3 = y3;
        v.excPos += n;
    }

    if (v.nPad > 0) {
        if (bow) {
            if (trem) runBank<false, true, true>(v, x, xn, M, S, T, vb, n);
            else runBank<false, false, true>(v, x, xn, M, S, T, vb, n);
        } else if (exc) {
            if (trem) runBank<true, true, false>(v, x, xn, M, S, T, nullptr, n);
            else runBank<true, false, false>(v, x, xn, M, S, T, nullptr, n);
        } else {
            if (trem) runBank<false, true, false>(v, x, xn, M, S, T, nullptr, n);
            else runBank<false, false, false>(v, x, xn, M, S, T, nullptr, n);
        }
    }
    if (++v.cullTick >= 2) { v.cullTick = 0; cullVoice(v); }
}

void ModalObject::process(float* outL, float* outR, int numSamples) {
    if (voices_.empty()) return;
    int done = 0;
    while (done < numSamples) {
        const int n = std::min(kChunk, numSamples - done);
        processChunk(outL + done, outR + done, n);
        done += n;
    }
}

void ModalObject::processChunk(float* outL, float* outR, int n) {
    float L[kChunk], R[kChunk], mono[kChunk];
    float M[kChunk], S[kChunk], T[kChunk], D[kChunk];
    float gtL[kChunk], gtR[kChunk];
    std::fill(L, L + n, 0.f);
    std::fill(R, R + n, 0.f);
    std::fill(mono, mono + n, 0.f);

    // vibraphone motor: one shaft for every bar
    const float inc = tremRate_ / sr_;
    const float wNow = widthS_.y;
    for (int t = 0; t < n; ++t) {
        const float d = tremDepthS_.tick(tremRate_ > 0.f ? tremDepth_ : 0.f);
        const float ph = tremPhase_ * kTwoPi;
        gtL[t] = 1.f - d * 0.5f * (1.f - std::cos(ph));
        gtR[t] = 1.f - d * 0.5f * (1.f - std::cos(ph + 0.7f * wNow));
        tremPhase_ += inc;
        if (tremPhase_ >= 1.f) tremPhase_ -= 1.f;
    }
    const bool trem = tremDepth_ > 0.f && tremRate_ > 0.f;

    for (auto& v : voices_) {
        if (!v.active) continue;
        std::fill(M, M + n, 0.f);
        std::fill(S, S + n, 0.f);
        std::fill(T, T + n, 0.f);
        std::fill(D, D + n, 0.f);
        renderVoice(v, M, S, T, D, n);
        if (v.exciter == kSouffle || v.exciter == kFrotte) {
            // leveller: instant gain reduction above the ceiling, slow recovery (~0.4 s)
            float pk = 0.f;
            for (int t = 0; t < n; ++t) pk = std::max(pk, std::fabs(M[t]) + 0.5f * std::fabs(S[t]));
            const float gt = pk * v.agc > v.agcCeil ? v.agcCeil / pk : 1.f;
            const float g0 = v.agc;
            const float g1 = gt < g0 ? gt : g0 + (gt - g0) * agcRel_ * (float)n;
            v.agc = g1;
            if (g0 != 1.f || g1 != 1.f) {
                const float dg = (g1 - g0) / (float)n;
                for (int t = 0; t < n; ++t) {
                    const float g = g0 + dg * (float)(t + 1);
                    M[t] *= g; S[t] *= g; T[t] *= g; D[t] *= g;
                }
            }
        }
        float gl, gr;
        panGains(v.pan * wNow * 0.75f, gl, gr);
        const float gs = 0.3f * wNow;
        for (int t = 0; t < n; ++t) {
            const float ml = trem ? M[t] + (gtL[t] - 1.f) * T[t] : M[t];
            const float mr = trem ? M[t] + (gtR[t] - 1.f) * T[t] : M[t];
            L[t] += gl * (ml + D[t]) + gs * S[t];
            R[t] += gr * (mr + D[t]) - gs * S[t];
            mono[t] += M[t];
        }
    }

    // size body: a few broad box / cavity modes and a low shelf
    const float bodyT = size_ * size_ * 0.5f;
    for (int t = 0; t < n; ++t) {
        widthS_.tick(width_);
        const float gb = bodyS_.tick(bodyT);
        float acc[8] = {0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f};
        const float xin = mono[t];
        for (int j = 0; j < kBodyModes; ++j) {
            const float r0 = bRe_[j], i0 = bIm_[j];
            const float r1 = r0 * bCr_[j] - i0 * bCi_[j] + bIn_[j] * xin;
            const float i1 = r0 * bCi_[j] + i0 * bCr_[j];
            bRe_[j] = r1; bIm_[j] = i1;
            acc[j] = r1;
        }
        const float b = gb * (((acc[0] + acc[1]) + (acc[2] + acc[3])) + ((acc[4] + acc[5]) + (acc[6] + acc[7])));
        const float l = lowL_.tick(L[t] + b);
        const float r = lowR_.tick(R[t] + b);
        outL[t] += dcL_.tick(l);
        outR[t] += dcR_.tick(r);
    }
    for (int j = 0; j < kBodyModes; ++j) { bRe_[j] = flushDenorm(bRe_[j]); bIm_[j] = flushDenorm(bIm_[j]); }
}

}  // namespace pnb
