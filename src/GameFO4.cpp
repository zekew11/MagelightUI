// The game seam over CommonLibF4 (src/Game.h, docs/FO4_SEAM.md): Fallout 4 AE 1.11.x (PortingPlan.md D1).
//
// Phase 1 (an inert plugin): only what is safe without the later phases' research is real here, the task queue and
// the runtime facts. Everything else answers "not available" and says once in the log which phase brings it. In
// particular SwapChain() is null, so InstallHook installs no Present hook and nothing renders (Phase 2).
//
// Rules for what comes (PortingPlan.md section 2.2): every engine address the host uses is listed in kIds below with
// its AE id, its NG id where known and where it came from (the address library, our disassembly, an MIT source:
// never a GPL fork), resolved through REL::IDDB::try_id2offset and checked at load, never through a CommonLibF4
// inline function whose id is NG- or OG-only. A missing id or a failed check turns that feature off with a log line.
// Never include RE/Fallout.h (see cmake/PCH.h).

#include "Game.h"

#include <atomic>
#include <climits>
#include <utility>

namespace Magelight::Game
{
    namespace
    {
        // Each area that is not here yet logs once, the first time the host asks for it.
        enum class Later : std::uint8_t { kRenderer, kFeedback, kMenus, kEngineEnd, kControls, kCursor, kInput, kCount };

        void NotYet(Later area) noexcept
        {
            static std::atomic<bool> s_said[static_cast<int>(Later::kCount)]{};
            if (s_said[static_cast<int>(area)].exchange(true)) return;
            static constexpr const char* kWhat[] = {
                "the renderer (swapchain, device, framebuffer): Phase 2, so no Present hook and no views",
                "HUD messages: Phase 7",
                "the engine menus and the menu stack: Phase 3",
                "the engine's end-of-frame hook: Phase 8",
                "the game controls and the text-entry count: Phase 3 / 4",
                "the game's cursor: Phase 3",
                "input (the sinks, the keyboard mute, the pad): Phase 4 / 5",
            };
            try {
                MgLog::info("Magelight: Fallout 4 seam: {} - not yet", kWhat[static_cast<int>(area)]);
            } catch (...) {}
        }
    }

    // ── Tasks ───────────────────────────────────────────────────────────────

    bool HasTaskQueue() noexcept { return F4SE::GetTaskInterface() != nullptr; }

    bool AddTask(std::function<void()> fn)
    {
        const auto* ti = F4SE::GetTaskInterface();
        if (!ti) return false;
        ti->AddTask(std::move(fn));
        return true;
    }

    // ── Runtime facts ───────────────────────────────────────────────────────

    bool IsVR() noexcept { return false; }   // Fallout 4 VR is Phase 11 (D3)

    const wchar_t* ExtenderFolder() noexcept { return L"F4SE"; }

    // ── Renderer (Phase 2: RendererData 2704429, device +0x48, window 0 at +0x58 with its swapchain at +0x18) ──

    IDXGISwapChain* SwapChain() noexcept
    {
        NotYet(Later::kRenderer);
        return nullptr;
    }

    ID3D11Device* RendererDevice() noexcept
    {
        NotYet(Later::kRenderer);
        return nullptr;
    }

    ID3D11RenderTargetView* FramebufferRtv() noexcept
    {
        NotYet(Later::kRenderer);
        return nullptr;
    }

    std::uint32_t AdapterIndex() noexcept { return UINT32_MAX; }

    // ── Feedback (Phase 7: ShowHUDMessage AE 2222440, docs/FO4_RESEARCH.md 0.8) ─────────────────────────────

    void ShowHUDMessage(const char*) { NotYet(Later::kFeedback); }

    // ── Game state and the menu stack (Phase 3: UI 4796314, its menu stack at +0x190, pause count +0x1E0;
    //    ControlMap 4799307, text-entry count +0x140) ────────────────────────────────────────────────────

    const char* MenuName(Menu menu) noexcept
    {
        switch (menu) {
        case Menu::kHUD:     return "HUDMenu";
        case Menu::kMain:    return "MainMenu";
        case Menu::kLoading: return "LoadingMenu";
        case Menu::kConsole: return "Console";
        case Menu::kCursor:  return "CursorMenu";
        }
        return "";
    }

    bool IsMenuOpen(Menu menu) { return IsMenuOpen(MenuName(menu)); }

    bool IsMenuOpen(std::string_view)
    {
        NotYet(Later::kMenus);
        return false;
    }

    bool GameIsPaused() { return false; }
    std::uint32_t PauseCount() { return 0; }
    std::uint32_t TextEntryCount() { return 0; }
    bool PlayerInLoadedCell() { return false; }
    bool ReadPlayerSummary(PlayerSummary&) { return false; }
    bool FindMenu(std::string_view, MenuInfo&) { return false; }
    std::vector<StackedMenu> MenuStack() { return {}; }
    void NoteMenuOnce(std::string_view) {}
    void InstallMenuEvents() { NotYet(Later::kMenus); }

    // ── Magelight's own engine menus (Phase 3: the game's IMenu with copied vtables, an AS3 movie; 0.4) ──────

    bool RegisterMenu(OwnMenu)
    {
        NotYet(Later::kMenus);
        return false;
    }

    bool QueueMenu(std::string_view, bool)
    {
        NotYet(Later::kMenus);
        return false;
    }

    bool FocusMenuPauses() { return false; }
    bool FocusMenuFrozen() { return false; }
    bool SetFocusMenuFrozen(bool) { return false; }
    bool SetFocusMenuPause(bool) { return false; }

    // ── The engine's end of frame (Phase 8) ──────────────────────────────────

    bool InstallEngineEndHook()
    {
        NotYet(Later::kEngineEnd);
        return false;
    }

    // ── Controls and text entry (Phase 3: one input-enable layer, 0.5; the text-entry count, 0.8) ────────────

    void SuspendControls(bool, bool) { NotYet(Later::kControls); }
    bool ControlsWorkPending() { return false; }
    void WatchControls() {}
    void ForgetControlCopies() {}
    void SetTextEntry(bool) { NotYet(Later::kControls); }
    std::string InputContextStackText() { return "none"; }

    // ── The game's cursor (Phase 3: CursorMenu 245579 slots 3 and 4, menuCanBeVisible; 0.4) ─────────────────

    bool InstallCursorHide()
    {
        NotYet(Later::kCursor);
        return false;
    }
    bool InstallCursorDrawSkip() { return false; }
    bool InstallCursorPin() { return false; }
    bool CursorHiddenInAdvance() { return false; }
    void MarkCursorMovieStale() {}
    void HideVanillaCursor(bool) {}
    const void* HiddenCursorMovie() { return nullptr; }

    std::string DescribeCursorSprite(bool* shows, const void** movie)
    {
        if (shows) *shows = false;
        if (movie) *movie = nullptr;
        return "not read (Phase 3)";
    }

    // ── Input (Phase 4 / 5: the device manager's sinks, BSPCKeyboardDevice::Poll 553595 slot 1; 0.3, 0.3b) ────

    bool CursorPosition(float&, float&) { return false; }
    void SetCursorPosition(float, float) {}
    int CursorShowCount() { return INT_MIN; }
    bool MouseIsBackground() { return false; }
    PadState ReadGamepad() { return {}; }

    bool InstallInput()
    {
        NotYet(Later::kInput);
        return false;
    }

    bool InstallKeyboardMute() { return false; }
}
