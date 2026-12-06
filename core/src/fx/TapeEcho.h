// Penombre — "Bande" : écho à bande physique (send, 100 % wet).
//
// Modèle : le tampon de retard est indexé par POSITION SUR LA BANDE (cellules), pas par le temps.
//  * La bande avance à la vitesse v(t) (cellules / échantillon) donnée par un moteur à inertie
//    (asservissement du 2e ordre, freinage à frottement sec + visqueux, couple limité au démarrage)
//    multiplié par le pleurage / scintillement (wow & flutter) ;
//  * la tête d'enregistrement écrit chaque cellule franchie depuis l'échantillon précédent
//    (interpolation d'Hermite du signal d'enregistrement), après un passe-bas anti-repliement dont
//    la fréquence suit la vitesse (bande lente = enregistrement plus sombre) ;
//  * trois têtes de lecture à distance fixe (1, 2, 3 unités) derrière la tête d'enregistrement lisent
//    avec un noyau sinc fenêtré (16 points) : la hauteur à la lecture suit exactement la vitesse,
//    changer "Temps" = changer la vitesse du moteur (glissement de hauteur réaliste) ;
//  * enregistrement : pré-accentuation, hystérésis de Jiles–Atherton (RK4, sur-échantillonnage 2×,
//    sous-pas adaptatifs), dés-accentuation ; effacement avant la tête d'enregistrement ;
//  * lecture : bosse de tête, perte d'entrefer / d'espacement, passe-haut, léger flou d'azimut,
//    tout dépendant de la vitesse ; souffle (rose), pertes de contact (dropouts), bruit de modulation ;
//  * bande à deux pistes (A = gauche, B = droite) : "Largeur" passe de mono à stéréo puis ping-pong.
//  * Boucle : capture des N dernières temps de bande dans une boucle fermée (effacement coupé,
//    surimpression seulement), Gel, Inverse (la bande repart en arrière via le moteur), Dégradation.
//
// Sortie 100 % wet (effet de départ / send). Tout est pré-alloué dans prepare().
#pragma once

#include <vector>

#include "../dsp/Oversampler.h"
#include "Effect.h"

namespace pnb {
namespace bande {

/// 16-point Kaiser-windowed sinc fractional interpolator (polyphase table + linear phase blend).
class SincInterp {
public:
    static constexpr int kTaps = 16;     // taps at i-7 .. i+8
    static constexpr int kHalf = 7;
    static constexpr int kPhases = 256;
    void build();
    /// Fills c[kTaps] for fractional position f in [0,1).
    inline void coeffs(float f, float* c) const {
        const float x = f * (float)kPhases;
        int p = (int)x;
        if (p >= kPhases) p = kPhases - 1;
        const float t = x - (float)p;
        const float* a = &table_[(size_t)p * kTaps];
        const float* b = a + kTaps;
        for (int j = 0; j < kTaps; ++j) c[j] = a[j] + (b[j] - a[j]) * t;
    }

private:
    std::vector<float> table_;
};

/// Jiles–Atherton hysteresis, normalised units (h = H/a, m = M/Ms), RK4 integration in h
/// with adaptive sub-steps so that the stiff irreversible term stays inside RK4's stability region.
struct JilesAtherton {
    float m = 0.f, hPrev = 0.f;
    float alpha = 0.015f;  // mean-field coupling (normalised)
    float k = 0.6f;        // pinning (loop half-width, in units of a)
    float c = 0.85f;       // reversibility (bias -> closer to 1 = closer to anhysteretic)
    void reset() { m = 0.f; hPrev = 0.f; }
    inline float chi(float h, float mm, float delta) const;  // dm/dh
    inline float process(float h);
};

/// Pink-ish noise: white + three one-poles with decade-spaced corners (staircase 1/f).
struct PinkNoise {
    float s1 = 0.f, s2 = 0.f, s3 = 0.f, a1 = 0.f, a2 = 0.f, a3 = 0.f;
    void prepare(float sr);
    void reset() { s1 = s2 = s3 = 0.f; }
    inline float tick(float w) {
        s1 += a1 * (w - s1);
        s2 += a2 * (w - s2);
        s3 += a3 * (w - s3);
        // weights ~ 1/sqrt(f_corner), normalised to roughly unit rms
        return 0.32f * (6.0f * s1 + 1.9f * s2 + 0.6f * s3 + 0.19f * w);
    }
};

/// Logical view of the tape ring used by heads: whole ring (normal) or a closed loop region.
struct TapeMap {
    int base = 0;       // first cell of the region in the ring
    int len = 1;        // region length in cells
    double head = 0.0;  // record-head position, in [0, len)
    bool loop = false;
};

}  // namespace bande

class TapeEcho : public StereoEffect {
public:
    static constexpr const char* kId = "bande";
    static constexpr const char* kName = "Bande";

