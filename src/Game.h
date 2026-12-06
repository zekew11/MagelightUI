#pragma once

// The game seam (docs/FO4_SEAM.md; PortingPlan.md Phase 1.4, D4): every engine operation the host uses, behind
// plain functions. Engine-free: nothing here names RE::, REL::, SKSE:: or F4SE::, so the host files that include
// it compile against either game. One implementation per game (GameSkyrim.cpp today, GameFO4.cpp after the
// switch), which also holds every engine address the host uses, checked at load.

#include <functional>

namespace Magelight::Game
{
    // ── Tasks (area 2) ──────────────────────────────────────────────────────

    /// The script extender's task interface is there (it is from plugin load on; false means a post would be lost).
    bool HasTaskQueue() noexcept;

    /// Queue fn to run on the game's main thread as a script-extender task. False when there is no task interface
    /// (fn is dropped). May throw what the extender's queue throws (an allocation): GameTask::Post catches it.
    bool AddTask(std::function<void()> fn);

    // ── Runtime facts (area 3) ──────────────────────────────────────────────

    /// The VR build of the game. Decided at load, never changes. Always false on Fallout 4 until Phase 11.
    bool IsVR() noexcept;
}
