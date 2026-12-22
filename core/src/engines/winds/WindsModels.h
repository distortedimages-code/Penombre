// Penombre — "Winds": the instruments (docs/winds/README.md). Physical data and the player's habits per model.
#pragma once

namespace pnb {
namespace winds {

enum Family {
    kJet = 0,    // air jet on an edge + air column (flutes, recorder, shakuhachi, pan pipes)
    kReed,       // single / double reed + air column (clarinets, oboes, bassoon)
    kVessel,     // air jet + Helmholtz resonator (ocarina)
    kFree,       // free reeds sharing a wind supply (harmonium, accordion)
    kPipes,      // flue pipes (jet + pipe) on a shared wind chest
};

enum Model {
    kFlute = 0, kAltoFlute, kBassFlute, kClarinet, kBassClarinet, kOboe, kEnglishHorn, kBassoon,
    kRecorder, kPanFlute, kShakuhachi, kBansuri, kOcarina, kHarmonium, kAccordion, kOrgan, kNumModels
};

struct ModelSpec {
    const char* name;
    int family;
    float lo, hi;          // home range (MIDI notes); outside, the instrument is extended, then folded by octaves
    float reg2, reg3;      // first notes of the 2nd and 3rd registers (> 127: none)
    int mult[3];           // mode of the air column that sounds in each register (bore fundamental = f / mult)
    // air column
    int cone;              // conical bore (spherical-wave junction at the reed)
    int stopped;           // stopped far end (pan pipes)
    float x0;              // cone truncation: distance from the reed to the virtual apex (m)
    float lv;              // lumped volume at the excitation end, as an equivalent length of bore (m)
    float radius;          // bore radius for the wall losses (m)
    float openRad;         // radius of the radiating opening (first open hole / bell / pipe end) (m)
    float cutoff;          // tone-hole lattice cutoff (Hz); 0 = none
    // reed (normalised: Guillemain et al. 2005; double reeds: Vergez et al. 2003)
    float reedF, reedQ, zeta, psi;
    float gLo, gHi;        // blowing pressure gamma = p_mouth / p_closing, softest .. loudest
    // jet (normalised: Verge, Fabre, Hirschberg)
    float xi;              // jet travel time / period at the nominal pressure
    float y0;              // jet offset from the edge (units of the jet half-width)
    float loopGain;        // small-signal loop gain at the note (voicing)
    float pLo, pHi;        // blowing pressure (relative to nominal), softest .. loudest
    float vesselQ;         // Helmholtz resonator Q (ocarina)
    // character
    float noise;           // breath / turbulence noise
    float chiff;           // attack transient noise
    float vibBreath;       // idiomatic breath vibrato depth (fraction of the pressure)
    float vibCents;        // idiomatic pitch vibrato (cents)
    float vibRate;         // Hz
    float speak;           // natural attack time of the instrument (s)
    float levelDb;         // output calibration
};

const ModelSpec& modelSpec(int m);

}  // namespace winds
}  // namespace pnb
