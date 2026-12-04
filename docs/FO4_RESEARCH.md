# Fallout 4 port: Phase 0 research log

Findings of the Phase 0 spikes (`PortingPlan.md` section 4). Each spike's code is under `spikes/fo4/<spike>/`,
built with `spikes\fo4\build-spike.ps1 -Spike <spike> [-Deploy]`. Every **(verify)** in the plan's section 3 is
confirmed or corrected here before Phase 1.

Test setup: Fallout 4 **1.11.240** (Steam), F4SE **1.11.240** build, Address Library for F4SE Plugins (all bins up
to `version-1-11-240-0.bin`) in MO2. Spike plugins deploy to the MO2 mod **Magelight FO4 Spikes**
(`F4SE\Plugins\`). Logs: `My Games\Fallout4\F4SE\<plugin>.log`.

Tools: Ghidra 12.2 (`C:\Tools\ghidra_12.2_PUBLIC`, Temurin JDK 21), JPEXS FFDec 26.6.0, x64dbg. The Fallout 4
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

_Not started._

## 0.4 Menus and cursor

_Not started._

## 0.5 Controls

_Not started._

## 0.6 Composite hook

_Not started._

## 0.7 Papyrus

_Not started._

## 0.8 Sounds, HUD and text entry

_Not started._
