# Magelight UI → Fallout 4: porting plan

Branch `fo4-port`, starting from `7f18fb6` (host 1.10.0, Skyrim SE/AE/VR). The goal is a Magelight host that runs
as an F4SE plugin on Fallout 4. It keeps the same web UI engine, page core, public C API and manifest format, so
pages and C++ consumers move across with little or no change.

Statements below marked **(verify)** are what we expect from Fallout 4 / CommonLibF4. They have not yet been
confirmed against the game. Phase 0 exists to confirm or correct them before any product code changes.

---

## 1. Scope

**In scope (first release)**
- Fallout 4 flat, through F4SE, on the game versions picked in decision D1.
- The whole host feature set that does not depend on VR: views, UI mode, mouse/keyboard/IME, gamepad, page
  thread, low-memory guards, hot reload, manifests, the v1–v4 C API, the Papyrus tier, sounds, main-menu and
  loading-screen pages.

**Out of scope for the first release (revisit later)**
- Fallout 4 VR: `src/MagelightVR/` is compiled out and every `IsVR()` branch is fixed to false. Phase 11 covers it.
- SimpleIME integration (Skyrim-only mod). The Windows-level IME work itself is game-agnostic and stays.
- Tuning for specific Fallout 4 upscaler / frame-generation mods. Phase 8 makes a compatibility pass.

**Unchanged by the port (game-agnostic)**
- The Ultralight SDK pin (2.0.0-beta.3), the namespaced runtime and its byte patching, `gpu/` (MagelightGPU.dll).
- The pure rule headers: `GamepadCore.h`, `PageThreadCore.h`, `LowMemoryCore.h`, `FocusShareCore.h`,
  `HitTestCore.h`, `PageRootCore.h`, `A11yCore.h`, `InputCore.h`, `EditStateCore.h`, `ImeCore.h`,
  `PathTextCore.h`, `JsBridgeCore.h`, `HostThemeCore.h`, `MemoryReportCore.h`, `TooltipCore.h`, `PolledKeysCore.h`,
  `PageStackCore.h`, `CxxThrowCore.h`, and the page-core scripts (`GamepadScript.h`, `A11yScript.h`).
- `MlFileSystem`, the fonts loader, the CSP, the JS bridge, the page core, `views/`, `frontend/`, `examples/` pages.
- Every desktop tool under `tools/` (they run with no game). They remain the regression gates.
- The **shape** of `api/MagelightUI_API.h`: the ABI stays append-only, and only comments change (SKSE → F4SE).

---

## 2. Decisions needed before Phase 1

| # | Decision | Recommendation |
|---|---|---|
| D1 | Which Fallout 4 runtimes: Old-Gen 1.10.163, Next-Gen 1.10.984, Anniversary 1.11.x | Target the current runtime (Next-Gen/Anniversary through the F4SE Address Library). Add Old-Gen only if the chosen CommonLibF4 supports both from one binary at little cost. |
| D2 | Which CommonLibF4 fork | Choose in Phase 0.1. Requirements: **MIT** licence at the pinned commit (the same rule `ports/commonlibsse-ng/portfile.cmake` applies, because no GPL code goes into the plugin), Address Library support for D1's versions, and builds with VS 2026 + vcpkg. Pin it as an overlay port, as is done today. |
| D3 | Fallout 4 VR | Defer (section 1). Keep the VR sources in the tree but out of the build, so upstream VR fixes still merge. |
| D4 | Repository strategy | Convert in place on this branch (Fallout 4 only), but move engine calls behind a thin seam (`src/Game*.cpp/.h`, Phase 1.4). Then `Magelight.cpp` changes little compared with upstream, and upstream fixes to the game-agnostic logic keep merging. A single binary that targets both games is **not** recommended: 580 `RE::` uses in `Magelight.cpp` alone, and two engines' rules interleaved. |
| D5 | **Ultralight licence / DLL rename permission** | `build.ps1` says the written permission from Ultralight to rename and patch its DLLs is *the author's* (Severause's), and that other mods must not rename them. Before anything ships, confirm with the upstream maintainer and/or Ultralight that a Fallout 4 build may use the renamed runtime and is covered by the Free licence terms. Until then: development builds only, nothing published. |
| D6 | Product identity and version | Keep `Magelight.dll`, `Magelight_RequestApi`, and the manifest folder `Data/Magelight/<ModId>/`. Choose a version line (e.g. start at `0.1.0` for Fallout 4, or `1.10.0-fo4`) and say so in CHANGELOG. |
| D7 | How Papyrus receives host events | Fallout 4 has no SKSE-style `ModEvent`. Options: F4SE's external events (`RegisterForExternalEvent`, **verify** it exists and its signature), or a dispatcher that calls a registered script function. Choose in Phase 0.7. |

