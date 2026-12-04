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

**Early observation from the 0.1 run** (F4SE message threads; not the Present probe yet). F4SE's loader logged
`main thread id = 13052`.

| F4SE message | Thread |
|---|---|
| plugin load, kPostLoad, kPostPostLoad | 13052 (main) |
| kGameDataReady, kGameLoaded | 20124 |
| kPreLoadGame, kPostLoadGame | 12168 |
| kPreSaveGame, kPostSaveGame, kDeleteGame (the exit save) | 13052 (main) |

Unlike SKSE on Skyrim, **F4SE delivers the data-ready and load-game messages off the main thread.** Magelight's
world-ready rule (`s_worldReady` set at kPostLoadGame / kNewGame, invariant 1) and anything else its message
handler does must not assume the main thread there: set an atomic flag and let the main thread act on it. The 0.2
spike confirms this, adds kNewGame, and probes Present's threads.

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
