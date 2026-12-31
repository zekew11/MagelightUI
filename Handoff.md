# Handoff: Fallout 4 port, updated 2026-12-30

## Phase 5, the gamepad: 1.12.5.6, run on all three (2026-12-30)

The user bought a controller. The shared layer (`GamepadCore.h`, the pad stage, `GamepadScript.h`) was already there;
new is Fallout 4's half (docs/FO4_RESEARCH.md 0.3e):
- `GameFO4.cpp`: pad buttons and sticks translated; the pad's state read after `BSPCGamepadDeviceHandler::Poll`;
  `HasGamepadLayer` true unless that hook fails. The list's pad chord and `QueryCapability("gamepad")` follow it.
- `CursorScale::PadMove`: the pad's cursor starts from the drawn cursor and keeps the parts of a pixel (MenuCursor
  holds whole pixels and stands still under a page).
- `tools/gamepad-test/ingame/MgPadTest`: a test page, navigation style and cursor mode (F8, or the mod list).

Passed: the build, check_stage, cursorscale-, eventpool-, gamepad-, launcher-, pagecore- and gamepad-page-test (the
last on the fiber and the page thread too). On 1.12.5.6 all 30 test tools passed, plain, on the fiber and on the page
thread, and `stack_probe` with guarantees of 0 and 64 KB (bench-test and the desktop harness are not pass/fail: not run).

Deployed to all three instances with test settings: MgPadTest added, `launcher.padChord` LB + Start, `gamepad.trace`.
The settings before: `C:\b\mgl-logs\2026-12-30\backup-{AE,NG,OG}\Magelight.json`.

**AE run (16:32-16:37, an Xbox controller):** no error or fault. State read right (`button 0x10 in 0x110`); the chord,
the list and the page at the main menu; two B closes with the controls held until B was up; the sticks alive after some
1000 events taken out; a disconnect and reconnect with the page open. The user: the player stops as a page opens and
walks after, the outline, scroll and pointer behave, B did nothing in the game (whether the pointer jumps after the
mouse: asked again). Not covered: LT, RT, RB, X, Y, a button after the reconnect, many B closes. Log:
`C:\b\mgl-logs\2026-12-30\Magelight-ae-1.12.5.4.log`.

**NG run of 1.12.5.4 (16:44-16:48): failed.** The triggers and buttons acted in the game behind the page; the sticks
did not. The rest worked by the log: state read right, ten B closes, buttons after a reconnect, the Pip-Boy and the
Pause Menu. Cause (docs/FO4_RESEARCH.md 0.3f, the same on AE, where those buttons were not pressed): `PlayerControls`
reads the input before `MenuControls`, and the pad stage ran ahead of the second only. 1.12.5.5 runs it ahead of the
first after each poll, and holds Fighting on the input layer (watch for a weapon put away as a page opens). Log:
`C:\b\mgl-logs\2026-12-30\Magelight-ng-1.12.5.4.log`. A run must show `PlayerControls comes first after a poll`.

**NG run of 1.12.5.5 (16:55-16:58): passed.** Every pad button pressed on the page, nothing reached the game (the user);
the order line is there, no warning or fault, all buttons back in the game after the close, an LT held across a page
released in the game. The weapon stays drawn. **AE run of 1.12.5.5 (16:59-17:01):** the same by its log (every pad
button on the page, all back in the game after it, no warning; `Magelight-ae-1.12.5.5.log`); the user reported nothing
wrong.

**OG run of 1.12.5.5 (17:02-17:07): failed**, pages saw no pad while the game did, and nothing leaked. The log has a
connect and a disconnect every frame: OG polls a second handler, without a pad, whose reading replaced the first's.
1.12.5.6 keeps to the handler with the pad (`Gamepad::PadSource`). Log: `Magelight-og-1.12.5.5.log`.

**OG run of 1.12.5.6 (17:09-17:13): passed**, the full run ("everything worked"). Two handlers polled, one with the pad;
one disconnect, the user's own; twelve B closes in game, one of them after the reconnect; no error.
Log: `Magelight-og-1.12.5.6.log`. OG's settings are back and MgPadTest is gone from it. **NG's short check of 1.12.5.6 (17:28): passed** (one handler, the buttons,
a reconnect, A and B after it; `Magelight-ng-1.12.5.6.log`), its settings back and MgPadTest gone. **AE's (17:30-17:33):
passed** the same way (`Magelight-ae-1.12.5.6.log`), settings back, MgPadTest gone. All three instances have 1.12.5.6.

**Phase 5 is done, and 1.12.5.6 is published** (2026-12-30, the user's go-ahead), the second alpha, on the user's fork:
https://github.com/zekew11/MagelightUI/releases/tag/v1.12.5.6-fo4 (pre-release; the tag on `589bafe`, the packaged
commit; runtime, Examples and DevTools zips, notes in `dist\release-notes-1.12.5.6.md`). It is a clean build of the
source that was run; all three instances have it, their own settings kept, and it has not itself been started in game.
Left, the user's: the Nexus page (the new runtime zip, and its keyboard and mouse only line goes). Keep the `-pdb` zip,
never publish it.

The run (pad connected before the launch, Gamepad enabled in the game's settings):
1. Main menu, a minute's wait: LB + Start opens the mod list; d-pad and A pick "Gamepad test"; B closes it.
2. In game: walk with the left stick, press F8 while walking, let go. The page has the pad; the player stops.
3. On the page: d-pad and left stick move the yellow outline (hold one: it repeats); A clicks; the right stick
   scrolls; A on the slider, then left / right, then A; LT, RT, LB, RB, X, Y each show in the log on the right.
4. Click the right stick: cursor mode. Left stick moves the pointer, slowly too, each way; A clicks. Move the mouse,
   then the stick: the pointer does not jump. Right stick click again to leave.
5. B closes. Nothing happens in the game (no Pip-Boy, jump or shot). Then walk, look, shoot, Pip-Boy, Pause Menu.
6. Steps 2 and 5 about ten times, once with a stick held while B closes. The sticks and buttons still work after.
7. Pull the cable (or switch the pad off) with the page open, connect it again: it works again.

In the log: `gamepad connected`, `gamepad state read (button ...)`, no `state read says` or `not the XInput one`
warning. The docs say controllers work (README, MANIFEST.md, CPP.md, CHANGELOG, PortingPlan.md).

## Start here (2026-12-27)

**1.12.5.6 is the newest release (above).** **1.12.5.3, the first alpha, is published** on the user's fork: https://github.com/zekew11/MagelightUI/releases/tag/v1.12.5.3-fo4
(pre-release; tag on `894bad3`, the packaged commit). The packaged runtime zip is what all three MO2 instances run, with
Magelight's own keys unbound (`toggleKey` and the test hotkeys 0, the user's choice).

The fork (`origin`, zekew11/MagelightUI): `fo4-port` is the default branch and does **not** merge to `main`, since its
build replaces Skyrim's; upstream's `main` is merged into it instead (last: 1.12.5; nothing newer on 2026-12-27). The
README's top, the issue forms and SECURITY.md are the port's own: keep them when merging upstream. Issues and private
vulnerability reporting are on. `gh` is installed (`C:\Program Files\GitHub CLI`) and signed in as zekew11.

Left, the user's:
1. The Nexus page: titled Magelight-FO4, an alpha, only `dist\Magelight-FO4-1.12.5.3.zip`; text from
   `dist\release-notes-1.12.5.3.md`. Not known to be up yet.
