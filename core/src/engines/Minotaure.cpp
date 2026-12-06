// Penombre — "Minotaure" implementation. See Minotaure.h for the signal-path overview.
#include "Minotaure.h"

#include <cassert>

namespace pnb {
namespace minotaure {

namespace {

inline void chk(int got, int want) {
    assert(got == want);
    (void)got;
    (void)want;
}

double besselI0(double x) {
    double sum = 1.0, term = 1.0, k = 1.0;
    while (term > 1e-14 * sum) {
        term *= (x / (2.0 * k)) * (x / (2.0 * k));
        sum += term;
        k += 1.0;
    }
    return sum;
}

constexpr float kInGain = 0.7f;     // VCO mix level into the ladder (transistor tanh knee = 1)
constexpr float kEmphMax = 4.4f;    // emphasis feedback at 100 % (self-oscillation from ~91 %)
constexpr float kFbLim = 0.35f;     // emphasis-path limiter (self-oscillation amplitude, keeps it in tune)
constexpr float kShelfHz = 95.f;    // "Basses" shelf corner
constexpr float kOutGain = 0.37f;   // calibration: single note, vel 0.8 -> ~ -12 dBFS
constexpr float kKeyRef = 36.f;     // key-tracking reference (C2)

}  // namespace

// ---------------------------------------------------------------------------
void BlepTable::design(double fs) {
    const double fpass = std::min(19000.0, 0.41 * fs);
    const double fstop = std::min(fs - fpass, fpass + 10000.0);
    const double fc = 0.5 * (fpass + fstop) / fs;
    const double trans = (fstop - fpass) / fs;
    const double A = 90.0;
    const int taps = (int)std::ceil((A - 7.95) / (14.36 * trans)) + 1;
    D_ = std::max(3, std::min(kBlepMaxHalf, (taps + 1) / 2));
    const int D = D_;
    const double beta = 0.1102 * (A - 8.7);
    const double i0b = besselI0(beta);
    const int P = kBlepPhases;
    const int M = 8;
    const int total = 2 * D * P * M;
    const double h = 1.0 / (double)(P * M);
    auto kern = [&](double t) {
        const double x = 2.0 * fc * t;
        const double sinc = 2.0 * fc * ((std::fabs(x) < 1e-12) ? 1.0 : std::sin(kPiD * x) / (kPiD * x));
        const double r = t / (double)D;
        const double w = (std::fabs(r) >= 1.0) ? 0.0 : besselI0(beta * std::sqrt(1.0 - r * r)) / i0b;
        return sinc * w;
    };
    // S = integral of the kernel (band-limited step), IS = integral of S (band-limited ramp)
    std::vector<double> S((size_t)total + 1, 0.0), IS((size_t)total + 1, 0.0);
    double prev = kern(-(double)D), acc = 0.0;
    for (int i = 1; i <= total; ++i) {
        const double cur = kern(-(double)D + i * h);
        acc += 0.5 * (prev + cur) * h;
        S[(size_t)i] = acc;
        prev = cur;
    }
    const double norm = 1.0 / S[(size_t)total];
    for (auto& v : S) v *= norm;
    for (int i = 1; i <= total; ++i) IS[(size_t)i] = IS[(size_t)i - 1] + 0.5 * (S[(size_t)i - 1] + S[(size_t)i]) * h;
    // ramp residual R2(t) = IS(t) - max(t, 0); force R2(D) = 0 exactly (removes integration drift)
    const double endErr = IS[(size_t)total] - (double)D;
    const int W = 2 * D;
    step_.assign((size_t)((P + 1) * W), 0.f);
    ramp_.assign((size_t)((P + 1) * W), 0.f);
    for (int j = 0; j <= P; ++j) {
        for (int k = -D; k < D; ++k) {
            const size_t gi = (size_t)(((k + D) * P + j) * M);
            const double t = (double)k + (double)j / P;
            step_[(size_t)(j * W + (k + D))] = (float)(S[gi] - ((k >= 0) ? 1.0 : 0.0));
            const double r2 = IS[gi] - std::max(t, 0.0) - endErr * (double)gi / (double)total;
            ramp_[(size_t)(j * W + (k + D))] = (float)r2;
        }
    }
}

// ---------------------------------------------------------------------------
void Contour::set(float a, float d, float s, float r) {
    sus = clampf(s, 0.f, 1.f);
    if (a != lastA) {
        lastA = a;
        aC = 1.f - std::exp(-std::log(kTarget / (kTarget - 1.f)) / (std::max(a, 0.0005f) * sr));
    }
    if (d != lastD) { lastD = d; dC = std::exp(-6.9f / (std::max(d, 0.0005f) * sr)); }
    if (r != lastR) { lastR = r; rC = std::exp(-6.9f / (std::max(r, 0.0005f) * sr)); }
}

}  // namespace minotaure

using namespace minotaure;

// ---------------------------------------------------------------------------
void Minotaure::addParams(ParamBuilder& b) {
    b.setSection("Oscillateurs");
    chk(b.choice("wave1", "Onde 1", {"Scie", "Carré", "Triangle"}, 0), kWave1);
    chk(b.choice("wave2", "Onde 2", {"Scie", "Carré", "Triangle"}, 0), kWave2);
    chk(b.choice("oct2", "Octave 2", {"-1", "0", "+1"}, 1), kOctave2);
    chk(b.f("beat", "Beat", 0.f, 50.f, 6.f, 0.6f, "ct"), kBeat);
    chk(b.f("mix", "Mix", 0.f, 100.f, 50.f, 1.f, "%"), kMix);
    chk(b.f("noise", "Bruit", 0.f, 100.f, 0.f, 1.f, "%"), kNoise);
    b.setSection("Filtre");
    chk(b.f("cutoff", "Coupure", 20.f, 16000.f, 380.f, 0.25f, "Hz"), kCutoff);
    chk(b.f("emph", "Emphase", 0.f, 100.f, 25.f, 1.f, "%"), kEmphasis);
    chk(b.f("contour", "Contour", 0.f, 100.f, 45.f, 1.f, "%"), kContour);
    chk(b.f("fatk", "F-Attaque", 0.001f, 5.f, 0.003f, 0.3f, "s"), kFAttack);
    chk(b.f("fdec", "F-Déclin", 0.002f, 10.f, 0.5f, 0.3f, "s"), kFDecay);
    chk(b.f("fsus", "F-Maintien", 0.f, 100.f, 25.f, 1.f, "%"), kFSustain);
    b.setSection("Ampli");
    chk(b.f("aatk", "A-Attaque", 0.001f, 5.f, 0.002f, 0.3f, "s"), kAAttack);
    chk(b.f("adec", "A-Déclin", 0.002f, 10.f, 1.2f, 0.3f, "s"), kADecay);
    chk(b.f("asus", "A-Maintien", 0.f, 100.f, 85.f, 1.f, "%"), kASustain);
    chk(b.f("release", "Relâche", 0.002f, 10.f, 0.2f, 0.3f, "s"), kRelease);
    b.setSection("Jeu");
    chk(b.f("glide", "Glide", 0.f, 3.f, 0.f, 0.4f, "s"), kGlide);
    chk(b.toggle("legato", "Legato", false), kLegato);
    chk(b.f("keytrk", "Suivi clav.", 0.f, 100.f, 50.f, 1.f, "%"), kKeyTrack);
    chk(b.f("velvcf", "Vél→VCF", 0.f, 100.f, 35.f, 1.f, "%"), kVelVcf);
    b.setSection("Sortie");
    chk(b.f("drive", "Drive", 0.f, 100.f, 15.f, 1.f, "%"), kDrive);
    chk(b.f("bass", "Basses", 0.f, 100.f, 40.f, 1.f, "%"), kBass);
    chk(b.toggle("comp", "Compens.", false), kCompensate);
}

// ---------------------------------------------------------------------------
void Minotaure::prepare(double sampleRate, int maxBlock) {
    sr_ = (float)sampleRate;
    maxBlock_ = std::max(1, maxBlock);
    blep_.design(sampleRate);
    envF_.prepare(sr_);
    envA_.prepare(sr_);
    dc_.prepare(sr_, 4.f);
    lastBassDb_ = -1.f;
    if (!paramsSeen_) {  // defaults until the host sends its first parameter block
        ParamLayout l;
        ParamBuilder b(l, "", "", "");
        addParams(b);
        for (int i = 0; i < kNumParams; ++i) p_[i] = l.def(i).def;
    }
    setParams(p_);
    reset();
}

void Minotaure::reset() {
    ring_.clear();
    for (int i = 0; i < 4; ++i) s_[i] = 0.f;
    for (int i = 0; i < 5; ++i) T_[i] = 1.f;
    Tf_ = 1.f;
    gCur_ = -1.f;
    gInc_ = 0.f;
    gCount_ = 0;
    shIc1_ = shIc2_ = 0.f;
    dc_.reset();
    envF_.kill();
    envA_.kill();
    stackSize_ = 0;
    gate_ = false;
    silentSamples_ = 1 << 30;
    vco1_.phase = rng_.uni();
    vco2_.phase = rng_.uni();
    vco1_.drift = vco2_.drift = vco1_.driftTarget = vco2_.driftTarget = 0.f;
    vco1_.wave = (int)p_[kWave1];
    vco2_.wave = (int)p_[kWave2];
    snap_ = true;
}

void Minotaure::setBassShelf(float db) {
    // Zero-delay SVF low shelf (Simper): robust at very low f / high internal rates.
    const float A = std::pow(10.f, db / 40.f);
    shK_ = 1.f / 0.7f;
    shG_ = std::tan(kPi * kShelfHz / sr_) / std::sqrt(A);
    shM1_ = shK_ * (A - 1.f);
    shM2_ = A * A - 1.f;
}

void Minotaure::setParams(const float* p) {
    std::memcpy(p_, p, sizeof(float) * kNumParams);
    paramsSeen_ = true;
    envF_.set(p_[kFAttack], p_[kFDecay], p_[kFSustain] * 0.01f, p_[kRelease]);
    envA_.set(p_[kAAttack], p_[kADecay], p_[kASustain] * 0.01f, p_[kRelease]);
}

// ---------------------------------------------------------------------------
void Minotaure::trigger(float vel, bool fromSilence) {
    vel_ = clampf(vel, 0.f, 1.f);
    if (fromSilence) {  // free-running VCOs: arbitrary phase at the start of a phrase
        vco1_.phase = rng_.uni();
        vco2_.phase = rng_.uni();
        ring_.clear();
    }
    envF_.gateOn();  // from the current level (analog contour)
    envA_.gateOn();
    gate_ = true;
}

void Minotaure::noteOn(float note, float velocity) {
    if (velocity <= 0.f) { noteOff(note); return; }
    const bool wasHeld = stackSize_ > 0;
    int w = 0;
    for (int i = 0; i < stackSize_; ++i)
        if (stack_[i] != note) { stack_[w] = stack_[i]; stackVel_[w] = stackVel_[i]; ++w; }
    stackSize_ = w;
    if (stackSize_ >= kStack) {  // drop the oldest
        for (int i = 1; i < stackSize_; ++i) { stack_[i - 1] = stack_[i]; stackVel_[i - 1] = stackVel_[i]; }
        --stackSize_;
    }
    stack_[stackSize_] = note;
    stackVel_[stackSize_] = velocity;
    ++stackSize_;
    targetCv_ = note;
    const bool fromSilence = envA_.stage == Contour::Idle;
    if (p_[kGlide] <= 0.0005f || (fromSilence && silentSamples_ > (long)sr_ * 10)) cv_ = note;
    if (!wasHeld || p_[kLegato] < 0.5f) trigger(velocity, fromSilence);
    silentSamples_ = 0;
}

void Minotaure::noteOff(float note) {
    int idx = -1;
    for (int i = 0; i < stackSize_; ++i)
        if (stack_[i] == note) idx = i;
    if (idx < 0) return;
    const bool wasTop = idx == stackSize_ - 1;
    for (int i = idx + 1; i < stackSize_; ++i) { stack_[i - 1] = stack_[i]; stackVel_[i - 1] = stackVel_[i]; }
    --stackSize_;
    if (stackSize_ == 0) {
        envF_.gateOff();
        envA_.gateOff();
        gate_ = false;
    } else if (wasTop) {  // last-note priority: fall back to the previous held key
        targetCv_ = stack_[stackSize_ - 1];
        if (p_[kGlide] <= 0.0005f) cv_ = targetCv_;
        if (p_[kLegato] < 0.5f) trigger(stackVel_[stackSize_ - 1], false);
    }
}

void Minotaure::allNotesOff(bool hard) {
    stackSize_ = 0;
    gate_ = false;
    envF_.gateOff();
    envA_.gateOff();
    if (hard) {
        envF_.kill();
        envA_.kill();
        ring_.clear();
        for (int i = 0; i < 4; ++i) s_[i] = 0.f;
        shIc1_ = shIc2_ = 0.f;
        dc_.reset();
        silentSamples_ = 1 << 30;
    }
}

bool Minotaure::isSilent() const { return silentSamples_ > (long)(0.1f * sr_); }

// ---------------------------------------------------------------------------
void Minotaure::process(float* outL, float* outR, int numSamples) {
    if (envA_.stage == Contour::Idle && silentSamples_ > (long)(0.1f * sr_)) return;
    int offset = 0;
    while (offset < numSamples) {
        const int n = std::min(maxBlock_, numSamples - offset);
        float* L = outL + offset;
        float* R = outR + offset;
        offset += n;
        const float fn = (float)n;
        const float aFast = snap_ ? 1.f : 1.f - std::exp(-fn / (0.003f * sr_));
        const float aMid = snap_ ? 1.f : 1.f - std::exp(-fn / (0.010f * sr_));
        snap_ = false;
        struct Lin { float v, inc; };
        auto ramp = [&](float& state, float tgt, float a) {
            const float start = state;
            state += a * (tgt - state);
            return Lin{start, (state - start) / fn};
        };
        const float mix = clampf(p_[kMix] * 0.01f, 0.f, 1.f);
        Lin g1 = ramp(sG1_, std::cos(mix * kPi * 0.5f), aFast);
        Lin g2 = ramp(sG2_, std::sin(mix * kPi * 0.5f), aFast);
        Lin gN = ramp(sNoise_, p_[kNoise] * 0.01f, aFast);
        Lin cut = ramp(sCutOct_, std::log2(clampf(p_[kCutoff], 10.f, 30000.f)), aMid);
        Lin kE = ramp(sK_, kEmphMax * clampf(p_[kEmphasis] * 0.01f, 0.f, 1.f), aMid);
        Lin con = ramp(sContour_, p_[kContour] * 0.01f * 6.f, aMid);
        Lin drv = ramp(sDrive_, clampf(p_[kDrive] * 0.01f, 0.f, 1.f), aMid);
        Lin beat = ramp(sBeat_, p_[kBeat] * 0.01f, aMid);
        Lin oct2 = ramp(sOct2_, (p_[kOctave2] - 1.f) * 12.f, aFast);
        // "Basses" shelf: smoothed at block rate
        {
            const float db = clampf(p_[kBass] * 0.12f, 0.f, 12.f);
            const float sm = lastBassDb_ < 0.f ? db : lastBassDb_ + aMid * (db - lastBassDb_);
            if (std::fabs(sm - lastBassDb_) > 1e-4f) { setBassShelf(sm); lastBassDb_ = sm; }
        }
        // waveform switches: band-limited jump of the naive value (no aliasing)
        for (int v = 0; v < 2; ++v) {
            Vco& o = v == 0 ? vco1_ : vco2_;
            const int nw = std::max(0, std::min(2, (int)p_[v == 0 ? kWave1 : kWave2]));
            if (nw != o.wave) {
                const float g = v == 0 ? sG1_ : sG2_;
                ring_.add(blep_, blep_.step(), g * (Vco::naive(nw, o.phase) - Vco::naive(o.wave, o.phase)), 0.f);
                o.wave = nw;
            }
        }
        // analog drift (semitones): slow independent wander, ~0.3 ct rms
        {
            const float a = 1.f - std::exp(-fn / (1.2f * sr_));
            for (Vco* o : {&vco1_, &vco2_}) {
                if (rng_.uni() < fn / (0.5f * sr_)) o->driftTarget = rng_.gauss() * 0.0035f * driftScale_;
                const float end = o->drift + a * (o->driftTarget - o->drift);
                o->driftInc = (end - o->drift) / fn;
            }
        }
        const float glide = p_[kGlide];
        const float glideC = glide <= 0.0005f ? 1.f : 1.f - std::exp(-3.f / (glide * sr_));
        const float kt = p_[kKeyTrack] * 0.01f / 12.f;
        const float va = p_[kVelVcf] * 0.01f * (vel_ - 0.7f);
        const float velOct = 1.5f * va;
        const float conScale = std::max(0.f, 1.f + 1.2f * va);
        const float velGain = 0.6f + 0.5f * vel_;
        const bool comp = p_[kCompensate] >= 0.5f;
        const float dtScale = 440.f / sr_;
        const float dtMax = std::min(20000.f, 0.4f * sr_) / sr_;
        const float piOverFs = kPi / sr_;
        const int D = blep_.half();
        // drive constants for this block (the smoothed amount moves very little within a block)
        const float dAmt = drv.v + 0.5f * drv.inc * fn;
        const float dMix = dAmt > 1e-4f ? std::min(1.f, 4.f * dAmt) : 0.f;
        const float dG = 1.f + 10.f * dAmt * dAmt;
        const float dBias = 0.15f * dAmt;
        const float dTb = fastTanh(dBias);
        const float dNorm = 0.5f / (fastTanh(0.5f * dG + dBias) - dTb);  // peak-normalised at 0.5
        const float shG = shG_, shK = shK_;
        const float shA1 = 1.f / (1.f + shG * (shG + shK)), shA2 = shG * shA1, shA3 = shG * shA2;
        // cutoff coefficient: evaluated every gStride samples (~48 kHz), linearly interpolated
        const int gStride = std::max(1, (int)(sr_ / 48000.f + 0.5f));
        const float invStride = 1.f / (float)gStride;
        float s1 = s_[0], s2 = s_[1], s3 = s_[2], s4 = s_[3];
        float T0 = T_[0], T1 = T_[1], T2 = T_[2], T3 = T_[3], T4 = T_[4], Tf = Tf_;
        for (int i = 0; i < n; ++i) {
            const float fi = (float)i;
            cv_ += (targetCv_ - cv_) * glideC;
            const float eF = envF_.tick();
            const float eA = envA_.tick();
            // ---- VCOs ----
            const float dt1 = std::min(dtMax, dtScale * exp2Fast((cv_ + vco1_.drift - 69.f) * (1.f / 12.f)));
            const float dt2 = std::min(dtMax, dtScale * exp2Fast((cv_ + oct2.v + oct2.inc * fi + beat.v + beat.inc * fi +
                                                                  vco2_.drift - 69.f) * (1.f / 12.f)));
            vco1_.drift += vco1_.driftInc;
            vco2_.drift += vco2_.driftInc;
            float x = vco1_.step(dt1, (g1.v + g1.inc * fi) * vcoScale_, blep_, ring_);
            x += vco2_.step(dt2, (g2.v + g2.inc * fi) * vcoScale_, blep_, ring_);
            x = ring_.tick(x, D);
            x += (gN.v + gN.inc * fi + 1e-6f) * rng_.bi();
            // ---- ladder (ZDF, linearised tanh per node) ----
            const float k = kE.v + kE.inc * fi;
            if (--gCount_ <= 0) {
                gCount_ = gStride;
                const float oct = cut.v + cut.inc * fi + (con.v + con.inc * fi) * conScale * eF + kt * (cv_ - kKeyRef) + velOct;
                const float gT = tanPade(exp2Fast(oct) * piOverFs);
                if (gCur_ <= 0.f) gCur_ = gT;
                gInc_ = (gT - gCur_) * invStride;
            }
            gCur_ += gInc_;
            const float g = gCur_;
            // the four stage reciprocals 1/(1 + g T_i) with a single division
            const float p1 = 1.f + g * T1, p2 = 1.f + g * T2, p3 = 1.f + g * T3, p4 = 1.f + g * T4;
            const float p12 = p1 * p2, p34 = p3 * p4;
            const float ip = 1.f / (p12 * p34);
            const float d1 = p2 * p34 * ip, d2 = p1 * p34 * ip, d3 = p12 * p4 * ip, d4 = p12 * p3 * ip;
            const float a1 = g * T0 * d1, a2 = g * T1 * d2, a3 = g * T2 * d3, a4 = g * T3 * d4;
            const float b1 = s1 * d1, b2 = s2 * d2, b3 = s3 * d3, b4 = s4 * d4;
            const float A = a1 * a2 * a3 * a4;
            const float B = ((b1 * a2 + b2) * a3 + b3) * a4 + b4;
            const float kk = k * Tf;
            const float pre = comp ? 1.f + 0.4f * k : 1.f;
            const float u = (x * kInGain * pre - kk * B) / (1.f + kk * A);
            const float y1 = a1 * u + b1;
            const float y2 = a2 * y1 + b2;
            const float y3 = a3 * y2 + b3;
            const float y4 = a4 * y3 + b4;
            s1 = flushDenorm(2.f * y1 - s1);
            s2 = flushDenorm(2.f * y2 - s2);
            s3 = flushDenorm(2.f * y3 - s3);
            s4 = flushDenorm(2.f * y4 - s4);
            T0 = tanhDivX(u);
            T1 = tanhDivX(y1);
            T2 = tanhDivX(y2);
            T3 = tanhDivX(y3);
            T4 = tanhDivX(y4);
            Tf = tanhDivX(y4 * (1.f / kFbLim));
            const float post = comp ? 1.f + 0.15f * k : 1.f;
            float y = y4 * (post / kInGain) * eA * velGain;
            // ---- output stage: Basses shelf -> Drive -> DC blocker ----
            {
                const float v3 = y - shIc2_;
                const float v1 = shA1 * shIc1_ + shA2 * v3;
                const float v2 = shIc2_ + shA2 * shIc1_ + shA3 * v3;
                shIc1_ = flushDenorm(2.f * v1 - shIc1_);
                shIc2_ = flushDenorm(2.f * v2 - shIc2_);
                y = y + shM1_ * v1 + shM2_ * v2;
            }
            if (dMix > 0.f) {
                const float sat = (fastTanh(dG * y + dBias) - dTb) * dNorm;
                y += dMix * (sat - y);
            }
            y = dc_.tick(y) * kOutGain;
            L[i] += y;
            R[i] += y;
        }
        s_[0] = s1; s_[1] = s2; s_[2] = s3; s_[3] = s4;
        T_[0] = T0; T_[1] = T1; T_[2] = T2; T_[3] = T3; T_[4] = T4; Tf_ = Tf;
        if (envA_.stage == Contour::Idle) silentSamples_ += n;
        else silentSamples_ = 0;
    }
}

}  // namespace pnb
