#pragma once

// The game seam (docs/FO4_SEAM.md; PortingPlan.md Phase 1.4, D4): every engine operation the host uses, behind
// plain functions. Engine-free: nothing here names RE::, REL::, SKSE:: or F4SE::, so the host files that include
// it compile against either game. One implementation per game: GameFO4.cpp on this branch (every engine address as
// a per-runtime id, code checked at first use), GameSkyrim.cpp kept unbuilt for upstream merges.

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

    /// AddTask for the startup messages that install the Present hook: a task the extender runs off the main thread
    /// runs there (logged) instead of being held, since nothing runs a held task before that hook exists.
    bool AddStartupTask(std::function<void()> fn);

    /// Runs, in order, the tasks the extender handed to a thread other than the main thread (Fallout 4: F4SE drains
    /// its queue on another thread, in play and in a quick load), which AddTask held for the main thread. The host calls
    /// it at the start of each main-thread frame (at each main-thread Present once the overlay is dead), and AddTask's
    /// own main-thread run calls it first, so tasks keep their order. Skyrim: nothing to run.
    void RunHeldTasks();

    // ── Runtime facts (area 3) ──────────────────────────────────────────────

    /// The VR build of the game. Decided at load, never changes. Always false on Fallout 4 until Phase 11.
    bool IsVR() noexcept;

    /// The script extender's folder under Data ("SKSE", "F4SE"): the runtime lives in Data/<it>/Plugins/Magelight.
    const wchar_t* ExtenderFolder() noexcept;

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

    /// Fallout 4 only (MagelightSoundFO4.cpp): plays a sound descriptor as a menu sound, by its EditorID, which the
    /// engine looks up case-insensitively; an unknown name plays nothing. False when the call is not available.
    /// Game thread. Skyrim's MagelightSound.cpp plays by FormID and never calls it.
    bool PlayMenuSound(const char* editorId);

    /// Fallout 4 only (MagelightPapyrusFO4.cpp): true when `vm`, the pointer F4SE passes to the natives' register
    /// callback, is the game's Papyrus VM with DispatchMethodCall (handle form) in vtable slot 0x2E, the call the host
    /// sends events to scripts through (docs/FO4_RESEARCH.md D7). Any thread; logs what it found.
    bool CheckPapyrusVm(const void* vm) noexcept;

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

    /// The thread the engine runs its main loop on, as the engine records it; 0 when unknown (Fallout 4: no checked
    /// field yet, so the plugin's load thread stands; ResolveMainThread only logs the window's).
    std::uint32_t EngineMainThreadId();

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

    /// An engine menu that takes the player's input is open, other than Magelight's own, the cursor's and the Main
    /// Menu: hotkeys do not open a page over it (invariant 15). Skyrim: false, since its menus pause and the pause
    /// count gates them; Fallout 4's Pip-Boy and terminals do not pause. Any thread.
    bool InputMenuOpen();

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

    // ── Magelight's own engine menus (area 7) ────────────────────────────────
    // The focus menu: open while UI mode is on (kUsesCursor, menu context, the optional pause and world freeze; it
    // swallows the menu-mode user events and hands Cancel to the host). The overlay ("carrier"): open while an
    // interactive view is visible, for its PostDisplay (the UI-pass composite); it takes no input. Both load the
    // blank movie magelightfocus.swf. What they report goes to GameHost::OnFocusMenu* / OnOverlay*.

    inline constexpr const char* kFocusMenuName = "MagelightFocus";
    inline constexpr const char* kOverlayMenuName = "MagelightOverlay";
    /// The focus menu's depth on the game's own scale (Skyrim 10, Fallout 4 18), as MenuInfo::depth reads it.
    int FocusMenuDepth() noexcept;

    enum class OwnMenu : std::uint8_t { kFocus, kOverlay };

    /// Registers the menu with the engine's UI. False when the UI is not there. Main thread.
    bool RegisterMenu(OwnMenu menu);

    /// Queues a show or hide for a menu by name (ours or the engine's) on the engine's UI message queue.
    /// False when there is no queue.
    bool QueueMenu(std::string_view name, bool show);

    /// The open focus menu's pause and world-freeze flags (false when it is not open). Game thread.
    bool FocusMenuPauses();
    bool FocusMenuFrozen();

    /// Sets the open focus menu's world-freeze flag. False when the menu is not open. Game thread.
    bool SetFocusMenuFrozen(bool frozen);

    /// Sets the open focus menu's pause flag in place and moves the engine's pause count by hand to match (the
    /// close then balances against the flag it sees). False when the menu is not open. Game thread.
    bool SetFocusMenuPause(bool pause);

    // ── The engine's end of frame (area 8) ───────────────────────────────────

    /// Hooks the engine's end-of-frame call: GameHost::OnEngineFrameEnd runs right after it, on the thread that
    /// ran it. False (nothing changed) when the call site's bytes are not the expected call, so a game version that
    /// moved it keeps the other composite paths. Installed at most once. Flat only.
    bool InstallEngineEndHook();

    // ── Controls and text entry (area 10) ───────────────────────────────────
    // What UI mode turns off of the game's own controls while a page holds the input, and gives back. Game thread.

    /// Suspends (true) or gives back (false) the game controls UI mode holds: movement, looking, activate, the
    /// menus, the camera; fighting too when withFighting (no focus menu, whose menu context keeps attack and block
    /// from the game otherwise; Fallout 4 always takes it). The suspend takes only the controls that are on, and the give-back turns on only
    /// what it took, so a control another mod turned off stays off. It never bakes into a save.
    void SuspendControls(bool suspend, bool withFighting);

    /// The controls need watching a few times a second (a hold is on, or a copy of the controls the game writes back
    /// later still has some off because of one): the host then posts WatchControls.
    bool ControlsWorkPending();
    void WatchControls();

    /// At a load boundary: the load sets the controls, and a copy from before it is no longer written back.
    void ForgetControlCopies();

    /// Raises (true) or lowers (false) one share of the game's text-entry count. Balanced by the caller.
    void SetTextEntry(bool on);

    /// The engine's input-context stack, bottom to top, for the gamepad trace. Read without a lock.
    std::string InputContextStackText();

    // ── The game's cursor (area 9) ──────────────────────────────────────────
    // While a page holds the mouse, Magelight draws its own cursor; the game's sprite must not draw over the pages,
    // and the game's cursor menu must stay open (it moves the engine's cursor position). Each hook is installed at
    // most once, from the hook install (kDataLoaded); the host's answers come from GameHost::Cursor*.

    /// Hides the cursor menu's movie in its own update while GameHost::CursorHeldByPage, and shows it again after
    /// (VR too). True once installed.
    bool InstallCursorHide();

    /// Skips the cursor menu's draw while GameHost::SkipCursorDraw says so. Flat only. True once installed.
    bool InstallCursorDrawSkip();

    /// Refuses the engine's hide of the cursor menu while GameHost::KeepCursorMenuOpen says so (another menu opening
    /// over a page makes the engine close and rebuild it). True once installed.
    bool InstallCursorPin();

    /// InstallCursorHide is in force: the movie is hidden in the cursor menu's own update.
    bool CursorHiddenInAdvance();

    /// The cursor menu reopened: the movie the update hook sees may be a new one at the old address.
    void MarkCursorMovieStale();

    /// The fallback for InstallCursorHide (nothing once it is in force): hides (or shows) the cursor sprite from a
    /// game task. Flat only.
    void HideVanillaCursor(bool hide);

    /// The cursor movie last hidden while a page held the mouse, compared, never read.
    const void* HiddenCursorMovie();

    /// The game's cursor sprite as the log describes it: shows, the sprite draws; movie, the movie read. Game thread.
    std::string DescribeCursorSprite(bool* shows = nullptr, const void** movie = nullptr);

    // ── Input (area 11) ─────────────────────────────────────────────────────

    /// The engine's menu cursor (what a page's pointer follows, invariant 6), in back-buffer pixels. False when the
    /// cursor object does not exist yet.
    bool CursorPosition(float& x, float& y);

    /// Back-buffer pixels per raw mouse count for the host's own cursor before it has learned one from the engine's
    /// (Skyrim 1; Fallout 4, whose MenuCursor does not follow the mouse under a page, the speed players chose).
    float DefaultCursorDeltaScale();
    /// The engine's menu cursor follows the mouse while a page holds it (Skyrim). False on Fallout 4: its menu is hidden
    /// there, so the cursor only jumps (placed anew as a menu opens), and the host's scale is never learned there.
    bool CursorFollowsMouseUnderPage();
    void SetCursorPosition(float x, float y);

    /// The engine's cursor show count (INT_MIN when unknown) and whether the mouse is read non-exclusively. Logs only.
    int  CursorShowCount();
    bool MouseIsBackground();

    /// The pad as the engine last read it: connected and enabled, and its XInput state.
    struct PadState
    {
        bool          connected = false;
        std::uint16_t buttons = 0;
        std::uint8_t  leftTrigger = 0, rightTrigger = 0;
        std::int16_t  lx = 0, ly = 0, rx = 0, ry = 0;
    };
    PadState ReadGamepad();

    /// The gamepad layer can run on this game (false once its hook failed on Fallout 4: QueryCapability("gamepad") is 0).
    bool HasGamepadLayer() noexcept;

    /// One engine input event, engine-free. Buttons carry the engine's edge flags: down (pressed this event),
    /// up (released this event), pressed (held now).
    enum class MouseButton : std::uint32_t { kLeft, kRight, kMiddle, kBack, kForward, kWheelUp, kWheelDown, kOther };
    struct InputEvent
    {
        enum class Kind : std::uint8_t { kKey, kMouseButton, kMouseMove, kPadButton, kPadStick, kVrButton, kVrStick, kOther };
        Kind          kind = Kind::kOther;
        int           device = 0;     // the engine's device number (VR: which controller)
        std::uint32_t code = 0;       // key: DirectInput scancode; mouse: MouseButton; pad: the extenders' pad keycode
                                      // (266 D-pad up .. 281); VR: the engine's controller button id
        float         value = 0.0f;   // a button's level
        float         held = 0.0f;    // seconds a button has been held
        bool          down = false, up = false, pressed = false;
        int           dx = 0, dy = 0;               // mouse move
        float         x = 0.0f, y = 0.0f;           // stick
        bool          leftStick = false;            // pad stick
        bool          vrMenuButton = false;         // VR: B/Y (the application menu button)
        bool          vrTrigger = false;            // VR: the trigger
        const char*   userEvent = nullptr;          // the engine's name for the button (trace only)
    };

    /// Registers the input sinks: the pad stage ahead of the engine's own sinks, the main stage after them
    /// (GameHost::BeginInputBatch / OnInputEvent / EndInputBatch). False when there is no device manager yet (it
    /// exists from kInputLoaded). Once.
    bool InstallInput();

    /// Hooks the keyboard device's poll, which is skipped while GameHost::KeyboardMuted: no keyboard button event
    /// then exists anywhere in the engine (invariant 17). Skyrim: the skipped poll still drains the device's buffered
    /// events into the engine's key state (GameHost::OnMuted*), or the keys typed into a page replay into the game
    /// after. Fallout 4: the device keeps its state while muted; the pad stage takes out the closing press after.
    /// Flat only. True once installed.
    bool InstallKeyboardMute();
}

