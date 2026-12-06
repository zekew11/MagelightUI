# Handoff: Fallout 4 port, updated 2026-12-05

Read this first, then `PortingPlan.md` (the plan and decisions D1–D7) and `docs/FO4_RESEARCH.md` (what each
spike found). The project rules are in `CLAUDE.md`.

## Where we are

**Phase 0 (research spikes) is done: 0.1 to 0.8. Phase 1 is done (2026-12-05): the plugin loads on AE 1.11.240,
writes `Magelight.log`, preloads the Ultralight runtime and the GPU backend from `Data\F4SE\Plugins\Magelight`, and
stays inert through a save load, no crash. Phase 2 (the renderer) is next.**

### Phase 1 progress

- **The seam (1.4), done in Skyrim first** (`docs/FO4_SEAM.md`): `src/Game.h` is the engine-free interface
  (`Game::` what the host asks, `GameHost::` what the engine reports). `src/GameSkyrim.cpp` implements it over
  CommonLibSSE-NG as a temporary scaffold. `Magelight.cpp` and the other shared files make no engine call
  (`python -I tools/engine_uses.py src/Magelight.cpp` reports 0) and get the extender's headers only through
  `src/GameLog.h` (`MgLog::` is the logger). Each area was built against Skyrim and committed; the build passes
  `tools/check_stage.ps1`. Not run in Skyrim (no Skyrim test here), and it does not need to be: GameFO4.cpp replaces it.
- **Per-game files:** `main.cpp`, `MagelightPapyrus.cpp`, `MagelightSound.cpp`, `GameLog.h`, `cmake/PCH.h`,
  `GameSkyrim.cpp`.
- **The switch (done, built, `check_stage.ps1` passes):** the build is Fallout 4's now (CommonLibF4 port in
  `vcpkg.json`, PCH = `F4SE/F4SE.h` + `REL/REL.h`). Built instead of the Skyrim files, which stay in the tree unbuilt
  for upstream merges: `src/MainFO4.cpp` (F4SE entry, AE 1.11.240 only, log `My Games\Fallout4\F4SE\Magelight.log`),
  `src/GameFO4.cpp` (real: tasks, IsVR false, `ExtenderFolder` "F4SE"; everything else answers "not available" and
  logs once which phase brings it; `SwapChain()` is null, so no Present hook), `MagelightPapyrusFO4.cpp` and
  `MagelightSoundFO4.cpp` (stubs, Phase 7), `MagelightVRStub.cpp` (dormant). `build.ps1` stages `F4SE\Plugins`, no
  `Interface\` (the AS3 movie is Phase 3), and runs Fallout 4's Papyrus compiler, which refuses the script until
  Phase 7 flags it `Native` (a warning). `check_stage.ps1` defers the movie and the .pex.
- **In-game finding (the first run):** F4SE's messages do NOT come on the main thread as SKSE's do. Plugin load:
  main thread 25344. `kGameDataReady`: thread 15924. `kPostLoadGame`: thread 3560. So `OnF4SEMessage` must post the
  work that assumes the main thread (`InstallHook` reading the swapchain, `ForceExitUIMode`, `NotifyWorldReady`, the
  version gate) to the game's task queue, or check the thread, before Phase 2 makes any of it real (invariants 1, 2).
  Also: `F4SE::Init` must come before `log_directory()` (it names the folder from the save-folder name; the first
  build ended the game at load).
- **Next:** Phase 2 (the renderer through RendererData 2704429), starting with the message-thread fix above.
- **A baseline Skyrim build** lives in `C:\mgl` (vcpkg packages cached; a rebuild takes a few minutes).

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

The Phase 1 build (Magelight.dll 1.10.0 + the runtime under `F4SE\Plugins\Magelight`) is in the MO2 mod
"Magelight FO4 Spikes", recreated 2026-12-05 (the user had removed it; MgSpike08.dll is gone with it).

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
  - keep Escape from the game over a page (it opens the Pause Menu under ours);
  - drop flag bit 14 (`kDontHideCursorWhenTopmost`: no CursorMenu, mouse look stays on);
  - menu hooks run on job threads: nothing in them may assume the main thread;
  - the cursor pin against other menus over ours (console, Pip-Boy) is untested.
- **Phase 6, from 0.3:**
  - the `WM_CHAR` / `WM_SYSCHAR` block (expected, not run);
  - holding the Poll skip until the keys pressed during UI mode are up;
  - deduplicating presses (the main menu dispatches one queue twice);
  - stopping the game's twice-per-frame `ClipCursor` while a page holds the mouse;
  - a page's Tab against the game's Alt+Tab check;
  - the gamepad with a controller attached;
  - a virtual-key (not DirectInput) key table in the seam.
- From 0.1: whether `F4SEPlugin_Query` is called on AE.
- Phase 8: re-check the stack guarantee with a crash logger (Buffout 4) installed.

## Commits on `fo4-port` (local only)

See `git log`; the 0.4 work is the four commits after `53d6186`.
