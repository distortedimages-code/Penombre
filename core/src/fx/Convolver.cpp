// Penombre — non-uniformly partitioned convolution (see Convolver.h).
#include "Convolver.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace pnb {

namespace {
#if defined(__GNUC__) || defined(__clang__)
#define PNB_RESTRICT __restrict__
#elif defined(_MSC_VER)
#define PNB_RESTRICT __restrict
#else
#define PNB_RESTRICT
#endif
constexpr int kRatio = 8;  // partition growth between levels
inline double fftCost(int n) { return 2.5 * n * std::log2((double)n) + 4.0 * n; }
}  // namespace

// ================================================================================================ plan
ConvPlan ConvPlan::make(int B, int irTaps, bool zeroLatency, int maxP) {
    ConvPlan p;
    p.B = B;
    p.zeroLatency = zeroLatency;
    const int total = std::max(irTaps, 1) + (zeroLatency ? 0 : B);
    p.maxTaps = total;
    int P = B, start = B, l = 0;
    for (;;) {
        p.P[l] = P;
        p.start[l] = start;
        const int nextP = P * kRatio;
        if (l + 1 < kMaxLevels && nextP <= maxP && 2 * nextP < total) {
            p.maxParts[l] = (2 * nextP - start) / P;
            ++l;
            P = nextP;
            start = 2 * nextP;
            continue;
        }
        p.maxParts[l] = std::max(1, (total - start + P - 1) / P);
        break;
    }
    p.numLevels = l + 1;
    return p;
}

// ================================================================================================ kernel
void ConvKernel::allocate(const ConvPlan& plan, int numOut) {
    plan_ = plan;
    numOut_ = numOut;
    size_t base = 0;
    for (int l = 0; l < plan.numLevels; ++l) {
        levelBase_[l] = base;
        base += (size_t)numOut * (size_t)plan.maxParts[l] * 2u * (size_t)plan.P[l];
        parts_[l] = 0;
    }
    data_.assign(base, 0.f);
    direct_.assign((size_t)numOut * (size_t)plan.B, 0.f);
    hasDirect_ = false;
    taps_ = 0;
}

void KernelBuilder::prepare(const ConvPlan& plan) {
    plan_ = plan;
    int maxN = 0;
    for (int l = 0; l < plan.numLevels; ++l) {
        fft_[l].init(2 * plan.P[l]);
        maxN = std::max(maxN, 2 * plan.P[l]);
    }
    buf_.assign((size_t)maxN, 0.f);
    work_.assign((size_t)(2 * maxN), 0.f);
    dst_ = nullptr;
}

double KernelBuilder::estimateCost(int taps, int numOut) const {
    double c = 0.0;
    const int shifted = taps + plan_.latency();
    for (int l = 0; l < plan_.numLevels; ++l) {
        const int P = plan_.P[l];
        const int parts = std::clamp((shifted - plan_.start[l] + P - 1) / P, 0, plan_.maxParts[l]);
        c += (double)parts * numOut * fftCost(2 * P);
    }
    return c;
}

void KernelBuilder::begin(ConvKernel* dst, const float* const* ir, int numOut, int taps, float gain) {
    dst_ = dst;
    numOut_ = std::min(numOut, dst->numOut_);
    for (int c = 0; c < 2; ++c) ir_[c] = ir[std::min(c, numOut - 1)];
    taps_ = std::clamp(taps, 0, plan_.capacity());
    gain_ = gain;
    level_ = part_ = out_ = 0;
    dst->taps_ = taps_;
    const int shifted = taps_ + plan_.latency();
    for (int l = 0; l < plan_.numLevels; ++l) {
        const int P = plan_.P[l];
        dst->parts_[l] = std::clamp((shifted - plan_.start[l] + P - 1) / P, 0, plan_.maxParts[l]);
    }
    // direct head (zero-latency mode): taps 0..B-1, stored reversed
    const int B = plan_.B;
    dst->hasDirect_ = plan_.zeroLatency && taps_ > 0;
    for (int c = 0; c < dst->numOut_; ++c) {
        float* d = dst->direct_.data() + (size_t)c * (size_t)B;
        for (int v = 0; v < B; ++v) {
            const int u = B - 1 - v;
            const float x = (dst->hasDirect_ && c < numOut_ && u < taps_) ? gain_ * ir_[c][u] : 0.f;
            d[v] = std::fabs(x) < 1e-20f ? 0.f : x;
        }
    }
}

