// Penombre — "Poly 60" implementation. See Poly60.h for the signal-path overview.
#include "Poly60.h"

#include <cassert>

namespace pnb {
namespace poly60 {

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

// Chorus modes: LFO rate (Hz), delay range (ms), wet gain.
struct ChorusMode { float rate, loMs, hiMs, wet; };
constexpr ChorusMode kModes[4] = {
    {0.513f, 2.00f, 5.00f, 0.00f},  // off (parked on mode I settings)
    {0.513f, 2.00f, 5.00f, 0.85f},  // I   : slow, moderate depth
    {0.863f, 1.66f, 5.35f, 0.85f},  // II  : faster, deeper
    {9.75f, 3.30f, 3.70f, 0.85f},   // I+II: fast, shallow shimmer
};

constexpr float kHpfHz[4] = {8.f, 190.f, 420.f, 900.f};  // pos 0 = flat (DC guard only)
constexpr float kDrive = 0.22f;      // DCO level into the OTA cascade (OTA tanh knee = 1)
constexpr float kResMax = 4.3f;      // feedback at 100 % (self-oscillation from ~93 %)
constexpr float kFbLim = 0.17f;      // resonance-path limiter level (sets the self-oscillation amplitude)
constexpr float kVoiceGain = 0.17f;  // per-voice output scaling (calibration)

/// Output stage: slight cubic colour below the knee, then a tanh knee to a ceiling just under 0 dBFS.
inline float outStage(float x) {
    constexpr float t = 0.55f, c3 = 0.04f;
    constexpr float yt = t * (1.f - c3 * t * t);
    constexpr float st = 1.f - 3.f * c3 * t * t;  // slope at the knee (C1 continuity)
    constexpr float room = 0.985f - yt;
    const float a = std::fabs(x);
    if (a <= t) return x * (1.f - c3 * x * x);
    const float y = yt + room * fastTanh((a - t) * st / room);
    return x < 0.f ? -y : y;
}

}  // namespace

// ---------------------------------------------------------------------------
void BlepTable::design(double fs) {
    // Pass 0..19 kHz, stop from 29 kHz (or from fs - fpass at 1x, where the transition band is
    // centred on Nyquist): images never fold into the audio band, and the band-limited DCO leaves
    // headroom above the audio band for the nonlinear filter stages at 2x / 4x.
    const double fpass = std::min(19000.0, 0.41 * fs);
    const double fstop = std::min(fs - fpass, fpass + 10000.0);
    const double fc = 0.5 * (fpass + fstop) / fs;  // normalised cutoff (-6 dB)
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
    std::vector<double> S((size_t)total + 1, 0.0);
    double prev = kern(-(double)D), acc = 0.0;
    for (int i = 1; i <= total; ++i) {
        const double cur = kern(-(double)D + i * h);
        acc += 0.5 * (prev + cur) * h;
        S[(size_t)i] = acc;
        prev = cur;
    }
    const double norm = 1.0 / S[(size_t)total];
    const int W = 2 * D;
    step_.assign((size_t)((P + 1) * W), 0.f);
    for (int j = 0; j <= P; ++j) {
        for (int k = -D; k < D; ++k) {
            const size_t gi = (size_t)(((k + D) * P + j) * M);
            const double s = S[gi] * norm;
            const double u = (k >= 0) ? 1.0 : 0.0;  // side of the discontinuity of this segment
            step_[(size_t)(j * W + (k + D))] = (float)(s - u);
        }
    }
}

// ---------------------------------------------------------------------------
void Env::set(float a, float d, float s, float r) {
    sus = clampf(s, 0.f, 1.f);
    if (a != lastA) {
        lastA = a;
        const float t = std::max(a, 0.0005f);
        aC = 1.f - std::exp(-std::log(kTarget / (kTarget - 1.f)) / (t * sr));
    }
    if (d != lastD) { lastD = d; dC = std::exp(-6.9f / (std::max(d, 0.0005f) * sr)); }
    if (r != lastR) { lastR = r; rC = std::exp(-6.9f / (std::max(r, 0.0005f) * sr)); }
}

// ---------------------------------------------------------------------------
void BbdChorus::prepare(float sampleRate) {
    sr_ = sampleRate;
    line_.init((int)std::ceil(0.0065 * sr_) + 8);
    // MN3009-style band limiting: 4th-order Butterworth before and after the bucket chain.
    pre1_.set(9500.f, 0.541f, sr_);
    pre2_.set(9500.f, 1.307f, sr_);
    post1_.set(8800.f, 0.541f, sr_);
    post2_.set(8800.f, 1.307f, sr_);
    wetHp_.setCutoff(35.f, sr_);
    envAtt_ = 1.f - std::exp(-1.f / (0.004f * sr_));
    envRel_ = 1.f - std::exp(-1.f / (0.090f * sr_));
    reset();
}

void BbdChorus::reset() {
    line_.clear();
    pre1_.reset(); pre2_.reset(); post1_.reset(); post2_.reset();
    wetHp_.reset();
    const ChorusMode& m = kModes[mode_];
    center_ = 0.5f * (m.loMs + m.hiMs) * 1e-3f * sr_;
    depth_ = 0.5f * (m.hiMs - m.loMs) * 1e-3f * sr_;
    wet_ = m.wet;
    centerInc_ = depthInc_ = wetInc_ = 0.f;
    env_ = 0.f;
    phase_ = 0.25f;
    lastDelay_ = center_;
}

void BbdChorus::block(int n) {
    const ChorusMode& m = kModes[mode_];
    inc_ = m.rate / sr_;
    const float fn = (float)n;
    const float aShape = 1.f - std::exp(-fn / (0.040f * sr_));
    const float aWet = 1.f - std::exp(-fn / (0.015f * sr_));
    const float tc = 0.5f * (m.loMs + m.hiMs) * 1e-3f * sr_;
    const float td = 0.5f * (m.hiMs - m.loMs) * 1e-3f * sr_;
    centerInc_ = aShape * (tc - center_) / fn;
    depthInc_ = aShape * (td - depth_) / fn;
    wetInc_ = aWet * (m.wet - wet_) / fn;
}

inline void BbdChorus::tick(float x, float& l, float& r) {
    const float b = pre2_.tick(pre1_.tick(x).lp).lp;
    const float ab = std::fabs(b);
    env_ += (ab - env_) * (ab > env_ ? envAtt_ : envRel_);
    env_ = flushDenorm(env_);
    line_.write(b);
    phase_ += inc_;
    if (phase_ >= 1.f) phase_ -= 1.f;
    float tri = 4.f * std::fabs(phase_ - 0.5f) - 1.f;
    tri = 0.8f * tri + 0.2f * tri * (1.5f - 0.5f * tri * tri);  // slightly rounded corners
    const float d = center_ + depth_ * tri;
    center_ += centerInc_;
    depth_ += depthInc_;
    lastDelay_ = d;
    float w = 0.f;
    if (wet_ > 1e-5f || wetInc_ > 0.f) {
        float y = line_.readHermite(d);
        // compander: the expander lifts the bucket-chain hiss with the signal envelope
        y += noise_ * (6.0e-5f + 0.025f * env_) * rng_.bi();
        y = post2_.tick(post1_.tick(y).lp).lp;
        y = wetHp_.hp(y);
        w = wet_ * y;
    }
    wet_ = std::max(0.f, wet_ + wetInc_);
    l = x + w;
    r = x - w;
}

}  // namespace poly60

