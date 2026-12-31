# Magelight UI → Fallout 4: porting plan

Branch `fo4-port`, starting from `7f18fb6` (host 1.10.0, Skyrim SE/AE/VR). The goal is a Magelight host that runs
as an F4SE plugin on Fallout 4. It keeps the same web UI engine, page core, public C API and manifest format, so
pages and C++ consumers move across with little or no change.

Statements below marked **(verify)** are what we expect from Fallout 4 / CommonLibF4. They have not yet been
confirmed against the game. Phase 0 exists to confirm or correct them before any product code changes.

---

## 1. Scope

**In scope (first release)**
- Fallout 4 flat, through F4SE, on Anniversary 1.11.x (decision D1). Next-Gen / Old-Gen compatibility comes in later
  builds.
- The whole host feature set that does not depend on VR: views, UI mode, mouse/keyboard/IME, gamepad, page
  thread, low-memory guards, hot reload, manifests, the v1–v4 C API, the Papyrus tier, sounds, main-menu and
  loading-screen pages.

**Out of scope for the first release (revisit later)**
- Fallout 4 VR: `src/MagelightVR/` is compiled out and every `IsVR()` branch is fixed to false. Deferred until the
  flat plugin is complete (D3). Phase 11 covers it.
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

## 2. Decisions

| # | Decision | Status |
|---|---|---|
| D1 | Which Fallout 4 runtimes: Old-Gen 1.10.163, Next-Gen 1.10.984, Anniversary 1.11.x | **Done (2026-12-06).** The first build targeted **Anniversary 1.11.240** only, through the F4SE Address Library; 1.10.0.2 added Next-Gen 1.10.984 and 1.10.0.4 Old-Gen 1.10.163, one DLL for the three (Phase 10b; Handoff.md has the id tables and the runs). The seam keeps the per-runtime ids (`RuntimeId`); the library fork of section 2.2 item 5 was not needed. Earlier AE updates (1.11.137 to 1.11.221) are not declared. |
| D2 | Which CommonLibF4 fork | **Decided: `alandtse/CommonLibF4` (MIT), patched in its overlay port; fork at the end** (sections 2.1, 2.2). Pin an alandtse commit as an overlay port (as is done today) with two small patches: an exact-match ID check on flat, and AE classified as its own runtime. Magelight's own addresses (AE IDs, and NG IDs where known) live in the game seam (`src/GameFO4.cpp`, Phase 1.4), not in the library. Fork alandtse only at the end, when D1's backwards compatibility or upstreaming makes it worth it: the seam's IDs move into the library classes then. Pinning libxse is ruled out: its REL layer is GPL. The rule stays **MIT** at the pinned commit (as `ports/commonlibsse-ng/portfile.cmake` applies: no GPL code goes into the plugin), with VS 2026 + vcpkg builds. |
| D3 | Fallout 4 VR | **Deferred until the flat plugin is complete.** Keep the VR sources in the tree but out of the build, so upstream VR fixes still merge. |
| D4 | Repository strategy | **Decided (as recommended).** Convert in place on this branch (Fallout 4 only), and move engine calls behind a thin seam (`src/Game*.cpp/.h`, Phase 1.4). Then `Magelight.cpp` changes little compared with upstream, and upstream fixes to the game-agnostic logic keep merging. No single binary for both games: there are 580 `RE::` uses in `Magelight.cpp` alone, and the two engines' rules would interleave. |
| D5 | **Ultralight licence / DLL rename permission** | **Confirmed in writing (the user, 2026-12-20)**: a Fallout 4 build may ship the renamed runtime under the Free licence terms; the permission is kept with the release records. Before that: we were in contact with Severause. `build.ps1` says the written permission from Ultralight to rename and patch its DLLs is *the author's* (Severause's), and that other mods must not rename them. Confirm in writing that a Fallout 4 build may use the renamed runtime under the Free licence terms before anything is published. Development builds are not affected. |
| D6 | Product identity and version | **Decided.** Keep `Magelight.dll`, `Magelight_RequestApi`, and the manifest folder `Data/Magelight/<ModId>/`. The version line starts at **`1.10.0.0-fo4`**. The first three numbers are the upstream Magelight version the build is based on. The fourth counts Fallout 4 builds on that base (`1.10.0.1-fo4`, `1.10.0.2-fo4`, …). Merging a new upstream Magelight version moves the first three to match it and resets the fourth to 0. CMake's `project(... VERSION a.b.c.d)` carries all four numbers, and `-fo4` marks the CHANGELOG's headings. The mod's name for players is **Magelight-FO4** (decided 2026-12-06): the zips are `Magelight-FO4-<ver>.zip` (`tools/package.ps1`'s default on this branch), and the Nexus page and the installed mod carry it. Say so in CHANGELOG. |
| D7 | How Papyrus receives host events | **Decided 2026-12-06:** F4SE's external events. A script calls `RegisterForExternalEvent("Magelight_<Event>", "Callback")`; the host walks `GetExternalEventRegistrations` and calls each callback with `DispatchMethodCall`, giving `(string strArg, int view)`. The spike `spikes/fo4/d7-events` passed on AE (`docs/FO4_RESEARCH.md` D7). The registrations live in F4SE's cosave. |

