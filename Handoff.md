# Handoff: Fallout 4 port, end of session 2026-12-03

Read this first, then `PortingPlan.md` (the plan and decisions D1–D7) and `docs/FO4_RESEARCH.md` (what each
spike found). The project rules are in `CLAUDE.md`.

## Where we are

**Phase 0 (research spikes): 0.1, 0.2 and 0.3 are done. Next is 0.4, menus and cursor.**

| Spike | Status | Result in one line |
|---|---|---|
| 0.1 toolchain | done | alandtse/CommonLibF4 + our two overlay patches builds a plugin that loads on AE 1.11.240 |
| 0.2 threads | done | main thread presents in game and in menus; one loading thread presents loading screens |
| 0.3 / 0.3b input | done | mute = skip `BSPCKeyboardDevice::Poll` + keep `WM_CHAR` from the game; `MenuControls` is the first receiver |
| 0.4 menus and cursor | **next** | needs a minimal ActionScript 3 SWF (JPEXS is installed) |
| 0.5 controls, 0.6 composite hook, 0.7 Papyrus, 0.8 sounds/HUD/text entry | not started | 0.7's event delivery is deferred by D7 |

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
  - A headless auto-analysis of the AE exe (project `C:\Tools\ghidra-projects\FO4AE`) was still running at the
    end of the session.
  - **Set `GHIDRA_HEADLESS_MAXMEM=10G`** first: with the default 2 GB heap the analysis dies with
    `OutOfMemoryError` in `AddressTableAnalyzer` (both 2026-12-03 and the first 2026-12-05 run did).
  - If the project won't open or looks unanalysed, re-run it:
    `analyzeHeadless.bat C:\Tools\ghidra-projects FO4AE -import C:\Tools\ghidra-projects\Fallout4_1.11.240.exe -overwrite -max-cpu 6`
    (about an hour or more).
  - Delete the stale `FO4AE.lock*` files if Ghidra complains.
- **Also installed:** JPEXS FFDec 26.6.0 (SWF editing), x64dbg, the Creation Kit, the Papyrus compiler and the base
  script sources.
- **Reference clones** were in the scratchpad, which is gone next session. Re-clone shallow if needed:
  - `alandtse/CommonLibF4` at `15f504ea`;
  - `ianpatt/f4se` (facts only);
  - powerof3's CommonLibF4 (MIT, AE IDs up to 1.11.169: hints only, verify in game).

## Deployed right now

`MgSpike03.dll` (0.3b, with the F7 mute toggle) is in the spikes mod. Remove it, or replace it with the 0.4 spike,
before the next run: F7 still cycles the keyboard mute.

## Verified AE IDs (1.11.240)

| What | ID | How verified |
|---|---|---|
| RendererData singleton | 2704429 | 0.1, in game |
| UI singleton | 4796314 | 0.1, RTTI `UI` |
| UIMessageQueue singleton | 4796377 | **unverified** (no vtable); check in 0.4 by use |
| `BSPCKeyboardDevice` vtable (Poll = slot 1) | 553595 | 0.3b, hooked in game |
| `BSPCMouseDevice` / `BSPCGamepadDevice` / `BSPCVirtualKeyboardDevice` vtables | 506722 / 1194768 / 1474760 | 0.3, hooked |
| `UI` / `MenuControls` / `PlayerControls` vtables (PerformInputProcessing = slot 0) | 329855 / 897854 / 1410640 | 0.3, hooked |
| `PlayerCamera` receiver subobject vtable (+0x38) | 1571826 | 0.3, hooked |
| `CursorMenu` vtable / its +0x10 subobject | 245579 / 324946 | RTTI scan only |
| `MenuCursor` vtable / its +0x10 subobject | 4828645 / 4828646 | RTTI scan only |

Layouts confirmed on AE: RendererData (device +0x48, window 0 at +0x58: hwnd +0, swapChain +0x18);
`UI +0x190` menu stack (size +0x1A0); `UI +0x1E0` menuMode (plausible). The freeze-frame counters `+0x1EC` / `+0x1F0`
read 0 throughout: **unverified**, check in 0.4.

## Open items carried forward

- **0.4:**
  - build an AS3 SWF; register a custom menu with kUsesCursor; open and close it;
  - observe CursorMenu, MenuCursor, kAssignCursorToRenderer, pause and the freeze flags;
  - find CursorMenu's vtable layout and how to hide its movie in AS3;
  - verify UIMessageQueue 4796377 by use, and the freeze-frame counters.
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

```
d4af856 FO4 Phase 0.3b: the keyboard mute test
fb81911 FO4 Phase 0.3: input pipeline probe and its first run
c9934fc FO4 Phase 0.2: record the thread model
391eae3 FO4 Phase 0.2: thread model probe spike
fdbeb50 FO4 Phase 0.1: record the first in-game run
1f50a46 FO4 Phase 0.1: CommonLibF4 port and hello-world spike
```
plus the commit that adds this file and `spikes/fo4/tools/rtti_scan.py`.
