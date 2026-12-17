// Penombre — "Electric": tonewheel organ. See Tonewheel.h.
#include "Tonewheel.h"

#include <algorithm>
#include <cmath>

#include "ElectricDsp.h"

namespace pnb {
namespace electric {

namespace {
// driving / driven teeth of the 12 gear pairs, C .. B (published gear table of the tonewheel generator)
const int kGearA[12] = {85, 71, 67, 105, 103, 84, 74, 98, 96, 88, 67, 108};
const int kGearB[12] = {104, 82, 73, 108, 100, 77, 64, 80, 74, 64, 46, 70};
// drawbars: semitones from the 8' (16', 5 1/3', 8', 4', 2 2/3', 2', 1 3/5', 1 1/3', 1')
const float kBarOffset[kBars] = {-12.f, 7.f, 0.f, 12.f, 19.f, 24.f, 28.f, 31.f, 36.f};
constexpr double kMotorRevPerSec = 20.0;  // 1200 rpm synchronous motor
constexpr float kBarAmp = 0.062f;         // one wheel at drawbar 8 (output calibration)
}  // namespace

double TonewheelOrgan::gearHz(int w) {
    w = std::clamp(w, 1, kWheels);
    int pc, teeth;
    if (w <= 84) {
        pc = (w - 1) % 12;
        teeth = 2 << ((w - 1) / 12);
    } else {
        pc = w - 85 + 5;  // C8 .. F#8 on the gears of F .. B
        teeth = 192;
    }
    return kMotorRevPerSec * (double)kGearA[pc] / (double)kGearB[pc] * (double)teeth;
}
double TonewheelOrgan::etHz(int w) { return 440.0 * std::pow(2.0, (double)(w + 23 - 69) / 12.0); }
float TonewheelOrgan::barOffset(int bar) { return kBarOffset[std::clamp(bar, 0, kBars - 1)]; }
int TonewheelOrgan::wheelFor(int key, int bar) {
    int w = key - 23 + (int)kBarOffset[std::clamp(bar, 0, kBars - 1)];
    while (w > kWheels) w -= 12;   // foldback at the top of the generator
    while (w < 1) w += 12;         // and below its lowest wheel
    return w;
}

// ---------------------------------------------------------------------------------------------------------------
void Scanner::prepare(float fs) {
    fs_ = fs;
    step_ = 0.000125f * fs;  // 0.125 ms per tap: V3 sweeps 1 ms
    lpA_ = 1.f - std::exp(-kTwoPi * 6500.f / fs);
    reset();
}
void Scanner::reset() {
    std::fill(line_, line_ + 1024, 0.f);
    w_ = 0;
    lp_ = 0.f;
    ph_ = 0.0;
    wet_ = depth_ = chorus_ = 0.f;
}
void Scanner::process(float* x, int n) {
    static const float kSpan[4] = {0.f, 2.8f, 4.8f, 8.f};  // taps swept by V1, V2, V3
    const int m = mode_;
    const float targetDepth = m <= 0 ? depth_ : kSpan[m > 3 ? m - 3 : m];
    const float targetWet = m <= 0 ? 0.f : 1.f;
    const float targetChorus = m >= 4 ? 0.5f : 0.f;
    if (m <= 0 && wet_ < 1e-4f) {
        // keep the line filled so that switching on is clean
        for (int i = 0; i < n; ++i) {
            lp_ += lpA_ * (x[i] - lp_);
            w_ = (w_ + 1) & 1023;
            line_[w_] = lp_;
        }
        wet_ = 0.f;
        return;
    }
    const float a = 1.f - std::exp(-(float)n / (0.03f * fs_));
    const float w0 = wet_, d0 = depth_, c0 = chorus_;
    wet_ += (targetWet - wet_) * a;
    depth_ += (targetDepth - depth_) * a;
    chorus_ += (targetChorus - chorus_) * a;
    const float dw = (wet_ - w0) / (float)n, dd = (depth_ - d0) / (float)n, dc = (chorus_ - c0) / (float)n;
    float wet = w0, depth = d0, chorus = c0;
    const double inc = (double)rateHz_ / (double)fs_;
    for (int i = 0; i < n; ++i) {
        wet += dw;
        depth += dd;
        chorus += dc;
        lp_ += lpA_ * (x[i] - lp_);
        w_ = (w_ + 1) & 1023;
        line_[w_] = lp_;
        ph_ += inc;
        if (ph_ >= 1.0) ph_ -= 1.0;
        const float tri = 1.f - std::fabs(2.f * (float)ph_ - 1.f);  // up the line and back down
        const float s = depth * tri;
        const int k = (int)s;
        const float f = s - (float)k;
        const float wgt = f * f * (3.f - 2.f * f);  // the rotor plate passes from one stator plate to the next
        auto tap = [&](int j) {
            const float d = 2.f + (float)j * step_;
            const int di = (int)d;
            const float df = d - (float)di;
            const float y0 = line_[(w_ - di) & 1023], y1 = line_[(w_ - di - 1) & 1023];
            return y0 + (y1 - y0) * df;
        };
        const float v = (1.f - wgt) * tap(k) + wgt * tap(k + 1);
        const float dry = line_[(w_ - 2) & 1023];
        const float scanned = v * (1.f - chorus) + dry * chorus;
        x[i] = x[i] + wet * (scanned - x[i]);
    }
}

// ---------------------------------------------------------------------------------------------------------------
void TonewheelOrgan::prepare(float fs) {
    fs_ = fs;
    reset();
}

void TonewheelOrgan::reset() {
    for (auto& nt : notes_) nt = Note{};
    percEnv_ = 0.f;
    heldCount_ = 0;
    motorRev_ = 0.0;
}

void TonewheelOrgan::setInstance(uint32_t seed) {
    instSeed_ = seed;
    for (int w = 1; w <= kWheels; ++w) {
        const uint32_t h = seed * 0x9e3779b1u + (uint32_t)w * 0x85ebca6bu;
        wheelPhase_[w] = hash01(h);
        // level taper of the generator (bottom and top wheels weaker) and each wheel's own magnet / pole gap
        const float taperDb = -1.2f * std::max(0.f, (12.f - (float)w) / 12.f) - 3.f * std::max(0.f, ((float)w - 60.f) / 31.f);
        wheelLevel_[w] = std::pow(10.f, (taperDb + 0.6f * hashGauss(h ^ 0x1234567u)) * 0.05f);
        // tooth profile: some 3rd (and a trace of 2nd) harmonic, more on the big low wheels
        const float lowness = std::max(0.f, 1.f - (float)w / 60.f);
        wheelH3_[w] = (0.004f + 0.035f * lowness) * (0.7f + 0.6f * hash01(h ^ 0x9a1u));
        wheelH2_[w] = 0.006f * hash01(h ^ 0x51u) * (0.5f + lowness);
        // leakage: the wheel on the same shaft (4 octaves away) and the neighbouring filter
        leakA_[w] = 0.0063f * std::pow(10.f, 0.3f * hashGauss(h ^ 0xabcu));
        leakB_[w] = 0.0035f * std::pow(10.f, 0.3f * hashGauss(h ^ 0xdefu));
    }
}

void TonewheelOrgan::set(const OrganSettings& s) {
    set_ = s;
    // T60 1 s (fast) / 4 s (slow)
    const float t60 = s.percFast ? 1.0f : 4.0f;
    percDecay_ = std::exp(-6.9078f / (t60 * fs_));
}

int TonewheelOrgan::heldKeys() const {
    int c = 0;
    for (const auto& nt : notes_) c += (nt.active && nt.held) ? 1 : 0;
    return c;
}

void TonewheelOrgan::tuneNote(Note& nt) {
    const double bendRatio = std::pow(2.0, ((double)nt.frac + (double)nt.bend) / 12.0);
    for (int j = 0; j < kOrganOsc; ++j) {
        Osc& o = nt.osc[j];
        const double f = (set_.exact ? etHz(o.wheel) : gearHz(o.wheel)) * bendRatio;
        o.cpr = f / kMotorRevPerSec;
    }
}

void TonewheelOrgan::scheduleClose(Note& nt, const NoteVariation& v, float life, uint32_t seed) {
    Rng r(seed * 0x2545F491u + 77u);
    const float click = clampf(set_.click, 0.f, 1.f);
    // switching ramp: abrupt (1 sample) at Click 100 %, 4 ms (no click) at 0
    const float rampMs = 4.f * (1.f - click) * (1.f - click) + 0.01f;
    const int ramp = std::max(1, (int)(rampMs * 0.001f * fs_));
    // the key travels: the nine contacts close one after the other within a few milliseconds
    const float travel = 0.0012f + 0.0025f * (0.4f + 0.6f * life) * (0.5f + v.velocity * 0.5f);
    const int base = (int)(v.delay * fs_);
    for (int j = 0; j <= kBars; ++j) {
        Contact& c = nt.con[j];
        c.rampOn = ramp;
        c.rampOff = std::max(1, ramp * 2);
        c.ev = 0;
        c.nEv = 0;
        const int t = base + (int)((0.2f + 0.8f * r.uni()) * travel * fs_);
        c.t[c.nEv] = t; c.st[c.nEv++] = 1;
        // contact bounce: one or two short openings, more with Click and wear
        const float pBounce = click * (0.35f + 0.5f * set_.wear);
        int tt = t;
        for (int b = 0; b < 2 && c.nEv < 3 && r.uni() < pBounce; ++b) {
            tt += 1 + (int)((0.04f + 0.3f * r.uni()) * 0.001f * fs_);
            c.t[c.nEv] = tt; c.st[c.nEv++] = 0;
            tt += 1 + (int)((0.03f + 0.25f * r.uni()) * 0.001f * fs_);
            c.t[c.nEv] = tt; c.st[c.nEv++] = 1;
        }
    }
    // the percussion contact rides with the 1' contact
    nt.con[kBars] = nt.con[kBars - 1];
}

void TonewheelOrgan::scheduleOpen(Note& nt, int ramp, uint32_t seed) {
    Rng r(seed * 0x9E3779B9u + 13u);
    const float spread = 0.0015f * fs_;
    for (int j = 0; j <= kBars; ++j) {
        Contact& c = nt.con[j];
        c.ev = 0;
        c.nEv = 1;
        c.t[0] = nt.counter + (int)(r.uni() * spread);
        c.st[0] = 0;
        c.rampOff = ramp > 0 ? ramp : c.rampOff;
    }
}

void TonewheelOrgan::noteOn(float note, const NoteVariation& v, float life, uint32_t seed) {
    // single-trigger percussion: only when every key was up
    if (heldKeys() == 0) percEnv_ = 1.f;
    // a free slot, else the oldest released note, else the oldest held one
    int slot = -1;
    for (int i = 0; i < kOrganNotes && slot < 0; ++i)
        if (!notes_[i].active) slot = i;
    if (slot < 0) {
        unsigned best = ~0u;
        for (int i = 0; i < kOrganNotes; ++i)
            if (!notes_[i].held && notes_[i].age < best) { best = notes_[i].age; slot = i; }
    }
    if (slot < 0) {
        unsigned best = ~0u;
        for (int i = 0; i < kOrganNotes; ++i)
            if (notes_[i].age < best) { best = notes_[i].age; slot = i; }
    }
    Note& nt = notes_[slot];
    nt = Note{};
    nt.active = true;
    nt.held = true;
    nt.key = note;
    nt.pitch = note;
    nt.keyInt = (int)std::lround(note);
    nt.frac = note - (float)nt.keyInt;
    nt.age = ++ageCounter_;
    for (int j = 0; j < kBars; ++j) nt.osc[j].wheel = wheelFor(nt.keyInt, j);
    const int w8 = nt.osc[2].wheel;
    nt.osc[kBars].wheel = w8 + 48 <= kWheels ? w8 + 48 : w8 - 48 >= 1 ? w8 - 48 : w8 + 36;
    nt.osc[kBars + 1].wheel = std::min(w8 + 1, kWheels);
    for (int j = 0; j < kOrganOsc; ++j) {
        Osc& o = nt.osc[j];
        o.h2 = wheelH2_[o.wheel];
        o.h3 = wheelH3_[o.wheel];
        o.phase0 = wheelPhase_[o.wheel];
        o.gain = -1.f;  // takes its level at the first block (the contacts do the switching)
    }
    tuneNote(nt);
    // contact resistance: each busbar contact of this key passes a slightly different level this time
    Rng r(seed ^ 0x6C8E9CF5u);
    const float sigma = life * (0.06f + 0.18f * set_.wear);
    for (int j = 0; j < kBars; ++j) nt.cr[j] = std::exp(sigma * r.gauss());
    scheduleClose(nt, v, life, seed);
}

void TonewheelOrgan::noteOff(float note) {
    Note* best = nullptr;
    for (auto& nt : notes_)
        if (nt.active && nt.held && nt.key == note && (!best || nt.age < best->age)) best = &nt;
    if (!best) return;
    best->held = false;
    scheduleOpen(*best, 0, (uint32_t)best->age * 2654435761u);
}

void TonewheelOrgan::allNotesOff(bool hard) {
    for (auto& nt : notes_) {
        if (!nt.active) continue;
        nt.held = false;
        scheduleOpen(nt, hard ? (int)(0.004f * fs_) : 0, (uint32_t)nt.age * 2654435761u);
    }
}

void TonewheelOrgan::setBend(float note, float semitones) {
    for (auto& nt : notes_)
        if (nt.active && nt.key == note) nt.bend = semitones;
}

bool TonewheelOrgan::silent() const {
    for (const auto& nt : notes_)
        if (nt.active) return false;
    return true;
}

void TonewheelOrgan::render(int n, float* mono) {
    // drawbar gains (3 dB per step), percussion routing
    float bar[kBars];
    const float leakFloor = set_.leakage * 0.0025f;
    for (int j = 0; j < kBars; ++j) {
        const float lv = clampf(set_.bars[j], 0.f, 8.f);
        bar[j] = lv <= 0.f ? leakFloor : std::pow(10.f, (lv - 8.f) * 0.15f) * (lv < 1.f ? lv : 1.f);
        bar[j] = std::max(bar[j], leakFloor);
    }
    float percGain = 0.f;
    int percBar = set_.percThird ? 4 : 3;
    if (set_.perc) {
        bar[kBars - 1] = leakFloor;  // the 1' busbar feeds the percussion
        if (!set_.percSoft) {
            for (int j = 0; j < kBars; ++j) bar[j] *= 0.708f;
            percGain = 1.25f;
        } else {
            percGain = 0.55f;
        }
    }
    const float leakScale = 0.25f + 1.6f * set_.leakage;
    const double revPerSample = kMotorRevPerSec * motor_ / (double)fs_;
    const float gA = 1.f - std::exp(-1.f / (0.012f * fs_));  // a drawbar takes a hand's movement to move
    float percBuf[kOBlock];
    std::fill(percBuf, percBuf + n, 0.f);
    for (auto& nt : notes_) {
        if (!nt.active) continue;
        tuneNote(nt);
        // oscillators: exact phase of the shared wheel at the start of the block
        for (int j = 0; j < kOrganOsc; ++j) {
            Osc& o = nt.osc[j];
            const double ph = motorRev_ * o.cpr + (double)o.phase0;
            const double th = kTwoPi * (ph - std::floor(ph));
            o.c = (float)std::cos(th);
            o.s = (float)std::sin(th);
            const double dth = kTwoPi * o.cpr * revPerSample;
            o.cr = (float)std::cos(dth);
            o.sr = (float)std::sin(dth);
            const float wl = wheelLevel_[o.wheel];
            if (j < kBars) o.gTarget = bar[j] * wl * nt.cr[j] * kBarAmp;
            else o.gTarget = (j == kBars ? leakA_[nt.osc[2].wheel] : leakB_[nt.osc[2].wheel]) * leakScale * kBarAmp;
        }
        for (int j = 0; j < kOrganOsc; ++j)
            if (nt.osc[j].gain < 0.f) nt.osc[j].gain = nt.osc[j].gTarget;
        float* out = mono;
        bool anyOpen = false;
        for (int s = 0; s < n; ++s) {
            // contacts
            for (int j = 0; j <= kBars; ++j) {
                Contact& c = nt.con[j];
                while (c.ev < c.nEv && nt.counter >= c.t[c.ev]) {
                    c.target = (float)c.st[c.ev];
                    const int ramp = c.target > c.g ? c.rampOn : c.rampOff;
                    c.step = (c.target - c.g) / (float)ramp;
                    ++c.ev;
                }
                if (c.step != 0.f) {
                    c.g += c.step;
                    if ((c.step > 0.f && c.g >= c.target) || (c.step < 0.f && c.g <= c.target)) { c.g = c.target; c.step = 0.f; }
                }
            }
            float sum = 0.f, pv = 0.f;
            for (int j = 0; j < kOrganOsc; ++j) {
                Osc& o = nt.osc[j];
                const float c = o.c, sn = o.s;
                o.c = c * o.cr - sn * o.sr;
                o.s = sn * o.cr + c * o.sr;
                o.gain += (o.gTarget - o.gain) * gA;
                const float wave = sn + o.h2 * 2.f * sn * c + o.h3 * sn * (3.f - 4.f * sn * sn);
                const int cj = j < kBars ? j : 2;
                sum += wave * o.gain * nt.con[cj].g;
                if (j == percBar) pv = wave * wheelLevel_[o.wheel];
            }
            out[s] += sum;
            percBuf[s] += pv * nt.con[kBars].g;
            ++nt.counter;
        }
        for (int j = 0; j <= kBars; ++j)
            if (nt.con[j].g > 0.f || nt.con[j].ev < nt.con[j].nEv) anyOpen = true;
        if (!nt.held && !anyOpen) nt.active = false;
    }
    // percussion through the shared envelope
    if (percGain > 0.f) {
        for (int s = 0; s < n; ++s) {
            mono[s] += percBuf[s] * percEnv_ * percGain * kBarAmp;
            percEnv_ *= percDecay_;
        }
    } else {
        percEnv_ *= std::pow(percDecay_, (float)n);
    }
    if (percEnv_ < 1e-6f) percEnv_ = 0.f;
    motorRev_ += revPerSample * (double)n;
}

}  // namespace electric
}  // namespace pnb