### 2.1 D2 research (checked 2026-12-03 against GitHub and the sources)

| Fork | Licence | Last push | AE 1.11.x | Notes |
|---|---|---|---|---|
| `libxse/commonlibf4` (the main line; `shad0wshayd3/CommonLibF4` redirects here) | **GPL-3.0-or-later** since `0d96d540` (2026-07-26). Its `LICENSE` said MIT before that, **but** since `f5577367` (2025-05-03) REL, REX, the Address Library loader, the trampoline and hooks come from the submodule `libxse/commonlib-shared`, which has been **GPL-3.0 since its first commit** | 2026-11-17 | 137 – 240 | Its `EXCEPTIONS` file (a "Modding Exception") lets *the game's code* link with it. It does not free a plugin's own code: the same reading as `ports/commonlibsse-ng/portfile.cmake`. **So no libxse commit since May 2025 is MIT-clean. Excluded.** |
| `alandtse/CommonLibF4` ("CommonLibF4 NG") | **MIT** throughout; deps `rsm-mmio` and `spdlog` (MIT) | 2026-11-08 (active) | **none** | OG 1.10.163, NG 1.10.984, VR 1.2.72 from one DLL. Builds with CMake + vcpkg, as we do. Section 2.2 sizes the AE work. |
| `powerof3/CommonLibF4` | **MIT**, REL kept in-tree (the pre-`commonlib-shared` layout) | 2026-01-03 (stale) | 137, 159, 169 | Single runtime, AE only: one ID per address, so no OG/NG. Some classes still carry OG-era IDs, which are wrong on AE (e.g. `MenuCursor`'s functions). It is 27 commits ahead of and 219 behind libxse. **Verify** that its in-tree REL has no code that came from `commonlib-shared`. |
| `Ryan-rsm-McKenzie/CommonLibF4` (original) | MIT | 2025-11-14 | not checked | Expected Old-Gen only (**verify**). |
| `LucaDotGit/CommonLibF4` (OG + NG + AE 1.11.191+), `Dear-Modding-FO4/commonlibf4`, `FalloutCascadia/CommonLibF4` | GPL-3.0 | 2026 | yes | Excluded: licence. |

This corrects the first pass of this section, which recommended pinning libxse at its last MIT commit (`40a93f69`):
that commit builds against the GPL `commonlib-shared`. The MIT candidates are therefore **alandtse** (add AE) and
**powerof3** (AE only, stale, needs repair). Chosen: **alandtse**, patched in the overlay port, with Magelight's addresses kept
in the seam (section 2.2). powerof3's MIT AE IDs may be used as hints, checked against the Address Library and never
trusted unverified. Ask alandtse whether AE support is already planned or under way.

GPL sources (libxse after May 2025, commonlib-shared, LucaDotGit) were read for this sizing only. No code or ID
tables are copied from them: every AE ID and layout we add comes from the Address Library files, our own reverse
engineering, or an MIT source, and the commit says which.

### 2.2 AE on `alandtse/CommonLibF4`: a patched overlay port now, a fork at the end

Facts found (the libxse numbers come from its NG → AE transition, `34736526` "last before AE" to `40a93f69`):
- **Address Library format:** AE ships `Data/F4SE/Plugins/version-1-11-x-0.bin` in the same plain format as NG
  (a count, then sorted `{id, offset}` pairs; every F4SE `version-*.bin` loads as format "V0"). alandtse's
  `IDDB` reads it unchanged.
- **The ID space carries over.** AE keeps NG's ID numbers wherever the code did not move. About 80% of libxse's
  function and global IDs were unchanged (708 of 888), and 179 changed. Most of the changed ones are data globals and
  singletons, which got new 47xxxxx IDs (e.g. `ControlMap` singleton 2692014 → 4799307). Each later AE point
  release (169, 191, 221) changed only the runtime constant, with no ID changes.
- **Vtables and RTTI:** 495 of about 9,900 vtable IDs changed, 688 were added and 299 removed. Of the 7,584 vtables
  alandtse shares with libxse, 350 differ on AE. Every RTTI ID was regenerated.
- **alandtse today:**
  - `Module::load_version` classifies by `build > 163 → NG`. So AE 1.11.169 and later already load as "NG" and
    read their AE bin with NG IDs, and 1.11.137 / 1.11.159 are misread as Old-Gen.
  - `IDDB::id2offset` checks for an exact ID match only on VR. On flat, a missing ID silently resolves to the next
    ID's offset. An NG ID that AE moved is therefore a wrong address, not a clean failure.
  - Its NG coverage is thin: 309 addresses have `RelocationID(og, ng)`, while 472 still have a single `REL::ID`
    (mostly OG only, wrong on NG and AE). Among the APIs Magelight needs, these are OG only: the
    `RendererData` singleton (the swapchain), all of `MenuCursor`, `BSInputEnableManager` and
    `BSScaleformManager`, `BSInputDeviceManager`, `BSAudioManager`, 5 of 7 in `UI`, 3 of 4 in
    `SendHUDMessage`, and `MenuControls`. `ControlMap` and `UIMessageQueue` have NG IDs, but
    `ControlMap::SetTextEntryMode`'s (2268339) is one that moved in AE.
  - Its recent commits fix per-runtime **virtual slots** between OG and NG (`NiObject`, `NiAVObject`,
    `IVirtualMachine::CreateObject`): layouts do differ between runtimes, and AE may move more.
  - `PluginVersionData` (the NG-style F4SE plugin record) exists. The F4SE task interface and Papyrus
    `BindNativeMethod` are present.
- **Magelight's surface is small.** On Skyrim, `src/` uses 49 distinct `RE::` types, one direct relocation and two
  vtable hooks (`CursorMenu` and the keyboard device). The Fallout 4 equivalent should be roughly **40–70
  addresses** plus a handful of vtables and layouts.

**Approach.** Use alandtse for what does not change between runtimes, or changes rarely: types, layouts, F4SE
plumbing, the Address Library loader. Keep every address Magelight calls, hooks or reads in the game seam
(`src/GameFO4.cpp`, Phase 1.4) as local IDs, so the library never has to know about AE. A runtime change then touches
the seam, not a library branch. Two library fixes cannot live in the seam; they go in the overlay port as patch files
(`vcpkg_from_github(... PATCHES ...)`), pinned with the commit. Fork alandtse only at the end of the project.

**Why not target NG first and fork later** (considered 2026-12-03, rejected). alandtse's NG coverage of what
Magelight needs is thin (above), so an NG port finds most of the same 40–70 addresses anyway. It would save only the
AE runtime patch and the AE vtable/RTTI tables. It would also need a second game install held at 1.10.984 (the dev
machine runs AE 1.11.240), and the whole port would be checked twice: about 20% of IDs, the vtables that moved and
any changed layouts found again on AE, and every in-game check re-run. Deferring the fork works just as well while
targeting AE.

**Rules while the addresses live in the seam:**
- Magelight calls no alandtse inline function whose ID is NG-only or OG-only. The seam wraps the call with its own
  AE ID instead (e.g. `ControlMap::SetTextEntryMode`, whose NG ID 2268339 moved in AE). A type's layout and
  members may be used from the library once item 4 below checks them on AE.
- The vtables Magelight hooks or reads (`CursorMenu`, the keyboard device, the menus it derives) take their AE IDs
  from the seam, never from the library's `RE::VTABLE` / `RE::RTTI` tables, which hold OG/NG IDs.
- Each seam address records its AE ID, its NG ID where known (for D1 later), and where it came from (Address
  Library files, our disassembly, an MIT source, or the decompilation: never a GPL fork).
- Every seam address is resolved and checked at load, before any hook is written. A missing ID or a failed byte
  check turns that feature off with a log line (risk 5).

The work:

| # | Item | When | Size |
|---|---|---|---|
| 1 | **Patch: exact-match ID lookup on flat** (`IDDB::id2offset`), failing with the missing ID's number. Without it an ID AE moved resolves silently to the next ID's address. This is the safety net for everything else. | now (Phase 1.1) | S |
| 2 | **Patch: AE runtime detection** (`Module::load_version`: minor version 11 classifies as NG, plus `Module::IsAE()` and the `RUNTIME_1_11_*` constants). AE stays `Runtime::NG`, not a new enum value: the library picks every id by `IsNG()`, and AE shares the NG id space. Today's `build > 163 → NG` already loads 1.11.169+ as NG with the right AE bin; the patch stops 1.11.137 / 1.11.159 being read as Old-Gen and lets the seam ask whether it is on AE. No new ID slot in `RelocationID`. | now (Phase 1.1) | S |
| 3 | **F4SE on AE.** Confirm that AE's F4SE (1.11.240 on the dev machine) accepts `PluginVersionData` as alandtse writes it, and how `UsesAddressLibrary` / `IsLayoutDependent` are judged. | now (Phase 0.1) | S |
| 4 | **Magelight's addresses and layouts in the seam**: the 40–70 IDs, the hooked vtables, and the layout of each class Magelight derives from, hooks or reads (`IMenu` / `GameMenuBase`, `BSInputEventUser`, `CursorMenu`, `MenuCursor`, the keyboard device, `InputEvent` / `ButtonEvent`, `BSTEventSink`, `UI` (menu map), `RendererData` (swapchain), `UI_MENU_FLAGS`, `BSInputEnableManager`, `IVirtualMachine`). Each is found as its phase needs it, with a `static_assert` or a load-time byte check. The list is built during the Phase 0 spikes. The address hunting can wait for the open-source decompilation expected around January 2027 (check which executable it matches, whether it maps names to addresses, and its licence first). | Phases 0–8 | M–L (the bulk) |
| 5 | **The fork, at the end.** An AE slot in `RelocationID` / `VariantID` / `VariantOffset` that defaults to the NG ID (so only the ~20% that moved need a value); the seam's IDs moved into the library classes; AE RTTI / vtable tables generated with alandtse's `RTTIDump` run on AE; patches 1 and 2 folded in. Offer items 1, 2 and the AE slot upstream. | Phase 10b (D1) | M |

Overall, the AE work before release is **small** in the library (two patches) plus the address and layout work of
item 4, which the seam needs anyway. The fork (item 5) moves to the end, where D1's NG/OG builds need it.

Phase 0.1 settles the details with:
1. Get the AE 1.11.240 Address Library bin (Nexus mod 47327). The dev machine has the game and F4SE 1.11.240 but no
   AE bin.
2. Write patches 1 and 2, pin the overlay port, load a hello-world plugin on 1.11.240, and resolve the `RendererData`
   and `UI` singletons through seam IDs.
3. Confirm item 3 (F4SE on AE).
4. Start item 4's list during spikes 0.2–0.8, marking each address as known in alandtse (NG), known in powerof3 (AE,
   MIT), or to be found.
