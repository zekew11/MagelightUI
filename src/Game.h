#pragma once

// The game seam (docs/FO4_SEAM.md; PortingPlan.md Phase 1.4, D4): every engine operation the host uses, behind
// plain functions. Engine-free: nothing here names RE::, REL::, SKSE:: or F4SE::, so the host files that include
// it compile against either game. One implementation per game (GameSkyrim.cpp today, GameFO4.cpp after the
// switch), which also holds every engine address the host uses, checked at load.

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

struct ID3D11Device;
struct ID3D11RenderTargetView;
struct IDXGISwapChain;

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

    // ── Renderer (area 4) ───────────────────────────────────────────────────
    // Engine-owned objects, borrowed: never Released. Null until the renderer exists (it does by kDataLoaded).

    /// The swapchain of the game's main window, whose Present the host hooks.
    IDXGISwapChain* SwapChain() noexcept;

    /// The device the game renders with, for a swapchain that will not hand one out (an ENB or a frame generator).
    ID3D11Device* RendererDevice() noexcept;

    /// The render target view of the engine's framebuffer (the frame the UI pass draws into), or null.
    ID3D11RenderTargetView* FramebufferRtv() noexcept;

    /// The DXGI adapter index the game created its device on, or UINT32_MAX when unknown.
    std::uint32_t AdapterIndex() noexcept;

    // ── Feedback (area 5; sounds are MagelightSound.cpp, a per-game file) ─────

    /// A notification in the HUD's message area. Game thread.
    void ShowHUDMessage(const char* text);

    // ── Game state and the menu stack (area 6) ──────────────────────────────

    /// The engine menus the host names. Their engine names come from MenuName.
    enum class Menu : std::uint8_t { kHUD, kMain, kLoading, kConsole, kCursor };
    const char* MenuName(Menu menu) noexcept;

    bool IsMenuOpen(Menu menu);
    bool IsMenuOpen(std::string_view name);

    /// Some open menu pauses the game; PauseCount is how many do (0 when the UI is not there yet).
    bool GameIsPaused();
    std::uint32_t PauseCount();

    /// How many text-entry requests are up (the console's, a game field's, a mod's): the game's own input is typing.
    std::uint32_t TextEntryCount();

    /// The player exists in a loaded cell with its 3D loaded: the world-ready fallback.
    bool PlayerInLoadedCell();

    /// The demo playground's page data. Game thread. False when there is no player yet.
    struct PlayerSummary
    {
        std::string name, location;
        int         level = 0, gold = 0, health = 0, healthMax = 0;
    };
    bool ReadPlayerSummary(PlayerSummary& out);

    /// A registered menu's depth and whether it takes menu-context input, read in place: call it only where the
    /// engine's menu map may be read (the menu events, the main thread outside the UI message processing).
    struct MenuInfo
    {
        int  depth = 0;
        bool usesMenuContext = false;
    };
    bool FindMenu(std::string_view name, MenuInfo& out);

    /// The open menus, bottom first, by registered name ("?" for one that has none), with their depths. Main thread.
    struct StackedMenu
    {
        std::string name;
        int         depth = 0;
    };
    std::vector<StackedMenu> MenuStack();

    /// Logs a menu's depth and flags the first time it is seen (once per process), for depth choices. Main thread
    /// or the menu events.
    void NoteMenuOnce(std::string_view name);

    /// Starts the menu open/close events (GameHost::OnMenuOpenClose). Main thread, once the UI exists.
    void InstallMenuEvents();
}

// What the engine tells the host: defined in the host (Magelight.cpp), called by the game's implementation.
namespace Magelight::GameHost
{
    /// A menu opened or closed. On the thread processing UI messages, not always the main thread.
    void OnMenuOpenClose(std::string_view name, bool opening);
}