// What the engine tells the host: defined in the host (Magelight.cpp), called by the game's implementation.
namespace Magelight::GameHost
{
    /// A menu opened or closed. On the thread processing UI messages, not always the main thread.
    void OnMenuOpenClose(std::string_view name, bool opening);

    /// The flags a focus menu opens with: read by its constructor, on show.
    bool FocusMenuOpensPaused();
    bool FocusMenuOpensFrozen();

    /// Cancel (Escape, the pad's B) reached the focus menu. It is always handled there.
    void OnFocusMenuCancel();

    /// A Scaleform character event reached the focus menu (an IME's result, as SimpleIME types it). True: taken.
    bool OnFocusMenuChar(std::uint32_t code);

    /// The engine sent the focus menu a hide.
    void OnFocusMenuHide();

    /// The overlay opens with the world freeze's capture skipped (its flag is read by its constructor).
    bool OverlaySkipsFreezeCapture();

    /// The overlay menu object was built (true) or destroyed (false).
    void OnOverlayLifetime(bool open);

    /// The overlay's PostDisplay: once a frame while it is open, main thread, the frame's target bound.
    void OnOverlayPostDisplay();

    /// Right after the engine's end-of-frame call (Game::InstallEngineEndHook).
    void OnEngineFrameEnd();

    /// A page holds the mouse: the game's cursor sprite is hidden (Game::InstallCursorHide).
    bool CursorHeldByPage();