using namespace poly60;

// ---------------------------------------------------------------------------
void Poly60::addParams(ParamBuilder& b) {
    b.setSection("DCO");
    chk(b.choice("octave", "Octave", {"16'", "8'", "4'"}, 1), kOctave);
    chk(b.toggle("saw", "Scie", true), kSaw);
    chk(b.toggle("pulse", "Pulse", false), kPulse);
    chk(b.f("pw", "Largeur PW", 0.f, 100.f, 0.f, 1.f, "%"), kPwAmount);
    chk(b.choice("pwmsrc", "Source PWM", {"Manuel", "LFO", "ENV"}, 0), kPwmSource);
    chk(b.f("sub", "Sub", 0.f, 100.f, 0.f, 1.f, "%"), kSub);
    chk(b.f("noise", "Bruit", 0.f, 100.f, 0.f, 1.f, "%"), kNoise);
    b.setSection("Filtres");
    chk(b.i("hpf", "HPF", 0, 3, 0), kHpf);
    chk(b.f("cutoff", "Coupure", 20.f, 20000.f, 2500.f, 0.25f, "Hz"), kCutoff);
    chk(b.f("res", "Résonance", 0.f, 100.f, 15.f, 1.f, "%"), kResonance);
    chk(b.f("env", "Env VCF", -100.f, 100.f, 25.f, 1.f, "%"), kEnvAmount);
    chk(b.f("lfovcf", "LFO→VCF", 0.f, 100.f, 0.f, 1.f, "%"), kLfoVcf);
    chk(b.f("kybd", "Suivi clav.", 0.f, 100.f, 30.f, 1.f, "%"), kKeyFollow);
    chk(b.f("velvcf", "Vél→VCF", 0.f, 100.f, 0.f, 1.f, "%"), kVelVcf);
    b.setSection("Enveloppe");
    chk(b.choice("vca", "Mode VCA", {"ENV", "GATE"}, 0), kVcaMode);
    chk(b.f("attack", "Attaque", 0.0015f, 3.f, 0.005f, 0.3f, "s"), kAttack);
    chk(b.f("decay", "Déclin", 0.0015f, 12.f, 0.8f, 0.3f, "s"), kDecay);
    chk(b.f("sustain", "Maintien", 0.f, 100.f, 70.f, 1.f, "%"), kSustain);
    chk(b.f("release", "Relâche", 0.0015f, 12.f, 0.45f, 0.3f, "s"), kRelease);
    b.setSection("LFO");
    chk(b.f("lforate", "LFO vitesse", 0.1f, 20.f, 4.f, 0.4f, "Hz"), kLfoRate);
    chk(b.f("lfodelay", "LFO délai", 0.f, 3.f, 0.4f, 0.5f, "s"), kLfoDelay);
    chk(b.f("lfodco", "LFO→DCO", 0.f, 100.f, 0.f, 1.f, "%"), kLfoDco);
    b.setSection("Chorus");
    chk(b.choice("chorus", "Chorus", {"Arrêt", "I", "II", "I+II"}, 1), kChorus);
    chk(b.f("bbdnoise", "Bruit BBD", 0.f, 100.f, 25.f, 1.f, "%"), kBbdNoise);
    b.setSection("Global");
    chk(b.f("age", "Âge", 0.f, 100.f, 25.f, 1.f, "%"), kAge);
    chk(b.i("voices", "Voix", 1, kMaxVoices, 6), kVoices);
}

