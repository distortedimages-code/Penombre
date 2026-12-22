// Penombre — "Strings": bowed and plucked strings as physical models, from a soloist to a section of 16 players
// (docs/MOTEURS_V2.md, docs/strings/README.md).
//
// Each note of each player is a digital waveguide string (strings/Waveguide.h): bowed (friction junction with thermal
// rosin, torsional waves) or plucked (two polarisations, finger / nail / plectrum release). Every player owns an
// instrument body (strings/Body.h: published low modes + statistical high band with directivity) and sits somewhere in
// the stereo field; the bodies of a section are lighter. One bank of sympathetic strings (the instrument's open
// strings, the harp's scale, optional strings tuned to the harmony) rings with the bridge forces.
//
// The engine is the players: for every note it chooses the string, moves the bow (attack, sustain, automatic bow
// changes when the bow runs out, down-bow / up-bow alternation, release), the left hand (intonation that settles
// towards the player's pitch, vibrato that starts after the attack with its own irregular rate, legato slides),
// and listens (the slip period of the bowed string corrects the intonation slowly, as a player's ear does).
// The Organic layer (organic/Organic.h) makes every note and every player different: per note (NoteVariation), per
// player (individual traits drawn from the instrument seed), slow drifts (Drift).
#pragma once

#include <vector>

#include "../../organic/Organic.h"
#include "../../presets/Preset.h"
#include "../Instrument.h"
#include "Body.h"
#include "Models.h"
#include "Waveguide.h"

namespace pnb {

namespace strings {
constexpr int kMaxPlayers = 16;
constexpr int kMaxVoices = 16;
constexpr int kMaxSlots = 64;
constexpr int kSub = 32;
constexpr int kMaxSym = 12;
}  // namespace strings

class Strings : public Instrument {
public:
    static constexpr const char* kId = "strings";
    static constexpr const char* kName = "Strings";

    enum Param {
        kModel = 0, kPlayers, kArticulation,
        // Bow
        kPressure, kBowSpeed, kPosition, kRosin, kAttack, kRelease, kStroke, kTremRate, kLegato, kPortamento,
        // String
        kBright, kPluck, kHardness, kSympathy, kHalo, kRing,
        // Body
        kBody, kBodySize, kDistance, kWidth,
        // Vibrato
        kVibDepth, kVibRate, kVibOnset, kVibIrreg,
        // Section
        kSpread, kLoose, kSeating,
        // Organic
        kLife, kWear,
        // Output
        kLevel,
        kNumParams
    };

    static void addParams(ParamBuilder& b);
    static const std::vector<Preset>& presets();

    Strings();
    void prepare(double sampleRate, int maxBlock) override;
    void reset() override;
    void setParams(const float* p) override;
    void noteOn(float note, float velocity) override;
    void noteOff(float note) override;
    void allNotesOff(bool hard) override;
    void process(float* outL, float* outR, int numSamples) override;
    /// Eco and High run at the host rate (fractional delays keep the high notes in tune); Ultra at twice the rate.
    int oversampling(int quality) const override {
        quality_ = quality;
        return quality >= 2 ? 2 : 1;
    }
    bool isSilent() const override;
    void setInstanceSeed(uint32_t seed) override;
    void setHarmonyPitches(const float* chord, int numChord, const float* scale, int numScale, float period) override;
    void noteExpression(float note, float pressure, float timbre, float bend) override;
    void setLiveGesture(const LiveGesture& g) override;

    // ---- analysis (tests)
    int activeVoices() const;
    int activeSlots() const;
    /// Bow-force number phi = F (mu_s - mu_d) beta / (2 Z v) of a slot (1 = Schelleng's maximum force).
    float slotPhi(int slot) const;
    const strings::BowedWG& slotBow(int slot) const { return slots_[slot].bw; }
    bool slotOn(int slot) const { return slots_[slot].on; }
    bool slotPlucked(int slot) const { return slots_[slot].plucked; }
    float slotTargetHz(int slot) const { return slots_[slot].targetHz; }
    float slotEar(int slot) const { return slots_[slot].ear; }
    int slotStage(int slot) const { return slots_[slot].stage; }
    float slotBeta(int slot) const { return slots_[slot].bw.beta(); }
    const strings::Body& playerBody(int p) const { return players_[p].body; }
    /// Overrides the force law for tests: phi multiplier (1 = the player's own choice).
    void testForceScale(float k) { testPhi_ = k; }

private:
    struct Slot {
        strings::BowedWG bw;
        strings::PluckedSDL pl;
        bool on = false, plucked = false;
        int voice = -1, player = 0;
        // string
        int model = 0, str = 0, harm = 1;
        bool open = false;
        float openMidi = 60.f, Z = 0.3f, lenRel = 1.f, t60 = 1.f, t60Hi = 0.1f;
        float pitch = 60.f;  // note (fractional MIDI) the left hand aims at
        float glideFrom = 60.f, glideT = 1.f, glideDur = 0.f;
        float targetHz = 440.f, period = 100.f;
        // organic, fixed for the note
        float tune = 0.f, e0 = 0.f, eTau = 0.15f, wait = 0.f;
        float speedMul = 1.f, pressMul = 1.f, posMul = 1.f, attackMul = 1.f, relMul = 1.f;
        float vibDepth = 0.f, vibRate = 5.5f, vibOnset = 0.3f, vibFade = 0.35f;
        float noiseMul = 1.f, velMul = 1.f;
        Drift dPitch, dPress, dVib, dTrem;
        int driftK = 0, driftN = 0;
        // state
        int stage = 0;  // 0 waiting (micro-timing), 1 bowing / held, 2 bow leaving, 3 ringing
        float t = 0.f, tStage = 0.f, tHand = 0.f, tAtt = 0.f, tSpoke = 0.f;
        bool spoke = false;
        float lostT = 0.f, Fhold = 0.f;
        int dir = 1;
        float bowX = 0.1f, changeAt = 0.92f, changeT = -1.f, changeDur = 0.08f;
        float relSv = 1.f;
        float strokeT = 0.1f;   // spiccato stroke length (s)
        float tremPh = 0.f;
        float vibPh = 0.f;
        float ear = 0.f;
        float lastPhi = 0.f;
        bool damped = false;
        float fingerNoise = 0.f;
        // col legno click (three bow-stick modes)
        float clk[3][2] = {}, clkC[3][2] = {}, clkG[3] = {};
        int clkN = 0;
        float extAmp = 0.f, extT = 0.f, extW = 1.f;
        // output
        float gain = 1.f, fade = 1.f, fadeStep = 0.f, level = 0.f, quiet = 0.f;
    };

