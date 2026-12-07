// Penombre — parameter registry shared by the DSP core, the JUCE plugin and the web UI.
#pragma once

#include <cmath>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace pnb {

enum class ParamType { Float, Int, Choice, Bool };

struct ParamDef {
    std::string id;       // unique ASCII id, e.g. "t1.archet.pressure"
    std::string name;     // short display name (UTF-8, French), e.g. "Pression"
    std::string page;     // UI page, e.g. "T1" / "FX" / "MOD" / "GLOBAL"
    std::string section;  // UI section inside the page, e.g. "Archet"
    ParamType type = ParamType::Float;
    float min = 0.f, max = 1.f, def = 0.f;
    float skew = 1.f;     // JUCE-style skew: plain = min + (max-min) * norm^(1/skew)
    std::vector<std::string> choices;
    std::string unit;     // "Hz", "ms", "s", "dB", "%", "st", "ct", ""
    bool modulatable = true;
    bool automatable = true;
    int primary = -1;     // slot (0..7) in its engine's first layer ("macros" page), -1 = detail only
};

/// A macro moves a detail parameter by `depth` (normalised units) at +100 %, -depth at -100 %, nothing at 0.
struct MacroRoute { int macro, target; float depth; };

class ParamLayout {
public:
    int add(ParamDef d) {
        const int idx = (int)defs_.size();
        index_[d.id] = idx;
        defs_.push_back(std::move(d));
        return idx;
    }
    int size() const { return (int)defs_.size(); }
    const ParamDef& def(int i) const { return defs_[(size_t)i]; }
    ParamDef& defMutable(int i) { return defs_[(size_t)i]; }
    const std::vector<ParamDef>& defs() const { return defs_; }
    int indexOf(const std::string& id) const {
        auto it = index_.find(id);
        return it == index_.end() ? -1 : it->second;
    }

    float toPlain(int i, float norm) const {
        const ParamDef& d = defs_[(size_t)i];
        norm = norm < 0.f ? 0.f : (norm > 1.f ? 1.f : norm);
        if (d.type == ParamType::Bool) return norm >= 0.5f ? 1.f : 0.f;
        float v;
        if (d.skew != 1.f && norm > 0.f) v = d.min + (d.max - d.min) * std::pow(norm, 1.f / d.skew);
        else v = d.min + (d.max - d.min) * norm;
        if (d.type != ParamType::Float) v = std::round(v);
        return v;
    }
    float toNorm(int i, float plain) const {
        const ParamDef& d = defs_[(size_t)i];
        if (d.max <= d.min) return 0.f;
        float n = (plain - d.min) / (d.max - d.min);
        n = n < 0.f ? 0.f : (n > 1.f ? 1.f : n);
        if (d.skew != 1.f && n > 0.f) n = std::pow(n, d.skew);
        return n;
    }
    std::string toJson() const;  // implemented in Params.cpp

    std::vector<MacroRoute> macroRoutes;  // every engine's macros (see engines/Macros.cpp)

private:
    std::vector<ParamDef> defs_;
    std::unordered_map<std::string, int> index_;
};

/// Helper used by every module to register its parameters under an id prefix.
/// Modules register parameters in a FIXED order and read them back as a contiguous
/// slice of plain values: p[0] is the first parameter they registered.
class ParamBuilder {
public:
    ParamBuilder(ParamLayout& l, std::string idPrefix, std::string page, std::string section)
        : l_(l), prefix_(std::move(idPrefix)), page_(std::move(page)), section_(std::move(section)), first_(l.size()) {}

    void setSection(std::string s) { section_ = std::move(s); }

    int f(const char* id, const char* name, float min, float max, float def, float skew = 1.f, const char* unit = "") {
        ParamDef d;
        d.id = prefix_ + id; d.name = name; d.page = page_; d.section = section_;
        d.type = ParamType::Float; d.min = min; d.max = max; d.def = def; d.skew = skew; d.unit = unit;
        return push(std::move(d));
    }
    int i(const char* id, const char* name, int min, int max, int def, const char* unit = "") {
        ParamDef d;
        d.id = prefix_ + id; d.name = name; d.page = page_; d.section = section_;
        d.type = ParamType::Int; d.min = (float)min; d.max = (float)max; d.def = (float)def; d.unit = unit;
        return push(std::move(d));
    }
    int choice(const char* id, const char* name, std::vector<std::string> choices, int def) {
        ParamDef d;
        d.id = prefix_ + id; d.name = name; d.page = page_; d.section = section_;
        d.type = ParamType::Choice; d.min = 0.f; d.max = (float)(choices.size() - 1); d.def = (float)def;
        d.choices = std::move(choices);
        return push(std::move(d));
    }
    int toggle(const char* id, const char* name, bool def) {
        ParamDef d;
        d.id = prefix_ + id; d.name = name; d.page = page_; d.section = section_;
        d.type = ParamType::Bool; d.min = 0.f; d.max = 1.f; d.def = def ? 1.f : 0.f;
        d.modulatable = false;
        return push(std::move(d));
    }
    /// Global index of the first parameter registered through this builder.
    int first() const { return first_; }
    const std::string& prefix() const { return prefix_; }
    int count() const { return l_.size() - first_; }
    ParamLayout& layout() { return l_; }

private:
    int push(ParamDef d) { return l_.add(std::move(d)) - first_; }  // returns LOCAL index
    ParamLayout& l_;
    std::string prefix_, page_, section_;
    int first_;
};

}  // namespace pnb