// ---------------------------------------------------------------------------
void Poly60::prepare(double sampleRate, int maxBlock) {
    sr_ = (float)sampleRate;
    maxBlock_ = std::max(1, maxBlock);
    blep_.design(sampleRate);
    const size_t n = (size_t)maxBlock_;
    for (auto* v : {&lfo_, &cutOct_, &kRes_, &envOct_, &gSaw_, &gPulse_, &gSub_, &gNoise_, &pw_, &lfoPitch_, &mono_})
        v->assign(n, 0.f);
    chorus_.prepare(sr_);
    Rng seedRng(0x5EED6060u);
    for (int i = 0; i < kMaxVoices; ++i) {
        Voice& v = voices_[i];
        v.rng.seed(0x1234567u + 7919u * (uint32_t)i);
        // component tolerances: unit gaussians, scaled by Âge at use
        v.tolPitch = clampf(seedRng.gauss(), -2.5f, 2.5f);
        v.tolCut = clampf(seedRng.gauss(), -2.5f, 2.5f);
        v.tolRes = clampf(seedRng.gauss(), -2.5f, 2.5f);
        v.tolEnv = clampf(seedRng.gauss(), -2.5f, 2.5f);
        v.tolDrift = 0.6f + 0.8f * seedRng.uni();
        v.env.prepare(sr_);
        v.phase = seedRng.uni();
    }
    hpfPos_ = -1;
    lastA_ = lastD_ = lastR_ = lastS_ = lastAge_ = -1.f;
    if (!paramsSeen_) {  // defaults until the host sends its first parameter block
        ParamLayout l;
        ParamBuilder b(l, "", "", "");
        addParams(b);
        for (int i = 0; i < kNumParams; ++i) p_[i] = l.def(i).def;
    }
    setParams(p_);
    reset();
}

