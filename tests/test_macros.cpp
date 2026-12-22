// Penombre — engine macros (first layer): offsets, clamping, engine switch, LFO on macros and on targets.
#include "Engine.h"
#include <cstdio>
#include <cmath>
#include <vector>
using namespace pnb;
int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; std::printf("FAIL: " __VA_ARGS__); std::printf("\n"); } } while (0)
int main() {
    Engine e; e.prepare(48000, 256);
    const auto& L = e.layout();
    std::printf("routes %zu, params %d\n", L.macroRoutes.size(), L.size());
    // primary slots per (track 0, engine)
    for (int en = 0; en < kNumEngineTypes; ++en) {
        int lo = e.engineParamFirst(0, en), hi = en + 1 < kNumEngineTypes ? e.engineParamFirst(0, en + 1) : e.seqParam(1, 0);
        int slots = 0; for (int i = lo; i < hi; ++i) if (L.def(i).primary >= 0) ++slots;
        CHECK(slots == 8 || slots == 0, "engine %d: %d primary slots", en, slots);  // 0: placeholder slot
    }
    std::vector<float> l(256), r(256);
    auto idx = [&](const char* id) { int i = e.paramIndex(id); if (i < 0) std::printf("missing %s\n", id); return i; };
    auto setPlain = [&](const char* id, float v) { int i = idx(id); e.setParamNorm(i, L.toNorm(i, v)); };
    // the Lames engine (slot 4, "Mallets") declares its first layer with addLayer (Lames.cpp): "m_strike" (Mallet) moves
    // hardness +0.4, dynamics +0.1 (normalised offsets at +100 %)
    setPlain("t2.mix.engine", 4);
    const int force = idx("t2.lames.hardness"), speed = idx("t2.lames.dynamics");
    auto nrm = [&](int i) { return L.toNorm(i, e.paramPlain(i)); };
    e.setParamNorm(force, 0.3f);
    const float s0 = nrm(speed);
    setPlain("t2.lames.m_strike", 100.f); e.process(l.data(), r.data(), 256);
    CHECK(std::fabs(nrm(force) - 0.7f) < 2e-3f, "hardness %g (expected 0.7)", nrm(force));
    CHECK(std::fabs(e.paramModulatedNorm(speed) - std::fmin(1.f, s0 + 0.1f)) < 2e-3f, "dynamics modulated norm %g", e.paramModulatedNorm(speed));
    e.setParamNorm(force, 0.4f); e.process(l.data(), r.data(), 256);
    CHECK(std::fabs(nrm(force) - 0.8f) < 2e-3f, "detail edit under macro: %g", nrm(force));
    setPlain("t2.lames.m_strike", -100.f); e.process(l.data(), r.data(), 256);
    CHECK(nrm(force) < 2e-3f, "clamped low: %g", nrm(force));
    setPlain("t2.lames.m_strike", 0.f); e.process(l.data(), r.data(), 256);
    CHECK(std::fabs(nrm(force) - 0.4f) < 2e-3f, "back to neutral: %g", nrm(force));
    // switching the engine clears the offsets of the old engine
    setPlain("t2.lames.m_strike", 100.f); e.process(l.data(), r.data(), 256);
    setPlain("t2.mix.engine", 0); e.process(l.data(), r.data(), 256);
    CHECK(std::fabs(nrm(force) - 0.4f) < 2e-3f, "inactive engine keeps no offset: %g", nrm(force));
    setPlain("t2.mix.engine", 4); e.process(l.data(), r.data(), 256);
    CHECK(std::fabs(nrm(force) - 0.8f) < 2e-3f, "reactivated: %g", nrm(force));
    // LFO on a macro moves its targets every block
    setPlain("t2.lames.m_strike", 0.f);
    e.assignMod(0, idx("t2.lames.m_strike"), 0.5f);
    float mn = 9, mx = -9;
    for (int k = 0; k < 48000 * 8 / 256; ++k) { e.process(l.data(), r.data(), 256); mn = std::fmin(mn, nrm(force)); mx = std::fmax(mx, nrm(force)); }
    std::printf("LFO on macro: hardness %.3f .. %.3f\n", mn, mx);
    CHECK(mx - mn > 0.1f, "LFO on macro has no effect");
    // LFO on a target + macro offset add up
    e.assignMod(0, idx("t2.lames.m_strike"), 0.f);
    setPlain("t2.lames.m_strike", 50.f);
    e.assignMod(1, force, 0.2f);
    mn = 9; mx = -9;
    for (int k = 0; k < 48000 * 8 / 256; ++k) { e.process(l.data(), r.data(), 256); mn = std::fmin(mn, nrm(force)); mx = std::fmax(mx, nrm(force)); }
    std::printf("LFO on target + macro +50%%: hardness %.3f .. %.3f (centre 0.6)\n", mn, mx);
    CHECK(mn > 0.35f && mx < 0.85f && mx - mn > 0.1f, "lfo + macro");
    e.assignMod(1, force, 0.f); e.process(l.data(), r.data(), 256);
    CHECK(std::fabs(nrm(force) - 0.6f) < 2e-3f, "LFO removed, macro stays: %g", nrm(force));
    std::printf("%s (%d)\n", fails ? "FAILED" : "ALL PASSED", fails);
    return fails != 0;
}
