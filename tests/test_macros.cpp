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
        CHECK(slots == 8, "engine %d: %d primary slots", en, slots);
    }
    std::vector<float> l(256), r(256);
    auto idx = [&](const char* id) { int i = e.paramIndex(id); if (i < 0) std::printf("missing %s\n", id); return i; };
    auto setPlain = [&](const char* id, float v) { int i = idx(id); e.setParamNorm(i, L.toNorm(i, v)); };
    setPlain("t2.mix.engine", 7);
    const int force = idx("t2.friction.force"), speed = idx("t2.friction.speed");
    const float f0 = e.paramPlain(force);
    setPlain("t2.friction.m_pressure", 100.f); e.process(l.data(), r.data(), 256);
    CHECK(std::fabs(e.paramPlain(force) - (f0 + 0.4f)) < 1e-4f, "force %g (expected %g)", e.paramPlain(force), f0 + 0.4f);
    CHECK(std::fabs(e.paramModulatedNorm(speed) - 0.75f) < 1e-4f, "speed modulated norm %g", e.paramModulatedNorm(speed));
    setPlain("t2.friction.force", 0.3f); e.process(l.data(), r.data(), 256);
    CHECK(std::fabs(e.paramPlain(force) - 0.7f) < 1e-4f, "detail edit under macro: force %g", e.paramPlain(force));
    setPlain("t2.friction.m_pressure", -100.f); e.process(l.data(), r.data(), 256);
    CHECK(e.paramPlain(force) == 0.f, "clamped low: %g", e.paramPlain(force));
    setPlain("t2.friction.m_pressure", 0.f); e.process(l.data(), r.data(), 256);
    CHECK(std::fabs(e.paramPlain(force) - 0.3f) < 1e-4f, "back to neutral: %g", e.paramPlain(force));
    // switching the engine clears the offsets of the old engine
    setPlain("t2.friction.m_pressure", 100.f); e.process(l.data(), r.data(), 256);
    setPlain("t2.mix.engine", 0); e.process(l.data(), r.data(), 256);
    CHECK(std::fabs(e.paramPlain(force) - 0.3f) < 1e-4f, "inactive engine keeps no offset: %g", e.paramPlain(force));
    setPlain("t2.mix.engine", 7); e.process(l.data(), r.data(), 256);
    CHECK(std::fabs(e.paramPlain(force) - 0.7f) < 1e-4f, "reactivated: %g", e.paramPlain(force));
    // LFO on a macro moves its targets every block
    setPlain("t2.friction.m_pressure", 0.f);
    e.assignMod(0, idx("t2.friction.m_pressure"), 0.5f);
    float mn = 9, mx = -9;
    for (int k = 0; k < 48000 * 8 / 256; ++k) { e.process(l.data(), r.data(), 256); mn = std::fmin(mn, e.paramPlain(force)); mx = std::fmax(mx, e.paramPlain(force)); }
    std::printf("LFO on macro: force %.3f .. %.3f\n", mn, mx);
    CHECK(mx - mn > 0.1f, "LFO on macro has no effect");
    // LFO on a target + macro offset add up
    e.assignMod(0, idx("t2.friction.m_pressure"), 0.f);
    setPlain("t2.friction.m_pressure", 50.f);
    e.assignMod(1, force, 0.2f);
    mn = 9; mx = -9;
    for (int k = 0; k < 48000 * 8 / 256; ++k) { e.process(l.data(), r.data(), 256); mn = std::fmin(mn, e.paramPlain(force)); mx = std::fmax(mx, e.paramPlain(force)); }
    std::printf("LFO on target + macro +50%%: force %.3f .. %.3f (centre 0.5)\n", mn, mx);
    CHECK(mn > 0.25f && mx < 0.75f && mx - mn > 0.1f, "lfo + macro");
    e.assignMod(1, force, 0.f); e.process(l.data(), r.data(), 256);
    CHECK(std::fabs(e.paramPlain(force) - 0.5f) < 1e-4f, "LFO removed, macro stays: %g", e.paramPlain(force));
    std::printf("%s (%d)\n", fails ? "FAILED" : "ALL PASSED", fails);
    return fails != 0;
}