bool KernelBuilder::step(double budget) {
    if (!dst_) return true;
    const int lat = plan_.latency();
    do {
        if (level_ >= plan_.numLevels) {
            dst_ = nullptr;
            return true;
        }
        const int P = plan_.P[level_];
        if (part_ >= dst_->parts_[level_]) {
            ++level_;
            part_ = 0;
            out_ = 0;
            continue;
        }
        // shifted taps [start + part P, +P) -> unshifted u = shifted - lat
        const int s0 = plan_.start[level_] + part_ * P - lat;
        float* b = buf_.data();
        const float* h = ir_[out_];
        for (int i = 0; i < P; ++i) {
            const int u = s0 + i;
            b[i] = (u >= 0 && u < taps_) ? h[u] : 0.f;
        }
        std::memset(b + P, 0, sizeof(float) * (size_t)P);
        float* spec = dst_->spectrum(out_, level_, part_);
        fft_[level_].forward(b, spec, spec + P, work_.data());
        const float sc = gain_ / (float)P;  // inverse(forward) = P x for a size-2P transform
        for (int i = 0; i < 2 * P; ++i) {
            const float v = spec[i] * sc;
            spec[i] = std::fabs(v) < 1e-20f ? 0.f : v;  // with inputs >= 1e-15, products stay normal floats
        }
        budget -= fftCost(2 * P);
        if (++out_ >= numOut_) {
            out_ = 0;
            ++part_;
        }
    } while (budget > 0.0);
    return false;
}

// ================================================================================================ convolver
void Convolver::prepare(const ConvPlan& plan, int numOut) {
    plan_ = plan;
    numOut_ = std::clamp(numOut, 1, 2);
    const int B = plan.B;
    size_t total = 0;
    int maxN = 2 * B, maxStagger = 0;
    for (int l = 0; l < plan.numLevels; ++l) {
        const int P = plan.P[l];
        fft_[l].init(2 * P);
        maxN = std::max(maxN, 2 * P);
        total += (size_t)plan.maxParts[l] * 2u * (size_t)P;  // FDL
        total += 2u * 2u * 2u * (size_t)P;                   // accumulators
        if (l > 0) total += 2u * 2u * 2u * (size_t)P;        // double-buffered outputs
        maxStagger = std::max(maxStagger, l - 1);
    }
    mem_.assign(total, 0.f);
    float* m = mem_.data();
    int64_t sleep = 0;
    for (int l = 0; l < plan.numLevels; ++l) {
        Level& L = lv_[l];
        L = Level();
        L.P = plan.P[l];
        L.K = plan.P[l] / B;
        L.M = plan.maxParts[l];
        L.stagger = l > 0 ? l - 1 : 0;
        L.fft = &fft_[l];
        L.fdl = m;
        m += (size_t)L.M * 2u * (size_t)L.P;
        for (int s = 0; s < 2; ++s)
            for (int c = 0; c < 2; ++c) {
                L.acc[s][c] = m;
                m += 2u * (size_t)L.P;
            }
        if (l > 0)
            for (int s = 0; s < 2; ++s)
                for (int c = 0; c < 2; ++c)
                    for (int q = 0; q < 2; ++q) {
                        L.outBuf[s][c][q] = m;
                        m += (size_t)L.P;
                    }
        L.phase = 0;
        L.period = 0;
        sleep = std::max(sleep, (int64_t)(L.M + 4) * L.P);
    }
    blockIn_.assign((size_t)(2 * B), 0.f);
    int ring = 1;
    while (ring < 2 * maxN + (maxStagger + 2) * B) ring <<= 1;
    ring_.assign((size_t)ring, 0.f);
    ringMask_ = ring - 1;
    ringPos_ = 0;
    fftIn_.assign((size_t)maxN, 0.f);
    fftOut_.assign((size_t)maxN, 0.f);
    work_.assign((size_t)(2 * maxN), 0.f);
    for (int c = 0; c < 2; ++c) {
        blockOut_[c].assign((size_t)B, 0.f);
        for (int s = 0; s < 2; ++s) lvl0Out_[s][c].assign((size_t)B, 0.f);
    }
    dirGain_.assign((size_t)(2 * B), 0.f);
    sleepAfter_ = sleep + ring + 4 * B;
    slot_[0] = slot_[1] = nullptr;
    gen_[0] = gen_[1] = 0;
    act_ = 0;
    retired_ = nullptr;
    reset();
}

