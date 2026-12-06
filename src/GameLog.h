#pragma once

// The host's logger (docs/FO4_SEAM.md, area 1), and the one place a shared host file gets the script extender's
// headers from (they must come before windows.h). Every host file logs through MgLog::info / warn / error, never
// the extender's namespace directly, so the switch between games changes this file only. Not "Log":
// MagelightFonts.cpp has a member of that name.
#include <SKSE/SKSE.h>

namespace MgLog = SKSE::log;