void Poly60::reset() {
    for (Voice& v : voices_) {
        v.active = v.held = false;
        v.env.kill();
        v.gate = 0.f;
        v.blep.clear();
        for (int k = 0; k < 4; ++k) { v.s[k] = 0.f; v.T[k] = 1.f; }
        v.Tf = 1.f;
        v.high = false;
        v.sub = 1.f;
        v.drift = v.driftTarget = 0.f;
        v.prevPhaseErr = 0.f;
    }
    chorus_.reset();
    hpf_.reset();
    snap_ = true;
    lfoPhase_ = 0.f;
    lfoDelayClock_ = 1e9;
    silentSamples_ = 1 << 30;
    nextVoice_ = 0;
}

void Poly60::setVoiceEnv(Voice& v) {
    const float k = std::exp2(0.12f * age_ * v.tolEnv);  // +-8 % per sigma at 100 %
    v.env.set(p_[kAttack] * k, p_[kDecay] * k, p_[kSustain] * 0.01f, p_[kRelease] * k);
}

void Poly60::updateVoicePitch(Voice& v) {
    const double semis = (double)v.note + (double)octaveShift_ + (double)(v.tolPitch * age_ * 0.015f);
    const double hz = 440.0 * std::exp2((semis - 69.0) / 12.0);
    v.baseDt = hz / (double)sr_;
}

void Poly60::setParams(const float* p) {
    std::memcpy(p_, p, sizeof(float) * kNumParams);
    paramsSeen_ = true;
    const float oct = (p_[kOctave] - 1.f) * 12.f;
    const float age = clampf(p_[kAge] * 0.01f, 0.f, 1.f);
    const bool pitchDirty = (oct != octaveShift_) || (age != age_);
    octaveShift_ = oct;
    age_ = age;
    pwmSource_ = (int)p_[kPwmSource];
    gateMode_ = p_[kVcaMode] >= 0.5f;
    const int nv = std::max(1, std::min(kMaxVoices, (int)p_[kVoices]));
    if (nv < numVoices_)
        for (int i = nv; i < kMaxVoices; ++i)
            if (voices_[i].held) { voices_[i].held = false; voices_[i].env.gateOff(); }
    numVoices_ = nv;
    const bool envDirty = p_[kAttack] != lastA_ || p_[kDecay] != lastD_ || p_[kSustain] != lastS_ ||
                          p_[kRelease] != lastR_ || age_ != lastAge_;
    if (envDirty) {
        lastA_ = p_[kAttack]; lastD_ = p_[kDecay]; lastS_ = p_[kSustain]; lastR_ = p_[kRelease]; lastAge_ = age_;
        for (Voice& v : voices_) setVoiceEnv(v);
    }
    if (pitchDirty)
        for (Voice& v : voices_) if (v.active) updateVoicePitch(v);
    const int hp = std::max(0, std::min(3, (int)p_[kHpf]));
    if (hp != hpfPos_) { hpfPos_ = hp; hpf_.setCutoff(kHpfHz[hp], sr_); }
    chorus_.setMode((int)p_[kChorus]);
    chorus_.setNoise(p_[kBbdNoise] * 0.01f);
    lfoInc_ = clampf(p_[kLfoRate], 0.01f, 50.f) / sr_;
}

// ---------------------------------------------------------------------------
void Poly60::startVoice(Voice& v, float note, float vel) {
    v.note = note;
    v.vel = clampf(vel, 0.f, 1.f);
    v.velGain = 0.6f + 0.5f * v.vel;  // the original has no velocity: keep it gentle
    if (!v.active) {
        v.active = true;
        v.gate = 0.f;
        v.blep.clear();
    }
    v.held = true;
    v.order = ++orderCounter_;
    updateVoicePitch(v);
    setVoiceEnv(v);
    v.env.gateOn();  // analog behaviour: attack restarts from the current level
}

void Poly60::noteOn(float note, float velocity) {
    if (velocity <= 0.f) { noteOff(note); return; }
    bool anyHeld = false;
    for (const Voice& v : voices_) anyHeld |= v.held;
    if (!anyHeld) lfoDelayClock_ = 0.0;  // LFO delay restarts on a fresh phrase
    const int nv = numVoices_;
    int pick = -1;
    for (int i = 0; i < nv && pick < 0; ++i)
        if (voices_[i].active && voices_[i].note == note) pick = i;
    for (int j = 0; j < nv && pick < 0; ++j) {  // round-robin over free voices
        const int i = (nextVoice_ + j) % nv;
        if (!voices_[i].active) pick = i;
    }
    if (pick < 0) {  // quietest released voice
        float best = 1e9f;
        for (int i = 0; i < nv; ++i)
            if (!voices_[i].held && voices_[i].env.level < best) { best = voices_[i].env.level; pick = i; }
    }
    if (pick < 0) {  // oldest held voice
        unsigned oldest = ~0u;
        for (int i = 0; i < nv; ++i)
            if (voices_[i].order < oldest) { oldest = voices_[i].order; pick = i; }
    }
    if (pick < 0) pick = 0;
    nextVoice_ = (pick + 1) % nv;
    startVoice(voices_[pick], note, velocity);
    silentSamples_ = 0;
}

