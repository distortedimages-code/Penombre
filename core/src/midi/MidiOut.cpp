// Penombre — MIDI output of the six tracks (see MidiOut.h, docs/MIDI.md).
#include "MidiOut.h"

#include <cmath>
#include <cstring>
#include <limits>

namespace pnb {

namespace {
inline int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

/// Folds x into [lo, hi] by steps of `step` (keeps x when the range is narrower than a step and x cannot fit).
template <typename T>
T fold(T x, T lo, T hi, T step) {
    if (lo > hi) { const T t = lo; lo = hi; hi = t; }
    if (step <= 0) return x;
    while (x < lo) x += step;
    while (x > hi) x -= step;
    if (x < lo) x = (lo - x < x + step - hi) ? x + step : x;  // narrower than a step: the nearest fold
    return x;
}
}  // namespace

MidiOutGen::MidiOutGen() {
    for (auto& s : snd_) s.used = false;
    for (int k = 0; k < 128; ++k) keyTune_[k] = std::numeric_limits<double>::quiet_NaN();
}

void MidiOutGen::beginBlock() {
    numEvents_ = 0;
    poolUsed_ = 0;
}

void MidiOutGen::push(int offset, const uint8_t* bytes, int len) {
    if (len <= 0 || numEvents_ >= kMaxEvents || poolUsed_ + len > kPool) return;
    uint8_t* d = pool_ + poolUsed_;
    std::memcpy(d, bytes, (size_t)len);
    poolUsed_ += len;
    events_[numEvents_++] = MidiOutEvent{(offset < 0 ? 0 : offset) + base_, len, d};
}

void MidiOutGen::finish() {
    // stable merge sort by offset (events arrive per track, each track already in time order)
    int n = numEvents_;
    for (int w = 1; w < n; w *= 2) {
        for (int lo = 0; lo < n; lo += 2 * w) {
            const int mid = lo + w < n ? lo + w : n, hi = lo + 2 * w < n ? lo + 2 * w : n;
            int a = lo, b = mid, o = lo;
            while (a < mid && b < hi) sortTmp_[o++] = (events_[b].offset < events_[a].offset) ? events_[b++] : events_[a++];
            while (a < mid) sortTmp_[o++] = events_[a++];
            while (b < hi) sortTmp_[o++] = events_[b++];
        }
        std::memcpy(events_, sortTmp_, sizeof(MidiOutEvent) * (size_t)n);
    }
}

// ------------------------------------------------------------------------------------------------ helpers
int MidiOutGen::bendValue(double semis, int range) {
    if (range <= 0) return 8192;
    const long v = std::lround(8192.0 + semis / range * 8192.0);
    return (int)(v < 0 ? 0 : (v > 16383 ? 16383 : v));
}

void MidiOutGen::mtsFrequency(double pitch, uint8_t* xyz) {
    if (!(pitch > 0.0)) { xyz[0] = 0; xyz[1] = 0; xyz[2] = 0; return; }
    if (pitch >= 127.0 + 16382.0 / 16384.0) { xyz[0] = 127; xyz[1] = 127; xyz[2] = 126; return; }  // 7F 7F 7F = "no change"
    int semi = (int)std::floor(pitch);
    long frac = std::lround((pitch - semi) * 16384.0);
    if (frac >= 16384) { ++semi; frac = 0; }
    xyz[0] = (uint8_t)semi;
    xyz[1] = (uint8_t)((frac >> 7) & 0x7F);
    xyz[2] = (uint8_t)(frac & 0x7F);
}

int MidiOutGen::mtsSingleNoteMessage(const uint8_t* keys, const double* pitches, int count, uint8_t* out) {
    if (count < 1) return 0;
    if (count > 127) count = 127;
    int n = 0;
    out[n++] = 0xF0; out[n++] = 0x7F; out[n++] = 0x7F;  // universal real-time, all devices
    out[n++] = 0x08; out[n++] = 0x02;                    // MIDI tuning standard, single note tuning change
    out[n++] = 0x00;                                     // tuning program 0
    out[n++] = (uint8_t)count;
    for (int i = 0; i < count; ++i) {
        out[n++] = (uint8_t)(keys[i] & 0x7F);
        mtsFrequency(pitches[i], out + n);
        n += 3;
    }
    out[n++] = 0xF7;
    return n;
}

// ------------------------------------------------------------------------------------------------ modes
void MidiOutGen::configMpe(int offset, bool enable) {
    auto rpn = [&](int ch, int param, int value) {
        push3(offset, (uint8_t)(0xB0 | ch), 101, 0);
        push3(offset, (uint8_t)(0xB0 | ch), 100, (uint8_t)param);
        push3(offset, (uint8_t)(0xB0 | ch), 6, (uint8_t)clampi(value, 0, 127));
        push3(offset, (uint8_t)(0xB0 | ch), 38, 0);
        push3(offset, (uint8_t)(0xB0 | ch), 101, 127);  // null RPN
        push3(offset, (uint8_t)(0xB0 | ch), 100, 127);
    };
    rpn(0, 6, enable ? 15 : 0);  // MPE configuration message: lower zone, 15 member channels (0 = off)
    if (!enable) return;
    rpn(0, 0, 2);                // manager channel: +-2 semitones
    for (int ch = 1; ch < 16; ++ch) {
        rpn(ch, 0, bendRange_);  // member channels: +-bendRange (48 = MPE default)
        push3(offset, (uint8_t)(0xE0 | ch), 0x00, 0x40);
    }
}

void MidiOutGen::restoreMtsKeys(int offset) {
    uint8_t keys[128];
    double pitches[128];
    int n = 0;
    for (int k = 0; k < 128; ++k)
        if (!std::isnan(keyTune_[k]) && std::fabs(keyTune_[k] - k) > 1e-6) { keys[n] = (uint8_t)k; pitches[n] = k; ++n; }
    for (int at = 0; at < n; at += 64) {
        uint8_t msg[8 + 4 * 64];
        const int len = mtsSingleNoteMessage(keys + at, pitches + at, n - at < 64 ? n - at : 64, msg);
        push(offset, msg, len);
    }
    for (int k = 0; k < 128; ++k) keyTune_[k] = std::numeric_limits<double>::quiet_NaN();
}

void MidiOutGen::configure(int mode, int bendRange, int offset) {
    mode = clampi(mode, 0, (int)MidiPitchMode::Count - 1);
    bendRange = clampi(bendRange, 1, 96);
    if (mode == mode_ && bendRange == bendRange_) return;
    const int old = mode_;
    allOff(offset);
    if (old == (int)MidiPitchMode::Mts && mode != old) restoreMtsKeys(offset);
    mode_ = mode;
    bendRange_ = bendRange;
    if (mode == (int)MidiPitchMode::Mpe) configMpe(offset, true);
    else if (old == (int)MidiPitchMode::Mpe) configMpe(offset, false);
}

void MidiOutGen::resync(int offset) {
    allOff(offset);
    if (mode_ == (int)MidiPitchMode::Mpe) configMpe(offset, true);
    for (int k = 0; k < 128; ++k) keyTune_[k] = std::numeric_limits<double>::quiet_NaN();
}

// ------------------------------------------------------------------------------------------------ notes
int MidiOutGen::allocMpeChannel(int offset) {
    int best = -1;
    uint32_t bestStamp = 0xFFFFFFFFu;
    for (int ch = 1; ch < 16; ++ch)  // least recently released free channel: release tails can finish
        if (chNotes_[ch] == 0 && chStamp_[ch] < bestStamp) { bestStamp = chStamp_[ch]; best = ch; }
    if (best >= 0) return best;
    for (int ch = 1; ch < 16; ++ch)  // none free: steal the oldest
        if (chStamp_[ch] < bestStamp) { bestStamp = chStamp_[ch]; best = ch; }
    for (auto& s : snd_)
        if (s.used && s.ch == best) emitOff(offset, s);
    return best;
}

int MidiOutGen::allocMtsKey(double target) {
    const int n0 = clampi((int)std::lround(target), 0, 127);
    for (int d = 0; d < 24; ++d) {
        for (int sgn = 0; sgn < (d ? 2 : 1); ++sgn) {
            const int k = n0 + (sgn ? -d : d);
            if (k < 0 || k > 127) continue;
            if (keyUse_[k] == 0 || std::fabs(keyTune_[k] - target) < 1e-4) return k;
        }
    }
    return n0;  // every nearby key holds another pitch: share (rare)
}

void MidiOutGen::noteOn(int offset, const Note& n) {
    int slot = -1;
    for (int i = 0; i < kMaxSound; ++i)
        if (!snd_[i].used) { slot = i; break; }
    if (slot < 0) return;
    const uint8_t vel = (uint8_t)clampi((int)std::lround(n.vel * 127.f), 1, 127);
    int note = 0, ch = clampi(n.channel, 0, 15);
    switch ((MidiPitchMode)mode_) {
        case MidiPitchMode::Keys: {
            note = fold((int)std::lround(n.key) + n.transpose, n.lo, n.hi, n.keysPerPeriod > 0 ? n.keysPerPeriod : 12);
            if (note < 0 || note > 127) return;
        } break;
        case MidiPitchMode::Mpe: {
            const double target = fold((double)n.pitch + n.transpose, (double)n.lo, (double)n.hi + 0.5, 12.0);
            note = clampi((int)std::lround(target), 0, 127);
            ch = allocMpeChannel(offset);
            const int b = bendValue(target - note, bendRange_);
            push3(offset, (uint8_t)(0xE0 | ch), (uint8_t)(b & 0x7F), (uint8_t)(b >> 7));
            ++chNotes_[ch];
            chStamp_[ch] = ++stamp_;
        } break;
        case MidiPitchMode::Mts: {
            const double target = fold((double)n.pitch + n.transpose, (double)n.lo, (double)n.hi + 0.5, 12.0);
            if (target < 0.0 || target > 127.99) return;
            note = allocMtsKey(target);
            if (std::isnan(keyTune_[note]) || std::fabs(keyTune_[note] - target) >= 1e-4) {
                uint8_t msg[12];
                const uint8_t k = (uint8_t)note;
                const int len = mtsSingleNoteMessage(&k, &target, 1, msg);
                push(offset, msg, len);
                keyTune_[note] = target;
            }
            ++keyUse_[note];
        } break;
        default: {
            note = fold((int)std::lround(n.pitchNoRef) + n.transpose, n.lo, n.hi, 12);
            if (note < 0 || note > 127) return;
        } break;
    }
    push3(offset, (uint8_t)(0x90 | ch), (uint8_t)note, vel);
    snd_[slot] = Sound{n.track, n.key, (uint8_t)note, (uint8_t)ch, true};
}

void MidiOutGen::emitOff(int offset, Sound& s) {
    push3(offset, (uint8_t)(0x80 | s.ch), s.note, 0);
    if (mode_ == (int)MidiPitchMode::Mpe && s.ch < 16 && chNotes_[s.ch] > 0) { --chNotes_[s.ch]; chStamp_[s.ch] = ++stamp_; }
    if (mode_ == (int)MidiPitchMode::Mts && keyUse_[s.note] > 0) --keyUse_[s.note];
    s.used = false;
}

void MidiOutGen::noteOff(int offset, int track, float key) {
    for (auto& s : snd_)
        if (s.used && s.track == track && std::fabs(s.key - key) < 1e-4f) { emitOff(offset, s); return; }
}

void MidiOutGen::trackOff(int offset, int track) {
    for (auto& s : snd_)
        if (s.used && s.track == track) emitOff(offset, s);
}

void MidiOutGen::allOff(int offset) {
    for (auto& s : snd_)
        if (s.used) emitOff(offset, s);
    for (int ch = 0; ch < 16; ++ch) chNotes_[ch] = 0;
    for (int k = 0; k < 128; ++k) keyUse_[k] = 0;
}

int MidiOutGen::sounding(int track) const {
    int n = 0;
    for (const auto& s : snd_)
        if (s.used && (track < 0 || s.track == track)) ++n;
    return n;
}

}  // namespace pnb
