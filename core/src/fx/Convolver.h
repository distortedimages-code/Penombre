// Penombre — non-uniformly partitioned convolution, one input -> one or two outputs, no allocation while
// processing.
//
// Design (Gardner 1995; Garcia 2002; Wefers 2015, "Partitioned convolution algorithms for real-time
// auralization"): the impulse response is cut into LEVELS of uniform partitions whose size grows by 8:
//
//   [direct head: taps 0..B-1, time-domain FIR]          (zero-latency mode only)
//   level 0 : partitions of B      from tap B     to 16 B   (15 partitions, computed at every block)
//   level 1 : partitions of 8 B    from tap 16 B  to 128 B  (14 partitions)
//   level 2 : partitions of 64 B   from tap 128 B ...       (the last level takes the rest of the IR)
//
// Each level is a uniformly partitioned overlap-save convolution (UPOLS) with a frequency-domain delay line
// (FDL): one forward FFT of size 2P per P input samples, one complex multiply-accumulate per partition,
// one inverse FFT per output. A level of size P starts at tap 2P, so its result is needed only one full
// period after its input block is complete: its work (forward FFT, multiply-accumulates split into equal
// bin ranges, inverse FFTs) is DISTRIBUTED over the P/B base blocks of that period, and the levels' FFTs are
// staggered so that they never land on the same block. The cost per block is therefore nearly constant
// (no spikes every 8192 samples), which matters on a single audio thread (AudioWorklet).
//
// Latency: zero in zero-latency mode (direct head computed sample by sample); otherwise exactly B samples
// (the IR is shifted by B and the direct head disappears) — the reverb absorbs it into its pre-delay.
//
// Kernels (the partitioned IR spectra) are built by KernelBuilder, step by step, outside or inside the audio
// thread, into ConvKernel objects allocated beforehand for the largest IR. setKernel() switches to a new
// kernel without a click: during the change both kernels run on the same input history (the FDL does not
// depend on the kernel) and their outputs are cross-faded once the new one is complete at every level.
//
// Silence: when the input has been exactly zero for longer than the whole history, the state is exactly
// zero and the convolver only counts samples (no FFT) until the input comes back.
#pragma once

#include <cstdint>
#include <vector>

#include "../dsp/Fft.h"

namespace pnb {

struct ConvPlan {
    static constexpr int kMaxLevels = 5;
    int B = 128;                 // base block (power of two)
    bool zeroLatency = false;    // direct head + level 0 at tap B; else latency B
    int numLevels = 0;
    int P[kMaxLevels] = {0};     // partition size of each level (P[0] = B)
    int start[kMaxLevels] = {0}; // first tap of each level (in the shifted IR, see latency())
    int maxParts[kMaxLevels] = {0};
    int maxTaps = 0;             // capacity in taps of the shifted IR (includes the latency shift)
    int latency() const { return zeroLatency ? 0 : B; }
    /// Largest IR (unshifted taps) a kernel of this plan can hold.
    int capacity() const { return maxTaps - latency(); }
    /// irTaps: longest IR; maxP: largest partition (power of two, >= 8 B).
    static ConvPlan make(int B, int irTaps, bool zeroLatency, int maxP);
};

/// Partitioned spectra of one IR (1 or 2 output channels) for a given plan.
class ConvKernel {
public:
    void allocate(const ConvPlan& plan, int numOut);
    int numOut() const { return numOut_; }
    int parts(int level) const { return parts_[level]; }
    const float* spectrum(int out, int level, int part) const { return data_.data() + offset(out, level, part); }
    float* spectrum(int out, int level, int part) { return data_.data() + offset(out, level, part); }
    const float* direct(int out) const { return direct_.data() + (size_t)out * (size_t)plan_.B; }  // reversed taps
    bool hasDirect() const { return hasDirect_; }
    int taps() const { return taps_; }  // IR length (unshifted)

private:
    friend class KernelBuilder;
    size_t offset(int out, int level, int part) const {
        return levelBase_[level] + ((size_t)out * (size_t)plan_.maxParts[level] + (size_t)part) * 2u * (size_t)plan_.P[level];
    }
    ConvPlan plan_;
    int numOut_ = 0;
    int parts_[ConvPlan::kMaxLevels] = {0};
    size_t levelBase_[ConvPlan::kMaxLevels] = {0};
    std::vector<float> data_, direct_;
    bool hasDirect_ = false;
    int taps_ = 0;
};

/// Builds a ConvKernel from time-domain IRs, one partition (one FFT) per step.
class KernelBuilder {
public:
    void prepare(const ConvPlan& plan);
    /// Starts a build. ir[c] (numOut channels of `taps` samples, unshifted) must stay valid until done().
    /// gain: applied to the whole IR.
    void begin(ConvKernel* dst, const float* const* ir, int numOut, int taps, float gain = 1.f);
    /// Performs work worth about `budget` flops (at least one partition). Returns true when the kernel is done.
    bool step(double budget);
    /// Builds everything at once.
    void runToEnd() { while (!step(1e30)) {} }
    bool busy() const { return dst_ != nullptr; }
    void cancel() { dst_ = nullptr; }
    /// Estimated cost (flops) of building a whole kernel of `taps` samples.
    double estimateCost(int taps, int numOut) const;

private:
    ConvPlan plan_;
    RealFft fft_[ConvPlan::kMaxLevels];
    std::vector<float> buf_, work_;
    ConvKernel* dst_ = nullptr;
    const float* ir_[2] = {nullptr, nullptr};
    int numOut_ = 1, taps_ = 0;
    float gain_ = 1.f;
    int level_ = 0, part_ = 0, out_ = 0;
};

class Convolver {
public:
    /// Allocates everything for `plan` (not real-time).
    void prepare(const ConvPlan& plan, int numOut);
    void reset();  // clears the signal history (keeps the kernels)
    const ConvPlan& plan() const { return plan_; }
    int latency() const { return plan_.latency(); }