void Poly60::noteOff(float note) {
    for (Voice& v : voices_)
        if (v.held && v.note == note) { v.held = false; v.env.gateOff(); }
}

void Poly60::allNotesOff(bool hard) {
    for (Voice& v : voices_) {
        v.held = false;
        v.env.gateOff();
        if (hard) {
            v.active = false;
            v.env.kill();
            v.gate = 0.f;
            v.blep.clear();
        }
    }
    if (hard) { chorus_.reset(); hpf_.reset(); silentSamples_ = 1 << 30; }
}

int Poly60::activeVoices() const {
    int n = 0;
    for (const Voice& v : voices_) n += v.active ? 1 : 0;
    return n;
}

bool Poly60::isSilent() const { return silentSamples_ > (long)(0.12f * sr_); }

// ---------------------------------------------------------------------------
void Poly60::renderVoice(Voice& v, int n) {
    const int D = blep_.half();
    const float piOverFs = kPi / sr_;
    const float dtMax = std::min(20000.f, 0.4f * sr_) / sr_;
    const float gateC = 1.f - std::exp(-1.f / (0.0015f * sr_));
    const float noiseFloor = 1.0e-5f + 5.0e-5f * age_;
    const float kf = p_[kKeyFollow] * 0.01f;
    v.velOct = p_[kVelVcf] * 0.01f * 3.f * (v.vel - 0.7f);
    const float cutOff = kf * (v.note - 60.f) / 12.f + v.velOct + 0.15f * age_ * v.tolCut;
    const float resScale = 1.f + 0.035f * age_ * v.tolRes;
    const float target = v.held ? 1.f : 0.f;
    // slow pitch drift (octaves): random target every ~0.3 s, smoothed over ~0.6 s
    {
        const float fn = (float)n;
        if (v.rng.uni() < fn / (0.3f * sr_))
            v.driftTarget = v.rng.gauss() * age_ * v.tolDrift * (2.0f / 1200.f);
        const float a = 1.f - std::exp(-fn / (0.6f * sr_));
        const float end = v.drift + a * (v.driftTarget - v.drift);
        v.driftInc = (end - v.drift) / fn;
    }
    const BlepTable& tab = blep_;
    const bool envPwm = pwmSource_ == 2;
    float s0 = v.s[0], s1 = v.s[1], s2 = v.s[2], s3 = v.s[3];
    float T0 = v.T[0], T1 = v.T[1], T2 = v.T[2], T3 = v.T[3], Tf = v.Tf;
    float* mono = mono_.data();
    for (int i = 0; i < n; ++i) {
        const float e = v.env.tick();
        v.gate += (target - v.gate) * gateC;
        // ---- DCO ----
        float dt = (float)v.baseDt * exp2Fast(lfoPitch_[(size_t)i] + v.drift);
        v.drift += v.driftInc;
        dt = std::min(dt, dtMax);
        const float w = envPwm ? 0.5f - 0.45f * pw_[(size_t)i] * e : pw_[(size_t)i];  // high-time duty
        const float th = 1.f - w;
        const float gS = gSaw_[(size_t)i], gP = gPulse_[(size_t)i], gB = gSub_[(size_t)i];
        const float ph0 = v.phase;
        float ph1 = ph0 + dt;
        if (ph1 < 1.f) {
            const bool want = ph1 >= th;
            if (want != v.high) {
                const float e0 = v.prevPhaseErr, e1 = ph1 - th;
                const float den = e0 - e1;
                const float alpha = (std::fabs(den) > 1e-12f) ? clampf(e0 / den, 0.f, 1.f) : 1.f;
                v.blep.addStep(tab, (want ? 2.f : -2.f) * gP, 1.f - alpha);
                v.high = want;
            }
        } else {
            ph1 -= 1.f;
            const float inv = 1.f / dt;
            if (!v.high && ph0 < th && th < 1.f) {  // comparator edge just before the reset
                v.blep.addStep(tab, 2.f * gP, std::min(0.9999f, (ph1 + 1.f - th) * inv));
                v.high = true;
            }
            float amp = -2.f * gS;
            if (v.high) { amp -= 2.f * gP; v.high = false; }
            amp -= 2.f * v.sub * gB;
            v.sub = -v.sub;
            v.blep.addStep(tab, amp, std::min(0.9999f, ph1 * inv));
            if (ph1 >= th) {
                v.blep.addStep(tab, 2.f * gP, std::min(0.9999f, (ph1 - th) * inv));
                v.high = true;
            }
        }
        v.phase = ph1;
        v.prevPhaseErr = ph1 - th;
        const float naive = gS * (2.f * ph1 - 1.f) + gP * ((v.high ? 1.f : -1.f) - (2.f * w - 1.f)) + gB * v.sub;
        float x = v.blep.tick(naive, D);
        x += (gNoise_[(size_t)i] + noiseFloor) * v.rng.bi();
        // ---- VCF: 4 OTA stages, ZDF with per-stage linearised tanh ----
        const float oct = cutOct_[(size_t)i] + envOct_[(size_t)i] * e + cutOff;
        const float g = tanPade(exp2Fast(oct) * piOverFs);
        const float kLin = kRes_[(size_t)i] * resScale;
        const float k = kLin * Tf;  // feedback = k * Lim * tanh(y3 / Lim), linearised like the stages
        const float G0 = g * T0, G1 = g * T1, G2 = g * T2, G3 = g * T3;
        const float d0 = 1.f / (1.f + G0), d1 = 1.f / (1.f + G1), d2 = 1.f / (1.f + G2), d3 = 1.f / (1.f + G3);
        const float a0 = G0 * d0, a1 = G1 * d1, a2 = G2 * d2, a3 = G3 * d3;
        const float b0 = s0 * d0, b1 = s1 * d1, b2 = s2 * d2, b3 = s3 * d3;
        const float A = a0 * a1 * a2 * a3;
        const float B = ((b0 * a1 + b1) * a2 + b2) * a3 + b3;
        const float comp = 1.f + 0.25f * kLin;  // partial: bass still thins out with resonance
        const float u = (x * kDrive * comp - k * B) / (1.f + k * A);
        const float y0 = a0 * u + b0;
        const float y1 = a1 * y0 + b1;
        const float y2 = a2 * y1 + b2;
        const float y3 = a3 * y2 + b3;
        s0 = flushDenorm(2.f * y0 - s0);
        s1 = flushDenorm(2.f * y1 - s1);
        s2 = flushDenorm(2.f * y2 - s2);
        s3 = flushDenorm(2.f * y3 - s3);
        T0 = tanhDivX(u - y0);
        T1 = tanhDivX(y0 - y1);
        T2 = tanhDivX(y1 - y2);
        T3 = tanhDivX(y2 - y3);
        Tf = tanhDivX(y3 * (1.f / kFbLim));
        // ---- VCA ----
        const float amp = gateMode_ ? v.gate : e;
        mono[i] += y3 * (1.f / kDrive) * amp * v.velGain;
    }
    v.s[0] = s0; v.s[1] = s1; v.s[2] = s2; v.s[3] = s3;
    v.T[0] = T0; v.T[1] = T1; v.T[2] = T2; v.T[3] = T3; v.Tf = Tf;
    const bool done = gateMode_ ? (!v.held && v.gate < 1e-4f) : (v.env.stage == Env::Idle);
    if (done) {
        v.active = false;
        v.held = false;
        v.env.kill();
        v.gate = 0.f;
        v.blep.clear();
    }
}

