// Penombre — offline tools: reads assets/ir/*.flac (dr_flac) into an Engine.
#pragma once

#include <string>
#include <vector>

#include "Engine.h"

namespace pnbtools {

/// Decoded stereo file (L, R) at its own rate; false if the file is missing or unreadable.
bool readFlac(const std::string& path, std::vector<float>& L, std::vector<float>& R, double& sampleRate);

/// Loads every file of kImpulses found in `dir` with Engine::setImpulse. Returns the number loaded.
int loadImpulses(pnb::Engine& engine, const std::string& dir);

/// assets/ir of the source tree (compile definition PENOMBRE_IR_DIR), or "" when unknown.
std::string defaultImpulseDir();

}  // namespace pnbtools