5. Ask alandtse about AE plans, and whether they would take items 1, 2 and the AE slot upstream.
6. Check powerof3's in-tree REL provenance, in case its AE IDs are wanted as a cross-check.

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
checks run on AE 1.11.x (D1), with `pageThread` on and off.

### Phase 0: research spikes (no product code)
Write the findings into `docs/FO4_RESEARCH.md` as we go. Each spike is a throwaway plugin or reading of
CommonLibF4 / F4SE sources.

0.1 **Toolchain.** Shortlist CommonLibF4 forks and check licence, Address Library support for D1, and maintenance
state (sections 2.1 and 2.2 have the findings and the steps that settle D2). Build a hello-world F4SE plugin with our
vcpkg/Ninja/VS 2026 setup and load it on AE 1.11.x. → Settles D2.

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

0.7 **Papyrus.** Native binding in the chosen fork and a global native script. Compile a test `.psc` with the
Fallout 4 compiler from the command line. Event delivery to scripts (D7) is deferred.

0.8 **Sounds, HUD and text entry.** How to play a UI sound, the vanilla UI sound list in `Fallout4.esm`, the HUD
message API, and the text-entry flag.

**Exit:** every **(verify)** in section 3 is confirmed or corrected in `docs/FO4_RESEARCH.md`, and D2 is decided
(D3 and D7 stay deferred).