// ---------------------------------------------------------------------------
void Poly60::process(float* outL, float* outR, int numSamples) {
    int offset = 0;
    while (offset < numSamples) {
        const int n = std::min(maxBlock_, numSamples - offset);
        float* L = outL + offset;
        float* R = outR + offset;
        offset += n;
        const float fn = (float)n;
        // ---- block-rate smoothing of the global controls (ramped per sample) ----
        const float aFast = snap_ ? 1.f : 1.f - std::exp(-fn / (0.003f * sr_));
        const float aMid = snap_ ? 1.f : 1.f - std::exp(-fn / (0.008f * sr_));
        snap_ = false;
        auto ramp = [&](float& state, float tgt, float a, float* dst) {
            const float start = state;
            const float end = state + a * (tgt - state);
            const float inc = (end - start) / fn;
            for (int i = 0; i < n; ++i) dst[i] = start + inc * (float)i;
            state = end;
        };
        ramp(sSaw_, p_[kSaw] >= 0.5f ? 1.f : 0.f, aFast, gSaw_.data());
        ramp(sPulse_, p_[kPulse] >= 0.5f ? 1.f : 0.f, aFast, gPulse_.data());
        ramp(sSub_, p_[kSub] * 0.01f, aFast, gSub_.data());
        ramp(sNoise_, p_[kNoise] * 0.01f, aFast, gNoise_.data());
        ramp(sPw_, p_[kPwAmount] * 0.01f, aMid, pw_.data());
        ramp(sCutOct_, std::log2(clampf(p_[kCutoff], 10.f, 30000.f)), aMid, cutOct_.data());
        ramp(sRes_, kResMax * clampf(p_[kResonance] * 0.01f, 0.f, 1.f), aMid, kRes_.data());
        ramp(sEnvOct_, p_[kEnvAmount] * 0.01f * 8.f, aMid, envOct_.data());
        // LFO (triangle) with delayed fade-in, then per-sample destinations
        {
            const double dly = (double)p_[kLfoDelay];
            auto ampAt = [&](double t) -> float {
                if (dly < 1e-3) return 1.f;
                return (float)std::min(1.0, std::max(0.0, (t - 0.4 * dly) / (0.6 * dly)));
            };
            const float a0 = ampAt(lfoDelayClock_);
            lfoDelayClock_ = std::min(1e9, lfoDelayClock_ + (double)n / (double)sr_);
            const float a1 = ampAt(lfoDelayClock_);
            const float aInc = (a1 - a0) / fn;
            float* lf = lfo_.data();
            for (int i = 0; i < n; ++i) {
                lfoPhase_ += lfoInc_;
                if (lfoPhase_ >= 1.f) lfoPhase_ -= 1.f;
                lf[i] = (1.f - 4.f * std::fabs(lfoPhase_ - 0.5f)) * (a0 + aInc * (float)i);
            }
            float lv0 = sLfoVcf_, ld0 = sLfoDco_;
            const float lvEnd = lv0 + aMid * (p_[kLfoVcf] * 0.01f * 3.f - lv0);
            const float d = p_[kLfoDco] * 0.01f;
            const float ldEnd = ld0 + aMid * (d * d * 3.f / 12.f - ld0);
            const float lvInc = (lvEnd - lv0) / fn, ldInc = (ldEnd - ld0) / fn;
            const bool lfoPwm = pwmSource_ == 1;
            for (int i = 0; i < n; ++i) {
                const float fi = (float)i;
                cutOct_[(size_t)i] += (lv0 + lvInc * fi) * lf[i];
                lfoPitch_[(size_t)i] = (ld0 + ldInc * fi) * lf[i];
                if (pwmSource_ == 0) pw_[(size_t)i] = 0.5f - 0.45f * pw_[(size_t)i];
                else if (lfoPwm) pw_[(size_t)i] = 0.5f - 0.45f * pw_[(size_t)i] * (0.5f + 0.5f * lf[i]);
                // ENV source: pw_ keeps the depth, the voice applies its envelope
            }
            sLfoVcf_ = lvEnd;
            sLfoDco_ = ldEnd;
        }
        // ---- voices ----
        std::fill(mono_.begin(), mono_.begin() + n, 0.f);
        bool any = false;
        for (Voice& v : voices_)
            if (v.active) { renderVoice(v, n); any = true; }
        if (any) silentSamples_ = 0;
        else silentSamples_ += n;
        // ---- HPF -> BBD chorus -> output stage ----
        chorus_.block(n);
        const float* m = mono_.data();
        for (int i = 0; i < n; ++i) {
            const float x = hpf_.hp(m[i] * kVoiceGain);
            float l, r;
            chorus_.tick(x, l, r);
            L[i] += outStage(l);
            R[i] += outStage(r);
        }
    }
}

}  // namespace pnb
