// Penombre — preset audition: plays every factory preset of an engine through the full engine (voice FX, mixer,
// sends and spaces as in the app) on a short phrase, one WAV (and MP3) per preset.
//   penombre_audition <engine id|all> <outdir> [mp3] [only=<n>] [seconds=<tail>]
// The sequencer is stopped: the phrase is played live on track 1, the other tracks stay silent.
// Phrases: chords and a melody in A minor (keys, pads, voices), a low line for presets whose category is "Bass".
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "Engine.h"
#include "IrFiles.h"
#include "presets/Preset.h"
#include "presets/PresetApply.h"
#include "../tests/TestUtil.h"

namespace {

struct Ev { double t; float note; float vel; double dur; };

// About 15 s: chord + falling line, chord + rising line, chord + turn, four repeated notes (the organic layer:
// each one a little different), a wide final chord left to ring.
std::vector<Ev> keysPhrase() {
    return {
        {0.00, 57, .58f, 3.2}, {0.00, 64, .52f, 3.2}, {0.02, 72, .70f, 0.85}, {0.90, 71, .55f, 0.75}, {1.70, 69, .62f, 1.5},
        {3.40, 53, .60f, 3.2}, {3.40, 60, .52f, 3.2}, {3.42, 69, .64f, 0.75}, {4.20, 72, .68f, 0.75}, {5.00, 76, .74f, 1.6},
        {6.80, 55, .60f, 2.8}, {6.80, 62, .50f, 2.8}, {6.82, 74, .70f, 0.75}, {7.60, 71, .60f, 0.75}, {8.40, 67, .55f, 1.2},
        {9.90, 76, .55f, 0.30}, {10.25, 76, .62f, 0.30}, {10.60, 76, .58f, 0.30}, {10.95, 76, .66f, 0.55},
        {11.80, 45, .62f, 3.2}, {11.82, 52, .56f, 3.2}, {11.84, 60, .58f, 3.2}, {11.86, 64, .60f, 3.2}, {11.88, 69, .66f, 3.2},
    };
}

std::vector<Ev> bassPhrase() {
    return {
        {0.00, 33, .70f, 1.5}, {1.70, 33, .55f, 0.4}, {2.20, 40, .62f, 1.0}, {3.40, 29, .72f, 2.4}, {6.00, 36, .60f, 0.6},
        {6.80, 31, .70f, 1.4}, {8.40, 38, .58f, 1.2}, {9.90, 33, .55f, 0.3}, {10.25, 33, .62f, 0.3}, {10.60, 33, .58f, 0.3},
        {10.95, 33, .66f, 0.5}, {11.80, 33, .72f, 3.2},
    };
}

std::string slug(const char* name) {
    std::string in(name), s;
    static const char* kFold[][2] = {{"\xc3\xa0", "a"}, {"\xc3\xa2", "a"}, {"\xc3\xa4", "a"}, {"\xc3\xa7", "c"},
                                     {"\xc3\xa8", "e"}, {"\xc3\xa9", "e"}, {"\xc3\xaa", "e"}, {"\xc3\xab", "e"},
                                     {"\xc3\xae", "i"}, {"\xc3\xaf", "i"}, {"\xc3\xb4", "o"}, {"\xc3\xb6", "o"},
                                     {"\xc3\xb9", "u"}, {"\xc3\xbb", "u"}, {"\xc3\xbc", "u"}};
    for (const auto& f : kFold)
        for (size_t at; (at = in.find(f[0])) != std::string::npos;) in.replace(at, 2, f[1]);
    for (const char* p = in.c_str(); *p; ++p) {
        const unsigned char c = (unsigned char)*p;
        if (std::isalnum(c)) s += (char)std::tolower(c);
        else if (!s.empty() && s.back() != '_') s += '_';
    }
    while (!s.empty() && s.back() == '_') s.pop_back();
    return s;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::printf("usage: %s <engine id|all> <outdir> [mp3] [only=<n>] [seconds=<tail>]\n", argv[0]);
        return 1;
    }
    const std::string which = argv[1], outdir = argv[2];
    bool mp3 = false;
    int only = -1;
    double tail = 4.0;
    for (int a = 3; a < argc; ++a) {
        if (!std::strcmp(argv[a], "mp3")) mp3 = true;
        else if (!std::strncmp(argv[a], "only=", 5)) only = std::atoi(argv[a] + 5);
        else if (!std::strncmp(argv[a], "seconds=", 8)) tail = std::atof(argv[a] + 8);
    }
    if (std::system(("mkdir -p '" + outdir + "'").c_str()) != 0) return 2;