### Phase 1: build system and an inert plugin
1.1 Replace the overlay port with `alandtse/CommonLibF4` (D2): pinned commit and SHA, licence note in its
`portfile.cmake`, and section 2.2's two patches (exact-match ID lookup, AE runtime). Update `vcpkg.json` and
`cmake/PCH.h`.

1.2 `CMakeLists.txt`: drop the VR sources from the build (option `MG_VR OFF`), keep the targets, and set the
version to `1.10.0.0` (D6: four numbers; the zips are named `Magelight-FO4-<ver>`).

1.3 `build.ps1`:
- stage `F4SE\Plugins\Magelight\…`;
- find the Fallout 4 Papyrus compiler through Steam's library folders / `MAGELIGHT_FO4_DIR` with
  `Institute_Papyrus_Flags.flg`;
- update the stage-cleanup paths.

Update `tools/check_stage.ps1`, `tools/package.ps1` and the CI workflow to match.

1.4 **The game seam.** Add `src/Game.h` + `src/GameFO4.cpp`: one function per engine operation that the host uses
(get the swapchain, open/close the focus menu, suspend/restore controls, the text-entry flag, is-menu-open,
world-ready, HUD message, play sound, …). `Magelight.cpp` calls the seam instead of `RE::`, which keeps its diff
against upstream small. The seam also holds every engine address Magelight uses, with its AE ID (and NG ID where
known), checked at load (section 2.2's rules). Stub everything that is not needed yet.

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
- Rewrite `papyrus/Magelight.psc` for Fallout 4 (same functions where possible) and port the natives. Event
  delivery waits for D7 (deferred).
- Port `MagelightSound.cpp` and regenerate the sound table from `Fallout4.esm`. HUD messages. The version-gate page
  text. Manifests: only the docs change.

**Exit:** a script-only example mod (manifest + `.psc`) can create a view, call into the page, and play a vanilla
UI sound. Receiving DOM-ready and JS events is added once D7 is decided.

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

**Exit:** every in-game kit passes on AE 1.11.x, and there are no faults in the soak logs.

### Phase 10: docs, header and release
- `CLAUDE.md`: rewrite the changed invariants (table in section 5) and the build/deploy section.
- `docs/*`, `README.md`, `CONTRIBUTING.md`, `RELEASING.md`, `api/MagelightUI_API.h` comments, the `packages/`
  wording, and CHANGELOG.
- Run `/code-review` over the branch. `tools/check_abi.py` must pass with no ABI change.
- Release only after D5 is confirmed in writing (confirmed 2026-12-20).

### Phase 10b: backwards compatibility (D1) — done 2026-12-06 (Handoff.md Phase 10b / 10c)
- Fork `alandtse/CommonLibF4` (section 2.2, item 5): the AE ID slot, the seam's IDs moved into the library classes,
  AE RTTI / vtable tables, and patches 1 and 2 folded in.
- Next-Gen 1.10.984, then Old-Gen 1.10.163: per-runtime IDs and layouts, and the byte checks of risk 5. Re-run
  Phase 9's kits on each added runtime.

### Phase 11 (optional, after the flat plugin is complete): Fallout 4 VR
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
5. **Several runtimes.** AE is first (D1), but AE point releases, and later Next-Gen/Old-Gen, differ in addresses
   and sometimes layouts. Each hook needs a byte check, as `InstallEngineEndHook` does today, so that a mismatch turns a feature off rather than
   crashing.
6. **Licence / permission.** D5 was confirmed in writing on 2026-12-20.
   D2: the main CommonLibF4 line (libxse) is GPL, including its REL layer since May 2025, so we extend the MIT
   `alandtse/CommonLibF4` with AE ourselves (sections 2.1, 2.2). No ID or layout may be copied from a GPL fork.
7. **Upstream drift.** The Skyrim repo keeps moving. The seam (1.4) keeps merges cheap. Merge upstream `main` at
   the end of each phase, not at the end of the project.
8. **No Fallout 4 consumer yet.** Use the examples (`Magelight.CppPanel`, `ReactConfig`, a Papyrus example) as the
   stand-in consumer for every in-game check.

---

## 7. Rough size

| Phase | Size | Notes |
|---|---|---|
| 0 Research | M | Mostly in game with throwaway plugins. Decides the size of everything else. |
| 0b AE on alandtse's CommonLibF4 | S + item 4 | Section 2.2: two overlay-port patches now. Item 4 (addresses and layouts in the seam) is spread over Phases 0–8. The fork (M) comes in Phase 10b. |
| 1 Build / inert plugin | M | Port, scripts, seam, entry point. |
| 2 Rendering | M | Small if the thread model matches. L if not. |
| 3 UI mode / menus / cursor | L | ActionScript 3 SWF, menus, controls rewrite. |
| 4 Keyboard / text | M | |
| 5 Gamepad | M | Done 2026-12-30 (1.12.5.6), run with an Xbox pad on AE, NG and OG. |
| 6 Main-menu / loading pages | S–M | Depends on Phase 0.2. |
| 7 Papyrus / sounds | M | |
| 8 Compatibility | M | |
| 9 Hardening | M | |
| 10 Docs / release | M | Many docs. |
