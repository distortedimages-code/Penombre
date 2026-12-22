// Penombre — "Electric": the Ondes (ribbon, intensity key, diffuseurs). See OndesModel.h.
#include "OndesModel.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "ElectricDsp.h"

namespace pnb {
namespace electric {

namespace {
constexpr float kOutGain = 0.30f;      // calibration: velocity 0.8, Principal, about -15 dBFS peak
constexpr float kGongGain = 0.7f;
constexpr float kGongIn = 20.f;      // resonant gain of one mode (a harmonic exactly on it)
constexpr int kGongLow = 6, kGongMid = 18;  // the cascade: low modes -> middle and high, middle -> high
constexpr float kGongNl = 10.f, kGongDisp = 3.f, kGongDirect = 0.8f;
constexpr float kPalmeGain = 0.55f;
inline float smooth01(float x) { x = clampf(x, 0.f, 1.f); return x * x * (3.f - 2.f * x); }
}  // namespace

void OndesSynth::prepare(float fs) {
    fs_ = fs;
    k_ = 1.f / fs;
    // timbre tables
    for (int w = 0; w < 5; ++w)
        for (int h = 0; h < kOHarm; ++h) tabS_[w][h] = tabC_[w][h] = 0.f;
    for (int h = 0; h < kOHarm; ++h) {
        const float n = (float)(h + 1);
        const bool odd = ((h + 1) & 1) != 0;
        log2n_[h + 1] = std::log2(n);
        // Peak: all harmonics in cosine phase, slowly falling: a train of rounded pulses
        tabC_[1][h] = std::pow(n, -0.55f) * std::exp(-n / 22.f);
        tabS_[2][h] = odd ? 1.f / n : 0.f;                         // Square
        tabS_[3][h] = odd ? std::pow(n, -1.35f) : 0.012f / n;      // Creux
        tabS_[4][h] = std::pow(n, -0.3f) * (h == 0 ? 0.45f : 1.f) * (odd ? 1.f : -1.f);  // Nasal (before formants)
    }
    tabS_[0][0] = 1.f; tabS_[0][1] = 0.012f; tabS_[0][2] = 0.006f;  // the oscillator's own slight impurity
    for (int w = 0; w < 5; ++w) {
        double e = 0.0;
        for (int h = 0; h < kOHarm; ++h) {
            float f = 1.f;
            if (w == 4) f = waveAmp(4, h, 262.f);
            e += 0.5 * ((double)tabS_[w][h] * tabS_[w][h] + (double)tabC_[w][h] * tabC_[w][h]) * f * f;
        }
        norm_[w] = (float)(0.7071 / std::sqrt(std::max(e, 1e-9)));
    }
    // loudspeakers
    prHp_.set(Biquad::HighPass, 70.f, 0.9f, 0.f, fs);
    prPk_.set(Biquad::Peak, 2400.f, 1.2f, 2.5f, fs);
    prLp_.set(Biquad::LowPass, 7500.f, 0.75f, 0.f, fs);
    paHp_.set(Biquad::HighPass, 160.f, 0.8f, 0.f, fs);
    paLp_.set(Biquad::LowPass, 5000.f, 0.7f, 0.f, fs);
    paPk_.set(Biquad::Peak, 3200.f, 1.5f, 5.f, fs);
    meHp_.set(Biquad::HighPass, 120.f, 0.8f, 0.f, fs);
    dispA_ = 1.f - std::exp(-kTwoPi * 180.f / fs);
    vA_ = 1.f - std::exp(-kTwoPi * 2500.f / fs);
    mePk_.set(Biquad::Peak, 3600.f, 1.2f, 6.f, fs);
    toneApplied_ = 99.f;
    setInstance(seed_);
    reset();
}

void OndesSynth::setInstance(uint32_t seed) {
    seed_ = seed;
    // gong: 48 inharmonic modes from 110 Hz to about 8 kHz, long in the middle, each with its own drive and
    // pick-up points (two "microphones": decorrelated stereo)
    for (int i = 0; i < kGong; ++i) {
        const uint32_t h = seed * 0x9e3779b1u + (uint32_t)i * 0x85ebca6bu + 0x6a09e667u;
        const float f = 110.f * std::pow((float)(i + 1), 1.1f) * (1.f + 0.035f * hashGauss(h));
        gongF_[i] = std::min(f, 0.42f * fs_);
        const float t60 = 5.5f * std::pow(f / 110.f, -0.45f);
        const float sig = 6.9078f / t60;
        const float r = std::exp(-sig * k_);
        const float s = std::sin(kPi * gongF_[i] * k_);
        ga2_[i] = r * r;
        gA_[i] = -(1.f - r) * (1.f - r) - 4.f * r * s * s;
        gRr_[i] = r;  // (kept: the stiffening retunes A from it)
        const float sign = hash01(h ^ 0x55u) < 0.5f ? -1.f : 1.f;
        gb_[i] = k_ * (1.f + r * r) * sig * sign * (0.6f + 0.4f * hash01(h ^ 0x77u)) * std::pow(f / 500.f, -0.25f);
        gL_[i] = (hash01(h ^ 0x99u) < 0.5f ? -1.f : 1.f) * (0.5f + 0.5f * hash01(h ^ 0xaau));
        gR_[i] = (hash01(h ^ 0xbbu) < 0.5f ? -1.f : 1.f) * (0.5f + 0.5f * hash01(h ^ 0xccu));
        // the low modes' displacement (in velocity-like units) feeds the high ones squared
        // displacement of the low and middle modes in velocity-like units (they stretch the plate)
        gw_[i] = i < kGongMid ? kTwoPi * gongF_[i] * k_ * (hash01(h ^ 0xddu) < 0.5f ? -1.f : 1.f) : 0.f;
        // how strongly that stretching forces the higher modes
        gnl_[i] = i >= kGongLow ? k_ * sig * (hash01(h ^ 0xeeu) < 0.5f ? -1.f : 1.f) * (0.5f + hash01(h ^ 0xffu)) : 0.f;
    }
    for (int s = 0; s < kPalme; ++s) {
        const uint32_t h = seed * 0x2545F491u + (uint32_t)s * 0x9E3779B9u;
        float pl, pr;
        panGains(((float)(s % 12) / 11.f * 1.6f - 0.8f) * (s < 12 ? 1.f : -1.f) + 0.1f * hashGauss(h), pl, pr);
        str_[s].panL = pl;
        str_[s].panR = pr;
    }
}

void OndesSynth::reset() {
    for (auto& v : vo_) v = Voice{};
    for (int i = 0; i < kGong; ++i) gq_[i] = gp_[i] = 0.f;
    stretch_ = 0.f; riseApplied_ = 0.f; vLp_ = 0.f; dispLp_ = 0.f;
    sP_ = set_.principal; sPa_ = set_.palme; sM_ = set_.metal; sTone_ = set_.tone; sDrive_ = set_.drive; sGong_ = set_.gong;
    prHp_.reset(); prPk_.reset(); prLp_.reset(); paHp_.reset(); paLp_.reset(); paPk_.reset(); meHp_.reset(); mePk_.reset();
    for (auto& s : str_) {
        std::memset(s.buf, 0, sizeof(s.buf));
        s.w = 0; s.apX = s.apY = s.lp = 0.f; s.gm = 1.f; s.retune = false;
    }
    palmeInit_ = false;
    harmDirty_ = true;
    quiet_ = 1.f;
}

void OndesSynth::set(const OndesSettings& s) {
    const bool modeChanged = s.palmeHarmony != set_.palmeHarmony;
    set_ = s;
    nGong_ = s.eco ? kGong / 2 : kGong;
    if (modeChanged) harmDirty_ = true;
    if (std::fabs(s.palmeDecay - palmeDecayApplied_) > 1e-3f) {
        palmeDecayApplied_ = s.palmeDecay;
        for (auto& st : str_)
            if (!st.retune) tuneString(st, st.pitch);
    }
}

void OndesSynth::setHarmony(const float* chord, int nChord, const float* scale, int nScale, float period) {
    nChord_ = std::min(nChord, 12);
    nScale_ = std::min(nScale, 16);
    for (int i = 0; i < nChord_; ++i) chord_[i] = chord[i];
    for (int i = 0; i < nScale_; ++i) scale_[i] = scale[i];
    period_ = period > 1.f ? period : 12.f;
    harmDirty_ = true;
}

float OndesSynth::waveAmp(int wave, int h, float f0) const {
    if (wave != 4) return 1.f;
    // two nasal formants
    const float fh = f0 * (float)(h + 1);
    const float a = std::log2(std::max(fh, 1.f) / 1250.f), b = std::log2(std::max(fh, 1.f) / 2700.f);
    return 1.f + 2.5f * std::exp(-a * a / (2.f * 0.09f)) + 1.3f * std::exp(-b * b / (2.f * 0.05f));
}

// ---------------------------------------------------------------------------------------------------------------
void OndesSynth::voiceOn(Voice& vo, float note, float velocity, const NoteVariation& v, bool legato) {
    vo.key = note;
    vo.target = note + v.pitchCents * 0.01f * 0.3f;  // the instrument itself: a fraction of a cent
    vo.gate = true;
    vo.velPress = clampf(0.3f + 0.7f * velocity * v.velocity, 0.05f, 1.f);
    // touch: harder = faster, and every gesture a little different
    const float base = 0.004f + 0.35f * set_.touch * set_.touch;
    vo.attackT = base * (1.25f - 0.6f * velocity) * std::exp(-3.f * v.hardness);
    vo.bright = v.brightness * 1.2f + v.hardness * 0.4f;  // the touch colours the tone a little differently each time
    vo.rng.seed(v.seed);
    // this note's vibrato: rate and depth drawn from the touch's variation (v.spread, v.noise scale with Life)
    vo.rateVar = 1.f + 0.4f * (v.spread - 1.f);
    vo.depthVar = std::max(0.3f, 1.f + 1.5f * v.noise);
    vo.delay = (int)(v.delay * fs_);
    const bool fresh = !vo.active || (!legato && vo.amp < 0.03f);
    if (fresh) {
        // a new phrase: the finger lands on the ribbon (a few cents off, then corrects), or the key is pressed
        if (!vo.active) {
            vo.press = vo.press2 = 0.f;
            vo.amp = 0.f;
            vo.pc = 1.f; vo.ps = 0.f;
            vo.vibPh = vo.rng.uni();
        }
        vo.pitch = vo.target;
        vo.pvel = 0.f;
        vo.land = set_.keyboard ? 0.f : v.pitchCents * 5.f;
        vo.landK = std::exp(-(float)kOSub * k_ / (0.12f + 0.12f * vo.rng.uni()));
        vo.age = 0.f;
        vo.vibFade = 0.f;
    } else if (set_.keyboard) {
        vo.pitch = vo.target;  // keys: no slide
        vo.pvel = 0.f;
        vo.age = std::min(vo.age, 0.15f);
    } else {
        // the ring slides to the new note: longer for a larger interval
        const float dist = std::fabs(vo.target - vo.pitch);
        const float T = (0.02f + 0.5f * set_.glide * set_.glide) * (0.35f + 0.65f * std::sqrt(std::min(dist, 24.f) / 12.f));
        vo.glideW = 4.2f / std::max(T, 0.004f);
        vo.age = std::min(vo.age, 0.15f);  // the vibrato resettles after the slide
    }
    vo.active = true;
}

void OndesSynth::noteOn(float note, float velocity, const NoteVariation& v) {
    const int nv = set_.duo ? 2 : 1;
    if (nv == 1) {
        Voice& vo = vo_[0];
        if (vo.nStack < 8) { vo.stackKey[vo.nStack] = note; vo.stack[vo.nStack] = 1; ++vo.nStack; }
        const bool legato = vo.gate && vo.active;
        voiceOn(vo, note, velocity, v, legato);
        return;
    }
    // duo: a free voice, else the older one (it slides to the new note)
    int pick = -1;
    for (int i = 0; i < nv && pick < 0; ++i)
        if (!vo_[i].gate) pick = i;
    if (pick < 0) pick = voAge_[0] <= voAge_[1] ? 0 : 1;
    Voice& vo = vo_[pick];
    voAge_[pick] = ++order_;
    vo.nStack = 1;
    vo.stackKey[0] = note;
    voiceOn(vo, note, velocity, v, vo.gate && vo.active);
}

void OndesSynth::noteOff(float note) {
    const int nv = set_.duo ? 2 : 1;
    for (int i = 0; i < nv; ++i) {
        Voice& vo = vo_[i];
        // remove from the held stack
        int j = 0;
        for (int k = 0; k < vo.nStack; ++k)
            if (vo.stackKey[k] != note) vo.stackKey[j++] = vo.stackKey[k];
        const bool removed = j != vo.nStack;
        vo.nStack = j;
        if (!removed) continue;
        if (vo.key != note) continue;
        if (vo.nStack > 0 && !set_.duo) {
            // back to the last held note: the finger slides there
            NoteVariation nv0;
            const float back = vo.stackKey[vo.nStack - 1];
            vo.key = back;
            vo.target = back;
            const float dist = std::fabs(vo.target - vo.pitch);
            const float T = set_.keyboard ? 0.006f : (0.02f + 0.5f * set_.glide * set_.glide) * (0.35f + 0.65f * std::sqrt(std::min(dist, 24.f) / 12.f));
            vo.glideW = 4.2f / std::max(T, 0.004f);
            (void)nv0;
        } else {
            vo.gate = false;
        }
    }
}

void OndesSynth::allNotesOff(bool hard) {
    for (auto& vo : vo_) {
        vo.gate = false;
        vo.nStack = 0;
        vo.expr = false;
        if (hard) vo.attackT = 0.003f;
    }
}

void OndesSynth::expression(float note, float pressure, float timbre, float bend) {
    for (auto& vo : vo_)
        if (vo.active && vo.key == note) {
            vo.expr = true;
            vo.exprPress = clampf(pressure, 0.f, 1.f);
            vo.timbre = clampf(timbre, 0.f, 1.f);
            vo.bend = clampf(bend, -48.f, 48.f);
        }
}

// ---------------------------------------------------------------------------------------------------------------
void OndesSynth::tuneString(PString& s, float pitch) {
    s.pitch = pitch;
    s.target = pitch;
    const float f = midiToHz(pitch);
    const float D = fs_ / f;
    const float w = kTwoPi * f * k_;
    // metal strings: bright loop filter, long ring (Palme: 1.5 .. 9.5 s at 200 Hz)
    const float a = 0.06f + 0.22f * (1.f - set_.palmeDecay);
    s.lpA = a;
    const float dlp = std::atan2(a * std::sin(w), 1.f - a * std::cos(w)) / w;
    float rem = D - dlp;
    int N = (int)(rem - 0.5f);
    N = std::clamp(N, 2, kPalmeLen - 4);
    const float d = clampf(rem - (float)N, 0.1f, 1.9f);
    s.di = N;
    s.apC = (1.f - d) / (1.f + d);
    const float t60 = (1.5f + 8.f * set_.palmeDecay) * std::pow(std::max(f, 50.f) / 200.f, -0.4f);
    const float gt = std::pow(10.f, -3.f / (t60 * f));
    const float hm = (1.f - a) / std::sqrt(1.f - 2.f * a * std::cos(w) + a * a);
    s.g = std::min(gt / hm, 0.99995f);
    s.drive = (1.f - gt) * 1.0f;
}

void OndesSynth::palmeTargets() {
    harmDirty_ = false;
    float T[kPalme];
    int nt = 0;
    auto fold = [&](float p) {
        while (p < 43.f) p += 12.f;
        while (p > 88.f) p -= 12.f;
        return p;
    };
    auto has = [&](float p) {
        for (int i = 0; i < nt; ++i)
            if (std::fabs(T[i] - p) < 0.02f) return true;
        return false;
    };
    if (set_.palmeHarmony && nChord_ > 0) {
        const float per = period_;
        const float oct[3] = {-per, 0.f, per};
        for (float o : oct)
            for (int c = 0; c < nChord_ && nt < kPalme; ++c) {
                float p = chord_[c] + o;
                if (per == 12.f) p = fold(p);
                if (p >= 40.f && p <= 92.f && !has(p)) T[nt++] = p;
            }
        for (int c = 0; c < nScale_ && nt < kPalme; ++c) {
            float p = scale_[c];
            if (per == 12.f) p = fold(p);
            if (p >= 40.f && p <= 92.f && !has(p)) T[nt++] = p;
        }
        for (int c = 0; c < nScale_ && nt < kPalme; ++c) {
            float p = scale_[c] + per;
            if (p >= 40.f && p <= 92.f && !has(p)) T[nt++] = p;
        }
    }
    for (int i = 0; nt < kPalme; ++i) {
        const float p = 48.f + (float)(i % 24);
        if (!has(p) || i >= 24) T[nt++] = p;
    }
    // strings already at a target keep ringing; the others retune (muted while their tension changes)
    bool used[kPalme] = {};
    bool done[kPalme] = {};
    for (int s = 0; s < kPalme; ++s)
        for (int t = 0; t < kPalme; ++t)
            if (!used[t] && std::fabs(str_[s].target - T[t]) < 0.02f) { used[t] = true; done[s] = true; break; }
    int t = 0;
    for (int s = 0; s < kPalme; ++s) {
        if (done[s]) continue;
        while (t < kPalme && used[t]) ++t;
        if (t >= kPalme) break;
        used[t] = true;
        if (!palmeInit_) tuneString(str_[s], T[t]);
        else { str_[s].target = T[t]; str_[s].retune = true; }
    }
    palmeInit_ = true;
}

// ---------------------------------------------------------------------------------------------------------------
void OndesSynth::renderVoice(Voice& vo, int n, float* out) {
    const float dt = (float)kOSub * k_;
    const float aRel = 1.f - std::exp(-dt / (0.02f + 1.2f * set_.release * set_.release));
    float a[kOHarm], b[kOHarm];
    int pos = 0;
    while (pos < n) {
        const int m = std::min(kOSub, n - pos);
        // ---- intensity key
        float target = vo.expr ? vo.exprPress : (vo.gate ? vo.velPress : 0.f);
        if (vo.delay > 0) { vo.delay -= m; target = 0.f; }
        const float aAtt = 1.f - std::exp(-dt / std::max(vo.attackT, 0.001f));
        const float coef = target > vo.press ? aAtt : aRel;
        vo.press += coef * (target - vo.press);
        vo.press2 += coef * (vo.press - vo.press2);
        const float ampNew = std::pow(std::max(vo.press2, 0.f), 1.6f);
        // ---- ribbon: finger glide (mass-spring, slightly under-damped), landing correction, vibrato
        const float W = vo.glideW;
        const float acc = W * W * (vo.target - vo.pitch) - 2.f * 0.78f * W * vo.pvel;
        vo.pvel += acc * dt;
        vo.pitch += vo.pvel * dt;
        vo.land *= vo.landK;
        vo.age += dt;
        // slow wanders (rate, depth) and the hand's tremor: one-pole filtered noises, unit variance
        {
            const float a1 = 1.f - std::exp(-dt / 0.7f), a2 = 1.f - std::exp(-dt / 1.1f), a3 = 1.f - std::exp(-dt / 0.035f);
            vo.n1 += a1 * (vo.rng.gauss() * std::sqrt((2.f - a1) / a1) - vo.n1);
            vo.n2 += a2 * (vo.rng.gauss() * std::sqrt((2.f - a2) / a2) - vo.n2);
            vo.n3 += a3 * (vo.rng.gauss() * std::sqrt((2.f - a3) / a3) - vo.n3);
        }
        const float delayS = 0.05f + 1.2f * set_.vibDelay;
        vo.vibFade = smooth01((vo.age - delayS) / 0.6f);
        const float sliding = std::min(1.f, std::fabs(vo.pvel) * 0.4f);
        const float life = set_.life;
        const float rate = set_.vibRate * vo.rateVar * (1.f + 0.06f * life * vo.n1);
        vo.vibPh += rate * dt;
        if (vo.vibPh >= 1.f) vo.vibPh -= 1.f;
        const float depth = set_.vibDepth * 42.f * vo.depthVar * std::max(0.f, 1.f + 0.22f * life * vo.n2) * vo.vibFade * (1.f - 0.8f * sliding);
        const float vib = depth * (std::sin(kTwoPi * vo.vibPh) + 0.12f * std::sin(2.f * kTwoPi * vo.vibPh));
        const float tremor = 0.6f * life * vo.n3;
        const float pitchNow = vo.pitch + vo.bend + (vo.land + vib + tremor + driftCents_) * 0.01f;
        const float f0 = midiToHz(pitchNow);
        const float dth = kTwoPi * f0 * k_;
        const float dc = std::cos(dth), ds = std::sin(dth);
        // ---- timbre: tilt (Brightness, touch, MPE timbre), band limit
        const int w = std::clamp(set_.wave, 0, 4);
        const float bright = (set_.bright - 0.5f) * 2.f + vo.bright + (vo.timbre - 0.5f) * 1.2f + 0.35f * (vo.press2 - 0.6f);
        const float slope = clampf(bright, -2.f, 1.5f) * 0.9f;
        const float nyq = 0.45f * fs_;
        int H = 0;
        for (int h = 0; h < kOHarm; ++h) {
            const float fh = f0 * (float)(h + 1);
            float g = 0.f;
            if (fh < nyq) {
                const float lim = clampf((nyq - fh) / (0.08f * fs_), 0.f, 1.f);
                g = std::exp2(slope * log2n_[h + 1]) * lim * waveAmp(w, h, f0) * norm_[w];
                H = h + 1;
            }
            a[h] = tabS_[w][h] * g;
            b[h] = tabC_[w][h] * g;
        }
        // a change of wave or brightness glides over the sub-block (the timbre switches are not clicks)
        const int Hm = std::max(H, vo.hN);
        float da[kOHarm], db[kOHarm], ca[kOHarm], cb[kOHarm];
        const float invM = 1.f / (float)m;
        for (int h = 0; h < Hm; ++h) {
            da[h] = (a[h] - vo.hA[h]) * invM;
            db[h] = (b[h] - vo.hB[h]) * invM;
            ca[h] = vo.hA[h];
            cb[h] = vo.hB[h];
            vo.hA[h] = a[h];
            vo.hB[h] = b[h];
        }
        for (int h = Hm; h < kOHarm; ++h) { vo.hA[h] = a[h]; vo.hB[h] = b[h]; }
        vo.hN = H;
        // breath band (follows the pitch)
        const float bw = std::tan(kPi * std::min(2.f * f0, 0.4f * fs_) * k_);
        const float bk = 1.f / 3.f, ba1 = 1.f / (1.f + bw * (bw + bk)), ba2 = bw * ba1, ba3 = bw * ba2;
        const float breath = set_.breath * 0.5f;
        // ---- samples
        const float amp0 = vo.amp, dA = (ampNew - amp0) / (float)m;
        float amp = amp0;
        float pc = vo.pc, ps = vo.ps;
        for (int i = 0; i < m; ++i) {
            amp += dA;
            const float nc = pc * dc - ps * ds;
            ps = ps * dc + pc * ds;
            pc = nc;
            float zr = pc, zi = ps, acc2 = 0.f;
            for (int h = 0; h < Hm; ++h) {
                ca[h] += da[h];
                cb[h] += db[h];
                acc2 += ca[h] * zi + cb[h] * zr;
                const float r2 = zr * pc - zi * ps;
                zi = zr * ps + zi * pc;
                zr = r2;
            }
            // souffle
            const float nz = vo.rng.bi();
            const float v3 = nz - vo.bpS2;
            const float v1 = ba1 * vo.bpS1 + ba2 * v3;
            const float v2 = vo.bpS2 + ba2 * vo.bpS1 + ba3 * v3;
            vo.bpS1 = 2.f * v1 - vo.bpS1;
            vo.bpS2 = 2.f * v2 - vo.bpS2;
            // a second band-pass in series: the breath stays a band around the note
            const float u3 = v1 - vo.bpT2;
            const float u1 = ba1 * vo.bpT1 + ba2 * u3;
            const float u2 = vo.bpT2 + ba2 * vo.bpT1 + ba3 * u3;
            vo.bpT1 = 2.f * u1 - vo.bpT1;
            vo.bpT2 = 2.f * u2 - vo.bpT2;
            out[pos + i] += amp * (acc2 + breath * u1 * 4.f);
        }
        const float nr = 1.f / std::sqrt(pc * pc + ps * ps);
        vo.pc = pc * nr;
        vo.ps = ps * nr;
        vo.amp = ampNew;
        pos += m;
    }
    if (!vo.gate && vo.amp < 1e-6f && vo.press2 < 1e-5f) {
        vo.active = false;
        vo.expr = false;
    }
}

void OndesSynth::render(int n, float* L, float* R) {
    float* x = buf_;
    std::fill(x, x + n, 0.f);
    bool any = false;
    for (auto& vo : vo_)
        if (vo.active) { renderVoice(vo, n, x); any = true; }
    if (harmDirty_) palmeTargets();
    // mix settings glide over the block
    const float a = 1.f - std::exp(-(float)n / (0.01f * fs_));
    const float P0 = sP_, Pa0 = sPa_, M0 = sM_, D0 = sDrive_, G0 = sGong_;
    sP_ += a * (set_.principal - sP_);
    sPa_ += a * (set_.palme - sPa_);
    sM_ += a * (set_.metal - sM_);
    sDrive_ += a * (set_.drive - sDrive_);
    sGong_ += a * (set_.gong - sGong_);
    sTone_ += a * (set_.tone - sTone_);
    if (std::fabs(sTone_ - toneApplied_) > 2e-3f) {
        toneApplied_ = sTone_;
        prLp_.set(Biquad::LowPass, 7500.f * std::exp2(1.2f * sTone_), 0.75f, 0.f, fs_);
        prPk_.set(Biquad::Peak, 2400.f, 1.2f, 2.5f + 3.f * sTone_, fs_);
    }
    const float invN = 1.f / (float)n;
    const float dP = (sP_ - P0) * invN, dPa = (sPa_ - Pa0) * invN, dM = (sM_ - M0) * invN;
    const float drive = 0.5f * (D0 + sDrive_);
    const float gDrv = 1.f + 4.f * drive * drive;
    const float gOut = kOutGain / std::pow(gDrv, 0.75f);
    const float gg = 0.5f * (G0 + sGong_);
    const float gamma = 6.f * gg * gg + 0.4f * gg;
    float P = P0, Pa = Pa0, M = M0;
    float peak = 0.f;
    for (int i = 0; i < n; ++i) {
        P += dP;
        Pa += dPa;
        M += dM;
        // the drive of the loudspeakers: their cones and the gong's coil reach their excursion limits
        const float xd = fastTanh(x[i] * gDrv) * gOut;
        float l = 0.f, r = 0.f;
        {
            const float y = prLp_.tick(prPk_.tick(prHp_.tick(xd)));
            l += y * P * 0.95f;
            r += y * P * 0.86f;
        }
        // Palme: the speaker drives the soundboard and its strings
        {
            const float u = paLp_.tick(paHp_.tick(xd)) * Pa;
            float sl = 0.f, sr = 0.f;
            for (int s = 0; s < kPalme; ++s) {
                PString& st = str_[s];
                const float rd = st.buf[(st.w - st.di + 1) & (kPalmeLen - 1)];
                const float y = st.apC * rd + st.apX - st.apC * st.apY;
                st.apX = rd;
                st.apY = y;
                st.lp = (1.f - st.lpA) * y + st.lpA * st.lp;
                const float o = st.lp * st.g;
                st.w = (st.w + 1) & (kPalmeLen - 1);
                st.buf[st.w] = flushDenorm(o) + st.drive * u * st.gm;
                sl += o * st.gm * st.panL;
                sr += o * st.gm * st.panR;
            }
            const float d = paPk_.tick(u) * 0.35f;
            l += sl * kPalmeGain + Pa * d;
            r += sr * kPalmeGain + Pa * d * 0.8f;
        }
        // Metallique: transducer -> gong modes (+ the low modes' stretching feeding the high ones)
        {
            const float v = meHp_.tick(xd) * M;
            // the transducer's coil and the plate's mass: the modes are fed below about 2.5 kHz
            vLp_ += vA_ * (v - vLp_);
            // the plate's stretching (von Karman-like, quadratic, saturating): low -> middle/high, middle -> high
            // (the plate's overall displacement under the transducer, plus its low modes)
            dispLp_ += dispA_ * (v - dispLp_);
            float w1 = kGongDisp * dispLp_, w2 = 0.f;
            for (int g = 0; g < kGongLow; ++g) w1 += gw_[g] * gq_[g];
            for (int g = kGongLow; g < kGongMid; ++g) w2 += gw_[g] * gq_[g];
            const float s1 = w1 * w1, s2 = w2 * w2;
            const float f1 = gamma * kGongNl * s1 / (1.f + 2.f * s1), f2 = gamma * kGongNl * s2 / (1.f + 2.f * s2);
            float gl = 0.f, gr = 0.f;
            for (int g = 0; g < nGong_; ++g) {
                const float fnl = g < kGongMid ? f1 : f1 + f2;
                const float p = ga2_[g] * gp_[g] + gA_[g] * gq_[g] + gb_[g] * vLp_ * kGongIn + gnl_[g] * fnl;
                gp_[g] = p;
                gq_[g] += p;
                gl += gL_[g] * p;
                gr += gR_[g] * p;
            }
            // the plate's broadband radiation under the transducer (the modes add the ringing halo)
            const float d = mePk_.tick(v) * kGongDirect;
            l += gl * kGongGain + M * d;
            r += gr * kGongGain + M * d;
        }
        L[i] += l;
        R[i] += r;
        peak = std::max(peak, std::fabs(l) + std::fabs(r));
    }
    // palme strings being retuned: muted while the new tension settles
    for (auto& st : str_) {
        if (st.retune) {
            st.gm -= (float)n / (0.012f * fs_);
            if (st.gm <= 0.f) {
                st.gm = 0.f;
                std::memset(st.buf, 0, sizeof(st.buf));
                st.apX = st.apY = st.lp = 0.f;
                tuneString(st, st.target);
                st.retune = false;
            }
        } else if (st.gm < 1.f) {
            st.gm = std::min(1.f, st.gm + (float)n / (0.012f * fs_));
        }
    }
    for (int g = 0; g < nGong_; ++g) { gq_[g] = flushDenorm(gq_[g]); gp_[g] = flushDenorm(gp_[g]); }
    for (Biquad* b : {&prHp_, &prPk_, &prLp_, &paHp_, &paLp_, &paPk_, &meHp_, &mePk_}) b->flush();
    vLp_ = flushDenorm(vLp_);
    dispLp_ = flushDenorm(dispLp_);
    // stiffening: a plate driven hard stretches and every mode rises a little (the gong's pitch glide), more with "Gong"
    {
        float e = 0.f;
        for (int g = 0; g < kGongLow; ++g) { const float w = gw_[g] * gq_[g]; e += w * w; }
        stretch_ += 0.2f * (std::min(e, 4.f) - stretch_);
        const float rise = 1.f + 0.012f * gg * stretch_;
        if (std::fabs(rise - riseApplied_) > 2e-5f) {
            riseApplied_ = rise;
            for (int g = 0; g < nGong_; ++g) {
                const float sn = std::sin(kPi * std::min(gongF_[g] * rise, 0.45f * fs_) * k_);
                const float r = gRr_[g];
                gA_[g] = -(1.f - r) * (1.f - r) - 4.f * r * sn * sn;
            }
        }
    }
    if (!any && peak < 2e-6f) quiet_ += (float)n * k_;
    else quiet_ = 0.f;
}

bool OndesSynth::silent() const {
    for (const auto& vo : vo_)
        if (vo.active) return false;
    return quiet_ > 0.05f;
}

}  // namespace electric
}  // namespace pnb
