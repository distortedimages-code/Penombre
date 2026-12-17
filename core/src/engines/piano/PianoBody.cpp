// Penombre — Piano: soundboard, case and microphones. See PianoBody.h.
#include "PianoBody.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "PianoModels.h"

namespace pnb {
namespace piano {

namespace {
struct Hash {
    uint32_t s;
    float uni() {  // [0, 1)
        s = s * 1664525u + 1013904223u;
        uint32_t x = s;
        x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
        return (float)(x >> 8) * (1.f / 16777216.f);
    }
    float bi() { return 2.f * uni() - 1.f; }
};
const float kFdnMs[Body::kLines] = {0.43f, 0.59f, 0.77f, 1.03f, 1.37f, 1.79f};
const float kZoneX[kZones] = {0.15f, 0.38f, 0.62f, 0.85f};
const float kZonePan[kZones] = {-0.75f, -0.25f, 0.25f, 0.75f};
}  // namespace

void Body::prepare(float sampleRate) {
    fs_ = sampleRate;
    for (int i = 0; i < kLines; ++i) {
        const int len = (int)(kFdnMs[i] * 1.5f * 1e-3f * fs_) + 4;
        if ((int)fdnBuf_[i].size() < len) fdnBuf_[i].assign((size_t)len, 0.f);
    }
    dcL_.prepare(fs_, 8.f);
    dcR_.prepare(fs_, 8.f);
    if (model_ >= 0) design();
    reset();
}

void Body::reset() {
    for (int g = 0; g < kMaxModes / 4; ++g) { re_[g] = splat(0.f); im_[g] = splat(0.f); }
    for (auto& b : hp_) b.reset();
    for (auto& p : peak_) for (auto& b : p) b.reset();
    for (auto& b : shelf_) b.reset();
    for (auto& b : lp_) b.reset();
    for (auto& b : lp2_) b.reset();
    for (int i = 0; i < kLines; ++i) {
        std::fill(fdnBuf_[i].begin(), fdnBuf_[i].end(), 0.f);
        fdnPos_[i] = 0;
        fdnState_[i] = 0.f;
    }
    fdnHp_.reset();
    thockBp_.reset();
    thockLp_.reset();
    dcL_.reset();
    dcR_.reset();
    energy_ = 0.f;
    silent_ = true;
    quietBlocks_ = 0;
    swapState_ = 0;
    swapFade_ = 1.f;
    if (pendingModel_ >= 0 && pendingModel_ != model_) {
        model_ = pendingModel_;
        seed_ = pendingSeed_;
        design();
    }
}

void Body::setModel(int model, uint32_t seed, int quality) {
    const bool qualityChanged = quality != quality_;
    quality_ = quality;
    if (model_ < 0) {
        model_ = pendingModel_ = model;
        seed_ = pendingSeed_ = seed;
        design();
        return;
    }
    if (model == model_ && seed == seed_) {
        if (qualityChanged) design();  // number of modes / lines (the host re-prepares on a quality change anyway)
        return;
    }
    pendingModel_ = model;
    pendingSeed_ = seed;
    if (silent_) {  // nothing ringing: swap at once
        model_ = model;
        seed_ = seed;
        design();
        swapState_ = 0;
        swapFade_ = 1.f;
    } else if (swapState_ == 0) {
        swapState_ = 1;
    }
}

void Body::design() {
    const ModelSpec& S = modelSpec(model_);
    Hash h{seed_ * 2654435761u + 0x51ED27u + (uint32_t)model_ * 977u};
    nModes_ = quality_ <= 0 ? 16 : kMaxModes;
    float sumG = 0.f;
    for (int m = 0; m < kMaxModes; ++m) {
        const int g = m >> 2, l = m & 3;
        if (m >= nModes_) {
            cr_[g][l] = 0.f; ci_[g][l] = 0.f; oL_[g][l] = 0.f; oR_[g][l] = 0.f;
            for (int z = 0; z < kZones; ++z) win_[g][z][l] = 0.f;
            continue;
        }
        const float mm = (float)m;
        float f = S.sbF1 * (1.f + 0.06f * h.bi());
        if (m > 0) f = S.sbF1 + S.sbStep * std::pow(mm, 1.12f) * (1.f + 0.22f * h.bi());
        // with fewer modes (Eco) the same span is covered
        if (nModes_ < kMaxModes && m > 0) f = S.sbF1 + S.sbStep * std::pow(2.f * mm, 1.12f) * (1.f + 0.22f * h.bi());
        f = std::min(f, 0.4f * fs_);
        const float Q = S.sbQ * (1.f - 0.45f * mm / (float)nModes_) * (0.85f + 0.3f * h.uni());
        const float r = std::exp(-kPi * f / (Q * fs_));
        const float th = kTwoPi * f / fs_;
        cr_[g][l] = r * std::cos(th);
        ci_[g][l] = r * std::sin(th);
        const float gain = (0.6f + 0.8f * h.uni()) / std::sqrt(1.f + 0.15f * mm) * (1.f - r);
        sumG += gain / (1.f - r);
        const float k = 1.f + 0.35f * mm, ph = h.uni();
        for (int z = 0; z < kZones; ++z) win_[g][z][l] = gain * std::sin(kPi * (k * kZoneX[z] + ph));
        oL_[g][l] = (0.4f + 0.6f * h.uni()) * (h.uni() < 0.5f ? -1.f : 1.f);
        oR_[g][l] = (0.4f + 0.6f * h.uni()) * (h.uni() < 0.5f ? -1.f : 1.f);
    }
    // normalise the bank: each mode peaks on average at -4 dB re the direct radiation
    const float norm = sumG > 0.f ? 0.6f * (float)nModes_ / sumG : 1.f;
    for (int g = 0; g < kMaxModes / 4; ++g)
        for (int z = 0; z < kZones; ++z) win_[g][z] = win_[g][z] * splat(norm);
    // FDN: size of the board (grand larger)
    const float size = S.grand ? 1.3f : 1.0f;
    const float t60 = S.boardDecay;
    const int lines = quality_ <= 0 ? 4 : kLines;
    for (int i = 0; i < kLines; ++i) {
        int len = (int)(kFdnMs[i] * size * 1e-3f * fs_ * (0.95f + 0.1f * h.uni()));
        len = std::max(8, std::min(len, (int)fdnBuf_[i].size() - 2));
        fdnLen_[i] = len;
        if (fdnPos_[i] >= len) fdnPos_[i] = 0;
        fdnG_[i] = i < lines ? std::exp(-6.9078f * (float)len / (t60 * fs_)) : 0.f;
        fdnLp_[i] = 1.f - std::exp(-kTwoPi * 3500.f / fs_);
    }
    fdnHp_.setCutoff(350.f, fs_);
    for (float& k : filtKey_) k = -1.f;
    first_ = true;
}

void Body::updateFilters() {
    const ModelSpec& S = modelSpec(model_);
    const float key[5] = {cur_.lid, cur_.distance, cur_.moderator, (float)model_, 0.f};
    bool changed = false;
    for (int i = 0; i < 4; ++i)
        if (std::fabs(key[i] - filtKey_[i]) > 2e-3f) changed = true;
    if (!changed) return;
    for (int i = 0; i < 4; ++i) filtKey_[i] = key[i];
    for (int c = 0; c < 2; ++c) {
        hp_[c].set(SvfEq::HighPass, S.hpHz, 0.6f, 0.f, fs_);
        for (int p = 0; p < 3; ++p) peak_[p][c].set(SvfEq::Bell, S.caseF[p], S.caseQ[p], S.caseDb[p], fs_);
        // lid / front panel: brilliance shelf
        const float lidDb = -7.f + 10.f * cur_.lid;
        shelf_[c].set(SvfEq::HighShelf, 2500.f, 0.6f, lidDb, fs_);
        // air and off-axis: the farther, the darker
        const float fc = std::min(0.45f * fs_, 19000.f * std::pow(0.3f, cur_.distance));
        lp_[c].set(SvfEq::LowPass, fc, 0.6f, 0.f, fs_);
        lp2_[c].set(SvfEq::HighShelf, 6000.f, 0.7f, -4.f * cur_.distance, fs_);
    }
    const float fth = S.grand ? 2200.f : 1600.f;
    const float f = fth * std::pow(0.33f, cur_.moderator);
    thockBp_.set(f, 0.8f, fs_);
    thockLp_.setCutoff(std::min(0.45f * fs_, 9000.f * std::pow(0.4f, cur_.moderator)), fs_);
}

void Body::process(float* const* zones, const float* thock, const float* mechL, const float* mechR, int n, float* L,
                   float* R) {
    if (model_ < 0) return;
    // smooth the settings (about 30 ms)
    const float a = first_ ? 1.f : 1.f - std::exp(-(float)n / (0.03f * fs_));
    first_ = false;
    cur_.soundboard += a * (target_.soundboard - cur_.soundboard);
    cur_.lid += a * (target_.lid - cur_.lid);
    cur_.distance += a * (target_.distance - cur_.distance);
    cur_.width += a * (target_.width - cur_.width);
    cur_.mech += a * (target_.mech - cur_.mech);
    cur_.moderator += a * (target_.moderator - cur_.moderator);
    updateFilters();
    const ModelSpec& S = modelSpec(model_);
    const float d = clampf(cur_.distance, 0.f, 1.f), sb = clampf(cur_.soundboard, 0.f, 1.f);
    const float gD = 1.f - 0.4f * d;
    const float gM = 1.6f * sb * (0.55f + 0.7f * d);
    const float gF = 1.2f * sb * (0.4f + 0.7f * d);
    const float gT = cur_.mech * (1.f - 0.7f * d);
    const float w = clampf(cur_.width, 0.f, 1.f) * (1.f - 0.45f * d) * S.pan;
    for (int z = 0; z < kZones; ++z) panGains(kZonePan[z] * w * 1.25f, zonePan_[z][0], zonePan_[z][1]);
    const float mechG = cur_.mech * (1.f - 0.55f * d);
    // model swap: fade out, swap, fade in (no jump of the modal weights)
    float fadeStep = 0.f;
    if (swapState_ == 1) fadeStep = -1.f / (0.015f * fs_);
    else if (swapState_ == 2) fadeStep = 1.f / (0.015f * fs_);

    float e = 0.f;
    const int G = nModes_ / 4;
    for (int i = 0; i < n; ++i) {
        const float z0 = zones[0][i], z1 = zones[1][i], z2 = zones[2][i], z3 = zones[3][i];
        // direct radiation
        float dl = z0 * zonePan_[0][0] + z1 * zonePan_[1][0] + z2 * zonePan_[2][0] + z3 * zonePan_[3][0];
        float dr = z0 * zonePan_[0][1] + z1 * zonePan_[1][1] + z2 * zonePan_[2][1] + z3 * zonePan_[3][1];
        // low soundboard modes
        float ml = 0.f, mr = 0.f;
        const F4 Z0 = splat(z0), Z1 = splat(z1), Z2 = splat(z2), Z3 = splat(z3);
        for (int g = 0; g < G; ++g) {
            const F4 in = win_[g][0] * Z0 + win_[g][1] * Z1 + win_[g][2] * Z2 + win_[g][3] * Z3;
            const F4 nr = cr_[g] * re_[g] - ci_[g] * im_[g] + in;
            const F4 ni = ci_[g] * re_[g] + cr_[g] * im_[g];
            re_[g] = nr;
            im_[g] = ni;
            ml += hsum(oL_[g] * nr);
            mr += hsum(oR_[g] * nr);
        }
        // high-frequency board response (Householder FDN)
        const float xin = fdnHp_.hp(z0 + z1 + z2 + z3);
        float o[kLines], sum = 0.f;
        for (int k = 0; k < kLines; ++k) {
            o[k] = fdnBuf_[k][(size_t)fdnPos_[k]];
            fdnState_[k] += fdnLp_[k] * (o[k] - fdnState_[k]);
            sum += fdnG_[k] * fdnState_[k];
        }
        const float hh = sum * (2.f / (float)kLines);
        float fl = 0.f, fr = 0.f;
        for (int k = 0; k < kLines; ++k) {
            const float v = fdnG_[k] * fdnState_[k] - hh + ((k & 1) ? -xin : xin) * 0.5f;
            fdnBuf_[k][(size_t)fdnPos_[k]] = flushDenorm(v);
            if (++fdnPos_[k] >= fdnLen_[k]) fdnPos_[k] = 0;
            if (k & 1) fr += (k & 2) ? -o[k] : o[k];
            else fl += (k & 2) ? -o[k] : o[k];
        }
        // hammer impact radiated directly
        const float th = thockLp_.lp(thockBp_.tick(thock[i]).bp) * gT;
        float l = gD * dl + gM * ml + gF * fl + 0.7f * th;
        float r = gD * dr + gM * mr + gF * fr + 0.7f * th;
        // case, lid, air (direct + body together)
        for (int c = 0; c < 2; ++c) {
            float& x = c == 0 ? l : r;
            x = hp_[c].tick(x);
            x = peak_[0][c].tick(x);
            x = peak_[1][c].tick(x);
            x = peak_[2][c].tick(x);
            x = shelf_[c].tick(x);
            x = lp2_[c].tick(lp_[c].tick(x));
        }
        l += mechG * mechL[i];
        r += mechG * mechR[i];
        if (swapState_ != 0) {
            swapFade_ += fadeStep;
            if (swapState_ == 1 && swapFade_ <= 0.f) {
                swapFade_ = 0.f;
                model_ = pendingModel_;
                seed_ = pendingSeed_;
                for (int g = 0; g < kMaxModes / 4; ++g) { re_[g] = splat(0.f); im_[g] = splat(0.f); }
                design();
                updateFilters();
                swapState_ = 2;
                fadeStep = 1.f / (0.015f * fs_);
            } else if (swapState_ == 2 && swapFade_ >= 1.f) {
                swapFade_ = 1.f;
                swapState_ = 0;
                fadeStep = 0.f;
            }
            l *= swapFade_;
            r *= swapFade_;
        }
        l = dcL_.tick(l);
        r = dcR_.tick(r);
        L[i] += l;
        R[i] += r;
        e = std::max(e, std::fabs(l) + std::fabs(r));
    }
    energy_ = e;
    if (e < 1e-7f) {
        if (++quietBlocks_ > (int)(0.5f * fs_ / (float)std::max(1, n))) silent_ = true;
    } else {
        quietBlocks_ = 0;
        silent_ = false;
    }
}

}  // namespace piano
}  // namespace pnb
