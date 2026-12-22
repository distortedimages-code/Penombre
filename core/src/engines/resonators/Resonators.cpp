// Penombre — "Resonators" engine. See Resonators.h and docs/resonators/README.md.
#include "Resonators.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "../Macros.h"

namespace pnb {

using namespace resonators;

namespace {
inline float softLimit(float x) {
    const float a = std::fabs(x);
    if (a < 0.8f) return x;
    const float y = 0.8f + 0.2f * fastTanh((a - 0.8f) * 5.f);
    return x < 0.f ? -y : y;
}
/// Octave the sympathetic neighbours sit in, relative to the chord (which arrives around the 4th octave).
float symOffset(int model) {
    switch (model) {
        case kTamTam: return -36.f;
        case kTimpani: case kFrameDrum: return -24.f;
        case kChurchBell: case kOperaGong: case kBellPlate: return -12.f;
        default: return 0.f;
    }
}
inline bool membrane(int m) { return m == kFrameDrum || m == kTimpani; }
}  // namespace

// -----------------------------------------------------------------------------------------------------------------
void Resonators::addParams(ParamBuilder& b) {
    b.setSection("Model");
    b.choice("model", "Model", {"Church Bell", "Handbell", "Singing Bowl", "Glass Harmonica", "Tam-tam", "Opera Gong",
                                "Bell Plate", "Frame Drum", "Timpani", "Slit Drum", "Lithophone"}, 2);
    b.choice("excite", "Excite", {"Auto", "Strike", "Rub", "Strike + Rub"}, 0);
    b.setSection("Strike");
    b.choice("beater", "Beater", {"Auto", "Felt", "Rubber", "Wood", "Metal", "Hand"}, 0);
    b.f("hardness", "Hardness", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("position", "Strike point", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("dynamics", "Dynamics", 0.f, 100.f, 60.f, 1.f, "%");
    b.setSection("Rub");
    b.f("rubspeed", "Rub speed", 0.f, 100.f, 45.f, 1.f, "%");
    b.f("pressure", "Pressure", 0.f, 100.f, 45.f, 1.f, "%");
    b.f("grip", "Grip", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("rubattack", "Rub attack", 0.f, 100.f, 40.f, 1.f, "%");
    b.setSection("Object");
    b.f("decay", "Ring", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("damping", "HF damping", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("beating", "Beating", 0.f, 100.f, 50.f, 1.f, "%");
    b.choice("profile", "Bell tuning", {"Minor Third", "Major Third", "Old Bell"}, 0);
    b.f("air", "Air loading", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("aspect", "Plate shape", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("bloom", "Bloom", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("glide", "Pitch glide", -100.f, 100.f, 50.f, 1.f, "%");
    b.setSection("Hands");
    b.f("damper", "Damper", 0.f, 100.f, 50.f, 1.f, "%");
    b.f("sympathy", "Sympathy", 0.f, 100.f, 20.f, 1.f, "%");
    b.setSection("Output");
    b.f("width", "Width", 0.f, 100.f, 70.f, 1.f, "%");
    b.f("distance", "Distance", 0.f, 100.f, 30.f, 1.f, "%");
    b.f("level", "Level", -24.f, 12.f, 0.f, 1.f, "dB");
    b.i("voices", "Polyphony", 1, kMaxVoices, 10);
    Organic::addParams(b, 50.f, 30.f);
    static const LayerItem kLayer[8] = {
        {"model", nullptr, {}},
        {"excite", nullptr, {}},
        {"m_strike", "Strike", {{"hardness", 0.4f}, {"dynamics", 0.2f}, {"bloom", 0.25f}}},
        {"position", nullptr, {}},
        {"m_ring", "Ring", {{"decay", 0.45f}, {"damping", -0.3f}, {"damper", -0.35f}}},
        {"m_shimmer", "Shimmer", {{"beating", 0.4f}, {"bloom", 0.35f}, {"sympathy", 0.4f}}},
        {"m_rub", "Rub", {{"pressure", 0.4f}, {"rubspeed", 0.35f}, {"grip", 0.25f}}},
        {"m_space", "Space", {{"width", 0.35f}, {"distance", 0.45f}}},
    };
    addLayer(b, kLayer);
}

// -----------------------------------------------------------------------------------------------------------------
Resonators::Resonators() {
    for (float& x : p_) x = 0.f;
    p_[kModel] = 2.f;
}

void Resonators::setInstanceSeed(uint32_t seed) {
    seed_ = seed;
    organic_.setInstrument(seed);
    if (prepared_) {
        handV_.prepare(fs_, 0.35f, seed ^ 0x0A11u);
        handF_.prepare(fs_, 0.25f, seed ^ 0x0F0Fu);
    }
}

void Resonators::prepare(double sampleRate, int maxBlock) {
    (void)maxBlock;
    fs_ = (float)sampleRate;
    for (auto& v : pool_) v.prepare(fs_);
    dcL_.prepare(fs_, 6.f);
    dcR_.prepare(fs_, 6.f);
    handV_.prepare(fs_, 0.35f, seed_ ^ 0x0A11u);
    handF_.prepare(fs_, 0.25f, seed_ ^ 0x0F0Fu);
    prepared_ = true;
    reset();
    snapOutput();
}

void Resonators::reset() {
    for (auto& v : pool_) v.reset();
    for (auto& s : vs_) s = VState{};
    for (auto& b : sym_) b = SymBank{};
    symDirty_ = nChord_ > 0;
    dcL_.reset();
    dcR_.reset();
    lpL_ = lpR_ = 0.f;
    tail_ = 0.f;
}

float Resonators::ringScale() const { return std::pow(4.f, 2.f * p_[kDecay] * 0.01f - 1.f); }

void Resonators::designParamsInto(DesignParams& d) const {
    d.model = std::clamp((int)p_[kModel], 0, kNumModels - 1);
    d.excite = std::clamp((int)p_[kExcite], 0, 3);
    d.beater = std::clamp((int)p_[kBeater], 0, 5);
    d.profile = std::clamp((int)p_[kProfile], 0, 2);
    d.quality = quality_;
    d.hardness = p_[kHardness] * 0.01f;
    d.position = p_[kPosition] * 0.01f;
    d.dynamics = p_[kDynamics] * 0.01f;
    d.rubSpeed = p_[kRubSpeed] * 0.01f;
    d.pressure = p_[kPressure] * 0.01f;
    d.grip = p_[kGrip] * 0.01f;
    d.rubAttack = p_[kRubAttack] * 0.01f;
    d.decay = p_[kDecay] * 0.01f;
    d.damping = p_[kDamping] * 0.01f;
    d.beating = p_[kBeating] * 0.01f;
    d.air = p_[kAir] * 0.01f;
    d.aspect = p_[kAspect] * 0.01f;
    d.bloom = p_[kBloom] * 0.01f;
    d.glide = p_[kGlide] * 0.01f;
    d.fs = fs_;
}
DesignParams Resonators::designParams() const {
    DesignParams d;
    designParamsInto(d);
    return d;
}

void Resonators::applyModelChange(int m) {
    // the previous objects stop quickly (no click); the new model plays the next notes
    for (int i = 0; i < kPool; ++i)
        if (pool_[i].active()) pool_[i].startFade(0.03f);
    for (auto& s : vs_) { s.held = false; s.ownRub = false; }
    model_ = m;
    symDirty_ = nChord_ > 0;
}

void Resonators::setParams(const float* p) {
    for (int i = 0; i < kNumParams; ++i) p_[i] = p[i];
    const int m = std::clamp((int)p_[kModel], 0, kNumModels - 1);
    if (m != model_) applyModelChange(m);
    organic_.setParams(p_[kLife], p_[kWear]);
    levelTarget_ = dbToGain(p_[kLevel]);
}

// -----------------------------------------------------------------------------------------------------------------
int Resonators::pickVoice() {
    for (int i = 0; i < kPool; ++i)
        if (!pool_[i].active()) return i;
    int best = 0;
    float bl = 1e30f;
    for (int i = 0; i < kPool; ++i) {
        const float l = pool_[i].level() * (pool_[i].fading() ? 0.01f : 1.f);
        if (l < bl) { bl = l; best = i; }
    }
    pool_[best].kill();
    return best;
}

void Resonators::snapOutput() {
    const float width = clampf(p_[kWidth] * 0.01f, 0.f, 1.f), dist = clampf(p_[kDistance] * 0.01f, 0.f, 1.f);
    level_ = levelTarget_;
    side_ = 1.5f * width;
    lpA_ = 1.f - std::exp(-kTwoPi * std::min(20000.f * std::pow(0.2f, dist), 0.45f * fs_) / fs_);
    distGain_ = 1.f - 0.3f * dist;
    lpL_ = lpR_ = 0.f;
    dcL_.reset();
    dcR_.reset();
}

void Resonators::noteOn(float note, float velocity) {
    if (!prepared_) return;
    if (isSilent()) snapOutput();   // the host skips process() while silent: the output settings take effect now
    velocity = clampf(velocity, 0.f, 1.f);
    const float life = organic_.life();
    NoteVariation v = organic_.note(note, velocity);
    if (life <= 0.f) v.seed = 0x9E3779B9u * (uint32_t)(note * 64.f + 4096.f) + 1u;
    DesignParams d;
    designParamsInto(d);
    // the same object still ringing: struck again in its motion
    int vi = -1;
    for (int i = 0; i < kPool; ++i)
        if (pool_[i].active() && !pool_[i].fading() && pool_[i].note() == note && vs_[i].model == d.model) { vi = i; break; }
    const bool keep = vi >= 0;
    if (!keep) {
        // polyphony: the quietest released object (else the oldest) fades out politely
        const int maxV = std::clamp((int)p_[kVoices], 1, kMaxVoices);
        int count = 0;
        for (int i = 0; i < kPool; ++i) count += pool_[i].active() && !pool_[i].fading() ? 1 : 0;
        while (count >= maxV) {
            int victim = -1;
            float bl = 1e30f;
            for (int i = 0; i < kPool; ++i)
                if (pool_[i].active() && !pool_[i].fading() && !vs_[i].held && pool_[i].level() < bl) { bl = pool_[i].level(); victim = i; }
            if (victim < 0) {
                unsigned oldest = ~0u;
                for (int i = 0; i < kPool; ++i)
                    if (pool_[i].active() && !pool_[i].fading() && vs_[i].order < oldest) { oldest = vs_[i].order; victim = i; }
            }
            if (victim < 0) break;
            pool_[victim].startFade(0.05f);
            --count;
        }
        vi = pickVoice();
    }
    VoiceSetup S;
    const NoteDesign nd = designNote(S, d, organic_, note, velocity, v);
    ResonatorVoice& rv = pool_[vi];
    rv.start(S, keep);
    rv.setNote(note);
    VState& st = vs_[vi];
    st.held = true;
    st.model = d.model;
    st.order = ++order_;
    st.ownRub = nd.rub;
    st.rubSpeed = nd.rubSpeed;
    st.rubForce = nd.rubForce;
    st.nd = nd;
    st.expr = false;
    st.press = 0.f; st.timbre = 0.5f; st.bend = 0.f;
    st.relSigma = st.handSigma = 0.f;
    st.appliedSigma = -1.f;
    st.ringAtNote = ringScale();
    rv.setLive(1.f, 1.f);
    applyRub(vi);
    updateDamping(vi);
}

void Resonators::noteOff(float note) {
    for (int i = 0; i < kPool; ++i) {
        VState& st = vs_[i];
        if (!st.held || !pool_[i].active() || pool_[i].fading() || pool_[i].note() != note) continue;
        st.held = false;
        if (st.ownRub) { st.ownRub = false; applyRub(i); }
        // the player's hand (or damper) where the real instrument is damped; otherwise it rings on
        const float x = clampf(p_[kDamper] * 0.01f, 0.f, 1.f), w = releaseWeight(st.model);
        const float D = x <= 0.5f ? w * 2.f * x : w + (1.f - w) * (2.f * x - 1.f);
        st.relSigma = D * 46.f;
        updateDamping(i);
    }
}

void Resonators::allNotesOff(bool hard) {
    for (int i = 0; i < kPool; ++i) {
        if (!pool_[i].active()) continue;
        vs_[i].held = false;
        vs_[i].ownRub = false;
        applyRub(i);
        if (hard) pool_[i].startFade(0.01f);
        else { vs_[i].relSigma = std::max(vs_[i].relSigma, 20.f); updateDamping(i); }
    }
}

void Resonators::updateDamping(int i) {
    VState& st = vs_[i];
    const float s = std::max(st.relSigma, st.handSigma);
    if (std::fabs(s - st.appliedSigma) < 0.05f) return;
    st.appliedSigma = s;
    pool_[i].setDamper(s, 0.015f);
}

void Resonators::applyRub(int i) {
    VState& st = vs_[i];
    ResonatorVoice& rv = pool_[i];
    const float life = organic_.life();
    const float dv = 1.f + 0.07f * life * handV_.value(), df = 1.f + 0.12f * life * handF_.value();
    if (gest_.active) {
        const float f = gForce_ > 0.f ? rubForceFor(st.nd, gSpeed_, gForce_ * st.nd.growthMul) : 0.f;
        rv.setRub(gSpeed_ > 0.f && f > 0.f, gSpeed_ * dv, f * df);
        return;
    }
    if (!st.ownRub) { if (rv.rubbing()) rv.setRub(false, 0.f, 0.f); return; }
    float sp = st.rubSpeed, fo = st.rubForce;
    if (st.expr) {
        fo *= 0.25f + 1.75f * st.press;
        sp *= 0.5f + st.timbre;
    }
    rv.setRub(true, sp * dv, fo * df);
}

void Resonators::noteExpression(float note, float pressure, float timbre, float bend) {
    for (int i = 0; i < kPool; ++i) {
        VState& st = vs_[i];
        if (!pool_[i].active() || pool_[i].fading() || pool_[i].note() != note) continue;
        st.expr = true;
        st.press = clampf(pressure, 0.f, 1.f);
        st.timbre = clampf(timbre, 0.f, 1.f);
        st.bend = clampf(bend, -48.f, 48.f);
        // struck objects: a hand pressing on them damps them (drum heads: pressing raises the tension, see process)
        if (!st.ownRub && !membrane(st.model)) st.handSigma = std::max(0.f, st.press - 0.3f) / 0.7f * 25.f;
        else if (membrane(st.model)) st.handSigma = st.press * 4.f;
        else st.handSigma = 0.f;
        updateDamping(i);
        applyRub(i);
    }
}

void Resonators::setLiveGesture(const LiveGesture& g) {
    gest_ = g;
    if (g.active) {
        const float k = clampf(g.speed * 8.f, 0.f, 1.f);   // a still hand does not rub
        gSpeed_ = rubSpeedOf(g.speed) * k;
        gForce_ = k > 0.f ? rubGrowth(g.pressure) : 0.f;   // the growth the hand asks; the force follows each object
    }
    if (g.active != gWas_) {
        gWas_ = g.active;
        for (int i = 0; i < kPool; ++i)
            if (pool_[i].active() && !pool_[i].fading()) applyRub(i);
    }
}

void Resonators::setHarmonyPitches(const float* chord, int numChord, const float* scale, int numScale, float period) {
    (void)scale; (void)numScale; (void)period;
    const int n = std::min(numChord, kSymObjects);
    bool same = n == nChord_;
    for (int i = 0; i < n && same; ++i) same = std::fabs(chord_[i] - chord[i]) < 1e-3f;
    if (same) return;
    nChord_ = n;
    for (int i = 0; i < n; ++i) chord_[i] = chord[i];
    symDirty_ = true;
}

// -----------------------------------------------------------------------------------------------------------------
/// The neighbours (other bells, bowls, gongs of the same set) tuned to the chord: a new bank opens its input, the
/// previous one stops listening and rings out.
void Resonators::retuneSym() {
    symDirty_ = false;
    SymBank& old = sym_[symCur_];
    if (old.active) { old.inTarget = 0.f; old.outTarget = 0.f; }
    if (nChord_ == 0) return;
    symCur_ ^= 1;
    SymBank& b = sym_[symCur_];
    b = SymBank{};
    DesignParams d;
    designParamsInto(d);
    d.quality = 0;
    d.excite = kExStrike;
    NoteVariation v0;
    VoiceSetup S;
    const float k = 1.f / fs_;
    int n = 0;
    for (int c = 0; c < nChord_; ++c) {
        const float note = chord_[c] + symOffset(model_);
        designNote(S, d, organic_, note, 0.5f, v0);
        // the object's strongest few modes
        int idx[kMaxModes];
        for (int i = 0; i < S.n; ++i) idx[i] = i;
        std::sort(idx, idx + S.n, [&](int a, int bb) { return std::fabs(S.phiS[a] * S.rad[a]) > std::fabs(S.phiS[bb] * S.rad[bb]); });
        for (int j = 0; j < std::min(S.n, kSymModes); ++j) {
            const int i = idx[j];
            const float w = kTwoPi * std::min(S.f[i], 0.45f * fs_);
            const float r = std::exp(-6.9078f / (std::max(S.t60[i] * 0.8f, 0.05f) * fs_));
            const float sn = std::sin(0.5f * w * k);
            b.a2[n] = r * r;
            b.A[n] = -(1.f - r) * (1.f - r) - 4.f * r * sn * sn;
            b.g[n] = (1.f - r * r) * (S.phiS[i] >= 0.f ? 1.f : -1.f);
            const float pan = 0.6f * ((float)c / std::max(1.f, (float)(nChord_ - 1)) - 0.5f);
            b.oL[n] = (1.f - pan) * (0.6f + 0.4f * (float)((j & 1) == 0));
            b.oR[n] = (1.f + pan) * (0.6f + 0.4f * (float)((j & 1) == 1));
            ++n;
        }
    }
    b.n = n;
    b.active = true;
    b.in = 0.f;
    b.inTarget = 1.f;
    b.out = 1.f;
    b.outTarget = 1.f;
}

void Resonators::processSym(const float* in, float* L, float* R, int n) {
    const float s = clampf(p_[kSympathy] * 0.01f, 0.f, 1.f);
    const float cpl = 0.35f * s * s;
    for (int bi = 0; bi < 2; ++bi) {
        SymBank& b = sym_[bi];
        if (!b.active) continue;
        const float in0 = b.in, out0 = b.out;
        b.in += (b.inTarget - b.in) * std::min(1.f, (float)n / (0.04f * fs_));
        b.out += (b.outTarget - b.out) * std::min(1.f, (float)n / (0.8f * fs_));
        const float din = (b.in - in0) / (float)n, dout = (b.out - out0) / (float)n;
        float gi = in0, go = out0, pk = 0.f;
        for (int t = 0; t < n; ++t) {
            gi += din; go += dout;
            const float x = in[t] * gi * cpl;
            float l = 0.f, r = 0.f;
            for (int j = 0; j < b.n; ++j) {
                const float pn = b.a2[j] * b.p[j] + b.A[j] * b.q[j] + b.g[j] * x;
                b.p[j] = pn;
                b.q[j] += pn;
                l += b.oL[j] * pn;
                r += b.oR[j] * pn;
            }
            L[t] += l * go;
            R[t] += r * go;
            pk = std::max(pk, std::fabs(l) + std::fabs(r));
        }
        for (int j = 0; j < b.n; ++j) { b.p[j] = flushDenorm(b.p[j]); b.q[j] = flushDenorm(b.q[j]); }
        b.level = std::max(b.level * 0.97f, pk * go);
        // a bank that no longer listens rests once it has rung out
        if (b.inTarget == 0.f && (b.out < 1e-3f || b.level < 1e-7f)) { b.active = false; b = SymBank{}; }
        if (s <= 0.f && b.level < 1e-7f && b.inTarget > 0.f) {
            for (int j = 0; j < b.n; ++j) b.p[j] = b.q[j] = 0.f;
        }
    }
}

// -----------------------------------------------------------------------------------------------------------------
void Resonators::process(float* outL, float* outR, int numSamples) {
    ScopedNoDenormals noDenormals;
    if (symDirty_) retuneSym();
    const float ring = ringScale();
    const float width = clampf(p_[kWidth] * 0.01f, 0.f, 1.f), dist = clampf(p_[kDistance] * 0.01f, 0.f, 1.f);
    const float lpHz = 20000.f * std::pow(0.2f, dist);
    const float lpA = 1.f - std::exp(-kTwoPi * std::min(lpHz, 0.45f * fs_) / fs_);
    int pos = 0;
    while (pos < numSamples) {
        const int n = std::min(kVBlock, numSamples - pos);
        organic_.advance(n, fs_);
        handV_.tick(n);
        handF_.tick(n);
        std::fill(mixL_, mixL_ + n, 0.f);
        std::fill(mixR_, mixR_ + n, 0.f);
        bool any = false;
        for (int i = 0; i < kPool; ++i) {
            ResonatorVoice& rv = pool_[i];
            if (!rv.active()) continue;
            VState& st = vs_[i];
            // live: Ring follows the knob, pitch bend, drum head pressed by the hand (tension up to +2 semitones)
            float fm = 1.f;
            if (st.expr) {
                fm = std::exp2(st.bend / 12.f);
                if (membrane(st.model)) fm *= std::exp2(2.f * st.press / 12.f);
            }
            rv.setLive(ring / std::max(st.ringAtNote, 1e-3f), fm);
            if (rv.rubbing() || st.ownRub || gest_.active) applyRub(i);
            rv.render(n, mixL_, mixR_);
            any = true;
        }
        // sympathetic neighbours listen to the whole instrument
        const bool symOn = (sym_[0].active && (any || sym_[0].level > 1e-8f)) || (sym_[1].active && (any || sym_[1].level > 1e-8f));
        if (symOn) {
            for (int t = 0; t < n; ++t) mono_[t] = 0.5f * (mixL_[t] + mixR_[t]);
            processSym(mono_, mixL_, mixR_, n);
            any = true;
        }
        if (!any && tail_ < 1e-7f) {
            snapOutput();   // at rest: the output settings take their values at once
            pos += n;
            continue;
        }
        // output: width (mid / side), distance (air absorption), level, safety limiter
        const float l0 = level_;
        level_ += (1.f - std::exp(-(float)n / (0.01f * fs_))) * (levelTarget_ - level_);
        const float dl = (level_ - l0) / (float)n;
        const float s0 = side_;
        side_ += 0.2f * (1.5f * width - side_);
        const float ds = (side_ - s0) / (float)n;
        const float a0 = lpA_;
        lpA_ += 0.2f * (lpA - lpA_);
        const float da = (lpA_ - a0) / (float)n;
        const float g0 = distGain_;
        distGain_ += 0.2f * ((1.f - 0.3f * dist) - distGain_);
        const float dg = (distGain_ - g0) / (float)n;
        float lv = l0, sd = s0, a = a0, gd = g0, t = 0.f;
        for (int k = 0; k < n; ++k) {
            lv += dl; sd += ds; a += da; gd += dg;
            const float m = 0.5f * (mixL_[k] + mixR_[k]), s = 0.5f * (mixL_[k] - mixR_[k]) * sd;
            lpL_ += a * (m + s - lpL_);
            lpR_ += a * (m - s - lpR_);
            const float l = dcL_.tick(lpL_) * lv * gd, r = dcR_.tick(lpR_) * lv * gd;
            outL[pos + k] += softLimit(l);
            outR[pos + k] += softLimit(r);
            t = std::max(t, std::fabs(l) + std::fabs(r));
        }
        lpL_ = flushDenorm(lpL_);
        lpR_ = flushDenorm(lpR_);
        tail_ = any ? std::max(t, 1e-6f) : t;
        pos += n;
    }
}

bool Resonators::isSilent() const {
    for (const auto& v : pool_)
        if (v.active()) return false;
    for (const auto& b : sym_)
        if (b.active && b.level > 1e-8f) return false;
    return tail_ < 1e-7f && !symDirty_;
}

int Resonators::activeVoices() const {
    int c = 0;
    for (const auto& v : pool_) c += v.active() && !v.fading() ? 1 : 0;
    return c;
}
int Resonators::voiceIndexOf(float note) const {
    for (int i = 0; i < kPool; ++i)
        if (pool_[i].active() && !pool_[i].fading() && pool_[i].note() == note) return i;
    return -1;
}

}  // namespace pnb