void Convolver::reset() {
    std::fill(mem_.begin(), mem_.end(), 0.f);
    std::fill(blockIn_.begin(), blockIn_.end(), 0.f);
    std::fill(ring_.begin(), ring_.end(), 0.f);
    for (int c = 0; c < 2; ++c) {
        std::fill(blockOut_[c].begin(), blockOut_[c].end(), 0.f);
        for (int s = 0; s < 2; ++s) std::fill(lvl0Out_[s][c].begin(), lvl0Out_[s][c].end(), 0.f);
    }
    for (int l = 0; l < plan_.numLevels; ++l) {
        Level& L = lv_[l];
        L.head = 0;
        L.phase = 0;
        L.period = 0;
        for (int s = 0; s < 2; ++s) { L.run[s] = false; L.runGen[s] = -1; L.validFrom[s] = 0; }
        L.nIfft = L.macSteps = 0;
        L.macTotal = L.macDone = 0;
    }
    ringPos_ = 0;
    pos_ = 0;
    blocks_ = 0;
    samples_ = 0;
    silent_ = 0;
    sleeping_ = true;
    // a pending change completes at once: the history is empty
    if (slot_[1 - act_]) finishChange();
    fadePos_ = -1;
    early_ = earlyT_;
    late_ = lateT_;
    for (int s = 0; s < 2; ++s) ++gen_[s];
}

void Convolver::finishChange() {
    const int in = 1 - act_;
    retired_ = slot_[act_];
    slot_[act_] = nullptr;
    act_ = in;
    fadePos_ = -1;
}

bool Convolver::setKernel(const ConvKernel* k, int fadeSamples) {
    if (k == slot_[act_] && !slot_[1 - act_]) return true;
    if (slot_[1 - act_]) return false;  // a change is in progress
    if (!slot_[act_] || sleeping_) {
        // nothing audible to fade from: replace at once (levels switch on as they become valid)
        retired_ = slot_[act_];
        slot_[act_] = k;
        ++gen_[act_];
        // the direct head is used before the next block boundary recomputes its gain ramp
        std::fill(dirGain_.begin() + (size_t)act_ * (size_t)plan_.B, dirGain_.begin() + (size_t)(act_ + 1) * (size_t)plan_.B,
                  early_);
        return true;
    }
    const int in = 1 - act_;
    slot_[in] = k;
    ++gen_[in];
    fadeLen_ = std::max(plan_.B, fadeSamples);
    fadePos_ = -1;
    // complete at every level after at most two periods of the largest level
    changeAt_ = samples_ + 2 * (int64_t)lv_[plan_.numLevels - 1].P + 2 * plan_.B;
    return true;
}

bool Convolver::slotValid(const Level& L, int s) const {
    return slot_[s] && L.runGen[s] == gen_[s] && L.period >= L.validFrom[s];
}

