# Fallout 4 port: Phase 0 research log

Findings of the Phase 0 spikes (`PortingPlan.md` section 4). Each spike's code is under `spikes/fo4/<spike>/`,
built with `spikes\fo4\build-spike.ps1 -Spike <spike> [-Deploy]`. Every **(verify)** in the plan's section 3 is
confirmed or corrected here before Phase 1.

Test setup: Fallout 4 **1.11.240** (Steam), F4SE **1.11.240** build, Address Library for F4SE Plugins (all bins up
to `version-1-11-240-0.bin`) in MO2. Spike plugins deploy to the MO2 mod **Magelight-FO4**
(`F4SE\Plugins\`). Logs: `My Games\Fallout4\F4SE\<plugin>.log`.

Tools: Ghidra 12.2 (`C:\Tools\ghidra_12.2_PUBLIC`, Temurin JDK 25; JDK 21 is too old), JPEXS FFDec 26.6.0, x64dbg. The Fallout 4
Creation Kit, Papyrus compiler and base script sources are installed with the game.

Provenance rule (`PortingPlan.md` 2.2): every id, offset and layout recorded here names its source. Never a GPL
fork (libxse after May 2025, commonlib-shared, LucaDotGit, Dear-Modding-FO4, FalloutCascadia).

---

## 0.1 Toolchain

**Port.** `ports/commonlibf4`: `alandtse/CommonLibF4` at `15f504ea` (2026-11-08, MIT), built with
`ENABLE_FALLOUT_NG` only (Old-Gen and VR off), two patches:
- `0001-exact-match-id-lookup.patch`: `IDDB::id2offset` fails on an id the bin lacks on flat too (it checked only
  on VR, and returned the next id's offset otherwise); `IDDB::try_id2offset` is the same lookup returning
  `nullopt`.
- `0002-ae-runtime.patch`: 1.11.x classifies as `Runtime::NG` (by build alone 1.11.137 / 1.11.159 read as
  Old-Gen); `REL::Module::IsAE()`; `RUNTIME_1_11_137` … `RUNTIME_1_11_240`, and `RUNTIME_LATEST` = 1.11.240.
  AE stays `Runtime::NG` rather than a new enum value on purpose: the library picks every id by `IsNG()`, and AE
  shares the NG id space, so a separate value would cut AE off from the NG ids it uses.

**Build.** 2026-12-03, VS 18 Community (MSVC 19.52), standalone vcpkg at baseline `ee12231b`, Ninja,
`x64-windows-static`: the port builds with both patches applied (about 2 minutes cold), and the spike compiles and
links with no source changes. `MgSpike01.dll` exports `F4SEPlugin_Version`, `F4SEPlugin_Query` and
`F4SEPlugin_Load`.

**Spike `0.1-hello` (`MgSpike01`).** Logs the runtime (`IsNG`, `IsAE`, F4SE version), then at load and at each
F4SE message resolves candidate ids with `try_id2offset` and checks the objects they name:
- `RendererData` singleton (candidates: 2704429 from powerof3, MIT, an AE hint; 1235449 from alandtse, OG only):
  valid when the device at `+0x48` is an `ID3D11Device`, the window-0 swapchain at `+0x70` is an
  `IDXGISwapChain` whose `GetDevice` is that device and whose output window is the `hwnd` at `+0x58`, and the
  window is this process's. That checks the id and alandtse's layout on AE together.
- `UI` and `UIMessageQueue` singletons (NG ids from alandtse, AE hints from powerof3): valid when the object's
  RTTI name is `.?AVUI@@` / `.?AVUIMessageQueue@@`.
- Two ids that must not resolve (patch 0001).

Every read is SEH-guarded, so a wrong candidate logs `INVALID` or `unreadable` rather than crashing.

**In-game result (2026-12-03, run 1: main menu, load a save, quit to desktop).** Passed.

- **Load.** F4SE 0.7.9 logged `plugin MgSpike01.dll (00000001 MgSpike01 00010000) loaded correctly`: AE's F4SE
  reads `F4SEPlugin_Version` and accepts `UsesAddressLibrary` + `IsLayoutDependent` with `CompatibleVersions`
  1.11.240 / 221 / 191 (plan 2.2 item 3: **confirmed**). The plugin reported `game 1.11.240.0`, `IsNG=true
  IsAE=true`, and mapped `version-1-11-240-0.bin` through MO2's virtual `Data`.
- **Patch 0001 is needed.** The NG singleton ids alandtse carries are **absent** from the AE bin: `UI` 2689028,
  `UIMessageQueue` 2689091. Without the exact match they would have resolved silently to the next id's address.
  The two made-up ids were refused too.
- **Ids confirmed on AE 1.11.240** (each checked against the object it names):

  | Address | AE id | Source | Check |
  |---|---|---|---|
  | `BSGraphics::RendererData` singleton | 2704429 | powerof3/CommonLibF4 (MIT), verified here | device `QueryInterface(ID3D11Device)` OK; window-0 swapchain `QueryInterface(IDXGISwapChain)` OK; its `GetDevice` is that device; its output window is the `hwnd` field; the window is this process's; 3440×1440. Null fields at plugin load, kPostLoad and kPostPostLoad; valid from kGameDataReady on. |
  | `UI` singleton | 4796314 | powerof3/CommonLibF4 (MIT), verified here | RTTI `.?AVUI@@` from F4SEPlugin_Load on |
  | `UIMessageQueue` singleton | 4796377 | powerof3/CommonLibF4 (MIT) | **unverified**: it resolves to a non-null pointer, but the class is not polymorphic (`BSTSingletonSDM`, no vtable), so the RTTI check cannot apply. Check it by use in 0.4 (queue a message to a registered menu). |

- **Layout confirmed on AE:** alandtse's `RendererData` offsets, device at `+0x48`, `renderWindow[0]` at
  `+0x58` with `hwnd` at `+0x00` and `swapChain` at `+0x18`.
- **Timing:** the renderer's device and swapchain exist by kGameDataReady, not at plugin load or kPostLoad. The
  Present hook (Phase 2) has to be installed from kGameDataReady or later, or by polling.

Still open for 0.1:
- Whether `F4SEPlugin_Query` is called at all on AE (harmless either way; Magelight can drop it if not).
- Contact with alandtse about AE plans and upstreaming (the user is reaching out).

## 0.2 Thread model probe

**Spike `0.2-threads` (`MgSpike02`).** A watcher thread waits for the renderer's window-0 swapchain (RendererData,
AE id 2704429), then patches `Present` (vtable 8) and `Present1` (vtable 22) in its vtable. Each frame reads the UI
menu stack (`UI +0x190`, `BSTArray` data `+0x00`, size `+0x10`) and names each menu by RTTI. A log line is written
when the presenting thread or the menu stack changes, plus a per-thread frame count every 5 s, each presenting
thread's stack facts once, and the thread of every F4SE message. All reads are SEH-guarded.

**Run (2026-12-03, AE 1.11.240, F4SE 0.7.9, vanilla + Creation Club, no ENB or crash logger).** Main menu, load a
save, walk, Pip-Boy, terminal, pause menu, console, a load door, quit to the main menu, New Game into the intro and
character creation, quit. No faults.

**Threads.** The main thread (16252: F4SE's plugin-load thread, and the game window's thread) and **one**
loading-screen thread (3864, unnamed, the same thread for every load in the session). Nothing else presents.

| State | Presents on | Menu stack (bottom > top) |
|---|---|---|
| very first frame | main | `[]` |
| boot loading screen (frames 2–6) | loading thread | `FaderMenu > LoadingMenu > ButtonBarMenu` |
| main menu, from its first frame | **main** | `FaderMenu > MainMenu > ButtonBarMenu (> CursorMenu)` |
| loading a save, a load door, quit to main menu | loading thread | `(HUDMenu >) FaderMenu > LoadingMenu > ButtonBarMenu` |
| **New Game's first load** | loading thread | `HUDMenu > FaderMenu > ButtonBarMenu`: **no `LoadingMenu`** (about 20 s) |
| in game, Pip-Boy, terminal, pause menu, console, the intro video (`PlayBinkMenu`), character creation (`LooksMenu`) | **main** | e.g. `HUDMenu > PipboyMenu > ButtonBarMenu > CursorMenu` |

All frames came through `Present` (never `Present1`). The two threads take turns: in the 5 s windows that span a
load, both have frames, but neither presents while the other's state holds. The frame rate was about 30 fps
(150 frames / 5 s) in game and at the menus, and about 18 fps at the main menu. That is likely this machine's
settings; it does not matter here.

**Answers to the three questions:**
- *Is Present on the main thread in game?* **Yes**, and in every menu tried.
- *Does an engine thread present the first frames of the main menu?* **No.** Unlike Skyrim, the main thread
  presents the main menu from its first frame. Only the boot loading screen before it is on the loading thread.
- *Are loading screens presented from another thread while the main thread loads?* **Yes**, from one persistent
  loading thread. New Game's first load is presented by that thread with **no Loading Menu on the stack**.

**Stacks.** Main thread and loading thread: 1024 KB (the exe's PE stack reserve, commit 4 KB), stack guarantee
0 KB (no crash logger installed). A fixed-size guarantee would come from a crash logger (Buffout 4 and similar):
re-check with one installed in Phase 8.

**F4SE messages** (with the 0.1 run):

| Message | Thread |
|---|---|
| plugin load, kPostLoad, kPostPostLoad | main |
| kGameDataReady, kGameLoaded | another thread (1056 here, 20124 in 0.1) |
| kPreLoadGame, kPostLoadGame | a third (8980 here, 12168 in 0.1), while the loading thread presents |
| **kNewGame** | main |
| kPreSaveGame, kPostSaveGame, kDeleteGame | main |

**Swapchain.** 3440×1440, format 28 (`R8G8B8A8_UNORM`), 2 buffers, `DXGI_SWAP_EFFECT_DISCARD` (0, the blt model),
flags `0x2` (`ALLOW_MODE_SWITCH`), windowed, usage `0x430` (render target output, shader input, unordered access).
It appeared about 1.7 s after plugin load, and `Present` lives in `dxgi.dll` (no wrapper on this setup).

**UI layout on AE.** `menuStack` at `UI +0x190` is **confirmed** (every entry an `IMenu` with a sensible RTTI name;
the stack lists bottom to top, `CursorMenu` last when it is up). `menuMode` at `+0x1E0` behaves as expected: 1 while
a cursor menu or the Loading Menu is up, 0 in game, except `LooksMenu` at 0. `freezeFrameMenuBG` / `freezeFramePause`
at `+0x1EC` / `+0x1F0` read 0 throughout, the pause menu included: **unverified**, possibly wrong offsets or unused
by these menus (check in 0.4).

**What this means for Magelight** (input to Phase 2 and Phase 6, invariants 1 and 27):
- The gate on `s_mainThreadId` holds as on Skyrim: the main thread presents in game and in every menu, and loading
  frames come from another thread, which the gate already skips. Capture the main thread at plugin load (it is
  F4SE's load thread).
- **Main-menu pages are simpler than on Skyrim:** no engine thread presents the main menu, so the
  `MainMenuAskOpens` / `s_mainPresenting` wait is satisfied from the first main-menu frame. Keep the check
  anyway, since it costs nothing and covers a mod that changes this.
- **Loading-screen pages:** loading frames come from a single loading thread, as on Skyrim. However, New Game's
  first load has no `LoadingMenu` on the stack, so a rule keyed on "the Loading Menu is open" (`s_loadingMenuOpen`)
  shows no loading-screen page there. That is acceptable (the page simply does not show), but nothing may treat
  that thread as the main thread.
- **World-ready and load messages arrive off the main thread** (kGameDataReady, kPreLoadGame, kPostLoadGame), but
  kNewGame arrives on it. The F4SE message handler sets atomics only, and the main thread acts on them.
- The 1 MB main-thread stack makes the page fiber (`ulFiberMB` 8, invariant 1) the safe default here too, and the
  game-stack path's zones would have only 1 MB to work with.

## 0.3 Input pipeline map

**Static findings (AE 1.11.240).**
- **No DirectInput.** The executable imports neither `dinput8.dll` nor `DirectInput8Create`. Keyboard and mouse
  come through Raw Input (`RegisterRawInputDevices`, `GetRawInputData`), the pad through `XINPUT1_3.dll`. It also
  imports `GetAsyncKeyState`, `ClipCursor` / `GetClipCursor`, `SetCursorPos`, `GetCursorPos`, `ShowCursor` and
  `MapVirtualKeyA`.
- **Device classes and vtables** (found by scanning the executable's RTTI: TypeDescriptor, then the
  CompleteObjectLocator, then the vtable after it; the RVAs mapped through `version-1-11-240-0.bin`. The scanner is
  `spikes/fo4/tools/rtti_scan.py`):

  | Class | Vtable RVA | AE id |
  |---|---|---|
  | `BSInputDevice` (base) | `0x267E730` | 95476 |
  | `BSPCKeyboardDevice` | `0x267E800` | 553595 |
  | `BSPCMouseDevice` | `0x267E838` | 506722 |
  | `BSPCGamepadDevice` | `0x267F0B8` | 1194768 |
  | `BSPCVirtualKeyboardDevice` | `0x267EF50` | 1474760 |
  | `UI` (receiver at +0x00) | `0x271DAF8` | 329855 |
  | `MenuControls` (receiver at +0x00) | `0x25B1CA8` | 897854 |
  | `PlayerControls` (receiver at +0x00) | `0x2571A30` | 1410640 |
  | `PlayerCamera`'s `BSInputEventReceiver` subobject (+0x38) | `0x25AA700` | 1571826 |
  | `CursorMenu` / `MenuCursor` (for 0.4) | `0x25ACB60` / `0x2728B28` | 245579 / 4828645 |

  `BSInputDevice`'s slots 0–2 are `_purecall`, which matches alandtse's layout (Initialize 0, **Poll(float) 1**,
  Shutdown 2). Skyrim's Poll is slot 2, so the slot index does not carry over. `PlayerCamera`'s receiver is a
  secondary base: hook its subobject vtable, not the primary.
- **The pipeline is receiver-based, not event-source-based.** Each frame the device manager polls the devices into
  one `InputEvent` queue and hands its head to each `BSInputEventReceiver::PerformInputProcessing` (vtable slot 0).
  `MenuControls` and `PlayerControls` then walk their `BSInputEventUser` handler arrays. There is no
  `BSTEventSource<InputEvent*>` on the device manager, so Skyrim's way of prepending a sink there has no equivalent.
- **F4SE's `OnKeyDown` / `OnControlDown`** (read from ianpatt/f4se, for facts only) come from two
  `BSInputEventUser`s it inserts when the game builds the handler lists. One is **first** in `PlayerControls`' list
  and acts only while no pause-game menu is open. The other is **last** in `MenuControls`' list and acts only while
  one is. Both see the same `ButtonEvent` queue as every other handler, so a mute at the device keeps keys from
  Papyrus too.

**Spike `0.3-input` (`MgSpike03`).** The spike only observes, changing nothing in the game:
- It hooks the user32 imports above in the executable's IAT.
- It patches Poll (slot 1) on the four PC device vtables, and PerformInputProcessing (slot 0) on the four receivers.
- It subclasses the game window's procedure.
- It logs each device's and receiver's threads and the order the receivers are called in.
- It decodes every button and character event with its user-event name and the menu stack.
- Every 5 s it writes counts per item.

**Run (2026-12-03, same setup as 0.2, no controller).** The run covered the main menu, loading a save, walking and
attacking, the Pip-Boy, the pause menu, the console with typing, Alt-Tab, then quit. No faults. The hooks resolved,
installed, and called through cleanly.

**Raw Input registration.** One call, on the main thread, about 2 s after plugin load: keyboard (page 1, usage 6) and
mouse (page 1, usage 2), **flags 0**, targeting the game window. With no `RIDEV_NOLEGACY`, Windows still sends the
legacy messages: `WM_KEYDOWN` / `WM_KEYUP` / `WM_CHAR` for every key, and `WM_MOUSEMOVE` / `WM_LBUTTONDOWN` /
`WM_RBUTTONDOWN`. All of them, and `WM_INPUT`, arrive on the main thread in the window procedure. Each key press
gave one `WM_INPUT` per edge, each read by the game's `GetRawInputData` in the procedure. The keyboard device's
state therefore comes from `WM_INPUT`, buffered by the window procedure and turned into events by Poll.

**Threads.**

| State | Device Poll and receivers run on |
|---|---|
| boot loading screen | the loading thread |
| main menu; any menu in game (Pip-Boy, pause, console) | **main** |
| in game with only `HUDMenu > ButtonBarMenu` | **job threads**, a different one from frame to frame (five seen) |

This is the same rule as Skyrim's (invariant 17: the dispatch runs wherever the engine's input job lands). Everything
on the input path must be thread-agnostic. It also means a page in UI mode, which opens a cursor menu, will in
practice see input dispatched on main, but the code cannot rely on that.

**Order.** In every steady frame: `MenuControls > UI > PlayerControls > PlayerCamera`. `PlayerCamera` only runs in
game, and `PlayerControls` only once a world exists (it also runs at the main menu after the first load). Around a
menu opening, a round sometimes logged as `PlayerControls > MenuControls > UI`. The heuristic splits rounds on the
first repeated receiver, so the log cannot tell where a round starts. **Read from the code since (0.3f): the round
starts at the poll, and `PlayerControls` comes first.** Poll ran
once per frame per device (150 / 5 s, matching the 0.2 frame rate).

**Events.** Keyboard is device 0, mouse device 1. A `ButtonEvent`'s `idCode` is the Windows virtual-key code
(`0x41` A, `0x0D` Enter, `0xC0` backtick), not a DirectInput scan code as on Skyrim. Its `strUserEvent` names the
control in the current context: `Forward`, `Jump`, `PrimaryAttack` in game; `Up`, `Accept`, `Click`, `Cancel` in menus;
`Unmapped` for a letter typed into the console. Every key press also produced a `CharacterEvent` in the same queue,
in game too, so a page's typed text would reach the game twice over (button and character) without a mute. Two
oddities:
- At the main menu each key press logged **two** down events about 32 ms apart, both with `heldDownSecs` 0, and one
  up. Not seen in game or other menus. Unexplained; recheck in 0.3b.
- Tab closed the Pip-Boy as `Cancel`, and Escape opened the pause menu as `Pause`. These are the controls a page's
  Escape must never reach.

**Cursor and keys the game reads itself.**
- `ClipCursor` is called **twice per frame** on the main thread whenever the game owns the mouse: first a centred
  rectangle (`860,360,2580,1080`), then the whole virtual desktop (`0,-61,5696,1443`, two monitors). This would
  undo Magelight's `ConfineCursor` (invariant 6) within a frame: Phase 6 must stop it while a page holds the mouse,
  probably at this import.
- `ShowCursor(FALSE)` once, at the main menu's first frame.
- `GetAsyncKeyState` is called **once per frame** by Poll's thread, and about 2400 times a second while the game is
  in the background. Invariant 17's polled-keys block covers foreign plugins only, so the game's own reads are not
  in its way. What the per-frame read checks is not known yet.
- On Alt-Tab: `WM_SYSKEYDOWN` (Alt), `WM_ACTIVATEAPP 0`, `WM_KILLFOCUS`, then `WM_ACTIVATEAPP 1` and `WM_SETFOCUS`
  on return. `WM_IME_SETCONTEXT` (lParam `0xC000000F`, all `ISC_SHOW*` bits) and `WM_IME_NOTIFY` arrive with each
  focus gain: the hook point for invariant 26 exists.
- No `BSPCGamepadDevice::Poll` call at all, with no controller connected. Whether it polls once one is attached is
  open.

**Answers to the plan's questions:**
- *Event source or receiver to hook?* Receivers, at `PerformInputProcessing` (slot 0), or the handler lists inside
  `MenuControls` / `PlayerControls`. There is no event source.
- *A sink ahead of MenuControls and PlayerControls?* Yes, but `MenuControls` is not the first receiver, as this said until 0.3f. A hook on its
  `PerformInputProcessing` sees each frame's whole queue before any game handler, before F4SE's handlers, and
  before the camera. This is the place for the gamepad router (GamepadSink's role).
- *Keyboard device class and Poll?* `BSPCKeyboardDevice`, vtable id 553595, Poll at slot 1.
- *Other mods' dispatcher hooks?* With no event source, a mod either inserts a `BSInputEventUser` into a handler
  list (F4SE) or hooks a receiver. Either sits after Poll. A mute at the device's Poll, or before the game reads
  `WM_INPUT`, is ahead of every one of them, so invariant 17 can be kept at the device as on Skyrim.
- *Papyrus `OnKeyDown`?* F4SE's handlers inside the two handler lists, fed by the same queue.

### 0.3b Keyboard mute test

**Spike `0.3-input` v0.3.1.** Same probe, plus F7 (seen in the window procedure) cycles a mute:
- **OFF**.
- **SKIP-POLL:** `BSPCKeyboardDevice::Poll` returns without calling the game's.
- **DROP-WM_INPUT:** a keyboard `WM_INPUT` goes to `DefWindowProcW` instead of the game's procedure, which frees
  the raw input; the game never reads it.

Any keyboard event that reaches a receiver while muted is logged as `LEAK`. The probe also logs every thread each
hook runs on, which keys `GetAsyncKeyState` is asked for, and each event's address and `timeCode`.

**Run (2026-12-03, same setup, no controller).** The run used the play script in the session:
- Mute modes in game, including a key held across a mode change, twice.
- Quit to the main menu and press Down there.

The player kept walking after the first held-W test, not after the second.

**SKIP-POLL is the mute point.**
- While it held, **no keyboard `ButtonEvent` reached any receiver**: W, Space, Tab and Escape did nothing. Mouse
  look and clicks kept working.
- The keyboard's state keeps updating from `WM_INPUT` while Poll is skipped. On the first Poll after the mute, the
  device emits only the **net change**:
  - a key pressed and released inside the mute produces nothing (W, Space and Tab at 21:23:26: no late events);
  - a key held down across the mute's start gets its **release** at the end. In the second test W's `UP` arrived
    as Poll resumed, and the player stopped;
  - a key still down when the mute ends gets its **press** then. The F7 that ended a mute arrived as
    `Unmapped` DOWN, and in the first test W, pressed during the mute, arrived as `Forward` DOWN.
- So a page's closing key still held at exit reaches the game as a press. Magelight already handles this pattern on
  VR (`EndControlsHold`): Phase 6 keeps the Poll skip until every key pressed during UI mode is up.

**DROP-WM_INPUT is rejected: it loses releases.** In the first test, W was pressed during SKIP-POLL, and the switch
to DROP-WM_INPUT resumed Poll, which emitted W's press. W's release was then dropped, so the game kept W down and the
player walked for 43 s, until W was pressed again (`UP held 42.95` at 21:22:12). Any key held across the start of
such a mute sticks the same way.

**Characters are not from Poll.** `CharacterEvent`s leaked under both mutes (`'w'`, `' '`, Tab, Escape; W's auto-repeat
gave one per repeat). The executable imports no `ToUnicode` / `ToAscii` / `ToUnicodeEx`, so they come from
`WM_CHAR` in the game's window procedure. Nothing reacted to them in the HUD, but a game text field would. The mute
therefore also keeps `WM_CHAR` (and `WM_SYSCHAR`) from the game's procedure while a page has the keyboard. Magelight
consumes them there anyway. This is expected, not run: Phase 6 confirms it with the LEAK check.

**The main menu's doubled presses are one event seen twice.** Both downs carry the same event address and `timeCode`
(e.g. `ev …FC68 time 146`). The receivers ran twice on one queue between two Polls, and the up did not double because
the next round came after a Poll. In game no event was seen twice. A router that acts on presses (the gamepad router,
hotkeys) must not act twice on one event: key it on the event pointer and `timeCode`, or run it from the Poll side.

**Threads.**
- The loading thread runs Poll and the receivers during the boot loading screen.
- The main thread runs them at the main menu and in menus.
- In plain gameplay, `MenuControls` and `UI` ran on **six** different worker threads, and `PlayerControls` and
  `PlayerCamera` on the loading thread too.
- Device Poll stayed on the loading and main threads in this run. The probe logs only a hook's new threads, and
  Poll logged none in game, so in game Poll may run apart from the receivers.

Either way, the mute is a flag read from any thread, and the router must be thread-agnostic.

**`GetAsyncKeyState`, the game's own polled keys.**
- At startup, the loading thread asks for LButton, W, S, A, D and Q once.
- The main thread asks for Tab every frame, and Alt from the first Alt press: Alt+Tab handling.

A page's Tab could look like half of an Alt+Tab to the game; Phase 6 checks that this has no effect.

**Gamepad:** no controller was connected, and `BSPCGamepadDevice::Poll` was never called. The pad remains open for
Phase 6 (GamepadSink's place is `MenuControls::PerformInputProcessing` either way).

**What this means for Magelight:**
- Invariant 17's mute ports, with this shape for Phase 6:
  - skip `BSPCKeyboardDevice::Poll` (vtable id 553595, slot 1) while a page has the keyboard;
  - keep `WM_CHAR` / `WM_SYSCHAR` from the game's window procedure;
  - end the skip only once the keys pressed during it are up.

  Typing keeps riding `WM_KEYDOWN` / `WM_CHAR` on the window procedure, which the game leaves to Windows' legacy
  path.
- Key codes are virtual-key codes. Every place Magelight converts DirectInput scan codes (hotkeys, `toggleKey`, the
  manifest's key names, the polled-keys rule) needs an FO4 table in the game seam.
- The mouse arrives as window messages too (unlike Skyrim's DirectInput mouse), which offers Phase 6 a second way
  to route it. The cursor still has to follow the game's `MenuCursor` (0.4).
- The game clips the cursor every frame, which Phase 6 must handle.

### 0.3c The closing key (Phase 3 runs, 2026-12-05)

Not a spike: what Phase 3's runs added to 0.3b.
- **A tap is not always the net change.** An Escape pressed and released while Poll was skipped, released just
  before Poll resumed, came out of the first Polls as a press then a release (`Pause`, then `Cancel`): the Pause Menu
  opened and closed. In other runs the same tap produced nothing. Waiting for every key to be up does not help.
- **The queue's head cannot be unlinked, and zeroing it is not enough.** Each such event was the queue's head. Set to
  value 0 / held 0 it still opened the Pause Menu. With its type also set to kNone (7) no handler acted on it.
- So Magelight takes out a keyboard press in the first 300 ms after the mute ends, and its release, in the pad stage
  (before `MenuControls`), typing each kNone.

### 0.3d The input event pool (read from AE 1.11.240's code, 2026-12-22)

Why the keyboard died in the 2026-12-22 run after about 30 closed pages. The queue (slot id 4801677) holds fixed pools:
30 ButtonEvents of 0x40 bytes at +0x08, 45 character events at +0x788, 3 mouse moves at +0xFF8, and others. Its list is
front +0x1480, back +0x1488, count +0x1490, under a lock at +0x1478.
- The constructor (2268399) sets each event's type (+0x10) and its time (+0x20) to -1, never used.
- The adder (2268423) takes the first slot whose time is -1; once all 30 are used, the oldest event in the list whose
  type is 0, which it takes off the list. It writes device, id, value, held time and user event, **not the type**. With
  no such event it goes on with the last slot whatever its type is.
- The append (2268431) sets the time from the count and links the event after `back`. Nothing takes events off the list
  after a frame; each reader starts at the first event not older than its own last count.
- So an event typed kNone for good is one button slot lost, and one unlinked by hand is lost too (when it was the last,
  `back` still points at it and later events hang off the lost part). With no slot left every button event is typed
  kNone: no key and no mouse button, while mouse moves, `GetAsyncKeyState` and window messages go on. A nearly empty
  pool would drop some of several buttons in one frame first.
- Read on AE only: the NG and OG executables are encrypted on disk. Giving the type back is right whatever they do.

### 0.3e The gamepad (read from AE 1.11.240's code, 2026-12-30)

Read, then run with an Xbox pad on all three runtimes (2026-12-30). The vtable ids below resolve on all three runtimes.
- **The device manager polls a `BSPCGamepadDeviceHandler`** (vtable 503682, Poll slot 1), pad or no pad. It holds the
  pad's index at +0x0C (-1: none), connected at +0xAC (`IsConnected`, slot 3, reads both) and the device at +0xB0. With
  no pad its Poll looks for one (slot 14), frees the old device and makes a `BSPCGamepadDevice` (vtable 1194768, 0x108
  bytes, +0xB0 back to the handler). That is why 0.3 never saw `BSPCGamepadDevice::Poll`.
- **`BSPCGamepadDevice`** keeps XInput's state at +0xE0 (`XINPUT_GAMEPAD` at +0xE4; the state before it at +0xB8). A
  failed `XInputGetState` clears it and looks for a pad again.
- **Events:** device 2. A button is a ButtonEvent every frame while down and one at the release, its id the XInput
  mask; the triggers are ids 9 and 10 with their level as value (past 0.05). A stick is a ThumbstickEvent (type 4), id
  0xB left and 0xC right, x +0x38 and y +0x3C, past the game's own dead zone (0.25), every frame off centre and once at
  the centre.
- **The stick events' pool holds 6** (queue +0x1178, 0x48 bytes each; adder 2268427) and never writes the type, as the
  buttons' (0.3d). A page holding a stick takes one or two a frame, so without the give-back no stick would work after
  a few frames (`tools/eventpool-test`).
- **OG also has a `BSPCOrbisGamepadDevice`** (vtable 1540322, a DualShock 4 read natively): its state's place is not
  known, so Magelight reads none from it; its events should pass as any pad's.
- **OG polls two handlers of this vtable a frame** (seen in the 2026-12-30 runs: a connect and a disconnect
  in every frame, then `gamepad handler 1 polled (.., with a pad)` and `handler 2 polled (.., no pad)`). The pad is read from the
  handler that has one (`Gamepad::PadSource`); the log names each handler polled.
- NG and OG are encrypted on disk, so the offsets are checked in game: the device must point back at its handler, and
  the first button pressed must be in the state read (`gamepad state read` in the log, a warning if not).

### Menu flags seen (Phase 3 run, 2026-12-06)

Each menu's flags (`IMenu +0x58`) and depth (`+0x64`) the first time it opened: HUDMenu 0x80C840 d5, ButtonBarMenu
0x84CD44 d16, FaderMenu 0x842 d6, VignetteMenu 0x840 d3, CursorMenu 0x2800840 d20, PipboyMenu 0xACA145 d8,
ContainerMenu 0x80DA54C d6, PauseMenu 0x84C8E5D d11, Console 0x8C7 d19, MainMenu 0x80C8ECD d14, LoadingMenu 0x8AC1
d14. The menus that take input carry kUsesMenuContext (0x8); the HUD's, the button bar's and the cursor's do not.
The Pip-Boy and the container do not pause (no 0x1): the hotkey gate reads 0x8 (`Game::InputMenuOpen`).

## 0.4 Menus and cursor

**Addresses (AE 1.11.240).** Nearly every IMenu, UI and Scaleform id alandtse carries is Old-Gen only, and **absent
from the AE bin** (and from the NG bin: NG renumbered them). They were found in this executable instead, starting
from the string `"CursorMenu"` (`spikes/fo4/tools/xref_scan.py`, `disasm.py`, `id_check.py`; capstone in a venv
outside the repo). Two references lead to `UI::RegisterMenu` (`mov rcx, UI; lea rdx, "CursorMenu"; lea r8, create;
call`), and CursorMenu's create function shows the allocation, the IMenu constructor and `LoadMovie`.

| What | AE id | Source / check |
|---|---|---|
| `UI::RegisterMenu(UI*, const char*, create, staticUpdate)` | 2284766 | the "CursorMenu" registration; prologue checked at load; worked in game |
| `UIMessageQueue::AddMessage(queue, const BSFixedString&, type)` | 2284929 | NG id kept on AE (alandtse, MIT); its spinlock at `+0x218` matches alandtse's layout; worked in game |
| `UIMessageQueue` singleton | 4796377 | **verified by use** (0.1 left it open) |
| `BSScaleformManager` singleton | 4796889 | powerof3 (MIT) hint; CursorMenu's create loads it; worked in game |
| `MenuCursor` singleton | 4803837 | powerof3 (MIT) hint; CursorMenu's create loads it; fields read sensibly (below) |
| `BSScaleformManager::LoadMovie` | 2287422 | CursorMenu's create. **AE adds an 8th argument** (a bool; CursorMenu passes false): `(mgr, menu, Ptr<Movie>&, name, objPath, scaleMode, alpha, bool)`. The file is `Interface/%s.swf`, then `Interface/Exported/%s.gfx` |
| `IMenu::IMenu` / `IMenu::~IMenu` (non-deleting) | 2287369 / 2287370 | the constructor GameMenuBase's (2223195) calls; the destructor is the deleting one (2287397) less the free |
| `IMenu` vtables: primary / input subobject `+0x10` | 1345832 / 986550 | RTTI scan; 19 primary slots, alandtse's order (slot 3 ProcessMessage 2287371, 4 AdvanceMovie 2287372) |
| `CursorMenu` vtables, create function | 245579 / 324946, 2248675 | RTTI scan, the registration. CursorMenu overrides ProcessMessage (2248669), **not** AdvanceMovie (slot 4 is IMenu's) |
| `BSFixedString(const char*)` / `~BSFixedString` | 2268666 / 2268670 | the menu-name statics; used to build AddMessage's argument |
| `ControlMap` singleton | 4799307 | used by CursorMenu's kHide (pops input context 4 in a loop, 2268336) |

The IMenu constructor sets refcount 1 (`+0x08`), `passesTopMenuTest`/`menuCanBeVisible` 1 (`+0x60`/`+0x61`),
depth **a byte** at `+0x64` (kStandard 6), input context `+0x68` (kNone 0x22). `UIMessage`: menu name at `+0x08`, type
at `+0x10`. alandtse's `UI_DEPTH_PRIORITY` and `INPUT_CONTEXT_ID` values match (CursorMenu depth 20 = kCursor).

**How the spike builds a menu.** CommonLibF4's `IMenu` cannot be derived from on AE: its inline virtuals
(`ShouldHandleEvent`, `PassesRenderConditionText`, …) call Old-Gen ids. The spike allocates 0x80 bytes, runs the game's
IMenu constructor on them, and installs copies of the game's two IMenu vtables (with their RTTI locators, so the
menu reports as `IMenu`) with four slots of its own: the deleting destructor (primary and the input subobject's
thunk), ProcessMessage and AdvanceMovie, each forwarding to the game's. The destructor runs the game's non-deleting
one, then frees its own allocation. Phase 3 can do the same, or a C++ class with every virtual overridden by a
forwarder to these ids.

**SWF.** `spikes/fo4/0.4-menus/swf/make_swf.py` writes a minimal ActionScript 3 SWF (FileAttributes with the AS3 bit,
no DoABC, one DefineShape3 marker bar, 84 bytes); JPEXS parses and renders it. Loaded with object path `"root1"`.
**It loads and draws in game** (the marker shows): no Flash authoring tool is needed.

**Run 1 (2026-12-05, AE 1.11.240, same setup as 0.3).** Load a save; F7 open/close once per flag variant; F11 (not
applied: pressed only with the menu closed); the console at the end. No faults.

- **Lifecycle.** `RegisterMenu` from the window procedure (main thread). Each kShow calls the create function, then
  ProcessMessage(kShow) on the new menu (the IMenu default returns 0); each kHide runs ProcessMessage(kHide), the menu
  leaves the stack, and **the menu is destroyed** (deleting destructor, flags 1, on the main thread). So every open
  builds a new menu and loads the movie again. menuName (`+0x50`) is set to the registered name by the engine.
- **UI messages run on job threads in gameplay**: create, ProcessMessage, AdvanceMovie of our menu and of
  CursorMenu ran on five worker threads (and on the main thread while a pause menu was open, as input does, 0.3).
  The menu stack is changed there too. Anything a menu hook does must be thread-agnostic, and a hook may not assume
  the main thread (invariant 7's CursorMenu hooks, `SetUIMode`'s menu work, `s_focused`).
- **CursorMenu follows `kUsesCursor`**: our menu's kShow is followed, in the same message pass, by CursorMenu's
  kShow (a new CursorMenu each time, depth 20, flags `0x2800840`), and our kHide by CursorMenu's kHide. MenuCursor's
  `registeredCursors` (`+0x50`) goes 0 → 1 while it is up. The game cursor shows and follows the mouse; the Windows
  cursor is hidden (`GetCursorInfo` not showing).
- **`kDontHideCursorWhenTopmost` (bit 14) gave no CursorMenu at all** (registeredCursors stayed 0). Its meaning on
  Fallout 4 is not the name's; Magelight's flag set must leave it out.
- **The game stops clipping the cursor while a cursor menu is open**: its twice-a-frame `ClipCursor` (0.3) stops
  after the first frame, and the clip stays the whole virtual desktop. Magelight's `ConfineCursor` would therefore
  not be undone while its menu is up; the 0.3 concern only applies without a cursor menu.
- **Pause and freeze, confirmed:**
  - `UI +0x1E0` ("menuMode") is **the pause count**: 1 with `kPausesGame`, 0 for a cursor menu without it (and 1 at
    the main menu and loading screens, which pause). The player saw the world pause only with `kPausesGame`.
  - `kFreezeFrameBackground` raises `+0x1EC` (alandtse's `freezeFrameMenuBG`) to 1: the world shows as a **blurred
    still frame** behind the menu.
  - `kFreezeFramePause` raises `+0x1F0` (`freezeFramePause`) to 1: the screen behind the menu is **black**.
  - Neither hung: on close each counter went back to 0 with the pause. (Both were only tried together with the pause.)
  - `+0x1F8` ("disablesCompanion") counts every open menu without `kCompanionAppAllowed`: ours raised it to 1.
- `kAssignCursorToRenderer` with `kUsesCursor`: no visible difference, CursorMenu still opened.

**Run 2 (2026-12-05, same setup; the keys also print to the game console through `ConsoleLog::AddString`, AE id
2248593, singleton 4797437, both worked).** No faults.

- **Hiding the vanilla cursor: both ways work**, applied in a hook on CursorMenu's AdvanceMovie (vtable 245579
  slot 4, after the game's advance):
  - `menuCanBeVisible = false` (CursorMenu `+0x61`) hid the game cursor at once, and restoring it brought it back.
    The engine skips drawing a menu that cannot be visible: no Scaleform call at all, a byte write on whichever job
    thread advances the menu. **The preferred way.**
  - The movie's `SetVisible(false)` (GFx `Movie` vtable slot 9, `GetVisible` slot 10 confirmed reading back 1 → 0)
    hid it too; switching straight from the first way showed the cursor for one frame (the byte restored before the
    movie's hide took effect).
  CursorMenu and its movie are rebuilt on every open (a new address each time), so a hide is re-applied to each new
  CursorMenu, as Skyrim's AdvanceMovie hook does.
- **Escape reaches the game over our menu**: it opened the Pause Menu, with or without our `kPausesGame`. The engine
  slotted it **below** ours by depth (stack `HUDMenu > PauseMenu(d11) > ButtonBarMenu > MagelightFocus(d18) >
  CursorMenu`), so our menu, its marker and the cursor stayed on top. Magelight must keep Escape from the game
  (invariant 17's keyboard mute, 0.3b), and the stack is ordered by depth, not by opening order.
- **Tab did nothing** over our menu (input context 1, kBasicMenuNav): the Pip-Boy did not open.
- **`kDontHideCursorWhenTopmost` without CursorMenu**: no cursor at all, and **mouse movement turned the camera
  (aiming the gun)**. With CursorMenu up (every other variant) the mouse moved the cursor and the camera stayed put.
  So it is CursorMenu / MenuCursor taking the mouse that stops mouse look, not our menu context; Phase 3's menu flags
  keep `kUsesCursor` and drop bit 14.
- The console (`~`) opens its own CursorMenu (depth 19, then CursorMenu 20 on top).
- Threads: our menu's ProcessMessage / AdvanceMovie ran on six worker threads plus the main thread (the main thread
  only while the Pause Menu was open), and the same threads advanced CursorMenu in the same frames.

**0.4 answers (plan section 3):**
- Engine menus: a menu is built on the game's IMenu (0x70 bytes, vtables 1345832 / 986550, 19 + 9 slots), registered
  with `UI::RegisterMenu`, opened and closed with `UIMessageQueue::AddMessage` kShow 1 / kHide 3, and destroyed on
  every close.
- Menu SWF: ActionScript 3, generated by a script; no authoring tool.
- Menu flags: `kPausesGame` 0x1, `kUsesCursor` 0x4, `kUsesMenuContext` 0x8, `kFreezeFrameBackground` 0x20,
  `kFreezeFramePause` 0x1000000 behave as named; bit 14 (`kDontHideCursorWhenTopmost` in alandtse) does not.
- Cursor: CursorMenu opens and closes with any `kUsesCursor` menu; its vtable slots on AE are ProcessMessage 3,
  AdvanceMovie 4 (IMenu's, not overridden), PostDisplay 6; it hides with `menuCanBeVisible`. MenuCursor's layout from
  alandtse reads correctly (position `+0x24`/`+0x28`, bounds the screen, `registeredCursors` `+0x50`).
- Pause and freeze: `UI +0x1E0` is the pause count, `+0x1EC` / `+0x1F0` the two freeze counts (confirmed).
- Not done here (Phase 3): the cursor pin against CursorMenu's kHide when another menu opens (the Pause Menu opening
  over ours sent CursorMenu no kHide: it stayed up; the console, the Pip-Boy and others over ours are untested), and keeping Escape from the game.

### 0.3f The order within a frame (2026-12-30)

NG run of 1.12.5.4: with a page holding the pad, the triggers and buttons still acted in the game; the sticks did not.
Read from AE's code: a receiver gets the queue by a call of 2268421 (receiver +0x08 is the count it read up to). Two of
the three callers of the device poll (2268382), 2228917 and 2228927, walk `PlayerControls` (singleton 4799306) right
after it. `MenuControls` (4796375), `MenuCursor` and `UI` are walked later, by 2227547, 2227631 and 2228917. So
`PlayerControls` reads new events first, and a stage ahead of `MenuControls` alone takes them out too late. The
input-enable layer hid it for what it turns off (movement, look, jump, VATS), not for Fighting. The pad stage now runs
ahead of the first of the two after each poll, and Fighting is held too. Two receivers ahead of both are not covered:
the console's hotkey manager and `HUDDataModel`.

## 0.5 Controls

Spike `spikes/fo4/0.5-controls` (MgSpike05), run 2026-12-05 on AE 1.11.240, no faults. Fallout 4 has no
`ToggleControls` with a shared saved copy (Skyrim, invariant 6): each client takes a **layer** from
`BSInputEnableManager` and turns user events off on it; an event is on only while every layer has it on.

**AE addresses** (powerof3/CommonLibF4, MIT, as hints; prologues checked at load, the calls worked in game):

| What | AE id | Notes |
|---|---|---|
| `BSInputEnableManager` singleton | 4796297 | alandtse's layout reads correctly on AE (0x180 bytes) |
| `AllocateNewLayer(mgr, BSTSmartPointer<BSInputEnableLayer>&, const char* debugName)` | 2268244 | returns true; the layer object's refCount comes back 2 |
| `EnableUserEvent(mgr, layerID, USER_EVENT_FLAG, bool enable, SENDER_ID)` | 2268263 | writes the layer's user word |
| `EnableOtherEvent(mgr, layerID, OTHER_EVENT_FLAG, bool enable, SENDER_ID)` | 2268265 | writes the layer's other word |
| `BSInputEnableLayer::DecRef` (the release) | none yet | alandtse's 659989 is OG; not needed by the spike |

Manager fields read as alandtse names them: combined (cached) user `+0x118` / other `+0x11C`, forced user `+0x120` /
other `+0x124`, layers `+0x130` (8 bytes each: user, other), layer objects `+0x148`, debug names `+0x160`,
`isCurrentlyInSaveLoad` `+0x178`. The manager holds a **pool of 100 layers** made at startup; a free one is all-on
with refCount 1 (the manager's own reference) and no name, and `AllocateNewLayer` hands out the lowest free id
(ours got 0, the second 1). With no other mods, the game held no layer in play; at the main menu it briefly took one,
`'Camera Zoom Disable Pipboy'` (MainFour 0x100 off).

**Results (the user's report and the log):**
- **Set 1, gameplay = user events 0xFE7** (all but Menu 0x8 and Console 0x10): movement, look, jump, attack and Tab
  (Pip-Boy) all stopped; Escape (Pause Menu) and `~` still worked. Turning it back on gave everything back.
- **Set 2, all user events:** Escape stopped too. **`~` still opened the console**: the Console flag does not gate the
  console key. Set 3 (all other events off as well) behaved like set 2.
- **Layers combine as an AND:** with a second layer holding Movement + Jumping, ours on and off left the player unable
  to walk until the second layer let go; then walking came back. Each layer gives back only what it took.
- **The free camera overrides layers.** `tfc` sets the **forced** user flags to 0x3 (Movement + Looking), and the
  camera flew with our layer holding everything off; `tfc` again cleared the force (0) and walking came back.
- **A save load resets every layer.** With our layer holding gameplay off, loading a save (inSaveLoad 1) set every
  layer's words to all-on and cleared the debug names, but kept the references: our layer object and id stayed
  valid (refCount 2), its block gone. The player could walk after the load.
- Every call ran on the main thread (the window procedure); combined flags updated within one 100 ms sample.

**For Phase 3 (the FO4 counterpart of invariant 6):**
- Take one layer at startup and keep it for the session (no release id is needed); turn off gameplay (0xFE7) while a
  page holds the mouse; Menu (0x8) too, to keep Escape from opening the Pause Menu (0.4), unless the keyboard mute
  already does; the console key needs the keyboard mute (0.3b), since no user event gates it.
- Turn back on exactly what was turned off. Other mods' layers are untouched by construction: there is no shared
  saved copy to restore, so Skyrim's `s_suspendedControls` / storeState logic and `WatchFreeCameraCopy` have no
  counterpart here.
- The free camera's force wins over every layer: while a page is up, either leave it (as Skyrim's free camera) or
  hold the forced words too; decide in Phase 3.
- After a load the layer is all-on again: `ForceExitUIMode` on every load boundary already matches this, and the host
  must re-apply its block if UI mode survives a load (it must not).

## 0.6 Composite hook

Spike `spikes/fo4/0.6-composite` (MgSpike06), run 2026-12-05 on AE 1.11.240 (3440x1440, vanilla + Creation Club),
no faults. A carrier menu `MagelightOverlay` built as in 0.4 (movie `MagelightFocus.swf`, depth 18, input context
kNone 0x22, no cursor) gets our IMenu slots 5 / 6 (PreDisplay / PostDisplay: in IMenu both are shared `ret 0` stubs,
AE ids 2717562 / 2717553, and CursorMenu overrides neither). Blocks were drawn with `ID3D11DeviceContext1::ClearView`:
magenta from PostDisplay, green at `Present`.

**Results (the user's report and the log):**
- **The engine calls PreDisplay and PostDisplay once per frame for an open menu**, always on the main thread (the
  Present thread), never twice in a frame, in every menu state tried: gameplay, console, Pause Menu, Pip-Boy, and
  with each flag set (plain, `kCustomRendering`, `kRendersUnderPauseMenu | kAdvancesUnderPauseMenu`,
  `kRendersOffscreenTargets`).
- **The bound target in PostDisplay is the swapchain's back buffer** (3440x1440, `R8G8B8A8_UNORM`), one target, no
  depth target, the full-screen viewport. So the UI pass draws straight into the back buffer, and a carrier can draw
  there as Skyrim's does.
- **Once, as the Pip-Boy opened, PostDisplay ran with another target bound**: 3440x1440 `R11G11B10_FLOAT` (format
  26, an HDR scene target), for one frame. The host must draw only when the bound target is the back buffer (or
  matches its size and format), as `UiPassCompositeImpl`'s target check already does for the end-of-frame fallback.
- **`kCustomRendering` hides the menu's own movie** (the 0.4 pink bar did not draw) while PreDisplay / PostDisplay
  still ran: the same carrier recipe as Skyrim's (`MagelightOverlayMenu`, "kCustomRendering: nothing to draw").
- The magenta block drew over the HUD (depth 5) and the Pause Menu (11), and over the Pip-Boy (8), as its depth 18
  puts it; the green Present block drew over everything, the crosshair included.
- The carrier did not hide the HUD, take input or pause the game.
- Thread note: the carrier's ProcessMessage / AdvanceMovie ran on job threads in gameplay (as in 0.4); Display ran on
  the main thread only.

**For Phase 2 / 3:** the composite goes in the carrier's PostDisplay (`kCustomRendering`, depth 18, no input), drawn
only when the bound target is the back buffer; Present remains the fallback (menus hidden, loading screens). An
engine end-of-frame call (Skyrim's `75461/77246 + 0x9`) is not needed for this and is left for Phase 8, as the plan
allows.

## 0.7 Papyrus

Spike `spikes/fo4/0.7-papyrus` (MgSpike07), run 2026-12-05 on AE 1.11.240: **passed** on run 3.

**Binding.** Seven global natives of `MgSpike07.psc` (`Scriptname MgSpike07 Native Hidden`: int, string, float, bool and
void, with no argument and with up to two) are bound with CommonLibF4's own `IVirtualMachine::BindNativeMethod`, from
`F4SE::GetPapyrusInterface()->Register` (interface version 2). The register callback ran on a thread of its own (not
the main thread), about 8 s after plugin load. The VM is `BSScript::Internal::VirtualMachine`, vtable AE `+0x28FB520`;
alandtse's and powerof3's `IVirtualMachine` slot orders agree (BindNativeMethod 0x1B). Every native bound with no
warning, and all of them worked from compiled Papyrus (`cgf "MgSpike07Test.Run"`, which also showed
`Debug.Notification`) and straight from the console (`cgf "MgSpike07.Echo" "hi"`, `cgf "MgSpike07.Add" 3 4`).

**What CommonLibF4 needed on AE:**
- **Overlay patch 0003** (`ports/commonlibf4`): `MemoryManager::GetSingleton`'s NG id 2193197 is not in the AE bin, and
  every game-heap `new` goes through it (`RE::malloc`), a `NativeFunction` included. AE uses 4471522 (powerof3, MIT, as
  the hint): a function-local static at id 4807654, checked by disassembly. The other ids on the path are NG ids the
  AE bin has: MemoryManager Allocate / Deallocate 2267872 / 2267874, BSStringPool GetEntry 2268729 / 2268730, Entry
  release 2268720, `NativeFunctionBase::Call` 2314780. The VM's own singleton (`GameVM`, NG 2689134) is absent, but the
  basic types never ask for it; object, struct and array arguments do (`BSScriptUtil.h` GetTypeInfo), as does
  `baseObjectName` (648543, absent).
- **Never include `RE/Fallout.h`.** Runs 1 and 2 never loaded: "Failed to find the id within the address library"
  (1065542, then 1378547), from REL::Relocations at namespace or class scope that resolve in a static initializer when
  the DLL loads. `spikes/fo4/tools/loadtime_relocs.py` lists them: ten, in `ImageSpaceEffect.h`, `PowerArmor.h`,
  `Utilities.h` and `Workshop.h` (only `RE/Fallout.h` includes those), six missing on AE; none in the library's
  sources. The spike includes `src/FalloutAE.h`, `RE/Fallout.h`'s list without those four. Phase 1: the same rule
  (or a port patch making those lazy), and run the scanner at every port bump.

**Results:**
- Values round-trip: int, float (5.0 / 2 = 2.5), bool, string, and a void native.
- **Strings come back case-folded through the string pool**: the script passed `"hello"` and the native received
  `"Hello"`. `BSFixedString` is pooled case-insensitively, so a string equal but for case to one already in the pool
  (here, likely the game's own "Hello") arrives in that spelling. Skyrim's natives take the same kind of string, so
  Magelight's Papyrus tier already lives with this; worth a line in the FO4 docs for `Call` / `Eval` arguments.
- Natives called from the console and from a script that console started ran on the main thread, tasklet-callable or
  not; a script run from a quest or an event may run elsewhere (Papyrus threads): the host's Papyrus natives already
  post game work (invariant 2).
- **Compiler**: `PapyrusCompiler.exe` 2.8.0.4 from the game's `Papyrus Compiler` folder, with
  `Institute_Papyrus_Flags.flg` and the base sources from `Data\Scripts\Source\Base\Base.zip` (Creation Kit),
  extracted to the build directory (`compile.ps1`), compiled both scripts from the command line. The game folder
  came from `HKLM\SOFTWARE\WOW6432Node\Bethesda Softworks\Fallout4` `installed path`.
- D7 data point (not tested): F4SE's Papyrus interface v2 offers `GetExternalEventRegistrations`, the native side of
  `RegisterForExternalEvent`.

## 0.8 Sounds, HUD and text entry

Spike `spikes/fo4/0.8-ui` (MgSpike08), run 2026-12-05 on AE 1.11.240, no faults. Every call ran on the main thread
(the window procedure).

**AE addresses** (powerof3/CommonLibF4, MIT, as hints; disassembled, prologues checked at load, used in game):

| What | AE id | Notes |
|---|---|---|
| `UIUtils::PlayMenuSound(const char* editorID)` | 2249707 | looks the name up (2214758), then `BSAudioManager::GetSoundHandleByName` (2267105) on the manager (2267093) and plays; alandtse's 1227993 is OG |
| `SendHUDMessage::ShowHUDMessage(message, sound, throttle, warning)` | 2222440 | builds the message and sends it to the HUD (2222482) |
| `ControlMap` singleton | 4799307 | `byTextEntryCount` at `+0x140` (alandtse and powerof3 agree) |
| `ControlMap::SetTextEntryMode(bool)` | **no AE id** (NG 2268339 absent) | at AE `+0x166FCC0`, between its NG neighbours 2268338 / 2268341: `inc byte [rcx+0x140]` on true, `dec` (floored at 0) on false, nothing else. The host does the same write itself |

**Sounds.** `tools/esm_sndr.py` lists the SNDR records of a plugin: `Fallout4.esm` has 5475, 576 with EditorIDs
starting `UI` (`0.8-ui/ui_sounds.tsv`, FormID and EditorID). By name through `PlayMenuSound`:
- heard: `UIMenuOK`, `UIMenuCancel`, `UIMenuPrevNext`, `UIMenuFocus`, `UIMenuPopUpGeneric`, `UISelectOn`, `UISelectOff`,
  `UIPipBoyOKPress`, `UIQuestNew`, and `uimenuok`: **the lookup is case-insensitive**;
- silent: `UIMenuInactive` (it exists in `Fallout4.esm`; silent here, maybe in this context), Skyrim's `UIMenuOKSD`
  and an unknown name, both **safely** (no fault, no log).
Skyrim's built-ins map to `ok`/`click` `UIMenuOK`, `cancel` `UIMenuCancel`, `prevnext` `UIMenuPrevNext`,
`focus`/`hover` `UIMenuFocus`, `inactive` `UIMenuInactive`; `open` / `close` need a choice (Skyrim's blade sounds have
no FO4 counterpart: `UIMenuPopUpGeneric`, `UISelectOn` / `UISelectOff` are candidates). `PlayMenuSound` plays by
EditorID, so the generated table can be EditorIDs; a `Plugin.esp|0xFormID` sound needs the form's EditorID or another
call (`BSAudioManager` by form, not tested).

**HUD messages.** `ShowHUDMessage` shows its text in the top-left notification area (as Papyrus `Debug.Notification`):
- the sound argument plays with it (`UIMenuOK` heard);
- `warning` true looked the same as plain on the HUD;
- `throttle` true dropped a second identical message sent at once (one shown); with it false both showed.

**Text entry.** The console raises the count itself (0 → 1 while it is open, then back), and a share of ours stacks
with it (1 → 2 with the console open over ours, back to 1). **Unlike Skyrim, the count is not only a signal for other
mods: while it is above 0, the game's keyboard controls stop** (WASD, jump, Tab, Escape did nothing); mouse look and
the console key `~` still worked. So raising it while a page text field has focus also keeps typed keys from the
game's controls, but not `~` (the keyboard mute, 0.3b, still has to) and not the mouse (UI mode's layer, 0.5).


## D7 How other Fallout 4 mods send events to Papyrus (research, 2026-12-06)

Desk research only: no spike yet. Sources: F4SE's own source (ianpatt/f4se, read for facts only), alandtse/CommonLibF4
at `15f504ea` (MIT), Leidtier/F4SE_HTTP (MIT), LordRichardCL/Runtime-Framework-for-Fallout (its F4SE adapter targets
alandtse; licence not checked, read for the approach only), the Creation Kit wiki and the F4SE changelog. Big Iron
Script Extender (GPL-3.0) was seen in search results only: it raises game events as F4SE external events.

**Route A: F4SE external events (the common one).**
- Papyrus side: F4SE adds `ScriptObject.RegisterForExternalEvent(string eventName, string callbackName)` and
  `UnregisterForExternalEvent(eventName)`, callable on any script instance (`PapyrusScriptObject.cpp`). F4SE keeps the
  registrations (object handle, script name, callback name) and **saves them in its cosave**
  (`ExternalEventParameters::Save/Load`): unlike Skyrim's ModEvents, a registration survives save and load.
- Plugin side: `F4SEPapyrusInterface::GetExternalEventRegistrations(eventName, data, functor)` (interface v2, since
  F4SE 0.6.10) calls `functor(handle, scriptName, callbackName, data)` for each registration. The plugin then calls the
  callback with `IVirtualMachine::DispatchMethodCall(handle, scriptName, callbackName, args, nullptr)`. F4SE's own
  Scaleform `f4se.SendExternalEvent` (AS3 to Papyrus) walks the same registrations.
- Who does it: F4SE_HTTP (`SendPapyrusEvent.h`: `GetExternalEventRegistrations` + `DispatchMethodCall`, its scripts
  `RegisterForExternalEvent("OnHttpReplyReceived", ...)`); Big Iron; and alandtse's CommonLibF4 ships the same helper
  (`RE/Bethesda/SendPapyrusEvent.h`, `Papyrus::detail::SendPapyrusExternalEvent`, with an OG/NG split because NG changed
  DispatchMethodCall's argument functor).
- The callback's parameters must match what the plugin packs, or the VM refuses the call (logged in the Papyrus log).

**Route B: the plugin's own registry.** RFF binds natives that take a `ScriptObject` receiver, keeps
`receiver.GetHandle()` and the script name itself, and calls fixed callback names (`OnRuntimeEvent`, ...) with
`DispatchMethodCall`. More work: an object argument goes through `GetTypeInfo`, which needs the `GameVM` singleton (NG
id 2689134, absent on AE, 0.7), and persistence across loads is the plugin's.

**What Route A needs on AE** (to check in a spike before it is built):
- The VM pointer: F4SE_HTTP and CommonLibF4's helper read `GameVM::GetSingleton()`, whose id is absent on AE. The
  host can keep the pointer F4SE passes to the natives' register callback instead.
- `DispatchMethodCall` (handle form) is VM vtable slot 0x2E (alandtse; `BindNativeMethod` 0x1B was right on AE, 0.7);
  check the slot's target and which argument functor AE takes (CommonLibF4's helper takes NG's `std::function` form
  when `REL::Module::IsNG()`, which patch 0002 makes false on AE).
- Packing the arguments (`BSScrapArray<Variable>` of a string and a number) allocates through the game heap
  (patch 0003) and the string pool (0.7's ids).
- Threads: the host already delivers on the game thread (`GameTask::Post`, invariant 2). Whether a call dispatched
  while Magelight's focus menu pauses the game runs then or after the pause is not known.

**Recommendation:** Route A, with the Skyrim tier's event names (`Magelight_ViewDomReady`, `Magelight_JS_<name>`,
`Magelight_JSResult`, ...) as external event names, so a script reads
`RegisterForExternalEvent("Magelight_ViewDomReady", "OnMlDomReady")`. The callback's parameters are a choice to make
(Skyrim's handler takes eventName, strArg, numArg and a sender Form; a plain `(string strArg, int view)` fits
Fallout 4 better). In the host it replaces one function, `DeliverToScripts` in `MagelightPapyrusFO4.cpp`.

### D7 spike `spikes/fo4/d7-events` (MgSpikeD7), run 2026-12-06 on AE 1.11.240: **passed**

Route A as recommended, with the callback signature the user chose, `Function OnX(string strArg, int view)`.
- **Disassembly first:** AE's VM vtable is `+0x28FB520` (as in 0.7). Slot 0x2E (`DispatchMethodCall`, handle form) is
  `+0x211CEB0`, and slot 0x2C (`DispatchStaticCall`) is `+0x211CB20`. Slot 0x2E passes the argument functor to id
  2315262, which calls `[functor+0x38]` slot 2: an MSVC `std::function`, the NG form CommonLibF4 declares. The VM
  pointer is the one F4SE passes to the natives' register callback, and the spike checks the vtable and both slots
  against it at load.
- **Delivery:** a receiver (an activator in a generated `MgSpikeD7.esp`, placed at the player) registered in `OnInit`.
  `Fire` found it (`script 'MgSpikeD7Receiver'`, handle `0xFFFFFF0010D5`), `DispatchMethodCall` returned true, and
  `OnMlTest('Hello|from the plugin', 7)` ran on the main thread 34 ms later, at the VM's next update, with the console
  open. The dispatch itself took 50 to 300 us.
- **A dispatch from an F4SE task** queued 3 s later on another thread ran on the main thread and was delivered.
- **Save and load:** after a reload, `Fire` found the same registration without a new `Register` (F4SE's cosave),
  and the callback ran.
- **`DispatchStaticCall`** to a global `OnStatic(string, int)` was delivered.
- **A callback with the wrong parameters** (`OnMlBad(string)` given string + int): `DispatchMethodCall` returned true
  and the callback **never ran**. So the plugin cannot tell; the Papyrus log (off in this run) is where the VM says so.
  A scripter's handler must match exactly.
- **Case folding goes both ways:** the script's `"static"` and `"later"` reached the native as `"STATIC"` and `"Later"`.
  A host string becomes a `BSFixedString` when it is packed, so a short `strArg` equal but for case to a pooled
  string arrives in the pool's spelling. `modId|detail` and JSON payloads are unlikely to collide.
- **Compiling a receiver** needs F4SE's `ScriptObject.psc` (`RegisterForExternalEvent`) on the import path: F4SE's
  archive ships it in `Data\Scripts\Source\User`, and an ianpatt/f4se clone holds it as `scripts\vanilla` plus
  `scripts\modified`, joined (`compile.ps1`).

## 8.1 The engine's end of frame (Phase 8, 2026-12-06)

Found by disassembly of AE 1.11.240 (`spikes/fo4/tools/disasm.py`, a scan for `call [reg+0x40]` after a load of
RendererData, id 2704429): **`BSGraphics::Renderer::Present(Renderer*)`, id 2276834 (`+0x1818550`)**. It returns at
once when the Renderer's first byte (`skipNextPresent`, CommonLibF4's layout) is set; else it takes the current
window (id 2704431) +0x18, the swapchain, and calls its Present (vtable +0x40) with RendererData's
`presentInterval` (+0x40) and the flags in id 2704674, again while it returns `DXGI_ERROR_WAS_STILL_DRAWING`
(`0x887A000A`). Our Present hook's caller is `Fallout4.exe+0x181859F`, inside it. Five direct callers (ids 2205297,
2227631, 2228907, 2228913, 2300585), the main loop and the loading screens among them. Prologue
`40 53 48 83 EC 20 48 8B D9 B9 01 00 00 00`.

The host hooks its entry (MinHook) for engine mode. Run in game: at the entry the back buffer (format 28) is bound,
but for one frame as the Pip-Boy opens the scene's `R11G11B10_FLOAT` target (format 26) is, as 0.6 saw in
PostDisplay; engine mode draws into the framebuffer then. The framebuffer target is `renderWindow[0]
.swapChainRenderTarget.rtView` (RendererData +0x58+0x20+0x10), the back buffer's own view.

## 10b / 10c Next-Gen 1.10.984 and Old-Gen 1.10.163 (2026-12-06)

The id tables and each run are in Handoff.md (Phase 10b, 10c); this section keeps what was learned.

- **Both exes are Steam-DRM encrypted on disk** (`.bind` section; `.text` reads as noise, entropy 8.0), AE's is not.
  So code is compared in memory: `spikes/fo4/ng-ids` (MgSpikeNG) and `spikes/fo4/og-ids` (MgSpikeOG) are read-only
  plugins that dump each candidate's first bytes, an RTTI class per singleton, the slot loaded before each call to a
  manager's functions, and the fields the seam reads; their bytes were compared offline with AE's own functions. Run
  on AE first, MgSpikeNG recovered every AE id, which is how the method was checked.
- **NG and AE share every id but seven** (six singleton slots and the MemoryManager getter, which AE moved). **OG shares
  only the vtable ids**: every function and singleton has an OG id of its own. Candidates came from CommonLibF4
  (`RelocationID(og, ng)`, or a bare `ID()` in a header the fork did not port, which is an OG id) and F4SE 0.6.23's
  1.10.163 offsets (read for facts) mapped through the OG bin; IMenu's ctor and dtor, which neither names, are the only
  two functions that load IMenu's vtable; Renderer::Present is the one of five functions with its AE prologue whose
  body matches AE's.
- **OG code was built by an older toolset**: five functions start with other bytes (another push, reordered moves),
  and `~BSFixedString` is not a thunk: AE's is `jmp` to the pool's `release(Entry*&)`, which OG's id names directly.
- **F4SE 0.6.23** loads plugins only through `F4SEPlugin_Query` + `F4SEPlugin_Load` (no `F4SEPlugin_Version`, no
  preload phase); 0.7.x never calls Query. Its Papyrus interface already has `GetExternalEventRegistrations` and its
  task interface `AddTask`; `GetSaveFolderName` (0.7.1+) is missing and CommonLibF4 checks the version before
  calling it. Its messages come on the same threads as 0.7.x's (PostLoad on the main thread, GameDataReady and
  InputLoaded on one other, Pre/PostLoadGame on another).
- **OG's `VirtualMachine::DispatchMethodCall`** (the same slot, 0x2E) takes its arguments as the game's own
  `msvc::function`, made by the game (OG id 69733) from a `FunctionArgs`; Next-Gen changed it to take a
  `std::function`. Passing a `std::function` on OG faults inside the VM.
- **A fault inside F4SE's `GetExternalEventRegistrations` callback must be caught inside the callback.** Caught further
  out, the unwind skipped F4SE's own frames, which hold its registrations lock; F4SE's load handler then waited on that
  lock and the next load hung for good (no crash log: the game was alive, the loading thread waiting in F4SE).
- **CommonLibF4 built with `ENABLE_FALLOUT_NG` only** gives a `RelocationID`'s NG id on OG too; the OG address
  library lacks it, so every RE function with such an id fails there. Built with `ENABLE_FALLOUT_F4` as well, it
  picks by version (`> 163` is NG; the port's patch 0002 makes 1.11.x NG too).
- **A downgraded Old-Gen install** (Simple Fallout 4 Downgrader patches the exe and the launcher) keeps the Next-Gen
  data files, whose archives the 1.10.163 exe cannot read without Backported Archive2 Support System.
