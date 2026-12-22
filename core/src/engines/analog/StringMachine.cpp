// Penombre — "Analog": divide-down string machine. See StringMachine.h.
#include "StringMachine.h"

#include <algorithm>
#include <cmath>

namespace pnb {
namespace analog {

namespace {
constexpr float kTopBase = 120.f;  // master lines: C9 .. B9 (MIDI 120 .. 131.99)
// formant networks: high-pass, three peaks (Hz, dB, Q), low-pass — body resonances of the bowed instruments
// (air mode A0, main wood modes, bridge hill), the horn a single broad brass formant
struct Formant { float hp; float pk[3][3]; float lp, lpQ; };
const Formant kForm[StringMachine::kRegisters] = {
    {190.f, {{290.f, 3.f, 1.8f}, {540.f, 3.5f, 2.2f}, {2900.f, 6.f, 1.0f}}, 7500.f, 0.7f},   // violin
    {140.f, {{240.f, 3.f, 1.8f}, {430.f, 4.f, 2.2f}, {2100.f, 5.f, 1.0f}}, 5200.f, 0.7f},    // viola
    {55.f, {{105.f, 3.f, 1.6f}, {220.f, 4.5f, 2.0f}, {1250.f, 4.f, 1.1f}}, 3600.f, 0.7f},    // cello
    {110.f, {{950.f, 8.f, 1.3f}, {2400.f, 3.f, 1.5f}, {300.f, -2.f, 0.8f}}, 4200.f, 0.9f},  // horn
};
// loudness of the registers (measured: equal peak level for a held chord, tests/engines/analog)
const float kRegTrim[StringMachine::kRegisters] = {1.0f, 1.1f, 1.0f, 0.8f};
constexpr float kOutGain = 0.045f;
}  // namespace

float StringMachine::noteHz(float note) { return midiToHz(note); }

void StringMachine::prepare(float fs, const BlepTable* table) {
    fs_ = fs;
    T_ = table;
    for (int r = 0; r < kRegisters; ++r) {
        const Formant& F = kForm[r];
        form_[r][0].set(Biquad::HighPass, F.hp, 0.7f, 0.f, fs);
        for (int p = 0; p < 3; ++p) form_[r][1 + p].set(Biquad::Peak, F.pk[p][0], F.pk[p][2], F.pk[p][1], fs);
        form_[r][4].set(Biquad::LowPass, F.lp, F.lpQ, 0.f, fs);
        regGain_[r] = kRegTrim[r];
    }
    dc_.prepare(fs, 8.f);
    for (auto& k : keys_) k.env.prepare(fs);
    toneHz_ = -1.f;
    reset();
}

void StringMachine::reset() {
    for (auto& m : masters_) m = Master{};
    for (auto& k : keys_) {
        k.active = k.held = false;
        k.holds = 0;
        k.master = -1;
        k.env.kill();
        k.fade = 1.f;
        k.fadeStep = 0.f;
    }
    for (auto& r : ring_) r.clear();
    for (auto& f : form_)
        for (auto& b : f) b.reset();
    for (auto& g : regCur_) g = 0.f;
    tone_.reset();
    dc_.reset();
    tail_ = 0.f;
}

int StringMachine::findMaster(float cls) {
    int freeIdx = -1;
    unsigned oldest = ~0u;
    for (int i = 0; i < kMasters; ++i) {
        Master& m = masters_[i];
        if (m.cls >= 0.f) {
            float d = std::fabs(m.cls - cls);
            d = std::min(d, 12.f - d);
            if (d < 1e-3f) return i;
        }
        if (m.users == 0 && (m.cls < 0.f || m.lastUse < oldest)) {
            // never used first, then the one idle for longest
            if (m.cls < 0.f) { if (freeIdx < 0 || masters_[freeIdx].cls >= 0.f) { freeIdx = i; oldest = 0; } }
            else if (freeIdx < 0 || (masters_[freeIdx].cls >= 0.f && m.lastUse < oldest)) { freeIdx = i; oldest = m.lastUse; }
        }
    }
    if (freeIdx < 0) {
        // every line is sounding (more than 24 pitch classes held): the nearest one
        float best = 1e9f;
        for (int i = 0; i < kMasters; ++i) {
            float d = std::fabs(masters_[i].cls - cls);
            d = std::min(d, 12.f - d);
            if (d < best) { best = d; freeIdx = i; }
        }
        return freeIdx;
    }
    Master& m = masters_[freeIdx];
    m.cls = cls;
    m.baseInc = 2.0 * (double)midiToHz(kTopBase + cls) / (double)fs_ * 4294967296.0;
    m.inc = (uint64_t)(m.baseInc * std::exp2((double)lastClock_ / 12.0));
    // the line has been running all along: an arbitrary phase
    m.P = ((uint64_t)rng_.next() << 32) | (uint64_t)rng_.next();
    return freeIdx;
}

void StringMachine::setupTaps(Key& k, float pitch, const float contact[kFeet]) {
    const float o = std::floor(pitch / 12.f);
    const int m8 = (int)(10.f - o);                // division of the 8' (C9 line / 2^m)
    const int mm[kFeet] = {m8 + 1, m8, std::max(m8 - 1, 0)};
    const Master& M = masters_[k.master];
    for (int f = 0; f < kFeet; ++f) {
        Tap& t = k.tap[f];
        const int m = std::max(0, std::min(mm[f], 20));
        const float hz = midiToHz(kTopBase + M.cls) / (float)(1 << m);
        // staircase resolution: every step below 0.45 fs (one event per sample at most, band-limited by the table)
        int b = 4;
        while (b > 1 && hz * (float)(1 << b) > 0.45f * fs_) --b;
        b = std::min(b, m + 1);
        t.bits = b;
        t.k = m - b + 1;
        t.bus = f;
        t.w = contact[f];
        t.s = (uint32_t)((M.P + k.off) >> (32 + t.k));
    }
}

void StringMachine::noteOn(float note, float velocity, const NoteVariation& v, const Organic& org, float life) {
    (void)life;
    // a key: the same key again, a free keyer, the quietest released, else the oldest
    int pick = -1;
    for (int i = 0; i < kKeys && pick < 0; ++i)
        if (keys_[i].active && keys_[i].note == note) pick = i;
    for (int i = 0; i < kKeys && pick < 0; ++i)
        if (!keys_[i].active) pick = i;
    if (pick < 0) {
        float best = 1e9f;
        for (int i = 0; i < kKeys; ++i)
            if (!keys_[i].held && keys_[i].env.level < best) { best = keys_[i].env.level; pick = i; }
    }
    if (pick < 0) {
        unsigned oldest = ~0u;
        for (int i = 0; i < kKeys; ++i)
            if (keys_[i].order < oldest) { oldest = keys_[i].order; pick = i; }
    }
    Key& k = keys_[pick];
    const bool same = k.active && k.note == note;
    k.order = ++counter_;
    const float wear = org.wear();
    // velocity (string machines had none: a moderate sensitivity, normalised at 0.8)
    const float vs = clampf(velSens_, 0.f, 1.f);
    const float vv = clampf(velocity * v.velocity, 0.f, 1.2f);
    const float vg = ((1.f - vs) + vs * std::pow(vv, 1.3f)) / ((1.f - vs) + vs * std::pow(0.8f, 1.3f));
    // the builder's voicing: the top octaves a little louder (the formant networks roll them off)
    const float voicing = 2.5f * std::max(0.f, (note + range_ - 72.f) / 12.f);
    k.gain = vg * dbToGain(voicing + (0.25f + 0.9f * wear) * org.keyGauss(note, 44u));
    // contacts of the three footages: the key's own (fixed) and this press's (Life)
    Rng r(v.seed * 0x2545F491u + 0x6A09E667u);
    float contact[kFeet];
    for (int f = 0; f < kFeet; ++f) {
        const float keyDb = (0.2f + 1.0f * wear) * org.keyGauss(note, 40u + (uint32_t)f);
        const float pressDb = org.life() * (3.2f + 2.f * wear) * clampf(r.gauss(), -2.5f, 2.5f);
        contact[f] = dbToGain(keyDb + pressDb);
    }
    if (same) {
        // the key pressed again while its keyer still releases: new contacts, the keyer charges from where it is
        if (!k.held)
            for (int f = 0; f < kFeet; ++f) k.tap[f].w = contact[f];
        k.held = true;
        ++k.holds;
        k.fade = 1.f;
        k.fadeStep = 0.f;
        k.env.gateOn();
        return;
    }
    if (k.active && k.master >= 0) masters_[k.master].users--;
    const float pitch = note + range_;
    float cls = pitch - 12.f * std::floor(pitch / 12.f);
    if (cls >= 12.f - 1e-5f) cls = 0.f;
    k.master = findMaster(cls);
    masters_[k.master].users++;
    masters_[k.master].lastUse = counter_;
    k.note = note;
    k.off = 0;
    k.offInc = 0;
    k.press = 0.f; k.timbre = 0.5f; k.bend = 0.f;
    setupTaps(k, pitch, contact);
    k.atk = std::exp((0.05f + 0.2f * wear) * org.keyGauss(note, 45u) - 3.f * v.hardness);
    k.rel = std::exp((0.05f + 0.2f * wear) * org.keyGauss(note, 46u)) * v.decay;
    if (!k.active) k.env.kill();
    k.active = true;
    k.held = true;
    k.holds = 1;
    k.fade = 1.f;
    k.fadeStep = 0.f;
    k.env.set(atk_ * k.atk, 1.f, 1.f, rel_ * k.rel);
    k.env.gateOn();
}

void StringMachine::noteOff(float note) {
    for (auto& k : keys_) {
        if (!k.held || k.note != note) continue;
        if (--k.holds > 0) return;
        k.held = false;
        k.env.gateOff();
        return;
    }
}

void StringMachine::allNotesOff(bool hard) {
    for (auto& k : keys_) {
        if (!k.active) continue;
        k.held = false;
        k.holds = 0;
        k.env.gateOff();
        if (hard) k.fadeStep = 1.f / (0.008f * fs_);
    }
}

void StringMachine::expression(float note, float pressure, float timbre, float bend) {
    for (auto& k : keys_) {
        if (!k.active || k.note != note) continue;
        k.press = clampf(pressure, 0.f, 1.f);
        k.timbre = clampf(timbre, 0.f, 1.f);
        k.bend = clampf(bend, -48.f, 48.f);
    }
}

int StringMachine::activeKeys() const {
    int c = 0;
    for (const auto& k : keys_) c += k.active ? 1 : 0;
    return c;
}

bool StringMachine::silent() const {
    for (const auto& k : keys_)
        if (k.active) return false;
    return tail_ < 1e-6f;
}

void StringMachine::render(int n, float* L, float* R, const Settings& s) {
    range_ = s.range;
    velSens_ = s.velSens;
    // the clock: drift and vibrato move every line together
    lastClock_ = s.clockSemis;
    const double speed = std::exp2((double)s.clockSemis / 12.0);
    for (auto& m : masters_)
        if (m.cls >= 0.f) m.inc = (uint64_t)(m.baseInc * speed);
    // keyer times
    const bool timesChanged = s.attack != atk_ || s.release != rel_;
    atk_ = s.attack;
    rel_ = s.release;
    int act[kKeys];
    int na = 0;
    for (int i = 0; i < kKeys; ++i) {
        Key& k = keys_[i];
        if (!k.active) continue;
        if (timesChanged) k.env.set(atk_ * k.atk, 1.f, 1.f, rel_ * k.rel);
        // MPE bend: this key's dividers run on their own offset
        const double ratio = std::exp2((double)k.bend / 12.0) - 1.0;
        k.offInc = (int64_t)(ratio * (double)masters_[k.master].inc);
        act[na++] = i;
    }
    // registers and tone (block smoothing)
    const float sm = 1.f - std::exp(-(float)n / (0.02f * fs_));
    float rg0[kRegisters], rgd[kRegisters];
    bool regOn[kRegisters];
    for (int r = 0; r < kRegisters; ++r) {
        rg0[r] = regCur_[r];
        regCur_[r] += sm * (clampf(s.reg[r], 0.f, 1.f) - regCur_[r]);
        if (regCur_[r] < 1e-5f && s.reg[r] <= 0.f) regCur_[r] = 0.f;
        rgd[r] = (regCur_[r] - rg0[r]) / (float)n;
        regOn[r] = regCur_[r] > 0.f || rg0[r] > 0.f;
    }
    toneCur_ += sm * (clampf(s.cutHz, 40.f, 0.45f * fs_) - toneCur_);
    if (std::fabs(toneCur_ - toneHz_) > 0.5f || s.res != toneRes_) {
        toneHz_ = toneCur_;
        toneRes_ = s.res;
        tone_.set(toneHz_, 0.62f + 5.f * s.res * s.res, fs_);
    }
    const int D = T_->half();
    float peak = 0.f;
    for (int i = 0; i < n; ++i) {
        for (auto& m : masters_)
            if (m.cls >= 0.f) m.P += m.inc;
        float naive[kFeet] = {0.f, 0.f, 0.f};
        for (int a = 0; a < na; ++a) {
            Key& k = keys_[act[a]];
            if (!k.active) continue;
            float e = k.env.tick();
            if (k.fadeStep > 0.f) {
                k.fade -= k.fadeStep;
                if (k.fade <= 0.f) { k.fade = 0.f; k.env.kill(); }
            }
            const float amp = e * k.fade * k.gain * (1.f + k.press);
            const Master& M = masters_[k.master];
            k.off += (uint64_t)k.offInc;
            const uint64_t P = M.P + k.off;
            const double incTot = (double)M.inc + (double)k.offInc;
            const float tw[kFeet] = {1.5f - k.timbre, 1.f, 0.5f + k.timbre};
            for (int f = 0; f < kFeet; ++f) {
                Tap& t = k.tap[f];
                const int sh = 32 + t.k;
                const uint32_t sNew = (uint32_t)(P >> sh);
                const float w = amp * t.w * tw[f];
                const uint32_t steps = sNew - t.s;
                if (steps != 0u) {
                    if (steps <= 8u && incTot > 0.0) {
                        const uint64_t mask = (sh >= 64) ? ~0ull : ((1ull << sh) - 1ull);
                        const double frac = (double)(P & mask);
                        for (uint32_t j = 1; j <= steps; ++j) {
                            const uint32_t sj = t.s + j;
                            const double el = ((double)(steps - j) * (double)(1ull << sh) + frac) / incTot;
                            const float delta = stairValue(sj, t.bits) - stairValue(sj - 1u, t.bits);
                            if (w != 0.f) ring_[t.bus].add(*T_, T_->step(), w * delta, (float)el);
                        }
                    }
                    t.s = sNew;
                }
                naive[t.bus] += w * stairValue(sNew, t.bits);
            }
            if (!k.held && !k.env.active()) {
                k.active = false;
                if (k.master >= 0) masters_[k.master].users--;
                k.master = -1;
            }
        }
        const float b16 = ring_[0].tick(naive[0], D);
        const float b8 = ring_[1].tick(naive[1], D);
        const float b4 = ring_[2].tick(naive[2], D);
        float y = 0.f;
        const float fi = (float)i;
        if (regOn[0]) {
            float x = b8 + 0.55f * b4;
            for (auto& bq : form_[0]) x = bq.tick(x);
            y += (rg0[0] + rgd[0] * fi) * regGain_[0] * x;
        }
        if (regOn[1]) {
            float x = b8 + 0.15f * b16;
            for (auto& bq : form_[1]) x = bq.tick(x);
            y += (rg0[1] + rgd[1] * fi) * regGain_[1] * x;
        }
        if (regOn[2]) {
            float x = b16 + 0.45f * b8;
            for (auto& bq : form_[2]) x = bq.tick(x);
            y += (rg0[2] + rgd[2] * fi) * regGain_[2] * x;
        }
        if (regOn[3]) {
            // the horn voice: a transistor stage clipping the mix asymmetrically (brassy), then its formant
            const float u = 1.6f * (b8 + 0.5f * b16);
            float x = 0.62f * (fastTanh(u + 0.25f) - 0.2449f);
            for (auto& bq : form_[3]) x = bq.tick(x);
            y += (rg0[3] + rgd[3] * fi) * regGain_[3] * x;
        }
        const float out = dc_.tick(tone_.tick(y).lp) * kOutGain;
        L[i] += out;
        R[i] += out;
        peak = std::max(peak, std::fabs(out));
    }
    tail_ = na > 0 ? std::max(peak, 1e-3f) : peak;
    if (na == 0 && tail_ < 1e-6f) {
        for (auto& f : form_)
            for (auto& b : f) b.reset();
        tone_.reset();
        dc_.reset();
    }
}

}  // namespace analog
}  // namespace pnb
