#pragma once

// Precompiled for the host target (CMakeLists.txt): CommonLibF4's F4SE and REL layers, which must come before
// windows.h. Never RE/Fallout.h: four of its headers hold namespace-scope REL::Relocations that resolve when the DLL
// loads, with ids the AE address library lacks, and the plugin then fails to load (docs/FO4_RESEARCH.md 0.7,
// spikes/fo4/tools/loadtime_relocs.py). The seam (GameFO4.cpp) includes the RE headers it needs one by one.
#include <F4SE/F4SE.h>
#include <REL/REL.h>

#include "GameLog.h"   // MgLog (src/)
