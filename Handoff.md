# Handoff: Fallout 4 port, updated 2026-12-05 (end of day)

Read this first, then `PortingPlan.md` (the plan and decisions D1–D7) and `docs/FO4_RESEARCH.md` (what each
spike found). The project rules are in `CLAUDE.md`.

## Where we are

**Phase 0 (spikes 0.1–0.8), Phase 1 and Phase 2 (rendering) are done.** Phase 2's exit was met on 2026-12-05 for
the badge: it draws in game across load, New Game, quit to the main menu and load again, and alt-tab, with the
page thread on (async GPU), off (the fiber) and with `forceCpu`; the log is clean. The app page waits for UI mode
(Phase 3), as the exit's split allowed.
**Phase 3 (UI mode, menus and cursor) is done** (2026-12-06): every exit item ran in game but a menu opened by a
script over an open page, which cannot be made by hand while the keyboard is muted. See "Phase 3 (done)" below.
**Phase 4 (keyboard, text and IME) is done** (2026-12-06), with the Japanese IME not run (no IME installed; the
user chose to skip it). See "Phase 4 (done)" below. **Phase 5 (gamepad) is deferred**: the user has no controller,
spike 0.3 never ran one, and the pad stage sees every pad event, so it waits for a real XInput pad rather than
being ported blind. **Phase 6 (main-menu and loading-screen pages) is done** (2026-12-06); see "Phase 6 (done)" below. Next: Phase 7
(Papyrus, manifest, sounds and messages).

### Phase 6 (done 2026-12-06)

