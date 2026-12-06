// The game seam over CommonLibSSE-NG (src/Game.h, docs/FO4_SEAM.md). A scaffold: the host moves behind the seam
// one area at a time with this file compiled and run in Skyrim, then GameFO4.cpp replaces it (D4: no binary for
// both games) and this file is deleted.

#include "Game.h"

#include <utility>

namespace Magelight::Game
{
    bool HasTaskQueue() noexcept { return SKSE::GetTaskInterface() != nullptr; }

    bool AddTask(std::function<void()> fn)
    {
        auto* ti = SKSE::GetTaskInterface();
        if (!ti) return false;
        ti->AddTask(std::move(fn));
        return true;
    }

    bool IsVR() noexcept { return REL::Module::IsVR(); }
}