    /// Audio thread. Installs `k` (cross-faded over `fadeSamples` once it is complete at every level).
    /// Returns false while a previous change is still in progress (try again later).
    /// The previously active kernel is handed back through takeRetired() once it is no longer read.
    bool setKernel(const ConvKernel* k, int fadeSamples = 2048);
    const ConvKernel* takeRetired() { const ConvKernel* r = retired_; retired_ = nullptr; return r; }
    const ConvKernel* active() const { return slot_[act_]; }
    bool changing() const { return slot_[1 - act_] != nullptr; }

    /// Gains of the early part (direct head + level 0) and of the later levels; ramped over one block.
    void setEarlyLate(float early, float late) { earlyT_ = early; lateT_ = late; }

    /// out[c][n] are overwritten (100 % wet). in and out may not alias.
    void process(const float* in, float* const* out, int n);

    /// True when the state is all zero and nothing is computed.
    bool sleeping() const { return sleeping_; }

private:
    struct Level {
        int P = 0, K = 1, M = 0;     // partition size, base blocks per period, FDL depth
        int stagger = 0;             // forward FFT at step `stagger`, inverse FFTs end `stagger` steps early
        RealFft* fft = nullptr;
        float* fdl = nullptr;        // M spectra of 2P floats (re P, im P)
        int head = 0;                // newest FDL slot
        float* acc[2][2] = {};       // [slot][out] 2P floats
        float* outBuf[2][2][2] = {}; // [slot][out][parity] P samples
        int phase = 0;               // base block index inside the period
        int64_t period = 0;
        bool run[2] = {false, false};      // slot computed during the current period
        int runGen[2] = {-1, -1};          // kernel generation the slot runs with
        int partsRun[2] = {0, 0};          // partitions of the slot's kernel at this level
        int64_t validFrom[2] = {0, 0};     // first period whose output buffer is valid for the slot
        // schedule of the current period
        int nIfft = 0, macFirst = 0, macSteps = 0;
        int64_t macTotal = 0, macDone = 0;
    };
    void blockBoundary();
    void runLevelStep(Level& L, int lvIndex);
    void macRange(Level& L, int lvIndex, int64_t from, int64_t to);
    void assemble();
    void finishChange();
    bool slotValid(const Level& L, int s) const;

    ConvPlan plan_;
    int numOut_ = 1;
    RealFft fft_[ConvPlan::kMaxLevels];
    Level lv_[ConvPlan::kMaxLevels];
    std::vector<float> mem_;
    std::vector<float> blockIn_;   // 2B: previous block, current block
    std::vector<float> ring_;      // input history for levels >= 1
    int ringMask_ = 0, ringPos_ = 0;
    std::vector<float> fftIn_, fftOut_, work_;
    std::vector<float> blockOut_[2];   // assembled level outputs for the current block, per output
    std::vector<float> lvl0Out_[2][2]; // [slot][out] B samples (level 0, synchronous)
    std::vector<float> dirGain_;       // [slot][B] gain of the direct head over the current block
    int pos_ = 0;                      // position inside the current base block
    int64_t blocks_ = 0;

    const ConvKernel* slot_[2] = {nullptr, nullptr};
    int gen_[2] = {0, 0};    // incremented whenever a slot gets a kernel
    int act_ = 0;
    const ConvKernel* retired_ = nullptr;
    int64_t changeAt_ = 0;   // sample index when the incoming kernel is complete at every level
    int fadeLen_ = 2048, fadePos_ = -1;
    int64_t samples_ = 0;
    float early_ = 1.f, late_ = 1.f, earlyT_ = 1.f, lateT_ = 1.f;

    int64_t silent_ = 0, sleepAfter_ = 0;
    bool sleeping_ = true;
};

}  // namespace pnb