---

## 3. Inventory: everything Skyrim-specific

Line numbers are `src/Magelight.cpp` unless another file is named. The Fallout 4 counterpart is what we expect to
use, and Phase 0 confirms it.

| Area | Skyrim mechanism today | Where | Fallout 4 counterpart |
|---|---|---|---|
| Plugin entry | `SKSEPluginInfo`, `SKSEPluginLoad`, `SKSE::Init`, messaging listener | `src/main.cpp` | `F4SEPlugin_Query`/`F4SEPlugin_Load` (or the fork's declarative macro), `F4SE::Init` |
| Load-phase messages | `kInputLoaded`, `kDataLoaded`, `kPreLoadGame`, `kPostLoadGame`, `kNewGame` | `main.cpp:96-121` | F4SE's `kInputLoaded`, `kGameDataReady` (**verify**: the equivalent of kDataLoaded), `kPreLoadGame`, `kPostLoadGame`, `kNewGame` |
| Logging dir | `SKSE::log::log_directory()` → `My Games\Skyrim Special Edition\SKSE` | `main.cpp:68-74` | `F4SE::log::log_directory()` → `My Games\Fallout4\F4SE` |
| Game tasks | `SKSE::GetTaskInterface()->AddTask` via the pump | `MagelightGameTask.h` | F4SE task interface (**verify** that it exists in the fork, and on which thread it drains) |
| Trampoline | `SKSE::AllocTrampoline`, `write_call<5>` | `3242-3244` | `F4SE::AllocTrampoline`, `GetTrampoline()` |
| CommonLib | `RE/Skyrim.h`, `SKSE/SKSE.h`, overlay port `commonlibsse-ng` | `cmake/PCH.h`, `ports/`, `vcpkg.json` | `RE/Fallout.h`, `F4SE/F4SE.h`, new overlay port |
| Swapchain | `BSGraphics::Renderer::GetRendererDataSingleton()->renderWindows[0].swapChain` | `11970-11975`, `7009`, `8984-8986` (framebuffer RT) | `RE::BSGraphics::RendererData` (**verify** member names) |
| Engine end-of-frame hook | `RelocationID(75461, 77246) + 0x9`, `write_call` (the "engine"/"ui" composite) | `3235-3246` | Find the equivalent call in Fallout 4 (Phase 0.6), or ship Present-only first |
| Engine menus | `MagelightOverlayMenu`, `MagelightFocus` derive `RE::IMenu`; `static_assert(size == 0x40)` for the VR layout | `~2940-3200` | Fallout 4 `IMenu` / `GameMenuBase` (different layout and vfuncs) |
| Menu SWF | `Interface/magelightfocus.swf`, **ActionScript 2** (Scaleform for Skyrim) | `interface/`, `3099`, `3255` | Fallout 4's Scaleform uses **ActionScript 3**, so the SWF has to be rebuilt |
| Menu flags | `kPausesGame`, `kUsesCursor`, `kFreezeFrameBackground`, `kAssignCursorToRenderer`, `UI_MENU_Unk09`, input context `kMenuMode` | `3008-3011`, `3832`, `13176-13199` | Fallout 4's `UI_MENU_FLAGS` (has kPausesGame, kUsesCursor, kFreezeFrameBackground, kFreezeFramePause, kAssignCursorToRenderer: **verify**) |
| Cursor | `CursorMenu` vtable hooks: ProcessMessage (0x4), AdvanceMovie (0x5), PostDisplay (0x6); `MenuCursor` singleton; `_root` ActionScript 2 writes in `HideVanillaCursor` | `3700-3830`, `3934` | Fallout 4 `CursorMenu` / `MenuCursor` (**verify** vtable indices, and how the cursor movie hides in ActionScript 3) |
| Controls | `ControlMap::ToggleControls(UEFlag, enable, storeState)`, saved-copy tracking, `WatchFreeCameraCopy`, `PlayerCamera` | `4195-4270` (invariant 6) | `BSInputEnableManager` input-enable **layers** (**verify** the API). Layers should remove most of the saved-copy logic |
| Text entry | `ControlMap::AllowTextInput`, `textEntryCount` | `4491-4510`, `4817`, `MagelightApi4.cpp:1329` | Fallout 4's text-entry mode on `ControlMap` (**verify**) |
| Input sink | `BSInputDeviceManager` `BSTEventSink<InputEvent*>`, prepended GamepadSink | `~12300-12700`, `12968` | Fallout 4's input pipeline differs (`BSInputEventUser`/`BSInputEventReceiver`, MenuControls, PlayerControls). Phase 0.3, the biggest research item |
| Keyboard mute | `BSWin32KeyboardDevice` vtable Poll (0x2) skipped in UI mode | `12955-12960` (invariant 17) | `BSPCKeyboardDevice` Poll (**verify** class and index) |
| Gamepad codes | `SKSE::InputMap::GamepadMaskToKeycode`, `Gamepad::FromSkseKeycode` | `12663`, `GamepadCore.h` | F4SE's key codes for XInput buttons (**verify** the mapping) |
| Pause / freeze | `UI::numPausesGame`, `kFreezeFrameBackground` while paused | `4113-4146`, `13176-13199` (invariant 18) | Same idea; Fallout 4 also has `kFreezeFramePause` (**verify** behaviour) |
| World ready | `kPostLoadGame`/`kNewGame`, fallback when the player is in a loaded cell | `10326-10349` | Same messages, plus the same fallback |
| Menu names | `MainMenu`, `LoadingMenu`, `Console`, `HUDMenu`, `CursorMenu` | sinks, hotkey refusal (invariant 15), main-menu and loading pages (invariant 27) | Same names in Fallout 4 (**verify**). Add Fallout 4 menus that need refusal: `PipboyMenu`, `TerminalMenu`, `WorkshopMenu`, `LooksMenu`, `PowerArmorModMenu`, … |
| HUD message | `SendHUDMessage::ShowHUDMessage` | `4383`, `11653` | `RE::SendHUDMessage::ShowHUDMessage` (**verify** signature) |
| Demo data | `PlayerCharacter` + `ActorValue::kHealth` | `2461-2467` | Fallout 4's `ActorValue` singleton (`health` ActorValueInfo) |
| Sounds | `Skyrim.esm` SNDR FormIDs, `MagelightSoundTable.inc` (generated), `BSAudioManager::Play` | `src/MagelightSound.cpp` | `Fallout4.esm` UI sounds, regenerated table; play by form or `UIUtils::PlayMenuSound` (**verify**) |
| Papyrus | `RegisterFunction` with `StaticFunctionTag`, `SKSE::ModCallbackEvent` for events, `papyrus/Magelight.psc`, compiled with `TESV_Papyrus_Flags.flg` | `src/MagelightPapyrus.cpp`, `build.ps1:312-359` | Fallout 4 `BindNativeMethod` style, no ModEvents (D7), Fallout 4 compiler + `Institute_Papyrus_Flags.flg`, base sources from `Data\Scripts\Source\Base` |
| Paths | `Data/SKSE/Plugins/Magelight`, `My Games\Skyrim Special Edition\SKSE\Magelight.json` | `5681`, `main.cpp:73`, settings loader | `Data/F4SE/Plugins/Magelight`, `My Games\Fallout4\F4SE\Magelight.json` |
| Module names | `SkyrimUpscaler.dll`, `SimpleIME.dll`, `NvPresent64.dll` | `3212`, `4745`, `11802-11805` | Fallout 4 equivalents (Phase 8), drop SimpleIME |
| Platform log | "Skyrim SE/AE/VR x.y.z, SKSE a.b.c" | `MagelightSysInfo.cpp:162-169` | "Fallout 4 x.y.z, F4SE a.b.c" |
| VR | `src/MagelightVR/*`, ~25 `REL::Module::IsVR()` branches, OpenVR device enums | many | Compiled out (D3) |
| Staging / packaging | `stage\SKSE\Plugins`, `Scripts\Magelight.pex`, `Interface\magelightfocus.swf`, Steam discovery of "Skyrim Special Edition" | `build.ps1`, `tools/check_stage.ps1`, `tools/package.ps1`, `.github/workflows/ci.yml` | `stage\F4SE\Plugins`, Fallout 4 discovery (`MAGELIGHT_FO4_DIR`) |
| In-game test kits | `MgStackTest`, `MgLoadTest`, `tools/*/ingame` (SKSE plugins) | `tools/` | Port to F4SE |
| Docs / packages | SKSE, Skyrim and Papyrus wording; `packages/*` README and template text | `docs/`, `README.md`, `CLAUDE.md`, `packages/` | Rewrite for Fallout 4 |

---

## 4. Phases

Each phase ends with a check that can be run. Nothing moves to the next phase until that check passes. In-game
checks run on the runtimes chosen in D1, with `pageThread` on and off.

### Phase 0: research spikes (no product code)
Write the findings into `docs/FO4_RESEARCH.md` as we go. Each spike is a throwaway plugin or reading of
CommonLibF4 / F4SE sources.

0.1 **Toolchain.** Shortlist CommonLibF4 forks and check licence, Address Library support for D1, and maintenance
state. Build a hello-world F4SE plugin with our vcpkg/Ninja/VS 2026 setup and load it on each target runtime.
→ Settles D1 and D2.

0.2 **Thread model probe** (most important). Hook Present and log thread ids against the main thread at: the
initial main menu, a loading screen, in game, the Pip-Boy, a terminal, and returning to the main menu. Invariants
1 and 27 depend on the answers:
- Is Present on the main thread in game?
- Does an engine thread present the first frames of the main menu?
- Are loading screens presented from another thread while the main thread loads?

Also check whether Fallout 4 has a fixed-size stack guarantee that affects the fiber / game-stack rules.

0.3 **Input pipeline map.** Find how a plugin sees every key, mouse and pad event before the game does:
- the event source or receiver to hook;
- whether a sink can be placed ahead of MenuControls/PlayerControls;
- the keyboard device class and its Poll vfunc;
- how other mods' dispatcher hooks are ordered;
- what Papyrus `OnKeyDown` (F4SE) listens to.

This decides how invariant 17 (a typed key exists nowhere else) is kept.

0.4 **Menus and cursor.** Build a minimal ActionScript 3 SWF (toolchain choice: Adobe Animate, Apache Flex
`mxmlc`, or JPEXS). Register a custom menu with kUsesCursor, open and close it, and observe CursorMenu, MenuCursor,
kAssignCursorToRenderer, pause, and the freeze flags. Find the CursorMenu vtable layout and how to hide its movie.

0.5 **Controls.** Use input-enable layers to turn off and restore controls, check how they combine with other
mods' layers, and check the free camera.

0.6 **Composite hook.** Find Fallout 4's UI render pass / end-of-frame call, the counterpart of `75461/77246 + 0x9`.
If none is found quickly, release with Present-only compositing (`compositeMode "present"`) and come back in
Phase 8.

0.7 **Papyrus.** Native binding in the chosen fork, a global native script, and event delivery to scripts (D7).
Compile a test `.psc` with the Fallout 4 compiler from the command line.

0.8 **Sounds, HUD and text entry.** How to play a UI sound, the vanilla UI sound list in `Fallout4.esm`, the HUD
message API, and the text-entry flag.

**Exit:** every **(verify)** in section 3 is confirmed or corrected in `docs/FO4_RESEARCH.md`, and D1–D7 are
decided.

### Phase 1: build system and an inert plugin
1.1 Replace the overlay port with the chosen CommonLibF4 (pinned commit and SHA, licence note in its
`portfile.cmake`). Update `vcpkg.json` and `cmake/PCH.h`.

1.2 `CMakeLists.txt`: drop the VR sources from the build (option `MG_VR OFF`), keep the targets, and update the
version (D6).

1.3 `build.ps1`:
- stage `F4SE\Plugins\Magelight\…`;
- find the Fallout 4 Papyrus compiler through Steam's library folders / `MAGELIGHT_FO4_DIR` with
  `Institute_Papyrus_Flags.flg`;
- update the stage-cleanup paths.

Update `tools/check_stage.ps1`, `tools/package.ps1` and the CI workflow to match.

1.4 **The game seam.** Add `src/Game.h` + `src/GameFO4.cpp`: one function per engine operation that the host uses
(get the swapchain, open/close the focus menu, suspend/restore controls, the text-entry flag, is-menu-open,
world-ready, HUD message, play sound, …). `Magelight.cpp` calls the seam instead of `RE::`, which keeps its diff
against upstream small. Stub everything that is not needed yet.

1.5 `main.cpp` → the F4SE entry, logging, messaging. `MagelightGameTask.h` → the F4SE task interface.
`MagelightSysInfo.cpp` → Fallout 4 / F4SE version line.

**Exit:** `build.ps1` builds on VS 2026, and `check_stage.ps1` passes. That includes the "host loads with the
runtime out of reach" test (invariant 3). Fallout 4 loads the plugin, it writes `Magelight.log`, `PreloadRuntime`
succeeds, and it stays inert without crashing.

### Phase 2: rendering
- Swapchain from the renderer data, the Present hook (`InstallHook`), and the late-present logic.
- World-ready from F4SE messages plus the loaded-cell fallback.
- Ultralight creation; `PageThread::Decide` (including the ENB / replaced-`d3d11.dll` check); the fiber path with
  `pageThread` false.
- Draw at Present only. "ui" and "engine" composite modes are off until Phase 8.
- Apply what Phase 0.2 found: if the thread model differs from Skyrim, change the `s_mainThreadId` gate and record
  the difference in CLAUDE.md before going on.

**Exit:** with `demoViews`, the badge and app pages draw in game:
- across new game, save/load, quit to main menu and load again, and alt-tab;
- with `pageThread` on and off, and `forceCpu`;
- the log is clean and `fiber-gc-test --thread` still passes.

### Phase 3: UI mode, menus and cursor
- Rebuild `magelightfocus.swf` in ActionScript 3. Port `MagelightFocus` and `MagelightOverlayMenu` to Fallout 4's
  menu class (check sizes against the Fallout 4 layout).
- MenuCursor driving, the CursorMenu hooks (pin, hide in AdvanceMovie), `ConfineCursor`, and `ForceExitUIMode` at
  every load boundary.
- Controls through an input-enable layer. Rewrite invariant 6: the saved-copy and `WatchFreeCameraCopy` logic is
  probably no longer needed, but confirm before deleting it.
- Pause and world freeze (invariant 18 rewritten for Fallout 4's flags; never freeze over a running game).
- `EndControlsHold` for the closing press.

**Exit:** the toggle key opens and closes a page, and the mouse clicks and hovers. Game controls are suspended and
then restored, including when another mod has its own layer turned off. Pause works, Escape closes, the vanilla
cursor does not show through and is not rebuilt, and opening the Pip-Boy, a terminal or the console over a page
behaves sensibly.

### Phase 4: keyboard, text and IME
- The window procedure path (WM_KEYDOWN/WM_CHAR) and the keyboard device mute (invariant 17).
- The text-entry flag and the polled-keys filter (user32 hooks are game-agnostic; check the module-path rule
  against `F4SE\Plugins`).
- Hotkey refusal (invariant 15) with Fallout 4's menu list.
- IME: game-agnostic apart from SimpleIME detection, which is removed.

**Exit:** typing into a page field never triggers a game or mod bind (Tab/Pip-Boy, `~` console, quick-save, an
F4SE mod's hotkey, Papyrus `OnKeyDown`). Ctrl/Shift combinations work. A Japanese IME composes, with the candidate
box drawn by the page core.

### Phase 5: gamepad
- Place GamepadSink according to Phase 0.3, map F4SE key codes in `GamepadCore.h`'s adapter (the core itself
  stays engine-free), and route the B close.
- Port `s_heldPad`, the held-button hold.

**Exit:** `tools/gamepad-test` and `gamepad-page-test` still pass. In game an XInput pad moves focus on a
gamepad-enabled page, while it holds the pad the game never sees a press, and the closing B does not reach the game.

### Phase 6: main-menu and loading-screen pages
- Adapt `StartsAtMainMenu`, `MainMenuAskOpens` / `s_mainPresenting`, and `LoadingScreenFrame` to the threads found
  in Phase 0.2, and to `s_presentMutex`.

**Exit:** a `mainMenu` page and a `loadingScreen` page each work with the page thread on. With it off, they are
correctly not offered. Nothing draws from a thread that must not touch Ultralight.

### Phase 7: Papyrus, manifest, sounds and messages
- Rewrite `papyrus/Magelight.psc` for Fallout 4 (same functions where possible), port the natives, and implement
  event delivery (D7).
- Port `MagelightSound.cpp` and regenerate the sound table from `Fallout4.esm`. HUD messages. The version-gate page
  text. Manifests: only the docs change.

**Exit:** a script-only example mod (manifest + `.psc`) can create a view, receive DOM-ready and JS events, call
into the page, and play a vanilla UI sound.

### Phase 8: composite modes and compatibility
- The engine end-of-frame hook (from Phase 0.6), the UI-pass composite, and engine mode.
- Compatibility pass: ENB, ReShade, Fallout 4 upscaler / frame-generation mods (replace the Skyrim module names),
  NVIDIA Smooth Motion, Steam/RTSS overlays, borderless vs fullscreen, and resolution changes.

**Exit:** a compatibility table in `docs/TROUBLESHOOTING.md`, and every listed combination draws or is refused with
a log line.

### Phase 9: hardening and tests
- Port the in-game kits (`MgStackTest`, `MgLoadTest`, `tools/pageroot-test/ingame`, `tools/a11y-test/ingame`) to
  F4SE.
- Run every desktop tool (all should pass unchanged, including with `MG_PAGE_FIBER=1` and `MG_PAGE_THREAD=1`).
- Low-memory guards: tune for Fallout 4's memory profile (heavy texture mods) and check `lowMemoryFloorMB`
  defaults.
- Soak: a two-hour session, 50 save/load cycles, many views, and hibernation.

**Exit:** every in-game kit passes on each D1 runtime, and there are no faults in the soak logs.

### Phase 10: docs, header and release
- `CLAUDE.md`: rewrite the changed invariants (table in section 5) and the build/deploy section.
- `docs/*`, `README.md`, `CONTRIBUTING.md`, `RELEASING.md`, `api/MagelightUI_API.h` comments, the `packages/`
  wording, and CHANGELOG.
- Run `/code-review` over the branch. `tools/check_abi.py` must pass with no ABI change.
- Release only after D5 is settled.

### Phase 11 (optional, later): Fallout 4 VR
- F4SEVR, CommonLibF4 VR support, bringing back the VR presenter, and Fallout 4 VR's controller devices.

---

## 5. Invariants: what the port does to each (CLAUDE.md numbering)

| Invariant | Effect |
|---|---|
| 1 One Ultralight thread / fiber / VM lock | **Re-verify** with Phase 0.2's findings. The Ultralight-side rules are unchanged. |
| 2 Callbacks on the render thread, GameTask | Rename to F4SE. The pump stays. |
| 3 Namespaced runtime | Unchanged technically. **D5** (permission) applies. |
| 4, 5 Platform code, own FileSystem | Unchanged. |
| 6 Mouse, controls suspend/give-back | **Rewrite** for input-enable layers and Fallout 4's MenuCursor. |
| 7 Own engine menu, CursorMenu | **Rewrite** (ActionScript 3 movie, Fallout 4 vtables, cursor pin). |
| 8–14 | Unchanged (VR parts dormant). |
| 15 Hotkeys never over game input | **Rewrite** the menu list for Fallout 4. |
| 16 Load-listener reentrancy | Unchanged. |
| 17 Typed keys exist nowhere else | **Rewrite** for Fallout 4's input chain and keyboard device. |
| 18 World freeze lives with the pause | **Rewrite** for Fallout 4's freeze flags. |
| 19–26 | Unchanged (VR keyboard parts dormant). Re-run their tools. |
| 27 Page thread, main-menu and loading pages | **Re-verify** with Phase 0.2's findings, Fallout 4 ENB, and the end-of-frame site. |
| 28 Low memory | Rules unchanged. **Re-tune** the numbers. |
| 29–32 | Unchanged (pure WebKit / page behaviour). |

---

## 6. Risks

1. **The thread model differs from Skyrim** (Phase 0.2). If Present, loading screens or the main menu run on
   different threads, invariants 1 and 27 need rework before anything else. That is why this is the first spike.
2. **Input containment** (invariant 17) depends on finding a point ahead of every other consumer in Fallout 4's
   input chain. It is the hardest part to get fully right.
3. **CommonLibF4 coverage gaps.** Some types (CursorMenu internals, input-enable layers, menu layouts) may need
   reverse engineering or local definitions in the seam.
4. **ActionScript 3 SWF.** A new authoring toolchain that the repo does not have today. Keep the SWF tiny and
   commit its source.
5. **Several runtimes.** Next-Gen/Anniversary and Old-Gen differ in addresses and sometimes layouts. Each hook
   needs a byte check, as `InstallEngineEndHook` does today, so that a mismatch turns a feature off rather than
   crashing.
6. **Licence / permission** (D5) can block a release regardless of the code.
7. **Upstream drift.** The Skyrim repo keeps moving. The seam (1.4) keeps merges cheap. Merge upstream `main` at
   the end of each phase, not at the end of the project.
8. **No Fallout 4 consumer yet.** Use the examples (`Magelight.CppPanel`, `ReactConfig`, a Papyrus example) as the
   stand-in consumer for every in-game check.

---

## 7. Rough size

| Phase | Size | Notes |
|---|---|---|
| 0 Research | M | Mostly in game with throwaway plugins. Decides the size of everything else. |
| 1 Build / inert plugin | M | Port, scripts, seam, entry point. |
| 2 Rendering | M | Small if the thread model matches. L if not. |
| 3 UI mode / menus / cursor | L | ActionScript 3 SWF, menus, controls rewrite. |
| 4 Keyboard / text | M | |
| 5 Gamepad | M | |
| 6 Main-menu / loading pages | S–M | Depends on Phase 0.2. |
| 7 Papyrus / sounds | M | |
| 8 Compatibility | M | |
| 9 Hardening | M | |
| 10 Docs / release | M | Many docs. |