void Convolver::macRange(Level& L, int lvIndex, int64_t from, int64_t to) {
    // linear index over (pair = running slot x output, partition, bin)
    const int P = L.P;
    int64_t base = 0;
    for (int s = 0; s < 2 && from < to; ++s) {
        if (!L.run[s]) continue;
        const ConvKernel* k = slot_[s];
        const bool ok = k && L.runGen[s] == gen_[s];
        const int parts = L.partsRun[s];
        for (int c = 0; c < numOut_; ++c) {
            const int64_t span = (int64_t)parts * P;
            const int64_t a = std::max(from, base), b = std::min(to, base + span);
            if (ok && a < b) {
                float* ar = L.acc[s][c];
                float* ai = ar + P;
                int64_t i = a - base;
                const int64_t e = b - base;
                while (i < e) {
                    const int part = (int)(i / P);
                    const int b0 = (int)(i - (int64_t)part * P);
                    const int b1 = (int)std::min<int64_t>(P, e - (int64_t)part * P);
                    const float* x = L.fdl + (size_t)((L.head - part + L.M) % L.M) * 2u * (size_t)P;
                    const float* h = k->spectrum(std::min(c, k->numOut() - 1), lvIndex, part);
                    RealFft::multiplyAccumulateRange(x, x + P, h, h + P, ar, ai, b0, b1);
                    i = (int64_t)part * P + b1;
                }
            }
            base += span;
        }
    }
}

void Convolver::runLevelStep(Level& L, int lvIndex) {
    const int B = plan_.B;
    const int P = L.P;
    if (L.phase == 0) {
        // new period: decide which slots run, build the schedule
        int running = 0;
        L.macTotal = 0;
        for (int s = 0; s < 2; ++s) {
            L.run[s] = slot_[s] != nullptr;
            if (!L.run[s]) continue;
            if (L.runGen[s] != gen_[s]) {
                L.runGen[s] = gen_[s];
                L.validFrom[s] = L.period + 1;
            }
            L.partsRun[s] = slot_[s]->parts(lvIndex);
            ++running;
            L.macTotal += (int64_t)L.partsRun[s] * P * numOut_;
            for (int c = 0; c < numOut_; ++c) std::memset(L.acc[s][c], 0, sizeof(float) * 2u * (size_t)P);
        }
        L.nIfft = running * numOut_;
        L.macDone = 0;
        L.macFirst = L.stagger + 1;
        const int firstIfft = L.K - L.stagger - L.nIfft;
        L.macSteps = std::max(1, firstIfft - L.macFirst);
    }
    if (sleeping_) return;
    const int phase = L.phase;
    if (phase == L.stagger) {
        // forward FFT of the 2P input samples that ended at the start of the period
        const int start = (ringPos_ - L.stagger * B - 2 * P) & ringMask_;
        const int first = std::min(2 * P, ringMask_ + 1 - start);
        std::memcpy(fftIn_.data(), ring_.data() + start, sizeof(float) * (size_t)first);
        if (first < 2 * P) std::memcpy(fftIn_.data() + first, ring_.data(), sizeof(float) * (size_t)(2 * P - first));
        L.head = (L.head + 1) % L.M;
        float* x = L.fdl + (size_t)L.head * 2u * (size_t)P;
        L.fft->forward(fftIn_.data(), x, x + P, work_.data());
    }
    if (phase >= L.macFirst && phase < L.macFirst + L.macSteps) {
        const int64_t target = L.macTotal * (phase - L.macFirst + 1) / L.macSteps;
        macRange(L, lvIndex, L.macDone, target);
        L.macDone = target;
    }
    const int lastIfft = L.K - 1 - L.stagger;
    const int firstIfft = lastIfft - L.nIfft + 1;
    if (L.nIfft > 0 && phase >= firstIfft && phase <= lastIfft) {
        int idx = phase - firstIfft;
        for (int s = 0; s < 2; ++s) {
            if (!L.run[s]) continue;
            if (idx >= numOut_) { idx -= numOut_; continue; }
            const int c = idx;
            float* dst = L.outBuf[s][c][(L.period + 1) & 1];
            if (slot_[s] && L.runGen[s] == gen_[s] && L.partsRun[s] > 0) {  // (a short IR leaves late levels empty)
                L.fft->inverse(L.acc[s][c], L.acc[s][c] + P, fftOut_.data(), work_.data());
                std::memcpy(dst, fftOut_.data() + P, sizeof(float) * (size_t)P);
            } else {
                std::memset(dst, 0, sizeof(float) * (size_t)P);
            }
            break;
        }
    }
}

