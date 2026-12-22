// Penombre — "Lames": the parts of an instrument that every note shares.
//
//  * body: the case / box / frame / shell, a few modes driven by the support forces of all the sounding objects
//    (clamp reactions of rods and tines, cords of the bars, shell force of the note fields);
//  * cavity: a Helmholtz resonator (kalimba box, handpan "Gu" port, tongue-drum tank) driven by the volume velocity of
//    the note fields / tongues and by the body (kalimba soundboard); tunable, the hand can cover the hole (MPE pressure);
//  * buzzers: light parts lying on the body (bottle caps of an mbira, loose parts of a toy piano) that lift off when the
//    body's acceleration exceeds gravity and fall back: a unilateral contact (the same energy-quadratised power law as
//    the strikers) whose impacts ring the parts' own modes. Buzz needs loud notes, and dies with them, as on the
//    real instrument;
//  * sympathetic objects: the other tines / fields / tongues of the instrument, tuned to the current harmony
//    (setHarmony), driven by the body;
//  * mechanism: key / hammer action thumps (toy piano, celesta), the governor of a music box.
#pragma once

#include "LamesModels.h"

namespace pnb {
namespace lames {

constexpr int kMaxSym = 12;
constexpr int kSymModes = 3;

struct SharedSettings {
    float weight = 1.f;      // blend weight of this instrument
    float body = 0.5f;       // Corps 0..1
    float resonator = 0.5f;  // Résonateur 0..1 (cavity level)
    float resoTune = 0.f;    // semitones
    float cover = 0.f;       // hand over the sound hole 0..1 (MPE pressure, kalimba)
    float buzz = 0.3f;       // Grésillement 0..1
    float mech = 0.3f;       // Mécanique 0..1
    float sympathy = 0.3f;   // Sympathie 0..1
    float decay = 0.5f, hfDamp = 0.5f;
    float width = 0.6f;
};

class SharedPart {
public:
    void prepare(float fs);
    void reset();
    void setModel(int m);
    int model() const { return model_; }
    void setHarmony(const int* chord, int nChord, const int* scale, int nScale);
    /// Tuned harmony (fractional MIDI pitches, any register) and the period of the tuning (12 = octave).
    void setHarmonyPitches(const float* chord, int nChord, const float* scale, int nScale, float period);
    void setSettings(const SharedSettings& s);
    /// Action thump (key bottoming / release) of the given strength, after `delay` seconds.
    void thump(float amp, float delay);
    /// A note started (the music-box mechanism runs while notes are played).
    void noteActivity() { activity_ = 1.f; }
    /// force: support forces of the objects (N); vol: their volume velocity (m^3/s). Adds into out.
    void process(const float* force, const float* vol, int n, float* outL, float* outR, Rng& rng);
    bool silent() const { return silent_; }
    // analysis (tests)
    int capContacts() const { return capHits_; }
    float bodyLevel() const { return bodyLevel_; }
    /// output peak, stored motion, mechanism activity, click envelope, pending thumps, buzzers asleep (last block)
    const float* silenceState() const { return dbg_; }

private:
    void buildBody();
    void buildCavity();
    void buildSympathetic();

    float fs_ = 48000.f, k_ = 1.f / 48000.f;
    int model_ = -1;
    SharedSettings set_;
    // body modes
    int nb_ = 0;
    float bq_[kMaxBody] = {}, bp_[kMaxBody] = {}, ba2_[kMaxBody] = {}, bA_[kMaxBody] = {}, bb_[kMaxBody] = {};
    float bL_[kMaxBody] = {}, bR_[kMaxBody] = {}, bRat_[kMaxBody] = {}, bVol_[kMaxBody] = {};
    float bodyDecayApplied_ = -1.f;
    float lpA_ = 1.f, lp1_ = 0.f, lp2_ = 0.f;  // low-pass of the force entering the body
    // cavity
    bool hasCavity_ = false;
    float hq_ = 0.f, hp_ = 0.f, ha2_ = 0.f, hA_ = 0.f, hb_ = 0.f, hGain_ = 0.f;
    float cavTuneApplied_ = -99.f, cavCoverApplied_ = -1.f;
    // buzzers
    int nCaps_ = 0;
    struct Cap {
        float z0 = 0.f, z1 = 0.f, psi = 0.f, etaPrev = 0.f, sign = 1.f;
        bool touching = true;
        float mq[kCapModes] = {}, mp[kCapModes] = {};
    } caps_[kMaxCaps];
    float capA2_[kCapModes] = {}, capAA_[kCapModes] = {}, capB_[kCapModes] = {}, capOut_[kCapModes] = {};
    float capK_ = 1e6f, capP_ = 1.5f, capLam_ = 0.4f, capMass_ = 0.003f, capW2_ = 3.5e6f;
    int capHits_ = 0;
    bool capsAsleep_ = false, capWake_ = false;
    // sympathetic objects
    int nSym_ = 0;
    float sRatio_[kSymModes] = {1.f, 2.f, 3.f}, sMassRel_[kSymModes] = {1.f, 1.f, 1.f};
    float sF_[kMaxSym] = {};
    float sq_[kMaxSym * kSymModes] = {}, sp_[kMaxSym * kSymModes] = {}, sa2_[kMaxSym * kSymModes] = {},
          sA_[kMaxSym * kSymModes] = {}, sb_[kMaxSym * kSymModes] = {}, sL_[kMaxSym * kSymModes] = {},
          sR_[kMaxSym * kSymModes] = {};
    float harmChord_[12] = {}, harmScale_[16] = {}, period_ = 12.f;
    int nChord_ = 0, nScale_ = 0;
    bool symDirty_ = true;
    float symDecayApplied_ = -1.f;
    // mechanism
    struct Thump { int wait = 0, len = 0, pos = 0; float amp = 0.f; };
    Thump th_[8];
    float clickLp_ = 0.f, clickA_ = 0.f, clickEnv_ = 0.f, clickDec_ = 0.f;
    float activity_ = 0.f, actDec_ = 0.f, whirPhase_ = 0.f, whirLp1_ = 0.f, whirLp2_ = 0.f, whirHp_ = 0.f;
    float whirA1_ = 0.f, whirA2_ = 0.f;
    // DC / level
    float bodyLevel_ = 0.f;
    bool silent_ = true;
    float dbg_[6] = {};
};

}  // namespace lames
}  // namespace pnb