    enum Param {
        kTime = 0,   // Temps (ms) — temps de la tête 1 (= vitesse du moteur) en mode libre
        kSync,       // Sync
        kDivision,   // Division (tempo)
        kHeads,      // Têtes
        kFeedback,   // Feedback (%)
        kDrive,      // Saturation (%)
        kBias,       // Biais (%)
        kBass,       // Basses (dB)
        kTreble,     // Aigus (dB)
        kErase,      // Effacement (%)
        kWow,        // Wow (%)
        kFlutter,    // Flutter (%)
        kWear,       // Usure (%)
        kHiss,       // Souffle (%)
        kWidth,      // Largeur (%)
        kMotor,      // Moteur
        kInertia,    // Inertie (%)
        kVarispeed,  // Varispeed (st)
        kLoop,       // Boucle
        kLoopLen,    // Long. boucle (temps)
        kOverdub,    // Overdub (%)
        kFreeze,     // Gel
        kReverse,    // Inverse
        kDegrade,    // Dégradation (%)
        kNumParams
    };

    static void addParams(ParamBuilder& b);

    void prepare(double sampleRate, int maxBlock) override;
    void reset() override;
    void setParams(const float* p) override;
    void setTempo(double bpm) override;
    void process(float* L, float* R, int numSamples) override;

    // ---- introspection (tests / UI) ----
    double motorSpeed() const { return vMotor_; }                // cells / sample (signed)
    double nominalSpeed() const { return vNominal_; }            // cells / sample, motor target w/o direction
    double cellsPerUnit() const { return (double)kUnitCells; }   // head spacing
    bool loopActive() const { return loopActive_; }
    int loopLengthCells() const { return cur_.loop ? cur_.len : 0; }
    double unitTimeSeconds() const { return unitTime_; }
    int latencySamples() const { return kLatency; }

    static constexpr int kUnitCells = 24000;          // head spacing (cells), sample-rate independent
    static constexpr int kTapeCells = kUnitCells * 64;  // whole tape ring (≈ 22 s at 350 ms)

private:
    static constexpr int kSub = 32;
    static constexpr int kLatency = 54;          // record chain latency (2x FIR up+down + Hermite writer)
    static constexpr float kFbNorm = 0.81f;      // feedback 100 % ~ unity loop gain at the head-bump peak
    static constexpr float kWowScale = 0.0055f;  // wow depth (speed fraction) at 100 %
    static constexpr float kFlutScale = 0.0021f; // flutter depth at 100 %
    static constexpr float kOutGain = 1.0f;
    static constexpr float kFbSat = 0.7f;        // feedback preamp saturation level
    static constexpr float kEmph = 2.5118864f;   // record pre-emphasis (+8 dB shelf)

    void processSub(float* L, float* R, int n);
    void updateSpeedCoeffs(float speedRatio);
    void updateToneCoeffs();
    void computeHeadTargets();
    void captureLoop();
    void exitLoop();
    inline void readHead(const bande::TapeMap& mp, double off, float& a, float& b) const;
    inline void stepMotor();
    inline float wfSample();
    void wfControl();

    // ---------------- configuration ----------------
    float sr_ = 48000.f;
    int maxBlock_ = 512;
    double bpm_ = 120.0;
    bool first_ = true;
    float prm_[kNumParams] = {};
    float lastWear_ = -1.f, lastBias_ = -1.f;

    // ---------------- tape ----------------
    std::vector<float> tapeA_, tapeB_;
    bande::TapeMap cur_, prev_;
    float xf_ = 1.f, xfInc_ = 0.f;  // map crossfade (1 = done)
    bool loopActive_ = false, frozen_ = false;
    bande::SincInterp sinc_;

    // ---------------- motor ----------------
    double vMotor_ = 1.0, dvMotor_ = 0.0, vTarget_ = 1.0, vNominal_ = 1.0;
    double brakeC_ = 0.0, brakeTau_ = 0.6;
    bool motorOn_ = true, wasMotorOn_ = true;
    float servoW_ = 10.f, servoZeta_ = 0.75f, accelMax_ = 1.f;
    double unitTime_ = 0.35;
    float speedRatioCoef_ = -1.f;  // last speed ratio used for coefficient design