void Convolver::blockBoundary() {
    const int B = plan_.B;
    // ---- input history
    {
        const float* cur = blockIn_.data() + B;
        const int first = std::min(B, ringMask_ + 1 - ringPos_);
        std::memcpy(ring_.data() + ringPos_, cur, sizeof(float) * (size_t)first);
        if (first < B) std::memcpy(ring_.data(), cur + first, sizeof(float) * (size_t)(B - first));
        ringPos_ = (ringPos_ + B) & ringMask_;
    }
    ++blocks_;
    if (!sleeping_ && silent_ > sleepAfter_ && !slot_[1 - act_]) sleeping_ = true;

    // ---- level 0: synchronous
    if (!sleeping_) {
        Level& L = lv_[0];
        L.head = (L.head + 1) % L.M;
        float* x = L.fdl + (size_t)L.head * 2u * (size_t)B;
        L.fft->forward(blockIn_.data(), x, x + B, work_.data());
        for (int s = 0; s < 2; ++s) {
            const ConvKernel* k = slot_[s];
            if (!k) continue;
            const int parts = k->parts(0);
            for (int c = 0; c < numOut_; ++c) {
                float* ar = L.acc[s][c];
                float* ai = ar + B;
                std::memset(ar, 0, sizeof(float) * 2u * (size_t)B);
                const int kc = std::min(c, k->numOut() - 1);
                for (int p = 0; p < parts; ++p) {
                    const float* xs = L.fdl + (size_t)((L.head - p + L.M) % L.M) * 2u * (size_t)B;
                    const float* h = k->spectrum(kc, 0, p);
                    RealFft::multiplyAccumulate(xs, xs + B, h, h + B, ar, ai, B);
                }
                L.fft->inverse(ar, ai, fftOut_.data(), work_.data());
                std::memcpy(lvl0Out_[s][c].data(), fftOut_.data() + B, sizeof(float) * (size_t)B);
            }
        }
    }
    // ---- levels >= 1: one scheduled step each
    for (int l = 1; l < plan_.numLevels; ++l) {
        Level& L = lv_[l];
        L.phase = (int)(blocks_ % L.K);
        L.period = blocks_ / L.K;
        runLevelStep(L, l);
    }
    // ---- kernel change: start / advance the cross-fade
    if (slot_[1 - act_]) {
        if (sleeping_) {
            finishChange();
        } else if (fadePos_ < 0 && samples_ >= changeAt_) {
            const int in = 1 - act_;
            bool ready = true;
            for (int l = 1; l < plan_.numLevels; ++l) ready = ready && (slot_[in]->parts(l) == 0 || slotValid(lv_[l], in));
            if (ready) fadePos_ = 0;
        }
    }
    assemble();
    // ---- shift the block buffer
    std::memcpy(blockIn_.data(), blockIn_.data() + B, sizeof(float) * (size_t)B);
}