2. Keep the `-pdb` zip and the written Ultralight permission with the release records (`dist\` is not in git). Never
   publish a `-pdb` zip, 1.12.5.1 or 1.12.5.2-dev: they carry the user's Windows name.
3. FO4Net is switched off in the NG instance since the exit-fault runs.

Next work: whatever testers report; ENB, ReShade, upscalers and overlays (untested); the long soak (a New Game,
hibernation). Small: README's "Building the host" still names
Skyrim's CommonLib.

A test run's rules, learnt today: wait a minute at the main menu before pressing a Magelight key (it shows 30 to 40 s
before kGameDataReady); all three games write one log, so copy it before the next launch; the script demo needs `Run`
before `Ask`; on NG, quitting soon after a voiced line can fault in the game's own teardown (below).

## The release: 1.12.5.3, keys at the main menu (2026-12-27)

`PlayerControls` gets no input until a world exists, so the main input stage never ran at the
main menu of a fresh launch: no hotkey, no toggle key, no click on a page. Now it follows `MenuControls` in a round
with no `PlayerControls` call (`EventPool::MainStageRound`), and a press the main menu dispatches twice counts once
(`PressOnce`); `tools/eventpool-test` checks both. Deployed to all three instances.

- **NG (18:29-18:32): passes.** Page Up opened the mod list at the main menu before the first load and after a return to
  it, a pick opened the page; 16 opens and closes; Pip-Boy, console, Pause Menu, quick load. The two 5 s page-thread
  warnings are MgStackTest's own `json` and `errors` tests (16 of 16 passed).
- The first NG try (18:25) ended before Magelight started: the main menu shows 30 to 40 s before kGameDataReady.
- **OG of 1.12.5.2 (18:11-18:14): the dead-keyboard fix holds**, 55 opens and closes; the user confirms the controls.
- **OG of 1.12.5.3 (18:36-18:39): passes**, the same checks as NG, 18 opens and closes. One handled access violation in
  `FO4NetIds.dll +0x22CD8D` at the main menu, the same address as in the OG run before: that plugin's own.
- **AE (18:41-18:49, FO4Net): passes**, 11 opens and closes, three loads; the user: everything worked.
- **Packaged 2026-12-27:** `dist\Magelight-FO4-1.12.5.3{,-DevTools,-Examples,-pdb}.zip`, a clean build of the source that
  was run; the runtime zip is deployed to all three instances (settings kept, keys unbound). `build.ps1` now takes the
  Windows user name, PC name and source path out of every .pex header (`Clear-PexHeader`); **the 1.12.5.1 and
  1.12.5.2-dev zips still carry them**: do not publish those. The scrubbed scripts ran on NG (below).
- **The packaged build on NG:** a run with FO4Net 0.11 (six pages, two loads) worked, but took an access violation at
  `Fallout4.exe+0xFF77B7` on the main thread one second after the exit save, quitting by the Pause Menu: only the
  game's frames, probably its teardown of the loaded world. Two runs without FO4Net, quit the same way, had none, the
  second with the script demo's `Run`, `Open` and `Ask` (all worked, with the scrubbed scripts). Seen once.
  The FO4Net session's reading (its docs/research/runtimes.md, 7.144): the game's own bug. At quit the subtitle manager
  is gone before references are deleted, and one with a voiced line still attached calls HideSubtitle (2249543, from
  2200888) on null; AE checks for that, OG does not, NG inferred from its function's size. Those two ids are the
  trace's first callers. Log: `Magelight-ng-1.12.5.3-final.log`.
- **Pushed 2026-12-27:** `fo4-port` and the tag `v1.12.5.3-fo4` (on `894bad3`, the packaged commit) to `origin`. The
  GitHub pre-release holds the runtime, Examples and DevTools zips; its notes are `dist\release-notes-1.12.5.3.md`.
- **Published on GitHub 2026-12-27** by the user (pre-release); `fo4-port` is the fork's default branch.
- Logs: `C:\b\mgl-logs\2026-12-27\`.

## Earlier: 1.12.5.2, the dead keyboard (2026-12-22)

**1.12.5.1 has a bug that should stop its release:** after about 30 closed pages in one session the game takes no key
and no mouse button until it is restarted (the AE run of 17:57-18:22 with FO4Net 0.10.80, dead by its 32nd to 34th
close; the FO4Net session says a private tester reported it too). Every UI-mode exit in the log is complete; nothing
there names it. Cause, from the game's code (docs/FO4_RESEARCH.md 0.3d): the closing key's event was typed kNone and
never given its type back, so each one cost a slot of the game's 30 pooled button events. FO4Net is not at fault.

Fixed in 1.12.5.2: `src/EventPoolCore.h` (events are marked, never unlinked, and get their type back at the next
batch), `tools/eventpool-test` (a model of the pool; the two old ways fail in it, 10000 closes pass). Built,
check_stage passed, deployed to all three instances (settings kept, keys still unbound).

**AE run of 1.12.5.2 (18:54-19:22, FO4Net): the fix holds.** 84 closed pages (the old build died by the 32nd to 34th)
and more than 124 events taken out and given back, over four times the pool; the Pip-Boy, a terminal, VATS and, after
some 80 closes, the console still opened. No error or fault. Warnings: the loading thread's skipped frame, and one 1.5 s
gap without a frame at 19:08:15 with no page in UI mode. The user confirms (2026-12-27) that W + A,
W + A + Shift and strafe + aim + fire worked.

**NG run of 1.12.5.2 (19:35-19:36): clean, but it did not test the fix.** It loads on 1.10.984, reaches the game, the
console opens, no warning; no page was opened (0 UI-mode entries), because FO4Net is only in the AE instance and
Magelight's own keys are unbound on NG and OG.

**NG run of 1.12.5.2 (2026-12-27, 18:06-18:09): the fix holds.** 50 opens and closes of MgStackTest, all by F7, more
than 30 events taken out and given back; the console opened a minute after the last close, and the user confirms the
movement and fire combinations worked. Only the loading thread's warning. Not covered: an Escape close, the mod list
(Page Up not pressed), a main-menu page, a quick load.

**Test settings used on NG and OG (undone 2026-12-27, every key unbound again):** F7 = MgStackTest, Page Up = the mod list, and MgStackTest's
deployed manifest has `launcher` and `mainMenu` true (no deployed view was listed otherwise). Originals:
`C:\b\mgl-logs\2026-12-27\backup-NG` and `backup-OG` (`Magelight.json`, `manifest.json`); the day's logs are beside them.

**Tester build (AE):** `dist\Magelight-FO4-1.12.5.2-dev.zip`, zipped from the same stage as the tested build (only
VERSION.txt differs from the deployed mod). Packaged without `-Examples`, so its Examples zip is empty. The user sends
it; no tester result yet.

Logs of the day: `C:\b\mgl-logs\2026-12-22\` (the dead-keyboard run, and the AE and NG runs of 1.12.5.2).
Its remaining steps were done as 1.12.5.3 (above).

## Earlier: the first alpha, 1.12.5.1 (2026-12-20)

Decided by the user (2026-12-20): **D5 is confirmed in writing** (keep the permission with the release records); the
alpha ships **keyboard and mouse only** (Phase 5 stays deferred); the version is **1.12.5.1**, no suffix ("alpha" in
the changelog and on the Nexus page); the gate before calling it packaged is **one play run each on NG and OG**.

Done: `45398f7` (version, CHANGELOG's 1.12.5.1 entry, README, RELEASING, PortingPlan D5, TROUBLESHOOTING's log line);
`npm ci && npm run build`, `build.ps1 -Clean -Examples` (`package-lock.json` reverted), `tools\package.ps1 -Version
1.12.5.1`: all stage checks passed, `dist\Magelight-FO4-1.12.5.1{,-DevTools,-Examples,-pdb}.zip`. The runtime zip's
contents are deployed to all three instances (each `Magelight.json` kept: keys still unbound).
AE run of 1.12.5.0 that morning (10:53-12:29, 1.5 h): 21 UI-mode cycles, a load, memory flat, no fault; the only
warning the loading thread's skipped frame. Log: scratchpad `Magelight-before-alpha.log`.

NG run of 1.12.5.1 (14:03-14:10, F4SE 0.7.2): clean. Heap resolved, 30 natives, DispatchMethodCall at 0x2E; the
script demo's ViewDomReady, mlDemoSend, UIModeExited and JSResult each dispatched to its script; UI mode on and off;
Pip-Boy, container, a quick load, quit to the main menu and a load. The only warning the loading thread's skipped
frame. The demo page's first load cost the page thread one 179 ms frame and the game thread one 28 ms present (first
replay), then about 0.3 ms. Log: scratchpad `Magelight-ng-1.12.5.1.log`.

OG run of 1.12.5.1 (14:11-14:14, F4SE 0.6.23, Buffout 4 1.28.6): clean, the same checks as NG. Allocate and
Deallocate called through Buffout 4's hooks, the heap resolved; the four script events dispatched; the only warning
the loading thread's skipped frame. The demo page's first load cost the page thread one 239 ms frame (the game thread
under 18 ms). Log: scratchpad `Magelight-og-1.12.5.1.log`.

**The alpha gate passed (2026-12-20):** the CHANGELOG entry is dated and `fo4-port` is fast-forwarded to it (local).
The zips in `dist\` are the release (the changelog date is not in them). `fo4-port` was pushed to `origin` (the
user's fork, zekew11/MagelightUI) at the user's ask on 2026-12-20, up to `8fe03ee`; nothing went to `upstream`. Left:
1. The user publishes: the Nexus page titled Magelight-FO4, the runtime zip only (never the `-pdb` zip), requirements
   per runtime as README lists them.

## Earlier: upstream 1.12.5 merged (branch `fo4-merge-1.12.5`, 2026-12-17)

`git merge upstream/main` (59 commits from `7f18fb6c`, Severause's 1.12.5) on a local branch off `fo4-port`;
nothing pushed. The build is **1.12.5.0**. Eleven files conflicted; in shared code upstream's logic was kept and
its engine calls went through the seam (`tools/engine_uses.py` reports 0 on every shared host file):
- New seam entries: `Game::EngineMainThreadId` (Skyrim: `Main::threadID`; Fallout 4: 0, so `ResolveMainThread`
  keeps the load thread and logs the window's thread), `Game::CursorFollowsMouseUnderPage` (false on Fallout 4:
  every MenuCursor move is a jump, so the cursor scale is never learned),
  `GameHost::OnUnmutedPoll` (the window's key messages given back, `Input::KeyMessages`; both games' poll hooks
  call it). The muted poll's callbacks carry upstream's repeat and lost-events changes, but only Skyrim's hook calls
  them: Fallout 4's mute skips the poll outright, so its lost-key fallback and the once-a-second key-message re-ask do
  not run (only the re-ask at UI-mode entry). Fallout 4 has shown no exclusive keyboard (typing reaches the window).
- The cursor scale learns nothing on Fallout 4 (2, or `cursorScale`): its menus re-place the cursor as each opens.
- The mod list: the toggle key opens it on Fallout 4 behind the existing hotkey gate; no pad chord
  (`ListChordUsable` asks `Game::HasGamepadLayer`); `SetLauncherEntry` / `ClearLauncherEntry` bound in
  `MagelightPapyrusFO4.cpp`, the open event an external event. The overlay hide at the main-menu refusal is
  `Game::QueueMenu(kOverlayMenuName, false)`.
- Read folders refuse `F4SE` and `F4SE\Plugins` too (`ReadFolderCore.h`, with a readfolder-test case).
- The hotkey gate is upstream's `Api4::HotkeyOpenBlocked`; only its body (the seam calls, `Game::InputMenuOpen`)
  differs from upstream.
- Upstream 1.11.1: main-menu pages follow the in-game composite target (the carrier and UI pass where in-game pages
  use them, else Present): not yet run on
  Fallout 4.
- Skyrim-only files (`MagelightPapyrus.cpp`, `GameSkyrim.cpp`) took upstream's changes where they apply, unbuilt.

Done: the desktop tools (29 tools in all three modes, all pass; `input-test` failed once on a key the real keyboard
held and passed on rerun), `/code-review` (six lenses, no high or critical findings; the medium and most low ones fixed:
upstream's cursor-scale learning kept off on Fallout 4, the duplicate hotkey gate folded into upstream's, docs that
read as true for Fallout 4 but were not), the merge commit (`7b4c608`, local), and a deploy to all three MO2 instances.

**Every Magelight key is unbound in the deployed settings** (the user asked, 2026-12-17): each instance's
`Magelight-FO4\F4SE\Plugins\Magelight\Magelight.json` has `"toggleKey": 0` and `"hotkeys"` setting
`MgStackTest/test`, `MgLoadTest/load` and `Magelight.ReactConfig/config` to 0. A deploy keeps that file, so the keys
stay off until it is edited; no page opens by key and the mod list cannot open.

AE play run (2026-12-17, the log of 19:30-19:36): clean. Main thread kept (engine 0, window 16280); the three keys
logged as disabled; FO4Net's `ask` page entered and left UI mode through the API (cursor scale 2.00, Escape closed it,
controls back); the game's menus (dialogue, barter, Pause, Pip-Boy, workshop, sit and sleep) opened and closed
cleanly; one loading-screen stretch of foreign-thread frames skipped as expected. Two handled first-chance access
violations in `FO4NetS18.dll` (+0x3CD9C/F) at startup are FO4Net's own.

Next:
1. Read a play run's log on NG and on OG (the log file is shared, so one run per check).
2. Once the keys are back (or with a page opened through FO4Net), check the mod list on Page Up, a main-menu
   page (the composite target), F7 MgStackTest, a quick load, and Escape without the Pause Menu.
3. Then fast-forward `fo4-port` to `fo4-merge-1.12.5` (local only; nothing is pushed).
4. Deferred by the user: FO4Net's keep-controls UI mode request (`C:\b\magelight-report-ui-mode-keeps-controls.md`).

## Earlier: state as of 2026-12-07

Read this first, then `PortingPlan.md` (the plan and decisions D1–D7) and `docs/FO4_RESEARCH.md` (what each
spike found). The project rules are in `CLAUDE.md`.

## Where we are

| Phase | Status |
|---|---|
| 0 spikes (0.1-0.8) | done |
| 1 build and inert plugin | done 2026-12-05 |
| 2 rendering | done 2026-12-05 |
| 3 UI mode, menus and cursor | done 2026-12-06 (a script-opened menu over a page not testable by hand) |
| 4 keyboard, text and IME | done 2026-12-06 (the Japanese IME not run: user skipped it) |
| 5 gamepad | done 2026-12-30 (1.12.5.6): run on AE, NG and OG |
| 6 main-menu and loading-screen pages | done 2026-12-06 |
| 7 Papyrus, manifest, sounds and messages | done 2026-12-06 |
| D7 events to Papyrus | done 2026-12-06 (F4SE external events) |
| 8 composite modes and compatibility | done 2026-12-06 (ENB, ReShade, upscalers, frame generation, Smooth Motion, overlays: untested, listed so) |
| 9 hardening and tests | done 2026-12-06; a one-hour soak run on AE (the longer one, with a New Game and hibernation, is still open) |
| 10b Next-Gen 1.10.984 | done 2026-12-06 (1.10.0.2; re-checked on 1.10.0.4) |
| 10c Old-Gen 1.10.163 | done 2026-12-06 (1.10.0.3, 1.10.0.4) |
| **10 docs, header and release** | **in progress**: docs (three runtimes), notices, version, packaging (`Magelight-FO4-<ver>.zip`) done; `/code-review` done 2026-12-07 and its findings fixed (1.10.0.5-1.10.0.8); release waits on D5 and on a decision about Phase 5 |

## Next session

The build is **1.10.0.8** (local commits on `fo4-port`, last `7bb95c4`; nothing pushed), one DLL for AE 1.11.240,
NG 1.10.984 and OG 1.10.163, deployed to all three MO2 instances with the new script demo scripts (see "Deployed
right now"). Keys there: F7 MgStackTest, F8 the ReactConfig panel, F10 MgLoadTest, Page Up the host's toggle.

**Done 2026-12-07: the whole-branch `/code-review`** (eight lenses; check_stage passed; the ABI untouched, export
tables v1 13, v2 19, v3 20, v4 77 in member order). Fixed, by version:
- 1.10.0.5 (`ae2aaf8`, run on all three): held game tasks keep their order (a task F4SE runs on the main thread runs
  the held ones first); held tasks also run at Present once FrameWork does not (render death); the startup messages
  use `Game::AddStartupTask` (never held for a hook they install); `InstallInput` both-or-neither; `QueryCapability
  ("gamepad")` 0 on Fallout 4 (`Game::HasGamepadLayer`).
- 1.10.0.5 (`715d1c8`): `Game::FocusMenuDepth` (18 on Fallout 4); the window-path toggle key only while the keyboard
  is muted; a C++ exception in a Papyrus call passes the fault guard; docs/FO4_SEAM.md is the seam's reference with
  the AE/NG/OG id table; the API header's Fallout 4 note.
- 1.10.0.6-1.10.0.7 (`91f42c6`, `d2a0681`): **found on OG in game**: Buffout 4's `MemoryManager` patch puts a jump
  over Allocate / Deallocate, the prologue check refused them and menu events went off when the sink list had to
  grow. `ResolveCode` now calls through such a hook (logged with the module); the heap is resolved at every launch
  (OG log: both "hooked at its start ... Buffout4.dll", "the game heap ... resolved"). Not yet seen: an allocation
  through it in game (the list has not had to grow since), and whether AE's MiniBuff / NG's Buffout patch it too.
- 1.10.0.8 (`788a55a`, deployed, **not yet run**): with `"gamepad": false` the closing key's swallow after the mute
  still runs (it opened the Pause Menu); `ResolveDetourTarget` keeps Renderer::Present on the strict check (engine
  mode refused over another mod's detour); `HookSlot` for the cursor and keyboard hooks; the UI pass falls back to
  Present after 30 scene-target passes; the demo quest filters its JSResult; the SKSE-only examples not staged;
  build.ps1's Steam path; DirectXTK / rapidcsv dropped.

Decided by the user: a fault inside the Papyrus VM is caught (delivery ends for the session), never a crash.
Advised against and left: atomics on the engine's pause / freeze counts (the engine's own updates are not atomic),
a shared Papyrus policy header (MagelightPapyrus.cpp is not built here), sharing the log sink with main.cpp.

In order:

1. **A short run of 1.10.0.8** on any runtime: F7 then Escape (no Pause Menu), again with `"gamepad": false` in that
   instance's Magelight.json (put back after), a quick save / load, `cgf "MagelightScriptDemo.Ask"`; read the log
   for the heap lines, the menu sink, no "does not start as expected".
2. **D5, and Phase 5's place in the release** (the user asks Severause): whether the Ultralight permission covers a
   Fallout 4 build on all three runtimes, who publishes, a copy of the permission; and whether a first release may
   ship keyboard and mouse only (Phase 5, the gamepad, needs a real XInput pad the user does not have).
3. **Soaks** (the user plays; Claude reads the logs): NG and OG one session each; on AE the open part (a New Game, a
   view that hibernates: no deployed mod sets one).
4. **Compatibility runs** the user can do: ENB, ReShade, an upscaler / frame generation, the Steam overlay or RTSS
   (docs/TROUBLESHOOTING.md lists each as untested, with the log line that names it).
5. After 2: bump the version, finish the CHANGELOG, `npm ci && npm run build`, `build.ps1 -Clean -Examples`,
   `tools\package.ps1 -Version <ver>`, the Nexus page titled Magelight-FO4, then push and open the PR (RELEASING.md).

Build notes: `build.ps1 -Examples` stages the Badge example (F7, removed from the instances at the user's request):
deploy only a stage built without `-Examples`, and copy example files by hand. An `-Examples` build rewrites
`package-lock.json` (npm's `peer` flags): revert it.

### Phase 9 (done 2026-12-06, the soak deferred)

Done:
- **In-game plugins on F4SE** (`eedcc05`): `tools/ingame/MgTestPlugin.h` gives MgA11yTest and MgPageRootTest their
  plugin record, log (`My Games\Fallout4\F4SE\<name>.log`) and data-loaded call for F4SE or SKSE; on Fallout 4 the
  checks run at kGameDataReady as one F4SE task on the main thread. Built with `cmake -DMG_TEST_PLUGINS=ON C:\mgl`
  then the two targets (turned off again after). MgStackTest and MgLoadTest are manifest mods: unchanged.
- **Desktop tools** (scratchpad runner, all 25 `build.bat`s), plain, `MG_PAGE_FIBER=1` and `MG_PAGE_THREAD=1`: every
  test passes in all three. Not run: `bench-test` (a two-build comparison, takes arguments), `desktop-harness` (not a
  test), `ime-box-test` (needs Node.js). `pagethread-test`'s "the game thread's Go and TakeAll never take a
  millisecond" failed once while the other tools loaded the machine; three runs alone passed.
- **In game, run A (page thread on):** MgPageRootTest 18 PASS and the three boxes PASS (`control` refused); MgA11yTest
  `a11y=1`, listener registered, page / focus / edit messages from the pages used; MgStackTest 16 of 16 (F8:
  `"hotkeys": { "MgStackTest/test": "F8" }`, F7 is the example panel's); MgLoadTest: the game thread stayed at
  0.12-0.19 ms a frame at every load (script 2-20 ms, layout), the page thread took the load (20 ms: the page at
  49-50 frames/s); Hang: the watchdog's `the page thread has been in its page work ... for 5 s`, Escape gave the
  controls back, `page thread: 0 frames` after (`views=4`: the badge and the page-root boxes, not the panel).
- **Run B (`pageThread` false, the fiber):** MgStackTest 16 of 16; MgLoadTest's load in the game's frame (5 ms ->
  4.9, 10 -> 9.9, 20 -> 19.8 ms, about 41 frames/s: the drop the user saw).
- **Run C (`ulFiberMB` 0, the game's stack, about 1 MB left at Present, no guarantee):** MgStackTest 16 of 16, the
  three layout tests included.
- **Run D (low memory):** `lowMemoryFloorMB` 16384 did not raise the guard: this PC (31.7 GB RAM, RX 6800 16 GB) has
  page files that can still grow by 91 GB, counted as free commit, so the most the setting can ask (about 39 GB at
  3440x1440) fits. The guard's raise is untested in game here; `lowmemory-test` checks its rules. No default changed:
  there is no Fallout 4 field data yet.

Deferred by the user (2026-12-06), to come back to: the soak (about two hours, ~50 quick save / load cycles, Main Menu loads, a New Game, pages opened and left to
hibernate), then read the whole log. The deployed mod holds the kits (`Magelight\MgStackTest`, `Magelight\MgLoadTest`,
`MgPageRootTest\`, `F4SE\Plugins\MgA11yTest.dll`, `MgPageRootTest.dll`) and `Magelight.json` is
`{ "demoViews": true, "hotkeys": { "MgStackTest/test": "F8" } }`.

### Phase 8 (done 2026-12-06)

Commits `8309c83`, `22581e2` and the docs after them. Built:
- `Game::InstallEngineEndHook`: a MinHook detour on `BSGraphics::Renderer::Present` (AE id 2276834, found by our
  disassembly (docs/FO4_RESEARCH.md 8.1): the engine's call to the swapchain's Present with `presentInterval`, retried on
  WAS_STILL_DRAWING; `Renderer` +0 is `skipNextPresent`; five callers), after a 14-byte prologue check; it calls
  `OnEngineFrameEnd` before the original.
- `Game::FramebufferRtv`: window 0's `swapChainRenderTarget.rtView` (RendererData +0x58+0x20+0x10), checked.
- `UiPassCompositeImpl`: a bound `R11G11B10_FLOAT` target (the scene, bound for a frame as the Pip-Boy opens) gets
  nothing in the UI pass, and the framebuffer in engine mode; engine mode with nothing bound uses the framebuffer.

Run in game, five launches, all passed (the matrix is `docs/TROUBLESHOOTING.md`'s Fallout 4 section):
1. `composite` `ui`: the carrier's UI pass drew into the 3440x1440 back buffer (format 28).
2. `composite` `engine`: drawn after every menu; save, Main Menu, load clean. A one-frame badge flicker as the
   Pip-Boy opened (the format 26 target bound at the end of frame) is fixed (`22581e2`, re-run: none).
3. `auto` (draws at Present), exclusive fullscreen, alt-tab; the demo's new `Throw` (a thrown and an uncaught page
   error): logged, the page answers on. Steam overlay / RTSS: the user did not say.
4. Borderless window (the game kept 3440x1440) with `pageThread` false (the fiber). One `Windows' own cursor shows
   over the game` line, probably the alt-tab return; nothing seen.
5. Exclusive fullscreen 2560x1080 with `pageThread` false and `ulFiberMB` 0 (the game's stack): Buffout 4 AE and
   CrashLoggerAE were both loaded and the main thread had **no stack guarantee** (`no stack guarantee`), so the
   Skyrim 0xC00000FD case does not arise with them; `Throw` was harmless.
The deployed `Magelight.json` is `{ "demoViews": true }` again. Untested by the user's choice: ENB, ReShade,
upscalers / frame generation, Smooth Motion, overlays (none installed); the table says what detection should do.
`SkyrimUpscaler.dll` checks stay (harmless on Fallout 4): the Fallout 4 upscalers' module names are unconfirmed, and
the wrapper / Streamline detection that does not need names covers them.

### D7 events to Papyrus (done 2026-12-06)

Decided with the user: F4SE's external events, callback `(string strArg, int view)`. The spike
`spikes/fo4/d7-events` passed on AE (`docs/FO4_RESEARCH.md` D7: delivery, a dispatch from an F4SE task, survival
across save and load; a callback with the wrong parameters is accepted and never runs). Commits `13bb0f3`, `f6c57ca`.

Built into the host:
- `MagelightPapyrusFO4.cpp` `DeliverToScripts`: walks F4SE's `GetExternalEventRegistrations` and calls each with the
  VM's `DispatchMethodCall` (handle form, slot 0x2E), packing `(BSFixedString strArg, int32 view)`. The VM is the one
  F4SE passes to `RegisterFuncs`, kept only once `Game::CheckPapyrusVm` (`GameFO4.cpp`) found its vtable (AE id
  614600) and slot 0x2E (id 2315167) where expected; otherwise one warning and no delivery. Each event name's
  first delivery logs how many scripts it reached.
- `papyrus/Magelight.psc` and `docs/PAPYRUS.md` say how to subscribe.
- `examples/Magelight.ScriptDemo`: `MagelightScriptDemo.esp` (light, written by `esp/make_esp.py`, committed) holds a
  start-game-enabled, run-once quest with `MagelightScriptDemoQuest.psc`, which registers in `OnInit` for
  ViewDomReady, UIModeExited, `Magelight_JS_mlDemoSend` and `Magelight_JSResult`. The page has a "Send to Papyrus"
  button; the script gained `Open` (UI mode) and `Ask` (EvalAsync).
- `build.ps1 -Examples` compiles example scripts with F4SE's installed sources (`Data\Scripts\Source`, or
  `MAGELIGHT_F4SE_SCRIPTS`) on the import path and stages each example's `.esp` at the Data root; `package.ps1`
  moves it into the examples zip.

**First run (2026-12-06 11:04):** `ViewDomReady` and `JSResult` reached the quest (the log's first-delivery lines:
1 script, 1 dispatch; "EvalAsync answered" shown). Two demo bugs, fixed after it: the view was on the `hud` layer, so
`Open` was refused ("a Hud / click-through view cannot take UI mode") and the button and UIModeExited could not be
tried; and the quest's ViewDomReady text went through `mlDemoSet`, which `Run`'s own Call overwrote (the two run in
no fixed order in the VM). The view is a `panel` now, and the quest writes to the page's own list (`mlDemoEvent`).

**Second run (2026-12-06 11:14, after a game restart): the exit passed.** The quest had registered in the first run
only; F4SE's co-save kept it. ViewDomReady, `Magelight_JS_mlDemoSend` (the button, twice), UIModeExited and
JSResult each reached it (1 script, 1 dispatch) and showed on the page and as notifications; UIModeEntered, which
the quest does not register for, reached none. UI mode on and off as expected.

**The exit, as planned:** with `MagelightScriptDemo.esp` enabled, `Run` shows the page with "Quest: heard ViewDomReady";
`Open` + the button reaches the quest (a notification, the OK sound, "Quest: heard the page: click 1"); Escape gives
"UI mode closed"; `Ask` gives "EvalAsync answered: title|...". After a game restart and load, the same without the
quest registering again.

### Phase 7 (done 2026-12-06)

**Run in game (2026-12-06, 10:36):** the exit passed. `cgf "MagelightScriptDemo.Run"` adopted the manifest mod, created
view 7, and the page got the Call (count 1, then 2) with the OK sound; `Sound` played `open` (UISelectOn), `close`
(UISelectOff), `cancel`, `UIMenuPopUpGeneric`; an unknown name warned once and stayed silent; `Hide` and `Info` worked.
The script's `"ok"` arrived as `"OK"` (the string pool's case folding, 0.7). Phase 3 re-check with tasks on the main
thread: F7 (deployed Badge manifest edited to pause + freeze, put back after) paused, froze, kept controls off and
closed on Escape without the Pause Menu, three times; the freeze count went back to 0 each time.

**A heap corruption at the main menu, once (open).** The first launch of this build (10:29) ended in `0xC0000374`
(heap corruption) on a game worker thread, before kGameDataReady, 5 s after the natives were bound: the game's
`MemoryManager::Deallocate` (2267874) freeing an array's old buffer (2189130 +0x73) under a recursive release
(2193090) found the block damaged. Magelight was not on the stack. The next two launches of the same build were
clean. The native binding is the only new thing that ran by then (each `NativeFunction` and its parameter table are
allocated on Magelight's CRT heap, which is the process heap), so it stays a suspect. If it comes back: Windows'
page heap (Debugging Tools for Windows, not installed) to catch the write.

Commit `81e6d8d`. Decided with the user: `open` / `close` play `UISelectOn` / `UISelectOff`; sounds by EditorID only
(`Plugin.esp|0xFormID` warns once, not played); D7 researched (below), still to decide.
- `MagelightPapyrusFO4.cpp`: the 28 natives, bound with `BindNativeMethod`; every event delivery goes through
  `DeliverToScripts`, which drops it with one log line until D7. `Magelight.psc` is flagged `Native` and compiles;
  build, `check_stage.ps1` and `package.ps1` require `Magelight.pex` again.
- Sounds: `Game::PlayMenuSound` (AE 2249707) by EditorID; `src/MagelightSoundTableFO4.inc` (639 vanilla UI*/ITM*
  names, `spikes/fo4/tools/esm_sndr.py --inc`). HUD: `Game::ShowHUDMessage` (AE 2222440), throttled; only the host's
  low-memory and render-dead notices call it, so the example does not exercise it.
- `examples/Magelight.ScriptDemo` (manifest + page + `MagelightScriptDemo.psc`): `build.ps1 -Examples` compiles
  example scripts into `stage\Scripts`; `package.ps1` moves them into the examples zip (checked).
- **D7 research** (`docs/FO4_RESEARCH.md` D7): F4SE external events (`RegisterForExternalEvent`, kept in F4SE's cosave;
  `GetExternalEventRegistrations` + `DispatchMethodCall`) are what F4SE_HTTP, Big Iron and CommonLibF4's own helper
  use. Recommended; needs a spike for `DispatchMethodCall`'s slot and argument form on AE, and the VM pointer kept
  from the register callback (`GameVM` is absent on AE). The callback's parameters are still to choose.
- Gate page: its text is the same for both games; nothing changed.

The plan as it was:

The plan (`PortingPlan.md`): rewrite `papyrus/Magelight.psc` for Fallout 4 (same functions where possible) and
port the natives (`MagelightPapyrusFO4.cpp` is a stub); event delivery waits for D7. Port the sounds
(`MagelightSoundFO4.cpp` is a stub) and regenerate the sound table from `Fallout4.esm`; HUD messages
(`Game::ShowHUDMessage`); the version-gate page text; manifests change only in their docs.
**Exit:** a script-only example mod (manifest + `.psc`) creates a view, calls into the page and plays a vanilla UI
sound.

What is already known (docs/FO4_RESEARCH.md 0.7, 0.8):
- Natives bind through F4SE's Papyrus interface (`BindNativeMethod`, port patch 0003); spike 0.7 round-tripped int,
  float, bool, string and void. Strings come back case-folded through the string pool. Never include `RE/Fallout.h`.
- The compiler: `PapyrusCompiler.exe` from the game's `Papyrus Compiler` folder, `Institute_Papyrus_Flags.flg`, base
  sources from `Data\Scripts\Source\Base\Base.zip`; `build.ps1` already runs it (the script must be flagged
  `Native` for Fallout 4, today a warning), `spikes/fo4/0.7-papyrus/compile.ps1` is the reference. `check_stage.ps1`
  still defers the .pex.
- Sounds: `UIUtils::PlayMenuSound(editorID)` (2249707), case-insensitive EditorIDs; the Skyrim built-in names'
  mapping is in 0.8 (`open` / `close` still need a choice). `tools/esm_sndr.py` lists SNDR records.
- HUD: `SendHUDMessage::ShowHUDMessage(message, sound, throttle, warning)` (2222440).
- Natives may run on Papyrus threads: their game work goes through `GameTask::Post` (on Fallout 4 that now always
  lands on the main thread, see Phase 6).

Before or alongside Phase 7, worth one short run: the Phase 3 tests (controls given back, pause and freeze, Escape
without the Pause Menu) ran while F4SE still ran the host's tasks on job threads. Phase 6 moved those tasks to the
main thread; UI mode open, type and close has run that way, the rest has not.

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
  movement, look, activate, menu, POV, sneak, Pip-Boy, zoom, jump, VATS and fighting; the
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
  The host's toggle key (Page Up) opened over the Pip-Boy at first; it is gated now (see "Toggle key gated"). A menu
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

Carried from Phase 2 (still open unless marked):
- The app page (`views/app`) needed UI mode: done in Phase 3 (Page Up opens it).
- **One 1.7 s stall on the first page frame, seen once (the first run) and not since** (four runs, both page modes
  and `forceCpu`): the present thread was inside the AMD driver (`amdxx64.dll`) called from
  `MagelightGPU.dll+0x55F9 / +0x70E0 / +0xA97B`, i.e. the first replay creating its shaders / pipeline state. Likely
  a cold driver shader cache. If it comes back, warm the driver's state at render init instead of in the first
  shown frame.
- `PlayerInLoadedCell()` is still false, so the world-ready fallback is off; F4SE's kPostLoadGame / kNewGame
  arrived in every run so far. Needs the PlayerCharacter singleton and parent-cell / 3D-loaded offsets on AE.
- `GameIsPaused` / `PauseCount` / `TextEntryCount`: done (Phases 3 and 4; `UI +0x1E0` counts pausing menus only).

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

- **D1:** done: AE 1.11.240, NG 1.10.984 and OG 1.10.163, one DLL (Phase 10b / 10c). Other builds are not declared.
- **D2:** alandtse/CommonLibF4 (MIT) at `15f504ea`, through the vcpkg overlay port `ports/commonlibf4` (port-version 2,
  built with `ENABLE_FALLOUT_F4` and `ENABLE_FALLOUT_NG`) with three patches: 0001 exact-match ID lookup and
  `try_id2offset`, 0002 AE runtime detection (`REL::Module::IsAE()`), 0003 AE's MemoryManager getter. Every address
  lives in our game seam as a `RuntimeId` (AE, NG, OG ids), never in a library inline function; the fork was not
  needed.
  Never use GPL code: libxse/commonlibf4 (after 40a93f69), commonlib-shared, LucaDotGit, Dear-Modding-FO4 and
  FalloutCascadia are all excluded. ianpatt/f4se is read for facts only, never copied.
- **D3:** VR deferred until the flat plugin is complete. **D4:** as recommended. **D5:** the user is in contact with
  Severause. **D6:** keep `Magelight.dll`, `Magelight_RequestApi` and the manifest folder; versions are four numbers
  (1.10.0.4 now); the mod's name for players is **Magelight-FO4** (the zips, the Nexus page, the installed mod).
  **D7:** done: F4SE external events.

## How we work (from the user)

- Work on branch `fo4-port`. **Commit locally, never push** unless asked. `origin` is the user's fork
  (zekew11/MagelightUI) and `upstream` is Severause's: run `git remote -v` before any push.
- Commit messages: no double quotes; end with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.
- Builds and spikes deploy into the MO2 mod **"Magelight-FO4"** of each instance: `%LOCALAPPDATA%\ModOrganizer\Fallout 4-AE`
  (AE), `Fallout 4-NG`, `Fallout 4-OG` (`...\mods\Magelight-FO4\`), never a game's Data folder. Deploy only with the
  games closed (`Get-Process Fallout4`); rename or add MO2 mods only with MO2 closed (`Get-Process ModOrganizer`).
  All three games log to the same `Documents\My Games\Fallout4\F4SE`: copy a log before the next launch.
- Claude can't play the game: give the user a short numbered play script, then read the log yourself.
- The user handles outside contact (alandtse, Severause).

## Tools and paths

- **Build a spike:** `powershell -ExecutionPolicy Bypass -File spikes\fo4\build-spike.ps1 -Spike <dir> [-Deploy]`.
  It builds into `C:\b\fo4spike\<dir>`, uses vcpkg at `C:\vcpkg` and triplet `x64-windows-static`, and refuses to
  deploy while Fallout4 runs.
- **Spike logs:** `Documents\My Games\Fallout4\F4SE\MgSpikeNN.log`.
- **Games:** AE `E:\SteamLibrary\steamapps\common\Fallout 4\Fallout4.exe` (1.11.240, F4SE 0.7.9); NG
  `E:\Games\Fallout4-NG` (1.10.984, F4SE 0.7.2, Buffout 4 NG); OG `E:\Games\Fallout4-OG` (1.10.163 by Simple Fallout 4
  Downgrader, F4SE 0.6.23, Backported Archive2 Support System, Buffout 4 1.28.6). Both NG and OG exes are Steam-DRM
  encrypted on disk: read their code in game (`spikes/fo4/ng-ids`, `spikes/fo4/og-ids`).
- **Node.js 24.22.3** (`C:\Program Files\nodejs`, installed 2026-12-06): `npm ci && npm run build` builds the
  packages and the ReactConfig example's page. It rewrites `package-lock.json`'s `"peer": true` lines: check out the
  file again, the dependencies do not change.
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

**1.10.0.4** in the MO2 mod "Magelight-FO4" of all three instances (AE, NG, OG): `F4SE\` (Magelight.dll and the
runtime), `Interface\`, `Scripts\` (`Magelight.pex`, the script demo's two), `MagelightScriptDemo.esp` at the root
(ticked in each), and `Magelight\`: `Magelight.CppPanel`, `Magelight.InspectTarget`, `Magelight.ReactConfig` (with its
page now), `Magelight.ScriptDemo`, and the kits `MgStackTest` (F8) and `MgLoadTest` (F10). Removed at the user's
request (2026-12-06), all still in the build output: MgPageRootTest (the PASS boxes) and its data, MgA11yTest, the
`Magelight.Badge` example (the clock badge and the F6 / F7 / F11 panel the earlier play scripts used), MgSpikeNG,
MgSpikeOG, and MgSpikeD7 with its esp and scripts. Nothing draws until a hotkey or a `cgf` command.

`F4SE\Plugins\Magelight\Magelight.json` in each: `{ "demoViews": false, "hotkeys": { "MgStackTest/test": "F7" } }`
(AE's also has `"memoryLogMinutes": 5`); F8 is the ReactConfig example's panel. (Until 2026-12-07 the stack tests were
rebound to F8, where ReactConfig, registered first, won and MgStackTest had no key.) 1.10.0.8 is deployed in all three. Test settings go in the mod's copy, never the Documents folder, and are put back after a run.

Deploy (games closed): copy `C:\b\mgl\stage\*` into each mod, keeping its `Magelight.json`; the test plugins
(`C:\b\mgl\tools\*\ingame\*.dll`, built with `cmake -DMG_TEST_PLUGINS=ON`) and the Badge example only when a
test needs them. The MO2 files the rename touched are backed up in the scratchpad (`mo2-backup\`).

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

### Phase 10b: Next-Gen 1.10.984, offline check (2026-12-06)

The user made a second install on 1.10.984 (`E:\Games\Fallout4-NG`, its own MO2 instance `Fallout 4-NG`, F4SE
0.7.2, the NG Address Library, Buffout 4 NG; the exe swapped by `download_depot 377160 377162
5698952341602575696`). Its exe's `.text` is Steam-DRM encrypted on disk (the AE exe's is not), so code bytes can only
be read in the running game. Checked offline against the NG bin and a Ghidra-exported 1.10.984 PDB (Nexus 64880,
read with `spikes/fo4/tools/pdb_publics.py`):
- 27 of the seam's 34 ids exist in the NG bin with the same id. Every code id lands exactly on a PDB function start;
  the named ones match (MemoryManager::Allocate, UIUtils::PlayMenuSound, UIMessageQueue::AddMessage,
  BSScaleformManager::LoadMovie, IMenu::AdvanceMovie, BSFixedString's ctor; the dtor is a thunk on both). The Present
  hook's id is the PDB's `BSGraphics::Renderer::End`: to confirm in game.
- All 8 vtables have the same RTTI class on NG, and every slot the seam checks holds the same function (VM 0x2E,
  IMenu 0/3/4, the input thunk, CursorMenu 4).
- The 7 AE-only singleton ids (47xxxxx) are absent. CommonLibF4 names NG ids for four: UI 2689028, UIMessageQueue
  2689091, ControlMap 2692014, MemoryManager getter 2193197 (all present in the NG bin; unchecked). BSScaleformManager,
  BSInputEnableManager and MenuCursor have Old-Gen ids only (absent from the NG bin).
- Not checked: the struct offsets (UI +0x190 / +0x1E0 / +0x1EC, ControlMap +0x140, MenuCursor +0x24/+0x28,
  RendererData's window and target), the code prologues.

**In game (2026-12-06), `spikes/fo4/ng-ids` (MgSpikeNG 0.2, read only), run on NG and on AE:**
- All 16 checked prologues pass on NG, the Present hook and the NG MemoryManager getter (2193197) included.
- The NG ids of the seven AE-only singleton slots, each found by two methods (a pointer search for the object the
  RTTI scan finds, and the `mov rcx,[rip+d]` before every call to its member functions in the decrypted code), and
  the same methods recover every one of the seam's AE ids on AE:

  | Slot | AE | NG | NG evidence |
  |---|---|---|---|
  | UI | 4796314 | 2689028 | RTTI; the only pointer to the UI object |
  | UIMessageQueue | 4796377 | 2689091 | the only pointer to the queue; leads AddMessage's callers (3 of 11, as on AE) |
  | ControlMap | 4799307 | 2692014 | the text-entry count (+0x140) is 1 with the console open |
  | BSScaleformManager | 4796889 | 2689600 | the only pointer to the object; 47 of 47 LoadMovie calls |
  | BSInputEnableManager | 4796297 | 2689007 | 71 of 71 AllocateNewLayer / EnableUserEvent calls |
  | MenuCursor | 4803837 | 2696546 | the only pointer to the object |
  | MemoryManager getter | 4471522 | 2193197 | prologue |

- Fields, same on both: UI menu stack +0x190 (Fader / Main / ButtonBar / Cursor at the main menu; HUD / Fader /
  ButtonBar in game), pause count +0x1E0 (1 with the console, Pip-Boy, Pause Menu, 0 after), ControlMap +0x140,
  MenuCursor +0x24 / +0x28, RendererData window 0 swapchain (dxgi) and back-buffer view (d3d11). Not exercised: the
  freeze count +0x1EC (0 throughout), IMenu's own fields, input events, the input-enable layer's layout.
- Logs: scratchpad `ng/MgSpikeNG-ng.log`, `-ng2.log`, `-ae.log`.

**NG support, 1.10.0.2 (`0c68b87`):** the seven ids are `RuntimeId`s in GameFO4.cpp, chosen by
`REL::Module::IsAE()`; the plugin record and the in-game test plugins declare 1.10.984 beside 1.11.240. First NG run
(2026-12-06, F4SE 0.7.2, the user: "all looks good"): the badge, F6 / F7 with mouse and typing, MgStackTest 16 of 16
(page thread), MgPageRootTest 19 PASS 0 FAIL, MgA11yTest listener registered, hotkeys refused over the Pip-Boy and
the console, a quick save and load, the VM's DispatchMethodCall found at slot 0x2E and 28 natives bound. No fault, no
error but ReactConfig's known missing page, and no stall report at either load (1.10.0.1's fix; NG showed no
load-start gap anyway). Log: scratchpad `ng/Magelight-ng1.log`.
Second NG run (`"composite": "engine"`, MagelightScriptDemo.esp enabled): engine mode hooked
`BSGraphics::Renderer::Present` at NG +0x16fd270 and drew from it all session (about 0.04 ms a frame); the script
demo's four external events were each delivered to its one registered script through F4SE 0.7.2 (ViewDomReady,
JS_mlDemoSend, UIModeExited, JSResult), with the notifications the user saw. AE re-run on 1.10.0.2 (F4SE 0.7.9):
MgStackTest 16 of 16, the panel, three loads with no stall report (1.10.0.1's fix; 8 of 16 loads reported before).
No fault and no new warning in any of them. Logs: scratchpad `ng/Magelight-ng2.log`, `Magelight-ae-1.10.0.2.log`.
NG runs A and B (2026-12-06): `"composite": "ui"` drew in the UI pass with the Pip-Boy and Pause Menu over it;
MgLoadTest on the page thread kept the game thread at 0.06-0.14 ms a frame for script 2-20 ms and layout (the page
at 49 frames/s at 20 ms), and Hang froze only the pages (the watchdog's 5 s report with the page thread's stack),
Escape gave the controls back. `"auto"` drew at Present; alt-tab kept the badge; `Throw`: the EvalAsync throw came
back as `Magelight_JSError` (no subscriber), the uncaught timer error was logged, the page answered after. No new
warning. Logs: scratchpad `ng/Magelight-ng-runA.log`, `-runB.log`. Not yet on NG: a soak, `pageThread` off.

### Phase 10c: Old-Gen 1.10.163, the ids (2026-12-06)

Install: `E:\Games\Fallout4-OG` (exe 1.10.163 by Simple Fallout 4 Downgrader, F4SE 0.6.23, Backported Archive2
Support System, Address Library 1.10.163, Buffout 4 1.28.6), MO2 instance `Fallout 4-OG`. The OG exe's .text is
Steam-DRM encrypted on disk, as NG's. Candidates came from CommonLibF4's OG ids (RelocationID's first, or a bare `ID()`
in a header the fork did not port), F4SE 0.6.23's 1.10.163 offsets (read for facts) mapped through the OG bin, and the
vtables' slots; `spikes/fo4/og-ids` (MgSpikeOG, `5c13691`, loaded through `F4SEPlugin_Query`) checked them in game and
found the rest; each function's bytes were compared with AE's own (`scratchpad og/MgSpikeOG.log`).

All seven vtable ids are the same on OG. Every other id differs:

| Seam | AE / NG | OG | How it was checked |
|---|---|---|---|
| RendererData slot | 2704429 | 1235449 | swapchain (+0x70) in dxgi, back view (+0x88) in d3d11 |
| UI slot | 4796314 / 2689028 | 548587 | RTTI UI, F4SE; stack +0x190, pause +0x1E0, names at IMenu +0x50 |
| MemoryManager getter | 4471522 / 2193197 | 343176 | AE prologue |
| Allocate / Deallocate | 2267872 / 2267874 | 652767 / 1582181 | AE prologues |
| ShowHUDMessage | 2222440 | 1163005 | same body, one more push (prologue differs) |
| PlayMenuSound | 2249707 | 1227993 | AE prologue |
| DispatchMethodCall (VM slot 0x2E) | 2315167 | 1392276 | same frame and 7th-argument read |
| ControlMap slot | 4799307 / 2692014 | 325206 | text entry +0x140 rose with the console |
| RegisterMenu | 2284766 | 1519575 | F4SE; same TLS shape |
| AddMessage | 2284929 | 1182019 | its calls load the queue slot |
| UIMessageQueue slot | 4796377 / 2689091 | 82123 | F4SE; AddMessage's calls |
| BSScaleformManager slot | 4796889 / 2689600 | 106578 | RTTI, F4SE; all 31 LoadMovie calls load it |
| LoadMovie | 2287422 | 1526234 | F4SE; same shape |
| IMenu ctor / dtor | 2287369 / 2287370 | 660909 / 1444883 | the only two functions that load IMenu's vtable; AE prologues |
| IMenu deleting dtor, input thunk | 2287397 / 2287396 | 42932 / 505153 | vtable slots; thunk AE prologue |
| IMenu ProcessMessage / AdvanceMovie | 2287371 / 2287372 | 819719 / 1165196 | slots 3 / 4, F4SE; CursorMenu slot 4 the same |
| BSFixedString(const char*) | 2268666 | 640273 | F4SE; same ops reordered (prologue differs) |
| ~BSFixedString | 2268670 | 1204430 | AE's is `jmp` release(Entry*&) 2268720; OG's release has its prologue |
| Renderer::Present | 2276834 | 700869 | AE prologue at 5 places; the one whose body matches AE's |
| BSInputEnableManager slot | 4796297 / 2689007 | 781703 | all 21 AllocateNewLayer and 47 EnableUserEvent calls load it |
| AllocateNewLayer / EnableUserEvent | 2268244 / 2268263 | 537494 / 1432984 | AE prologues |
| MenuCursor slot | 4803837 / 2696546 | 695696 | RTTI; position +0x24 / +0x28 |

Six prologue checks differ (ShowHUDMessage, RegisterMenu, AddMessage, LoadMovie, BSFixedString ctor and dtor): the seam's
ResolveCode needs an OG prologue for each. F4SE 0.6.23 sends its messages on the same threads as 0.7.x (PostLoad on the
main thread, GameDataReady and InputLoaded on one other, Pre/PostLoadGame on another). Magelight on OG still needs:
`F4SEPlugin_Query` beside `F4SEPlugin_Version`; a third id per `RuntimeId` (OG by version, 1.10.163); the CommonLibF4
port's MemoryManager getter on OG (patch 0003 picks AE or NG only: RE::malloc would fail); the OG prologues above;
then the Phase 9 kits on OG.

**OG support, 1.10.0.3 (`05ac63b`) and 1.10.0.4 (`5b1819e`):** every non-vtable id a three-way `RuntimeId` (OG by
version 1.10.163), OG prologues for the six, `F4SEPlugin_Query` in Magelight and the test plugins, CommonLibF4 built
with `ENABLE_FALLOUT_F4` (its RelocationIDs give OG ids on OG; port-version 2). First OG run (1.10.0.3): pages, UI mode,
input, MgStackTest 16 of 16 and the hotkey gates worked, but the first script call faulted inside OG's VM: NG changed
`DispatchMethodCall`'s parameters, and OG takes the game's own `msvc::function` for the arguments (CommonLibF4's
FunctionArgs.h / SendPapyrusEvent.h say so). The v4 sink's guard caught it outside F4SE's
`GetExternalEventRegistrations`, so F4SE's registrations lock stayed held and the next load (F9) waited on it for good
(the loading thread's stack in F4SE, a wait; no crash log). 1.10.0.4 calls `DispatchMethodCallOG` with a FunctionArgs
on OG and gives each call its own SEH frame inside F4SE's callback (a fault ends script delivery for the session,
logged after F4SE returns). Second OG run (1.10.0.4, 2026-12-06): no fault, no new warning; MgStackTest 16 of 16,
MgPageRootTest 19 PASS 0 FAIL, the script demo's four events each dispatched to its script, two quick loads.
Logs: scratchpad `og/Magelight-og1.log`, `og/Magelight-og2.log`. Not yet on 1.10.0.4: AE and NG (the library rebuild
and the dispatch change reach them); on OG, a soak.
OG runs A-C (1.10.0.4, 2026-12-06): `"composite": "ui"` drew in the UI pass under the Pip-Boy and Pause Menu;
MgLoadTest kept the game thread at 0.05-0.16 ms a frame for script 2-20 ms and layout (the page at 49 frames/s at
20 ms), Hang froze only the pages (the watchdog's 5 s report). `"engine"` hooked Renderer::Present at OG +0x1d0b670 and
drew from it all session (0.03 ms a frame). `"auto"` drew at Present; alt-tab kept the badge; `Throw`: the EvalAsync
throw came back as `Magelight_JSError`, the uncaught timer error was logged, the page answered after. No new warning.
Logs: scratchpad `og/Magelight-og-runA.log`, `-runB.log`, `-runC.log`.
NG on 1.10.0.4 (2026-12-06): read as NG with the OG-enabled library, DispatchMethodCall at slot 0x2E, 28 natives,
MgStackTest 16 of 16, ViewDomReady dispatched to the script demo, a quick load; no fault, no new warning (scratchpad
`ng/Magelight-ng-1.10.0.4.log`). AE on 1.10.0.4 (F4SE 0.7.9): the same checks pass, no fault, no new warning
(`ng/Magelight-ae-1.10.0.4.log`). 1.10.0.4 is checked on all three runtimes; a soak on NG and OG is still open.

## Open items carried forward

- **Phase 9's soak, part 1 (2026-12-06, 1.10.0.0, about an hour):** 16 quick / Main Menu loads, pages opened and
  closed, the Pip-Boy, Pause Menu, console and terminals; the user saw nothing odd. No fault and no error but the
  known ReactConfig page. Magelight's memory was flat from 13:05 to 13:55 (JS 3.5 MB, tiles 64.8 MB, render targets
  107.2 MB, 11 views live); the game's private bytes moved between 5.9 and 7.4 GB with its loads. Eight stall
  reports, every one the game's own 1.5-1.7 s without a frame as a quick load begins (kPreLoadGame came about 1.5 s
  before each; main thread in its message loop): 1.10.0.1 makes the watchdog skip a gap a load began
  (`NoteLoadBegun`, at most 10 s), since each such report counted toward its cap of 12 a session. Not exercised:
  hibernation (no deployed view sets it), a New Game. Still open: the longer soak, with those two. The log is in
  the scratchpad (`soak1-Magelight.log`).
- **`/code-review` over the branch:** deferred by the user to a fresh session.
- **Low-memory guard in game:** not raisable on the user's PC (page files can grow by 91 GB); needs a PC short of
  commit.

- **Phase 5 (deferred):** the gamepad stage (pad codes, the B close, `s_heldPad`, `EndControlsHold`) needs a real
  XInput pad; spike 0.3's gamepad questions are open too.
- **Phase 3 leftovers:** the cursor pin (`InstallCursorPin`, a stub) for a menu a script opens over a page; a pause
  changed in place on an open page has no Fallout 4 caller until Phase 7's natives.
- **From 0.3, still to confirm:** the main menu dispatches one input queue twice (a press acted on twice: hotkeys
  dedupe the same key within 250 ms, the gamepad router does not); a page's Tab against the game's Alt+Tab check
  (not seen). Settled: the `WM_CHAR` block (typing reached nothing in Phase 4), the game's `ClipCursor` (it stops
  while a cursor menu is open, 0.4), the virtual-key table (the seam converts to the host's scancodes; the
  polled-keys rule reads virtual keys).
- **Not run:** the Japanese IME (Phase 4's exit), a plugin's polled key read hidden, another mod's input layer
  against ours (0.5 only), `tools/input-test` with the F4SE path rule.
- `PlayerInLoadedCell()` is still false (the world-ready fallback is off; F4SE's messages arrived in every run).
- The React config example: Node.js 24 is installed (2026-12-06); `npm ci && npm run build` then `build.ps1
  -Examples` builds its page (`example Magelight.ReactConfig: built`), and it is deployed to all three installs.
- From 0.1, settled: F4SE 0.7.x never calls `F4SEPlugin_Query` (its loader reads `F4SEPlugin_Version` only); 0.6.23
  (Old-Gen) calls only Query and Load. Magelight exports both (1.10.0.3).
- The 1.7 s first-frame stall in the AMD driver, seen once (not seen in Phase 8's five launches). The stack
  guarantee with Buffout 4 AE + CrashLoggerAE: none (Phase 8 run 5).

## Commits on `fo4-port` (the earlier phases)

See `git log` (`origin` is the user's fork; `upstream` is
Severause's). Today, Phase 10b / 10c and the release prep: `c5db3c2` .. `7f3b3b5`. Phase 1: the seam
(`09a22b8` .. `365c524`), the switch (`42e0803`), Phase 1 done (`bbdb912`). Phase 2: the renderer and menu stack
(`c02889a`), the menu events and main-menu world-ready (`abda524`, `0b79a8e`). Phase 3: the engine menus (`73443d5`),
input stages and cursor (`c5f7aea`, `1454945`), the keyboard mute and closing key (`44f9154` .. `2985f20`), controls
(`2ba3992`), pause and freeze (`5ae8789`), the menu gate (`3b70d99`), the toggle-key gate and cursor scale (`a8c0b89`,
`7e33669`). Phase 4: `61fd66e`. Phase 6: the held F4SE tasks (`36fd3e9`). Plus the handoff and CLAUDE.md commits.
