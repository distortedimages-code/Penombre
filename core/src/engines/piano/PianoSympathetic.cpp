// Penombre — Piano: sympathetic strings. See PianoSympathetic.h.
#include "PianoSympathetic.h"

#include "PianoModels.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace pnb {
namespace piano {

namespace {
/// One-pole loss filter b0 / (1 + a1 z^-1) for T60 t1 at f0 and th at fh (loop period 1 / f0).
void lossFor(double f0, double t1, double hfCorner, double fs, float& g, float& a) {
    const double fh = std::min(6.0 * f0, 0.3 * fs);
    const double th = fh > f0 * 1.01 ? t1 * (1.0 + (f0 / hfCorner) * (f0 / hfCorner)) / (1.0 + (fh / hfCorner) * (fh / hfCorner)) : t1;
    const double w1 = 2.0 * kPiD * f0 / fs, wh = 2.0 * kPiD * std::max(fh, f0 * 1.01) / fs;
    const double G1 = std::exp(-6.9078 / (t1 * f0)), Gh = std::exp(-6.9078 / (std::max(th, 0.005) * f0));
    const double ratio = Gh / G1;
    auto rat = [&](double a1) {
        return std::sqrt(1.0 + 2.0 * a1 * std::cos(w1) + a1 * a1) / std::sqrt(1.0 + 2.0 * a1 * std::cos(wh) + a1 * a1);
    };
    double a1 = 0.0;
    if (ratio < 0.999999) {
        double lo = -0.99, hi = 0.0;
        if (rat(lo) > ratio) a1 = lo;
        else {
            for (int it = 0; it < 40; ++it) {
                const double m = 0.5 * (lo + hi);
                if (rat(m) > ratio) hi = m;
                else lo = m;
            }
            a1 = 0.5 * (lo + hi);
        }
    }
    double gg = G1 * std::sqrt(1.0 + 2.0 * a1 * std::cos(w1) + a1 * a1) / (1.0 + a1);
    if (gg > 0.9999) gg = 0.9999;
    g = (float)gg;
    a = (float)a1;
}
}  // namespace

void Sympathetic::prepare(float sampleRate) {
    fs_ = sampleRate;
    int total = 0;
    for (int i = 0; i < kStrings; ++i) {
        const float f = 440.f * std::exp2(((float)(21 + i) - 69.f) / 12.f);
        const int len = nextPow2((int)(fs_ / (f * 0.94f)) + 8);  // room for 1 semitone of retuning downwards
        off_[i] = total;
        mask_[i] = len - 1;
        total += len;
    }
    if ((int)buf_.size() != total) buf_.assign((size_t)total, 0.f);
    if (in_.size() < 4096) in_.assign(4096, 0.f);
    hpR_ = 1.f - kTwoPi * 12.f / fs_;
    for (int i = 0; i < kStrings; ++i) {
        zoneWeights((float)(21 + i), zw_[i]);
        z0_[i] = kZones - 2;
        for (int z = 0; z < kZones - 1; ++z)
            if (zw_[i][z] > 0.f) { z0_[i] = z; break; }
        if (pitch_[i] == 0.f) setString(i, (float)(21 + i), 10.f, 0.2f, 1500.f, 2.f, 0.f);
    }
    reset();
}

void Sympathetic::reset() {
    std::fill(buf_.begin(), buf_.end(), 0.f);
    w_ = 0;
    hpX_ = hpY_ = 0.f;
    for (int i = 0; i < kStrings; ++i) {
        y1_[i] = 0.f;
        dc_[i] = 0.f;
        dampedFor_[i] = 0;
        damp_[i] = target_[i] = 1.f;
        out_[i] = busy_[i] ? 0.f : 1.f;
        energy_[i] = 0.f;
        asleep_[i] = true;
        delay_[i] = delayTarget_[i];
        glideLeft_[i] = 0;
        coefs(i);
    }
    awake_ = 0;
}

void Sympathetic::setString(int i, float pitch, float t60, float t60Damped, float hfCorner, float Z, float glideSec) {
    if (i < 0 || i >= kStrings) return;
    const bool tuneChanged = std::fabs(pitch - pitch_[i]) > 1e-4f;
    const bool lossChanged = std::fabs(t60 - t60_[i]) > 1e-3f * t60 || std::fabs(t60Damped - t60d_[i]) > 1e-4f ||
                             std::fabs(hfCorner - hf_[i]) > 1e-2f;
    pitch_[i] = pitch;
    z_[i] = Z;
    const float f = 440.f * std::exp2((pitch - 69.f) / 12.f);
    if (lossChanged || tuneChanged) {
        t60_[i] = t60;
        t60d_[i] = t60Damped;
        hf_[i] = hfCorner;
        lossFor(f, t60, hfCorner, fs_, gF_[i], aF_[i]);
        lossFor(f, t60Damped, hfCorner, fs_, gD_[i], aD_[i]);
        coefs(i);
    }
    // loop delay: period minus the loss filter's delay (one-pole, at low frequency) and the linear interpolation
    float D = fs_ / f - (-aF_[i] / (1.f + aF_[i]));
    D = clampf(D, 2.f, (float)mask_[i] - 2.f);
    if (tuneChanged || delayTarget_[i] == 0.f) {
        delayTarget_[i] = D;
        const int steps = (int)(glideSec * fs_);
        if (steps <= 1 || delay_[i] == 0.f) {
            delay_[i] = D;
            glideLeft_[i] = 0;
        } else {
            glideLeft_[i] = steps;
            delayStep_[i] = (D - delay_[i]) / (float)steps;
        }
    }
}

void Sympathetic::coefs(int i) {
    const float e = damp_[i];
    const float g = gF_[i] + (gD_[i] - gF_[i]) * e;
    const float a = aF_[i] + (aD_[i] - aF_[i]) * e;
    b0_[i] = g * (1.f + a);
    a1_[i] = a;
}

void Sympathetic::process(const float* in, float level, int n, float* const* zones) {
    awake_ = 0;
    const uint32_t w0 = w_;
    // high-passed drive (12 Hz)
    n = std::min(n, (int)in_.size());
    float* x = in_.data();
    float inPeak = 0.f;
    for (int t = 0; t < n; ++t) {
        const float y = in[t] - hpX_ + hpR_ * hpY_;
        hpX_ = in[t];
        hpY_ = flushDenorm(y);
        x[t] = y;
        inPeak = std::max(inPeak, std::fabs(y));
    }
    in = x;
    const bool driven = level > 0.f && inPeak * level * 1e-3f > 1e-10f;
    const float dcBlk = 1.f - std::exp(-kTwoPi * 3.f * (float)n / fs_);
    const float dstep = (float)n / (0.02f * fs_);  // damper ramp: 20 ms
    for (int i = 0; i < kStrings; i += step_) {
        // damper ramp
        const float tgt = busy_[i] ? 1.f : target_[i];
        if (damp_[i] != tgt) {
            damp_[i] = tgt > damp_[i] ? std::min(tgt, damp_[i] + dstep) : std::max(tgt, damp_[i] - dstep);
            coefs(i);
        }
        const float outT = busy_[i] ? 0.f : 1.f;
        // asleep: quiet and either damped or not driven
        dampedFor_[i] = damp_[i] >= 0.999f ? dampedFor_[i] + 1 : 0;
        const bool longDamped = (float)dampedFor_[i] * (float)n > fs_;
        if ((energy_[i] < 1e-8f && (damp_[i] >= 0.999f || !driven)) || longDamped) {  // about -150 dBFS
            if (!asleep_[i]) {
                std::memset(&buf_[(size_t)off_[i]], 0, sizeof(float) * (size_t)(mask_[i] + 1));
                y1_[i] = 0.f;
                dc_[i] = 0.f;
                asleep_[i] = true;
            }
            out_[i] = outT;
            continue;
        }
        asleep_[i] = false;
        ++awake_;
        float* b = &buf_[(size_t)off_[i]];
        const uint32_t m = (uint32_t)mask_[i];
        float D = delay_[i];
        const float b0 = b0_[i], a1 = a1_[i];
        float y1 = y1_[i];
        // bridge velocity drive: force / bridge impedance (about 1000 string impedances)
        const float drive = level * 1e-3f;
        const float zo = -z_[i] * (1.f / 2.3f);  // force on the bridge ~ Z (a - r) = -Z (arr + r)
        float og = out_[i];
        const float ostep = (outT - og) / (float)n;
        const int za = z0_[i];
        const float wa = zw_[i][za], wb = zw_[i][za + 1];
        float* zA = zones[za];
        float* zB = zones[za + 1];
        float sum = 0.f, sum2 = 0.f;
        uint32_t w = w0;
        if (glideLeft_[i] > 0 || ostep != 0.f) {
            // retuning or muting: per-sample delay and output gain
            for (int t = 0; t < n; ++t) {
                if (glideLeft_[i] > 0) { D += delayStep_[i]; --glideLeft_[i]; }
                const int di = (int)D;
                const float fr = D - (float)di;
                const float x0 = b[(w - (uint32_t)di) & m], x1 = b[(w - (uint32_t)di - 1u) & m];
                const float arr = x0 + (x1 - x0) * fr;     // wave back at the bridge
                y1 = b0 * arr - a1 * y1;                    // losses (damper included)
                const float r = y1 + drive * in[t];         // reflected + bridge motion
                b[w & m] = r;
                const float o = zo * (arr + r) * og;
                og += ostep;
                zA[t] += o * wa;
                zB[t] += o * wb;
                sum += r;
                sum2 += r * r;
                ++w;
            }
        } else {
            const int di = (int)D;
            const float fr = D - (float)di;
            const float g = zo * og, ga = g * wa, gb = g * wb;
            uint32_t rd = w - (uint32_t)di;
            for (int t = 0; t < n; ++t, ++w, ++rd) {
                const float x0 = b[rd & m], x1 = b[(rd - 1u) & m];
                const float arr = x0 + (x1 - x0) * fr;
                y1 = b0 * arr - a1 * y1;
                const float r = y1 + drive * in[t];
                b[w & m] = r;
                const float o = arr + r;
                zA[t] += o * ga;
                zB[t] += o * gb;
                sum += r;
                sum2 += r * r;
            }
        }
        // AC level of the block around the slow mean (the loop's DC mode is inaudible)
        const float mean = sum / (float)n;
        float dc = dc_[i] + dcBlk * (mean - dc_[i]);
        const float var = sum2 / (float)n - 2.f * dc * mean + dc * dc;
        const float e = std::sqrt(std::max(0.f, var)) * 1.5f;
        dc_[i] = flushDenorm(dc);
        out_[i] = outT;
        y1_[i] = flushDenorm(y1);
        delay_[i] = D;
        energy_[i] = e;
    }
    w_ = w0 + (uint32_t)n;
}

}  // namespace piano
}  // namespace pnb