void Convolver::assemble() {
    const int B = plan_.B;
    // per-slot gains at the start and the end of this block
    float g0[2], g1[2];
    const int in = 1 - act_;
    if (slot_[in] && fadePos_ >= 0) {
        const float a = (float)fadePos_ / (float)fadeLen_;
        fadePos_ = std::min(fadeLen_, fadePos_ + B);
        const float b = (float)fadePos_ / (float)fadeLen_;
        g0[in] = std::sin(0.5f * 3.14159265f * a);
        g1[in] = std::sin(0.5f * 3.14159265f * b);
        g0[act_] = std::cos(0.5f * 3.14159265f * a);
        g1[act_] = std::cos(0.5f * 3.14159265f * b);
    } else {
        g0[act_] = g1[act_] = 1.f;
        g0[in] = g1[in] = 0.f;
    }
    const float e0 = early_, e1 = earlyT_, l0 = late_, l1 = lateT_;
    early_ = earlyT_;
    late_ = lateT_;
    const float inv = 1.f / (float)B;
    for (int c = 0; c < numOut_; ++c) std::memset(blockOut_[c].data(), 0, sizeof(float) * (size_t)B);
    for (int s = 0; s < 2; ++s) {
        float* dg = dirGain_.data() + (size_t)s * (size_t)B;
        if (!slot_[s] || (g0[s] == 0.f && g1[s] == 0.f)) {
            std::memset(dg, 0, sizeof(float) * (size_t)B);
            continue;
        }
        // the direct head gain is needed even while sleeping: the input may come back inside this block
        for (int j = 0; j < B; ++j) {
            const float t = (float)j * inv;
            dg[j] = (g0[s] + (g1[s] - g0[s]) * t) * (e0 + (e1 - e0) * t);
        }
        if (sleeping_) continue;
        for (int c = 0; c < numOut_; ++c) {
            float* PNB_RESTRICT y = blockOut_[c].data();
            const float* PNB_RESTRICT a0 = lvl0Out_[s][c].data();
            for (int j = 0; j < B; ++j) {
                const float t = (float)j * inv;
                const float g = g0[s] + (g1[s] - g0[s]) * t;
                y[j] += g * (e0 + (e1 - e0) * t) * a0[j];
            }
            for (int l = 1; l < plan_.numLevels; ++l) {
                const Level& L = lv_[l];
                if (!slotValid(L, s)) continue;
                const float* PNB_RESTRICT o = L.outBuf[s][c][L.period & 1] + (size_t)L.phase * (size_t)B;
                for (int j = 0; j < B; ++j) {
                    const float t = (float)j * inv;
                    const float g = g0[s] + (g1[s] - g0[s]) * t;
                    y[j] += g * (l0 + (l1 - l0) * t) * o[j];
                }
            }
        }
    }
    if (slot_[in] && fadePos_ >= fadeLen_) finishChange();
}

void Convolver::process(const float* in, float* const* out, int n) {
    const int B = plan_.B;
    int i = 0;
    while (i < n) {
        const int k = std::min(n - i, B - pos_);
        // inputs below -300 dBFS are zero: no denormal can appear downstream (kernels are flushed the same
        // way), even without flush-to-zero (WebAssembly), and the convolver can fall asleep
        float* cur = blockIn_.data() + B + pos_;
        bool nz = false;
        for (int j = 0; j < k; ++j) {
            const float v = in[i + j];
            const bool keep = std::fabs(v) >= 1e-15f;
            cur[j] = keep ? v : 0.f;
            nz |= keep;
        }
        if (nz) {
            silent_ = 0;
            sleeping_ = false;
        } else {
            silent_ += k;
        }
        for (int c = 0; c < numOut_; ++c) {
            float* PNB_RESTRICT y = out[c] + i;
            std::memcpy(y, blockOut_[c].data() + pos_, sizeof(float) * (size_t)k);
        }
        if (!sleeping_) {
            // direct head (zero-latency mode): y[j] += sum_v hrev[v] x[t - B + 1 + v], vectorised over j
            for (int s = 0; s < 2; ++s) {
                const ConvKernel* kk = slot_[s];
                if (!kk || !kk->hasDirect()) continue;
                const float* dg = dirGain_.data() + (size_t)s * (size_t)B + pos_;
                for (int c = 0; c < numOut_; ++c) {
                    const float* PNB_RESTRICT h = kk->direct(std::min(c, kk->numOut() - 1));
                    float tmp[256];
                    for (int j0 = 0; j0 < k; j0 += 256) {
                        const int kj = std::min(256, k - j0);
                        std::memset(tmp, 0, sizeof(float) * (size_t)kj);
                        const float* PNB_RESTRICT x = blockIn_.data() + pos_ + j0 + 1;
                        for (int v = 0; v < B; ++v) {
                            const float hv = h[v];
                            const float* PNB_RESTRICT xv = x + v;
                            for (int j = 0; j < kj; ++j) tmp[j] += hv * xv[j];
                        }
                        float* PNB_RESTRICT y = out[c] + i + j0;
                        for (int j = 0; j < kj; ++j) y[j] += dg[j0 + j] * tmp[j];
                    }
                }
            }
        }
        pos_ += k;
        i += k;
        samples_ += k;
        if (pos_ == B) {
            blockBoundary();
            pos_ = 0;
        }
    }
}

}  // namespace pnb