    /// The cursor menu is about to draw: true skips the draw (Game::InstallCursorDrawSkip). Main thread.
    bool SkipCursorDraw();

    /// Whether skipped draws are in force now (for the log's description of the sprite).
    bool CursorDrawSkipped();

    /// The engine asked to hide the cursor menu: true keeps it open (Game::InstallCursorPin). On the thread processing
    /// UI messages: atomics and the menu stack only.
    bool KeepCursorMenuOpen();

    /// The two input stages (Game::InstallInput): kPad runs ahead of the engine's sinks, kMain after them.
    enum class InputStage : std::uint8_t { kPad, kMain };

    /// A batch of engine input events, on whichever thread the engine's input job runs, one dispatch at a time. Begin
    /// false: the batch passes untouched (no OnInputEvent, no End). OnInputEvent true: the event is taken out, so no
    /// sink after this stage sees it.
    bool BeginInputBatch(InputStage stage, bool empty);
    bool OnInputEvent(InputStage stage, const Game::InputEvent& e);
    void EndInputBatch(InputStage stage);

    /// The keyboard poll is muted now (Game::InstallKeyboardMute). The poll's thread.
    bool KeyboardMuted();
    /// A muted poll: begin, each read's result (an HRESULT), each drained key, end.
    void OnMutedPollBegin();
    void OnKeyDeviceRead(std::int32_t hr);
    void OnMutedKey(std::uint8_t scancode, bool down);
    void OnMutedPollEnd();
    /// After every keyboard poll the mute did not skip (Input::KeyMessages: the window's key messages given back).
    void OnUnmutedPoll();
}