    struct Voice {
        bool active = false, gate = false;
        float note = 60.f, onNote = 60.f, vel = 0.8f;
        int model = 0, art = 0, nP = 1;
        int slot[strings::kMaxPlayers] = {};
        NoteVariation nv;
        float t = 0.f, tOff = 0.f;
        uint32_t order = 0;
        bool expr = false;
        float xP = 0.f, xT = 0.5f, xB = 0.f, sP = 0.f, sT = 0.5f, sB = 0.f;
        bool stealing = false, pending = false;
        float pendNote = 60.f, pendVel = 0.f;
    };

    struct Player {
        // traits (individuality: fixed for the instance)
        float vibRate = 1.f, vibDepth = 1.f, vibOnset = 1.f, speed = 1.f, press = 1.f, pos = 1.f, attack = 1.f;
        float timing = 0.f, pan = 0.f, row = 0.f, gain = 1.f, changeAt = 0.92f, tune = 0.f;
        // bow arm state, kept between notes (down-bow / up-bow alternation)
        int dir = -1;
        float bowX = 0.1f;
        // instrument body and output
        strings::Body body;
        std::vector<float> in, bl, br;
        float lpL = 0.f, lpR = 0.f, lpA = 1.f, gl = 1.f, gr = 1.f, side = 1.f;
        std::vector<float> del;  // spaced-pair delays (left, right)
        int dmask = 0, dw = 0, dL = 0, dR = 0;
        bool active = false;
        float quiet = 0.f;
        uint32_t designKey = 0;
    };

    struct Sym {
        strings::Line line;
        strings::Loss loss;
        float y = 0.f, d = 10.f, gain = 0.f, hz = 0.f, level = 0.f;
        bool on = false;
        int quiet = 0;        // samples spent below kSymSleep
        bool asleep = true;   // still, its line cleared: not computed until something drives it
    };

    // ---- helpers
    void startVoice(int vi, float note, float vel);
    void startSlot(Voice& v, int si, int p, bool legato);
    void releaseVoice(Voice& v);
    void legatoTo(Voice& v, float note, float vel);
    void retrigger(Voice& v, float vel);
    int findVoice(float note) const;
    int freeVoice() const;
    int freeSlots() const;
    int maxVoices() const;
    void designString(Slot& s, const Voice& v, bool initial);
    void controlBowed(Slot& s, Voice& v, float dt, float& vb, float& F, float& nz);
    void controlPlucked(Slot& s, Voice& v, float dt);
    void leftHand(Slot& s, Voice& v, float dt);
    void renderSlot(int si, int n);
    void updatePlayers();
    void retuneSym();
    void processSym(const float* in, float* out, int n);
    float bowDistance(const strings::ModelData& md, float pos) const;
    float dynamics(const Voice& v, const Slot& s) const;

    double fs_ = 48000.0;
    float fsf_ = 48000.f;
    int maxBlock_ = 0;
    mutable int quality_ = 1;
    int lineSize_ = 0;
    std::vector<float> mem_;
    std::vector<float> symMem_;
    std::vector<float> symIn_, symOut_, mixL_, mixR_, ext_;
    bool prepared_ = false;

    float p_[kNumParams] = {};
    int model_ = 2, players_n_ = 1, art_ = 0;
    Organic organic_;
    uint32_t seed_ = 0x5747u;

    Slot slots_[strings::kMaxSlots];
    Voice voices_[strings::kMaxVoices];
    Player players_[strings::kMaxPlayers];
    uint32_t order_ = 0;
    Sym sym_[strings::kMaxSym];
    int nSym_ = 0, nSymOpen_ = 0;
    bool symDirty_ = true, symActive_ = false;
    float harmChord_[12] = {}, harmScale_[16] = {}, harmPeriod_ = 12.f;
    int nChord_ = 0, nScale_ = 0;
    float learned_[strings::kNumModels][128] = {};

    LiveGesture gest_;
    float gw_ = 0.f, gSpeed_ = 0.f, gPos_ = 0.5f, gPress_ = 0.5f;
    bool gArmed_ = false;
    int gDir_ = 1;

    float limG_ = 1.f, limRel_ = 0.9999f;
    float levelGain_ = 1.f, levelS_ = 1.f, levelA_ = 0.001f;
    DcBlocker dcL_, dcR_;
    float testPhi_ = 1.f;
};

}  // namespace pnb
