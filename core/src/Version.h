// Penombre — the version of the instrument: the only place it is written. CMake reads it (project version,
// plugin bundles), the interface shows it (layout JSON "version"), the updater compares it with the latest
// GitHub release (plugin/src/Updater.cpp), and the release workflow checks that the git tag matches it.
#pragma once

#define PENOMBRE_VERSION_STRING "0.2.0"

namespace pnb {
inline constexpr const char* kVersion = PENOMBRE_VERSION_STRING;
}