    const int sr = 48000, block = 256;
    int fails = 0;
    for (int e = 0; e < pnb::kNumEngineTypes; ++e) {
        const pnb::EngineDesc& d = pnb::engineDesc(e);
        if (which != "all" && which != d.id) continue;
        if (!d.presets) { std::printf("%s: no presets\n", d.id); continue; }
        const auto& list = d.presets();
        std::printf("== %s (%zu presets)\n", d.name, list.size());
        for (int k = 0; k < (int)list.size(); ++k) {
            if (only >= 0 && k != only) continue;
            const pnb::Preset& p = list[(size_t)k];
            pnb::Engine engine;
            pnbtools::loadImpulses(engine, pnbtools::defaultImpulseDir());
            engine.prepare(sr, block);
            const auto& L = engine.layout();
            auto setPlain = [&](const std::string& id, float v) {
                const int i = engine.paramIndex(id);
                if (i >= 0) engine.setParamNorm(i, L.toNorm(i, v));
            };
            for (int t = 2; t <= 6; ++t) setPlain("t" + std::to_string(t) + ".mix.level", -60.f);
            if (!engine.applyPreset(0, e, k)) { std::printf("  cannot apply %d\n", k); ++fails; continue; }
            setPlain("g.play", 0.f);
            engine.finishImpulseBuilds();

            const bool bass = std::strstr(p.category, "Bass") != nullptr;
            const std::vector<Ev> evs = bass ? bassPhrase() : keysPhrase();
            double end = 0;
            for (const auto& ev : evs) end = std::max(end, ev.t + ev.dur);
            const size_t total = (size_t)((end + tail) * sr);
            struct Pending { size_t at; bool on; float note, vel; };
            std::vector<Pending> q;
            for (const auto& ev : evs) {
                q.push_back({(size_t)(ev.t * sr), true, ev.note, ev.vel});
                q.push_back({(size_t)((ev.t + ev.dur) * sr), false, ev.note, 0.f});
            }
            std::stable_sort(q.begin(), q.end(), [](const Pending& a, const Pending& b) { return a.at < b.at; });
            std::vector<float> outL(total), outR(total), bl(block), br(block);
            size_t qi = 0;
            for (size_t pos = 0; pos < total; pos += block) {
                while (qi < q.size() && q[qi].at < pos + block) {
                    if (q[qi].on) engine.liveNoteOn(0, q[qi].note, q[qi].vel);
                    else engine.liveNoteOff(0, q[qi].note);
                    ++qi;
                }
                const int n = (int)std::min<size_t>(block, total - pos);
                engine.process(bl.data(), br.data(), n);
                std::memcpy(&outL[pos], bl.data(), sizeof(float) * (size_t)n);
                std::memcpy(&outR[pos], br.data(), sizeof(float) * (size_t)n);
            }
            char base[256];
            std::snprintf(base, sizeof base, "%s/%s_%02d_%s", outdir.c_str(), d.id, k + 1, slug(p.name).c_str());
            const std::string wav = std::string(base) + ".wav";
            double peak = 0, sum = 0;
            bool finite = true;
            for (size_t i = 0; i < total; ++i) {
                const double a = std::fabs(outL[i]), b = std::fabs(outR[i]);
                if (!std::isfinite(a) || !std::isfinite(b)) finite = false;
                peak = std::max(peak, std::max(a, b));
                sum += 0.5 * (a * a + b * b);
            }
            const double rms = std::sqrt(sum / (double)total);
            std::printf("  %2d %-24s %-10s peak %6.1f dBFS  rms %6.1f dBFS%s\n", k + 1, p.name, p.category,
                        20 * std::log10(peak + 1e-12), 20 * std::log10(rms + 1e-12), finite ? "" : "  NON-FINITE");
            if (!finite || peak > 1.0) ++fails;
            pnbtest::writeWav(wav, outL, outR, sr);
            if (mp3) {
                const std::string cmd = "ffmpeg -loglevel error -y -i '" + wav + "' -codec:a libmp3lame -b:a 192k '" +
                                        std::string(base) + ".mp3' && rm -f '" + wav + "'";
                if (std::system(cmd.c_str()) != 0) std::printf("  ffmpeg failed\n");
            }
        }
    }
    return fails ? 1 : 0;
}
