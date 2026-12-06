#pragma once

// The host's logger (docs/FO4_SEAM.md, area 1). Every host file logs through MgLog::info / warn / error, never
// the script extender's namespace directly, so the switch between games changes this one line. Not "Log":
// MagelightFonts.cpp has a member of that name.
#include <SKSE/SKSE.h>

namespace MgLog = SKSE::log;