    // ---------------- wow & flutter ----------------
    static constexpr int kWfRate = 16;
    Rng rng_{0x51ED2701u};
    double wfPh_[6] = {0, 0, 0, 0, 0, 0};
    float wfDrift_[6] = {};
    float driftA_ = 0.f, driftScale_ = 1.f;
    float wowN1_ = 0.f, wowN2_ = 0.f, flutN1_ = 0.f, flutN2_ = 0.f;
    float wowNA_ = 0.f, wowNorm_ = 1.f, flutNA1_ = 0.f, flutNA2_ = 0.f, flutNorm_ = 1.f;
    float wfStep_ = 0.f, wfVal_ = 0.f;
    int wfCount_ = 0;
    float wowDepth_ = 0.f, flutDepth_ = 0.f;

    // ---------------- record chain (per track) ----------------
    Oversampler upA_, upB_, dnA_, dnB_;
    bande::JilesAtherton jaA_, jaB_;
    OnePole preA_, preB_, deA_, deB_;       // pre / de-emphasis (first-order shelves)
    Svf aa1A_, aa2A_, aa1B_, aa2B_;         // speed-dependent anti-alias / recording loss (4th order)
    OnePole dropLpA_, dropLpB_;
    bande::PinkNoise pinkA_, pinkB_;
    float modNoise_ = 0.f, modNoiseHp_ = 0.f, modA_ = 0.f, modHpA_ = 0.f, modAmt_ = 0.f;
    float drive_ = 3.f, makeup_ = 1.f, satCap_ = 2.f;            // targets
    float driveCur_ = 3.f, makeupCur_ = 1.f, satCapCur_ = 2.f;   // smoothed (per block, ramped)
    // dropouts
    int dropLeft_ = 0;
    float dropEnv_ = 0.f, dropTarget_ = 0.f, dropCoef_ = 0.f, dropAll_ = 0.f, dropHf_ = 0.f, dropB_ = 1.f;
    float dropRate_ = 0.f;
    // writer history (3 previous record samples per track)
    float histA_[3] = {0, 0, 0}, histB_[3] = {0, 0, 0};
    float degLpA_ = 0.f, degLpB_ = 0.f;

    // ---------------- playback (4 chains: outL, outR, fbA, fbB) ----------------
    struct Chain {
        Svf hp, bump, gap;            // modulated with the tape speed (TPT: no zipper)
        Biquad lowShelf, highShelf;   // tone (Basses / Aigus)
        Allpass1 az;
        float bumpGain = 0.41254f;    // (10^(3/20) - 1)
        inline float tick(float x) {
            x = hp.tick(x).hp;
            x += bumpGain * bump.k * bump.tick(x).bp;
            x = gap.tick(x).lp;
            x = az.tick(x);
            x = lowShelf.tick(x);
            return highShelf.tick(x);
        }
        void reset() { hp.reset(); bump.reset(); gap.reset(); az.reset(); lowShelf.reset(); highShelf.reset(); }
    };
    Chain ch_[4];
    float toneBass_ = 0.f, toneTreble_ = 0.f;
    bool toneDirty_ = true;

    // head mixing coefficients (target / smoothed): out L from A,B ; out R from A,B ; feedback
    float tLA_[3] = {}, tLB_[3] = {}, tRA_[3] = {}, tRB_[3] = {}, tF_[3] = {};
    float sLA_[3] = {}, sLB_[3] = {}, sRA_[3] = {}, sRB_[3] = {}, sF_[3] = {};
    float coefSmooth_ = 0.001f;

    // smoothed gains and their targets
    Smoother fbGain_, inGain_, keep_, degAmt_, ppAmt_, stIn_, hissGain_, outGain_, wrGain_;
    float fbTarget_ = 0.4f, keepTarget_ = 0.f, inTarget_ = 1.f, degTarget_ = 0.f, stTarget_ = 1.f, ppTarget_ = 0.f,
          hissTarget_ = 0.f;

    // ---------------- scratch (per sub-block) ----------------
    std::vector<float> recA_, recB_, osA_, osB_, magA_, magB_;
    std::vector<double> posA_;  // record head positions (map coordinates, unwrapped), n+1 values
};

}  // namespace pnb
