// Host-played UI sounds on Fallout 4 (MagelightSound.h; MagelightSound.cpp is Skyrim's, kept unbuilt for upstream
// merges). Fallout 4 plays a sound descriptor by its EditorID (Game::PlayMenuSound, UIUtils::PlayMenuSound, which
// looks the name up case-insensitively; docs/FO4_RESEARCH.md 0.8), so the names a page or script may use are:
//   - the built-ins, mapped to Fallout 4's own menu sounds (Skyrim's blade open / close have no counterpart: the
//     Pip-Boy's select on / off stand in);
//   - any vanilla UI* or ITM* descriptor by EditorID (MagelightSoundTableFO4.inc, generated from Fallout4.esm).
// "Plugin.esp|0xFormID" (Skyrim's way to name a mod's own SNDR) is not played here: the engine call takes an
// EditorID, and playing by form is not built. It warns once, as an unknown name does.

#include "MagelightSound.h"

#include "Game.h"

#include <cctype>
#include <chrono>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace Magelight::Sound
{
    namespace
    {
        struct Builtin { const char* name; const char* editorId; };
        constexpr Builtin kBuiltins[] = {
            { "ok",       "UIMenuOK" },
            { "click",    "UIMenuOK" },
            { "cancel",   "UIMenuCancel" },
            { "prevnext", "UIMenuPrevNext" },
            { "focus",    "UIMenuFocus" },
            { "hover",    "UIMenuFocus" },
            { "open",     "UISelectOn" },
            { "close",    "UISelectOff" },
            { "inactive", "UIMenuInactive" },   // in Fallout4.esm, but heard silent in 0.8
        };
        constexpr const char* kBuiltinList = "ok click cancel prevnext focus hover open close inactive";

        // Every vanilla UI* and ITM* EditorID, lowercased.
        constexpr const char* kVanilla[] = {
#include "MagelightSoundTableFO4.inc"
        };

        std::mutex s_mutex;
        std::unordered_map<std::string, std::string> s_cache;          // lowercased name -> EditorID ("" = unknown, warned)
        std::unordered_map<std::uint64_t, std::int64_t> s_hoverLast;   // view -> ms of the last hover play

        std::string Lower(std::string_view s)
        {
            std::string out(s);
            for (auto& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return out;
        }

        // The EditorID to play for a lowercased name, or "".
        std::string Resolve(const std::string& key)
        {
            for (const auto& b : kBuiltins)
                if (key == b.name) return b.editorId;
            static const std::unordered_set<std::string_view> s_vanilla(std::begin(kVanilla), std::end(kVanilla));
            return s_vanilla.contains(key) ? key : std::string();
        }
    }

    void Play(std::string_view nameIn, std::uint64_t view)
    {
        std::string raw(nameIn);
        while (!raw.empty() && std::isspace(static_cast<unsigned char>(raw.back()))) raw.pop_back();
        std::size_t lead = 0;
        while (lead < raw.size() && std::isspace(static_cast<unsigned char>(raw[lead]))) ++lead;
        raw.erase(0, lead);
        if (raw.empty() || raw.size() > 128) return;

        const std::string key = Lower(raw);
        if (key == "none" || key == "silent") return;   // explicit opt-out (data-ml-sound="none"), never warns
        std::string editorId;
        bool known = false;
        {
            std::lock_guard<std::mutex> lk(s_mutex);
            if (auto it = s_cache.find(key); it != s_cache.end()) { editorId = it->second; known = true; }
        }
        if (!known) {
            editorId = Resolve(key);
            {
                std::lock_guard<std::mutex> lk(s_mutex);
                s_cache[key] = editorId;
            }
            if (editorId.empty()) {
                if (raw.find('|') != std::string::npos)
                    MgLog::warn("Magelight[sound]: '{}' (view {}) - a Plugin.esp|0xFormID sound is not played on Fallout 4; "
                                "use a built-in ({}) or a vanilla UI*/ITM* EditorID. Silent from here on.",
                                raw, view, kBuiltinList);
                else
                    MgLog::warn("Magelight[sound]: unknown sound '{}' (view {}) - built-ins: {}; or any vanilla UI*/ITM* "
                                "sound descriptor by EditorID. Silent from here on.", raw, view, kBuiltinList);
            } else {
                MgLog::info("Magelight[sound]: '{}' -> {}", raw, editorId);
            }
        }
        if (!editorId.empty()) Game::PlayMenuSound(editorId.c_str());
    }

    bool HoverAllowed(std::uint64_t view)
    {
        const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        std::lock_guard<std::mutex> lk(s_mutex);
        auto& last = s_hoverLast[view];
        if (now - last < 60) return false;
        last = now;
        return true;
    }
}
