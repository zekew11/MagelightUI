// Host-played UI sounds on Fallout 4 (MagelightSound.h; MagelightSound.cpp is Skyrim's, kept unbuilt for upstream
// merges). Phase 7 plays them through UIUtils::PlayMenuSound (AE 2249707), which takes a sound descriptor's EditorID,
// case-insensitively (docs/FO4_RESEARCH.md 0.8), with the built-in names mapped to Fallout 4's UIMenu* descriptors.
// Until then nothing plays.

#include "MagelightSound.h"

#include <atomic>
#include <chrono>
#include <mutex>
#include <unordered_map>

namespace Magelight::Sound
{
    void Play(std::string_view, std::uint64_t)
    {
        static std::atomic<bool> s_said{ false };
        if (!s_said.exchange(true)) MgLog::info("Magelight[sound]: UI sounds not played on Fallout 4 yet (Phase 7)");
    }

    bool HoverAllowed(std::uint64_t view)
    {
        static std::mutex s_mutex;
        static std::unordered_map<std::uint64_t, std::int64_t> s_hoverLast;   // view -> ms of the last hover play
        const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        std::lock_guard<std::mutex> lk(s_mutex);
        auto& last = s_hoverLast[view];
        if (now - last < 60) return false;
        last = now;
        return true;
    }
}