- No host change was needed for the pages: the rules key on thread identity and the menu events. Run with the deployed
  Badge manifest edited (F7 panel `mainMenu`, F6 badge `loadingScreen`; the repo's is unchanged), page thread on:
  the badge stays off the main menu; F7 opens, types and closes over the main menu; the badge draws on the loading
  screen from the loading thread ("the loading screen (thread N) draws 1 loading-screen view(s)") and stays after;
  New Game's first load shows no badge until the intro (no LoadingMenu there, 0.2). With `pageThread` false both
  are refused ("needs the page thread: it stays off this session"), F7 does not open at the main menu, the badge does
  not draw on the loading screen.
- **Found and fixed:** F4SE drains its task queue on other threads (kPre/PostLoadGame in a quick load, and the
  host's own posts in play, which is why "UI mode ON" logged on job threads in earlier runs). `Game::AddTask` holds
  a task that runs off the main thread and `Game::RunHeldTasks` runs it at the next main-thread frame (CLAUDE.md
  invariant 2). Run with it: quickload, then F7 open, type and close, fine.
- The deployed test settings were put back: `Magelight.json` `{ "demoViews": true }`, the repo's Badge manifest.

### Phase 4 (done 2026-12-06)

- The keyboard mute, the window path and the closing key came in Phase 3 (see below).
- `TextEntryCount` / `SetTextEntry`: ControlMap (4799307) byte `+0x140`, moved as SetTextEntryMode does (no AE id;
  0.8). The host raises it for the whole of UI mode; on Fallout 4 that also stops the game's keyboard controls.
- The polled-keys rule (`Input::IsForeignPluginPath`) takes `F4SE\Plugins` as well as `SKSE\Plugins`, outside the
  `Magelight\` runtime folder. `tools/input-test` was not re-run for it.
- Run 2026-12-06: typing in the F7 panel reached nothing in the game; Tab, `~`, F5, F9 and Home (AAF's default key)
  stayed out; Ctrl+A, Shift selection, copy and paste and capitals worked; all came back after the close. Home with
  no page open is the example drawer's own binding, which takes it from AAF (`Magelight.json` `hotkeys` rebinds it).
- Not run: the Japanese IME (the exit's last item; the IME code is game-agnostic but for SimpleIME's detection,
  which is Skyrim's and does nothing here), a plugin's polled read hidden (no polled-key line in the log: nothing
  polled during UI mode), Papyrus `OnKeyDown` (the Papyrus tier is Phase 7).

### Phase 3 (done 2026-12-06)

In game and working (runs of 2026-12-05):
- **3a menus:** `MagelightFocus` (depth 18, kBasicMenuNav) and the overlay are the game's IMenu with copied vtables
  and the generated AS3 `interface/fo4/magelightfocus.swf` (`make_magelightfocus.py`). The menu stack names them by
  their `menuName` field (+0x50): their RTTI class reads `IMenu`, which made the host re-show a focus menu that was
  open.
- **Input stages:** the pad stage runs inside `MenuControls`' PerformInputProcessing (vtable 897854 slot 0) before
  it, the main stage after `PlayerControls`' (1410640 slot 0). Virtual keys become the host's scancodes in the seam;
  `MapVirtualKey` gives the navigation keys their keypad codes (Page Up read 0x49), so the extended ones are listed.
  Page Up, Home, F6, F7 hotkeys work; clicks, hover and typing reach the pages.
- **Cursor:** MenuCursor's position (+0x24 / +0x28, back-buffer pixels) is read and written. The game's cursor is
  hidden in CursorMenu's AdvanceMovie (245579 slot 4) with `menuCanBeVisible`. MenuCursor does not move under the
  mouse while ours is up, so the host integrates raw deltas ("MenuCursor stalled"). Its scale grew at every entry
  (2.35, 3.50, 4.47), learned from MenuCursor's jump when its menu opens: the host now learns only from movement,
  and Fallout 4 starts at `Game::DefaultCursorDeltaScale` 2 (1 was a little slow; 2 feels right, 2026-12-06).
- **Toggle key gated:** Page Up asks `Api4::EngineBlocksHotkey` before it opens (it opened over the Pip-Boy); shared
  host code, so Skyrim's toggle key is gated too. CLAUDE.md invariants 6, 15, 17 and 18 have Fallout 4 notes.
- **Keyboard mute:** `BSPCKeyboardDevice::Poll` (553595 slot 1) is skipped while UI mode is on and after it until no
  key is down (1.5 s cap). The toggle key closes from the window path (`PeekHotkey`, shared host code), since the
  muted stage never sees it.
- **The closing key:** a key pressed and released inside the mute is not always dropped by the device (0.3b's "net
  change" does not hold for a tap released just before Poll resumes): it came out as press + release, `Pause` /
  `Cancel`, and opened the Pause Menu. A keyboard press in the first 300 ms after the mute, and its release, are
  taken out in the pad stage. Every such event was the queue's head, and zeroing a head (value 0, held 0) is still
  acted on: a taken-out event's type is now set to kNone (7), which fixed it. This applies to every event the host
  consumes.

- **Controls (3c):** one `BSInputEnableManager` layer (0.5), taken at the first hold and kept, turns off
  movement, look, activate, menu, POV, sneak, Pip-Boy, zoom, jump, VATS (and fighting without a focus menu); the
  give-back turns on exactly those. Run 2026-12-05: attack and zoom stopped under a page, everything came back after
  Escape and after quick F7 toggles. A load with a page open cannot be made by hand (F9 and the console are keys the
  mute keeps from the game, as it should); `ForceExitUIMode` at the load boundary and the load's own layer reset
  (0.5) cover it. Another mod's layer was checked in 0.5, not again here.

- **Pause and freeze:** `PauseCount` reads `UI +0x1E0`; the open focus menu's pause and freeze flags change in
  place with their UI counts (`+0x1E0`, `+0x1EC`) moved by hand. A manifest view's `freezeWorld` (new, documented in
  MANIFEST.md, shared with Skyrim) calls `SetViewFreezeWorld`. Run 2026-12-05 with the deployed Badge manifest edited
  (F7 `hotkeyPause` + `freezeWorld`, Home `hotkeyPause`; the repo's manifest is unchanged): pause alone stops the
  world, the freeze shows a blurred still frame, the exit drops the freeze in place (count 1 -> 0) before the menu
  closes, five open/close cycles, no hang. Not exercised: a pause changed in place on an open page (no caller on
  Fallout 4 until the Papyrus tier or a test plugin).

- **Other menus:** Fallout 4's input menus mostly do not pause, so hotkeys are also refused while any menu with
  kUsesMenuContext is open (`Game::InputMenuOpen`; Magelight's, CursorMenu and MainMenu excepted; Skyrim answers
  false). Run 2026-12-06: F7 refused over the Pip-Boy, a terminal, a container and the console, and opens in play.
  The host's toggle key (Page Up) is not gated (ToggleVisible, as on Skyrim) and opens over the Pip-Boy. A menu
  opened over a page can only come from a script while the keyboard is muted: not tested by hand.
  Flags seen (first-seen log): HUDMenu 0x80C840, ButtonBarMenu 0x84CD44, FaderMenu 0x842, VignetteMenu 0x840,
  CursorMenu 0x2800840 (none with 0x8); PipboyMenu 0xACA145 d8, ContainerMenu 0x80DA54C d6, PauseMenu 0x84C8E5D
  d11, Console 0x8C7 d19, MainMenu 0x80C8ECD d14, LoadingMenu 0x8AC1 d14, MagelightFocus 0x84C d18.

Not done in Phase 3 (carried): a menu opened by a script over a page (the cursor pin, `InstallCursorPin`, is still a
stub; the AdvanceMovie hide covers a reopened CursorMenu); `EndControlsHold` is VR / gamepad only and waits for the
pad (Phase 5); a pause changed in place on an open page has no caller on Fallout 4 yet. `views/config` (the React
example) needs Node.js, which is not installed here.

### Phase 1 (done 2026-12-05)

- **The seam** (`docs/FO4_SEAM.md`): `src/Game.h` is the engine-free interface (`Game::` what the host asks,
  `GameHost::` what the engine reports). `Magelight.cpp` and the other shared files make no engine call
  (`python -I tools/engine_uses.py src/Magelight.cpp` reports 0) and get the extender only through `src/GameLog.h`
  (`MgLog::` is the logger).
- **The build is Fallout 4's:** CommonLibF4 through `ports/commonlibf4`; PCH = `F4SE/F4SE.h` + `REL/REL.h` only.
  Built files: `src/MainFO4.cpp` (F4SE entry, AE 1.11.240 only), `src/GameFO4.cpp` (the seam),
  `MagelightPapyrusFO4.cpp` and `MagelightSoundFO4.cpp` (stubs, Phase 7), `MagelightVRStub.cpp` (dormant).
  The Skyrim originals (`main.cpp`, `GameSkyrim.cpp`, `MagelightPapyrus.cpp`, `MagelightSound.cpp`,
  `src/MagelightVR/`) stay in the tree unbuilt so upstream changes still merge.
- **Staging:** `build.ps1` stages `F4SE\Plugins\Magelight.dll` + `F4SE\Plugins\Magelight\` (runtime). No
  `Interface\` (Skyrim's AS2 movie is useless here; the AS3 one is Phase 3). Papyrus runs Fallout 4's compiler
  (object name `Magelight`, through `cmd` so its stderr does not stop PowerShell); it fails until Phase 7 flags the
  script `Native`, which is only a warning. `check_stage.ps1` (passes) defers the movie and the .pex;
  `package.ps1` uses the F4SE paths.
- **Lessons:** `F4SE::Init` must run before `log_directory()` (it supplies the `Fallout4` folder name; without it the
  log could not open and `report_and_fail` ended the game). `build.ps1` touches `src\MainFO4.cpp` to force a relink.

### Phase 2 (done 2026-12-05)

Done and run in game (commit `c02889a`):
- **F4SE messages on the main thread.** `kGameDataReady` (10), `kPreLoadGame` (2) and `kPostLoadGame` (3) arrive on
  other threads (each logs "came on thread N; handled on the main thread"); `MainFO4.cpp` runs them through F4SE's
  task queue, which ran them on the main thread (the hook installed on main 22888). `kPreLoadGame`'s
  `ForceExitUIMode` therefore runs *after* the load: harmless now, **Phase 3 must decide** whether the pre-load exit
  can wait.
- **Renderer** (`GameFO4.cpp`): the window-0 swapchain and the device from RendererData (2704429, +0x58+0x18 and
  +0x48), each checked as a live COM interface, every read SEH-guarded. Present hooked in `dxgi.dll` (3440x1440,
  format 28, 2 buffers). `FramebufferRtv()` is null (the UI-pass and engine composites are Phase 8); composite
  `auto` draws at Present.
- **Menu stack** (`GameFO4.cpp`): UI (4796314) +0x190, each menu named by its RTTI class (image base from the COL's
  pSelf, so any module's class works). `IsMenuOpen` / `MenuStack` are real; `depth` is 0 (Phase 3).
- **Defaults that ran:** `pageThread` on, `pageGpu` async (page thread 4172 owns Ultralight; GPU path). Present cost
  about 0.10 ms a frame, the page thread about 0.2 ms. The loading thread's frames are skipped ("frame on foreign
  thread", as designed; loading-screen pages are Phase 6).

**Correction (user, 2026-12-05): the badge shows over the Main Menu.** It must not: with the page thread on, a
view that is not a main-menu page waits for the first in-game frame and is never drawn over the main menu
(invariant 27, `PageThread::ViewShowsNow`). The 21:55 log shows two causes, and both must be fixed:
1. **A Pre/PostLoadGame pair at the main menu.** Right after kGameDataReady, F4SE sent message 2 then 3, 33 ms
   apart, on thread 10800, with the Main Menu up and no load (the real load came at 21:56:18, its 3 at 21:56:26).
   The kPostLoadGame task called `NotifyWorldReady`, so the first main-thread frame set `s_viewsReleased` and both
   views loaded at the main menu. Unknown yet: which call sends it (the game, or a mod in the load order), and
   whether the pair's success flag is false. Fix: log what each message carries (kPreLoadGame's save name,
   kPostLoadGame's success bool, which F4SE passes in the pointer as with kGameDataReady); ignore a failed load; and
   do not take world ready while the Main Menu is open (the kPostLoadGame task runs on the main thread, where
   `Game::IsMenuOpen(kMain)` reads the stack; if a real load can still have it open there, hold the ready as pending
   and let the frame loop's fallback block take it once the Main Menu is gone).
2. **`s_mainMenuOpen` is never set on Fallout 4.** Only `GameHost::OnMenuOpenClose` writes it (and
   `s_loadingMenuOpen`), and `Game::InstallMenuEvents` is still `NotYet` in `GameFO4.cpp`. So even with world ready
   right, a quit to the main menu would keep drawing the badge. Fix: a `BSTEventSink<MenuOpenCloseEvent>` on the UI
   singleton's `BSTEventSource<MenuOpenCloseEvent>` at `UI +0x008` (CommonLibF4's layout; `+0x190` already checked on
   AE, so the bases before it are very likely the same; verify by reading the source's sink array). Registering it
   runs `BSTArray::push_back` on the game heap, which works on AE through overlay patch 0003. The events come on
   job threads (0.4); the host already expects that. This pulls one piece of Phase 3 forward into Phase 2.
**Fixed and run in game (2026-12-05, commits `abda524`, `0b79a8e`):**
- The sink registered after 7 others (F4SEOpenCloseHandler, MenuTopicManager, PlayerControls, MultiActivateManager,
  MainMenu, MenuEventHandler@GameScript, PlayerCharacter): the layout at `UI +0x18` is right. The menus already open
  at kGameDataReady (FaderMenu, MainMenu, ButtonBarMenu, CursorMenu) are reported from the stack.
- The main-menu pair is F4SE's report of a failed load of the exit save (`Exitsave0_...`, success false), now ignored.
- **kNewGame comes with the Main Menu still open.** The ready is held (`Magelight::HoldWorldReady`) and FrameWork
  takes it once the Main Menu and the Loading Menu are closed (about 21 s later, after the intro). The first try
  re-posted itself as an F4SE task and hung the game: **F4SE drains its task queue until it is empty, so a task must
  never post itself again.**
- Seen by the user: the badge hidden at the main menu, shown after a load and after New Game, hidden after quit to
  the main menu, shown again after the next load. No stall on the first page frame in this run.

Phase 2's exit (`PortingPlan.md`):
- ~~`"pageThread": false`~~ **done 2026-12-05**: pages on the 8 MB fiber of the main thread, the VM lock taken; load,
  alt-tab, quit to the main menu, load, New Game; no stall, no error. The pages' first frames cost one 229 ms present
  there (the loads run in the game's frame; staggered as on Skyrim), then 0.2-0.3 ms a frame. With the page thread
  off the badge also shows over a return to the main menu and over the New Game intro: as designed (`ViewShowsNow`).
- ~~`"forceCpu": true`~~ **done 2026-12-05**: the CPU rasterizer on the page thread, which falls back from async to a
  deferred context (Direct3D emulates its command lists); load, alt-tab, quit to the main menu, load; no stall, no
  error. One 31 ms present right after the first load (the pages' first uploads), then about 0.13 ms a frame; the page
  thread's own worst frame was 220 ms while the pages loaded, which the game thread does not wait for.
- CLAUDE.md: **done**. Invariant 1 has a Fallout 4 paragraph (F4SE's messages off the main thread, world-ready
  only from a successful load or a kNewGame and never under the Main Menu, and: a task on F4SE's queue never posts
  itself again); invariant 2 notes F4SE's task queue and that the menu events can come on the UI's job threads.
- `tools/fiber-gc-test/build.bat`: **GATE PASS** (2026-12-05; unchanged SDK): crashes without the lock as it must, passes with it on CPU and GPU, and the page thread passes with and without it.

Carried into Phase 3 and later (not part of Phase 2's exit):
- The app page (`views/app`) needs UI mode: the exit's "badge and app pages draw" split, app with Phase 3.
- **One 1.7 s stall on the first page frame, seen once (the first run) and not since** (four runs, both page modes
  and `forceCpu`): the present thread was inside the AMD driver (`amdxx64.dll`) called from
  `MagelightGPU.dll+0x55F9 / +0x70E0 / +0xA97B`, i.e. the first replay creating its shaders / pipeline state. Likely
  a cold driver shader cache. If it comes back, warm the driver's state at render init instead of in the first
  shown frame.
- `PlayerInLoadedCell()` is still false, so the world-ready fallback is off; F4SE's kPostLoadGame / kNewGame
  arrived in every run so far. Needs the PlayerCharacter singleton and parent-cell / 3D-loaded offsets on AE.
- `GameIsPaused` / `PauseCount` / `TextEntryCount` still answer 0 (Phase 3; note the research says `UI +0x1E0`
  reads 1 for any cursor menu or the Loading Menu, so check what it really counts before using it as a pause).

| Spike | Status | Result in one line |
|---|---|---|
| 0.1 toolchain | done | alandtse/CommonLibF4 + our two overlay patches builds a plugin that loads on AE 1.11.240 |
| 0.2 threads | done | main thread presents in game and in menus; one loading thread presents loading screens |
| 0.3 / 0.3b input | done | mute = skip `BSPCKeyboardDevice::Poll` + keep `WM_CHAR` from the game; `MenuControls` is the first receiver |
| 0.4 menus and cursor | done | own menu on the game's IMenu + copied vtables; generated AS3 SWF; CursorMenu hides with `menuCanBeVisible`; UI messages run on job threads |
| 0.5 controls | done | one input-enable layer, gameplay 0xFE7 off; layers AND together; `tfc` forces past them; a load resets them |
| 0.6 composite hook | done | a `kCustomRendering` carrier's PostDisplay runs once a frame on the main thread with the back buffer bound (check it: once it was an HDR target) |
| 0.7 Papyrus | done | BindNativeMethod works on AE with port patch 0003; never include `RE/Fallout.h` (load-time OG ids); the game compiler runs from the command line |
| 0.8 sounds/HUD/text entry | done | `PlayMenuSound` by EditorID (case-insensitive); `ShowHUDMessage`; text entry = `ControlMap +0x140` count (no AE setter id), and it stops the game's keyboard controls |

## Decisions in force

- **D1:** AE 1.11.x first (1.11.240 on this machine); backwards compatibility in Phase 10b.
- **D2:** alandtse/CommonLibF4 (MIT) at `15f504ea`, through the vcpkg overlay port `ports/commonlibf4` with two
  patches: 0001 exact-match ID lookup and `try_id2offset`, 0002 AE runtime detection (`REL::Module::IsAE()`).
  Every address lives in our game seam with AE IDs, never in a library inline function. Fork alandtse in Phase 10b.
  Never use GPL code: libxse/commonlibf4 (after 40a93f69), commonlib-shared, LucaDotGit, Dear-Modding-FO4 and
  FalloutCascadia are all excluded. ianpatt/f4se is read for facts only, never copied.
- **D3:** VR deferred until the flat plugin is complete. **D4:** as recommended. **D5:** the user is in contact with
  Severause. **D6:** keep `Magelight.dll`, `Magelight_RequestApi` and the manifest folder; versions start at
  `1.10.0.0-fo4`. **D7:** deferred.

## How we work (from the user)

- Work on branch `fo4-port`. **Commit locally, never push** unless asked. `origin` is the user's fork
  (zekew11/MagelightUI) and `upstream` is Severause's: run `git remote -v` before any push.
- Commit messages: no double quotes; end with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.
- Spikes deploy into the MO2 mod **"Magelight FO4 Spikes"**
  (`%LOCALAPPDATA%\ModOrganizer\Fallout 4\mods\Magelight FO4 Spikes\F4SE\Plugins`), never the Steam Data folder.
  Deploy only with the game closed.
- Claude can't play the game: give the user a short numbered play script, then read the log yourself.
- The user handles outside contact (alandtse, Severause).

## Tools and paths

- **Build a spike:** `powershell -ExecutionPolicy Bypass -File spikes\fo4\build-spike.ps1 -Spike <dir> [-Deploy]`.
  It builds into `C:\b\fo4spike\<dir>`, uses vcpkg at `C:\vcpkg` and triplet `x64-windows-static`, and refuses to
  deploy while Fallout4 runs.
- **Spike logs:** `Documents\My Games\Fallout4\F4SE\MgSpikeNN.log`.
- **Game:** `E:\SteamLibrary\steamapps\common\Fallout 4\Fallout4.exe` (1.11.240), with F4SE 0.7.9.
- **Address Library:** `...\mods\Address Library for F4SE Plugins\F4SE\Plugins\version-1-11-240-0.bin`.
- **RTTI scanner:** `python -I spikes\fo4\tools\rtti_scan.py <exe> <bin> <regex> [--slots N]`. It lists class
  vtables with their AE IDs and slot targets, and is how the 0.3 vtable IDs were found. Use it next for CursorMenu
  and the other menu vtables. Scan the copy at `C:\Tools\ghidra-projects\Fallout4_1.11.240.exe`.
- **Ghidra 12.2** (`C:\Tools\ghidra_12.2_PUBLIC`) needs **JDK 25**, installed at
  `C:\Program Files\Eclipse Adoptium\jdk-25.0.5.10002-hotspot`; JDK 21 is not enough. Set `JAVA_HOME` to it for
  `analyzeHeadless`.
  - **The AE exe is analysed and saved** in project `C:\Tools\ghidra-projects\FO4AE` (2026-12-05, 29 minutes,
    4 CPUs, `GHIDRA_HEADLESS_MAXMEM=10G`). The default analysis dies with `OutOfMemoryError` in
    `AddressTableAnalyzer` (2 GB and 10 GB alike), so it ran with the pre-script that turns that analyzer off.
    To redo it: `analyzeHeadless.bat C:\Tools\ghidra-projects FO4AE -import C:\Tools\ghidra-projects\Fallout4_1.11.240.exe
    -overwrite -max-cpu 4 -scriptPath C:\Tools\ghidra-projects\scripts -preScript DisableAddressTables.java`
    (the script lives outside the repo).
  - Delete the stale `FO4AE.lock*` files if Ghidra complains.
- **Also installed:** JPEXS FFDec 26.6.0 (SWF editing), x64dbg, the Creation Kit, the Papyrus compiler and the base
  script sources.
- **Reference clones** were in the scratchpad, which is gone next session. Re-clone shallow if needed:
  - `alandtse/CommonLibF4` at `15f504ea`;
  - `ianpatt/f4se` (facts only);
  - powerof3's CommonLibF4 (MIT, AE IDs up to 1.11.169: hints only, verify in game).

## Deployed right now

The Phase 3 build (commit `7e33669`, built with `build.ps1 -Examples`) is in the MO2 mod "Magelight FO4 Spikes":
`F4SE\`, `Interface\` and `Magelight\` (the example manifest mods) are deployed.
`F4SE\Plugins\Magelight\Magelight.json` in that mod is `{ "demoViews": true }` (the runtime-dir fallback, used
because there is no `My Games\Fallout4\F4SE\Magelight.json`; keep test settings in the mod, not the Documents
folder; the `pageThread` false and `forceCpu` runs changed it there and it was put back). The user re-enabled the mod
in MO2 after recreating it; MO2 was running, so `modlist.txt` was not touched. Deploy = robocopy `C:\b\mgl\stage\F4SE`
into the mod's `F4SE` (exit code 1-3 is success), keeping that `Magelight.json`.

## More tools

- `spikes/fo4/tools/loadtime_relocs.py <include or src dir> [<AE bin>]`: every CommonLibF4 REL::Relocation built when
  the DLL loads, and which of their ids the AE bin lacks. Run it at every port bump; never include `RE/Fallout.h`.
- `spikes/fo4/0.7-papyrus/compile.ps1`: the game's Papyrus compiler from the command line (base sources from
  `Base.zip`, extracted to the build directory).
- `spikes/fo4/tools/xref_scan.py` (code that references a string, and the calls after it),
  `disasm.py` (capstone; install it in a venv outside the repo), `id_check.py` (ids across bins, prologue bytes).
  This is how the 0.4 addresses were found without Ghidra: start from a menu or class name string.

## Verified AE IDs (1.11.240)

| What | ID | How verified |
|---|---|---|
| RendererData singleton | 2704429 | 0.1, in game |
| UI singleton | 4796314 | 0.1, RTTI `UI` |
| UIMessageQueue singleton | 4796377 | 0.4, by use |
| Menu ids: RegisterMenu, AddMessage, LoadMovie, IMenu ctor/dtor, BSFixedString, ConsoleLog | see FO4_RESEARCH 0.4 | 0.4, in game |
| `BSPCKeyboardDevice` vtable (Poll = slot 1) | 553595 | 0.3b, hooked in game |
| `BSPCMouseDevice` / `BSPCGamepadDevice` / `BSPCVirtualKeyboardDevice` vtables | 506722 / 1194768 / 1474760 | 0.3, hooked |
| `UI` / `MenuControls` / `PlayerControls` vtables (PerformInputProcessing = slot 0) | 329855 / 897854 / 1410640 | 0.3, hooked |
| `PlayerCamera` receiver subobject vtable (+0x38) | 1571826 | 0.3, hooked |
| `CursorMenu` vtable / its +0x10 subobject | 245579 / 324946 | 0.4, hooked (slots 3, 4) |
| `MenuCursor` vtable / its +0x10 subobject | 4828645 / 4828646 | RTTI scan only |

Layouts confirmed on AE: RendererData (device +0x48, window 0 at +0x58: hwnd +0, swapChain +0x18);
`UI +0x190` menu stack (size +0x1A0, ordered by depth); `UI +0x1E0` is the pause count; `+0x1EC` / `+0x1F0` the
freeze-background / freeze-pause counts (0.4).

## Open items carried forward

- **Phase 3, from 0.4:**
  - drop flag bit 14 (`kDontHideCursorWhenTopmost`: no CursorMenu, mouse look stays on);
  - menu hooks run on job threads: nothing in them may assume the main thread;
  - the cursor pin against other menus over ours (console, Pip-Boy) is untested.
- **Phase 6, from 0.3:**
  - the `WM_CHAR` / `WM_SYSCHAR` block (expected, not run);
  - deduplicating presses (the main menu dispatches one queue twice);
  - stopping the game's twice-per-frame `ClipCursor` while a page holds the mouse;
  - a page's Tab against the game's Alt+Tab check;
  - the gamepad with a controller attached;
  - the rest of the virtual-key table (the hotkeys' extended keys are listed; the polled-keys rule and the
    manifest's key names still assume DirectInput scancodes).
- From 0.1: whether `F4SEPlugin_Query` is called on AE.
- Phase 8: re-check the stack guarantee with a crash logger (Buffout 4) installed.

## Commits on `fo4-port` (local only)

See `git log`. This session: the seam (`09a22b8` .. `365c524`), the switch (`42e0803`), the Init-before-log fix
(`2d783f9`), Phase 1 done (`bbdb912`), Phase 2's renderer and menu stack (`c02889a`), the menu events and the main-menu world-ready (`abda524`,
`0b79a8e`), the CLAUDE.md thread notes and Phase 2 done, and these handoffs.
