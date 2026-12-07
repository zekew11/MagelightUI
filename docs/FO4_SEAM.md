# The game seam (Phase 1.4)

Working document for PortingPlan.md Phase 1.4 (decision D4): every engine call the host makes moves behind
`src/Game.h`, so `Magelight.cpp` and the other host files keep only game-agnostic logic and their diff against
upstream stays small. Delete this file when Phase 1 is done; its design notes go into `CLAUDE.md` then.

## Shape

- **`src/Game.h`**: the interface, engine-free (no `RE::`, `SKSE::`, `F4SE::`, `REL::` in it). Two directions:
  - `namespace Game`: what the host asks of the engine (open the focus menu, suspend controls, the text-entry
    flag, the swapchain, a HUD message, ...). Value types only (`enum class`, small structs, `std::string_view`).
  - `namespace GameHost`: what the engine tells the host (Cancel reached the focus menu, the game closed it, a
    menu opened, an input event, the overlay's PostDisplay ...). Declared in `Game.h`, defined in the host.
- **`src/GameFO4.cpp`**: the Fallout 4 implementation, and every engine address the host uses, as a `RuntimeId`
  with its AE, NG and OG ids (vtables keep one id on all three), and its source (section 2.2's rules: resolved and checked at load, a failure turns that
  feature off with a log line). The engine-facing classes live here: the focus and overlay menus (IMenu
  subclasses), the input sinks, the keyboard-device hook, the CursorMenu hooks. They translate engine messages
  into `GameHost` calls and hold no host policy.
- **`src/GameSkyrim.cpp`** (temporary scaffold): the same interface over CommonLibSSE-NG, filled first, so each
  step of moving the host behind the seam is compiled, and run in Skyrim if needed, before Fallout 4 replaces it.
  Not built since the switch to Fallout 4 (D4: no single binary for both games); kept in the tree, with `main.cpp`,
  `MagelightPapyrus.cpp`, `MagelightSound.cpp` and `src/MagelightVR/`, so upstream changes still merge.
- **Logging** goes through `MgLog::info / warn / error` (`src/GameLog.h`, a namespace alias of the extender's logger; not `Log`, which `MagelightFonts.cpp` uses),
  so the 519 `SKSE::log::` calls changed by a mechanical rename (done, step 1).
- **Papyrus** stays a per-game file (`MagelightPapyrus.cpp`): its natives are engine-typed by nature. Phase 1 builds
  it as a stub on Fallout 4; Phase 7 binds the natives (0.7: `BindNativeMethod` with `std::monostate`).

## Areas, in the order they move

Each step leaves the Skyrim build compiling (and its behaviour unchanged); `tools/engine_uses.py` shows what is
left. The Fallout 4 column is what `GameFO4.cpp` needs (Phase 0 findings, `docs/FO4_RESEARCH.md`); "stub" means
Phase 1 returns a safe default and logs once.

| # | Area | Host sites (Magelight.cpp unless named) | Seam (`Game::` / `GameHost::`) | Fallout 4 (Phase 1) |
|---|---|---|---|---|
| 1 | Logging (done) | 519 `SKSE::log::` calls, 15 files | `MgLog::` alias | F4SE's spdlog logger |
| 2 | Plugin entry, messages, tasks (done) | `main.cpp`, `MagelightGameTask.h`, `MagelightApi4.cpp` PostGameTask | `Game::HasTaskQueue()`, `Game::AddTask(fn)`; `main.cpp` is per-game (its messages already call plain `Magelight::` functions) | F4SE messaging and task interface (real) |
| 3 | Runtime facts (done) | `IsVR` (27 sites), `MagelightSysInfo.cpp` | `Game::IsVR()` (false on Fallout 4); `main.cpp` writes the game line, `SysInfo::LogPlatform(line)` | real |
| 4 | Renderer (done) | `EngineDevice`, `EngineFramebufferRtv`, `InstallHook`, `LogGraphicsAdapters` | `Game::SwapChain()`, `Game::RendererDevice()`, `Game::FramebufferRtv()`, `Game::AdapterIndex()` | RendererData (0.1, 0.2): swapchain real; framebuffer stub |
| 5 | Feedback (done) | `MagelightSound.cpp`, `SetUIModeImpl` / `AfterCompose` HUD messages | `Game::ShowHUDMessage(text)`; `MagelightSound.cpp` becomes per-game (its header is already engine-free; Fallout 4 plays by EditorID) | 0.8: `PlayMenuSound`, `ShowHUDMessage` (real or stub) |
| 6 | Game state, menu queries (done) | `FrameWork`, `MenuSink`, `CheckFocusMenuClosed`, `EngineBlocksHotkey` (Api4), `OnRequestPageData`, `LogMenusOverPages`, `NoteMenuForGamepad` | `Game::IsMenuOpen`, `GameIsPaused`, `PauseCount`, `TextEntryCount`, `PlayerInLoadedCell`, `ReadPlayerSummary`, `FindMenu`, `MenuStack`, `NoteMenuOnce`, `InstallMenuEvents`; `GameHost::OnMenuOpenClose` | UI menu stack (0.4) |
| 7 | Engine menus (done) | `MagelightFocusMenu`, `MagelightOverlayMenu`, `RegisterFocusMenu`, `RegisterOverlayMenu`, `SyncOverlayMenu`, `NoteUiPassState`, `TakeImeHostChar`, `SetUIModePause`, freeze | `Game::RegisterMenu(OwnMenu)`, `QueueMenu(name, show)`, `FocusMenuPauses / FocusMenuFrozen`, `SetFocusMenuFrozen`, `SetFocusMenuPause`; `GameHost::FocusMenuOpensPaused / Frozen`, `OnFocusMenuCancel / Char / Hide`, `OverlaySkipsFreezeCapture`, `OnOverlayLifetime`, `OnOverlayPostDisplay`. The IMenu classes live in the seam | 0.4 / 0.6: IMenu with copied vtables; Phase 1 stub |
| 8 | Engine end-of-frame (done) | `InstallEngineEndHook` | `Game::InstallEngineEndHook()`, `GameHost::OnEngineFrameEnd()` | none (0.6: Phase 8) |
| 9 | Cursor (done) | `Hook_Cursor*`, `Install*Cursor*`, `HideVanillaCursor`, `FocusMenuHoldsCursor`, `DescribeCursorSprite`, `SampleCursorState`, `PackCursorPos`, `CursorMenuWatchdog` | `Game::InstallCursorHide / DrawSkip / Pin`, `CursorHiddenInAdvance`, `MarkCursorMovieStale`, `HideVanillaCursor`, `HiddenCursorMovie`, `DescribeCursorSprite`; `GameHost::CursorHeldByPage`, `SkipCursorDraw`, `CursorDrawSkipped`, `KeepCursorMenuOpen` | 0.4: CursorMenu slots 3 / 4, `menuCanBeVisible`; Phase 1 stub |
| 10 | Controls, text entry (done) | `SetGameControlsSuspended`, `WatchFreeCameraCopy`, `FreeCameraOn`, `EndControlsHold`, `InputContextStackText`, `FollowFieldTextEntry` | `Game::SuspendControls(suspend, withFighting)`, `ControlsWorkPending`, `WatchControls`, `ForgetControlCopies`, `SetTextEntry(bool)`, `InputContextStackText`; the Skyrim control bookkeeping (stored copies, free camera) lives in the seam | 0.5 layers, 0.8 `ControlMap +0x140`; Phase 1 stub |
| 11 | Input (done) | `InputSink`, `GamepadSink`, `QueueInput`, `BeginGamepadBatch`, `EndGamepadBatch`, `Hook_KeyboardPoll`, `InstallKeyboardMute`, `RegisterInputSink` | `Game::InstallInput`, `InstallKeyboardMute`, `CursorPosition / SetCursorPosition`, `ReadGamepad`, `InputEvent`; `GameHost::BeginInputBatch / OnInputEvent / EndInputBatch` (two stages: pad, main), `KeyboardMuted`, `OnMutedPollBegin / OnKeyDeviceRead / OnMutedKey / OnMutedPollEnd` | 0.3 / 0.3b: device manager, `BSPCKeyboardDevice::Poll`; Phase 1 stub |
| 12 | Papyrus | `MagelightPapyrus.cpp` | per-game file | Phase 7 (stub in Phase 1) |

**Status (2026-12-05):** areas 1 to 11 are done. `Magelight.cpp`, `MagelightApi4.cpp`, `MagelightSysInfo.cpp`,
`MagelightGameTask.h`, `MagelightManifest.cpp` and `MagelightDevWatch.cpp` make no engine call and get the extender's
headers only through `GameLog.h`. Per-game files: `main.cpp`, `MagelightPapyrus.cpp`, `MagelightSound.cpp`, `GameLog.h`,
`cmake/PCH.h` and `GameSkyrim.cpp` (`GameFO4.cpp` next). The Skyrim build passes `check_stage.ps1`.

Skyrim VR code (`src/MagelightVR/`, the VR keyboard device, `IsVR` branches) leaves the build in step 1.2 (`MG_VR
OFF`); its sites call `Game::IsVR()`, which is false on Fallout 4, until Phase 11.

## Inventory at the start (2026-12-05)

Generated by `python -I tools/engine_uses.py <files> --markdown`. Excludes `SKSE::log` (area 1).

### src/Magelight.cpp (251 uses in 74 places)

| Where | Line | Engine symbols |
|---|---|---|
| `LoadHostSettings` | 579 | `REL::Module::IsVR` |
| `OnRequestPageData` | 2454 | `RE::PlayerCharacter::GetSingleton`, `RE::ActorValue::kHealth` |
| `TakeImeHostChar` | 2977 | `RE::UIMessage`, `RE::BSUIScaleformData`, `RE::GFxEvent::EventType::kCharEvent`, `RE::GFxEvent` |
| `MagelightFocusMenu` | 2998 | `RE::IMenu` |
| `MagelightFocusMenu` | 3004 | `RE::UI_MENU_FLAGS`, `RE::UserEvents::INPUT_CONTEXT_ID::kMenuMode`, `RE::BSScaleformManager::GetSingleton`, `RE::IMenu` |
| `ProcessMessage` | 3027 | `RE::UI_MESSAGE_RESULTS`, `RE::UIMessage`, `RE::UI_MESSAGE_TYPE::kUserEvent`, `RE::BSUIMessageData`, `RE::UI_MESSAGE_RESULTS::kHandled`, `RE::UI_MESSAGE_TYPE::kScaleformEvent`, `RE::UI_MESSAGE_TYPE::kHide`, `RE::IMenu::ProcessMessage` |
| `PostDisplay` | 3077 | `REX::EnumSet`, `RE::UI_MENU_Unk09`, `RE::UI_MENU_Unk09::kNone`, `RE::BSFixedString` |
| `RegisterFocusMenu` | 3096 | `RE::UI::GetSingleton` |
| `MagelightOverlayMenu` | 3156 | `RE::IMenu` |
| `MagelightOverlayMenu` | 3161 | `RE::UI_MENU_FLAGS`, `RE::BSScaleformManager::GetSingleton`, `RE::IMenu` |
| `ProcessMessage` | 3184 | `RE::UI_MESSAGE_RESULTS`, `RE::UIMessage`, `RE::UI_MESSAGE_TYPE::kUserEvent`, `RE::UI_MESSAGE_TYPE::kScaleformEvent`, `RE::UI_MESSAGE_RESULTS::kPassOn`, `RE::IMenu::ProcessMessage`, `REX::EnumSet`, `RE::UI_MENU_Unk09`, `RE::UI_MENU_Unk09::kNone`, `RE::BSFixedString` |
| `UiCompositeWanted` | 3205 | `REL::Module::IsVR` |
| `InstallEngineEndHook` | 3233 | `REL::Module::IsVR`, `REL::RelocationID`, `SKSE::AllocTrampoline`, `SKSE::GetTrampoline` |
| `RegisterOverlayMenu` | 3248 | `RE::UI::GetSingleton` |
| `SyncOverlayMenu` | 3280 | `RE::UI::GetSingleton`, `RE::UIMessageQueue::GetSingleton`, `RE::UI_MESSAGE_TYPE::kShow`, `RE::UI_MESSAGE_TYPE::kHide` |
| `NoteUiPassState` | 3315 | `RE::UI::GetSingleton`, `RE::UI_MENU_FLAGS::kFreezeFrameBackground` |
| `CursorRootShown` | 3670 | `RE::GFxMovieView`, `REL::Module::IsVR`, `RE::GFxValue` |
| `SetCursorRootHidden` | 3677 | `RE::GFxMovieView`, `REL::Module::IsVR`, `RE::GFxValue`, `RE::IMenu` |
| `Hook_CursorAdvanceMovie` | 3686 | `RE::IMenu`, `RE::GFxMovieView` |
| `InstallCursorAdvanceHide` | 3703 | `REL::Relocation`, `RE::VTABLE_CursorMenu` |
| `HideVanillaCursor` | 3729 | `REL::Module::IsVR`, `RE::UI::GetSingleton`, `RE::CursorMenu::MENU_NAME`, `RE::GFxValue`, `RE::IMenu` |
| `Hook_CursorPostDisplay` | 3751 | `RE::IMenu` |
| `InstallGameCursorSkip` | 3760 | `REL::Module::IsVR`, `REL::Relocation`, `RE::VTABLE_CursorMenu` |
| `FocusMenuHoldsCursor` | 3784 | `RE::UI::GetSingleton`, `RE::UI_MESSAGE_RESULTS`, `RE::IMenu`, `RE::UIMessage` |
| `Hook_CursorProcessMessage` | 3793 | `RE::UI_MESSAGE_RESULTS`, `RE::IMenu`, `RE::UIMessage`, `RE::UI_MESSAGE_TYPE::kHide`, `RE::UI_MESSAGE_RESULTS::kIgnore`, `RE::UI_MESSAGE_RESULTS::kPassOn` |
| `InstallCursorMenuPin` | 3807 | `REL::Relocation`, `RE::VTABLE_CursorMenu` |
| `MenuFlagNames` | 3828 | `REX::EnumSet`, `RE::UI_MENU_FLAGS` |
| `NoteMenuDepth` | 3848 | `RE::BSFixedString`, `RE::IMenu` |
| `MenuNamed` | 3859 | `RE::IMenu`, `RE::UI`, `RE::BSFixedString` |
| `MenuNameOf` | 3866 | `RE::BSFixedString`, `RE::UI`, `RE::IMenu` |
| `DescribeCursorSprite` | 3878 | `RE::UI`, `RE::CursorMenu::MENU_NAME`, `RE::GFxValue` |
| `LogMenusOverPages` | 3932 | `REL::Module::IsVR`, `RE::UI::GetSingleton`, `RE::IMenu`, `RE::CursorMenu::MENU_NAME`, `RE::BSFixedString` |
| `SampleCursorState` | 3991 | `RE::MenuCursor::GetSingleton`, `RE::BSInputDeviceManager::GetSingleton` |
| `ConfineCursor` | 4072 | `REL::Module::IsVR` |
| `DropFreezeWorld` | 4127 | `RE::IMenu`, `RE::UI_MENU_FLAGS` |
| `ApplyFreezeWorld` | 4137 | `RE::UI::GetSingleton`, `RE::UI_MENU_FLAGS` |
| `InputContextStackText` | 4167 | `RE::ControlMap::GetSingleton`, `RE::ControlMap::UEFlag` |
| `FreeCameraOn` | 4197 | `RE::PlayerCamera::GetSingleton` |
| `SetGameControlsSuspended` | 4204 | `RE::ControlMap`, `RE::ControlMap::UEFlag` |
| `WatchFreeCameraCopy` | 4245 | `RE::ControlMap::GetSingleton`, `RE::ControlMap::UEFlag` |
| `EndControlsHold` | 4293 | `RE::UIMessageQueue::GetSingleton`, `RE::UI_MESSAGE_TYPE::kHide`, `RE::ControlMap::GetSingleton` |
| `SetUIModeImpl` | 4361 | `RE::SendHUDMessage::ShowHUDMessage`, `RE::UIMessageQueue::GetSingleton`, `RE::CursorMenu::MENU_NAME`, `RE::UI_MESSAGE_TYPE::kShow`, `RE::UI_MESSAGE_TYPE::kHide`, `RE::ControlMap::GetSingleton` |
| `CheckFocusMenuClosed` | 4566 | `RE::UI::GetSingleton` |
| `FollowFieldTextEntry` | 4810 | `RE::ControlMap::GetSingleton` |
| `StallWatchdogLoop` | 5600 | `REL::Module::IsVR` |
| `EngineDevice` | 7007 | `RE::BSGraphics::Renderer::GetRendererDataSingleton` |
| `EngineFramebufferRtv` | 8982 | `RE::BSGraphics::Renderer::GetRendererDataSingleton`, `RE::RENDER_TARGETS::kFRAMEBUFFER` |
| `HdrUiBufferRtv` | 9023 | `REL::Module::IsVR` |
| `DrawOverlay` | 9100 | `REL::Module::IsVR` |
| `FrameWork` | 10309 | `RE::PlayerCharacter::GetSingleton`, `RE::UI::GetSingleton`, `RE::MainMenu::MENU_NAME`, `RE::LoadingMenu::MENU_NAME` |
| `AfterCompose` | 11616 | `RE::UIMessageQueue::GetSingleton`, `RE::UI_MESSAGE_TYPE::kHide`, `RE::UI::GetSingleton`, `RE::HUDMenu::MENU_NAME`, `RE::SendHUDMessage::ShowHUDMessage` |
| `InstallLatePresent` | 11878 | `REL::Module::IsVR` |
| `InstallHook` | 11964 | `RE::BSGraphics::Renderer::GetRendererDataSingleton` |
| `ModuleOf` | 12002 | `REL::Module::IsVR` |
| `PackCursorPos` | 12171 | `RE::MenuCursor::GetSingleton` |
| `NoteMenuForGamepad` | 12256 | `RE::BSFixedString`, `RE::CursorMenu::MENU_NAME`, `RE::UI::GetSingleton`, `RE::IMenu` |
| `BeginGamepadBatch` | 12315 | `REL::Module::IsVR`, `RE::BSInputDeviceManager::GetSingleton`, `RE::BSWin32GamepadDevice` |
| `EndGamepadBatch` | 12376 | `RE::MenuCursor::GetSingleton` |
| `InputSink` | 12441 | `RE::BSTEventSink`, `RE::InputEvent` |
| `ProcessEvent` | 12448 | `RE::BSEventNotifyControl`, `RE::InputEvent`, `RE::BSTEventSource`, `RE::BSEventNotifyControl::kContinue`, `RE::INPUT_EVENT_TYPE::kButton`, `RE::INPUT_DEVICE::kKeyboard`, `RE::INPUT_DEVICE::kVivePrimary`, `RE::INPUT_DEVICE::kWMRSecondary`, `RE::BSOpenVRControllerDevice::Keys::kBY`, `RE::BSOpenVRControllerDevice::Keys::kTrigger`, `RE::INPUT_DEVICE::kMouse`, `RE::BSWin32MouseDevice::Key` |
| `QueueInput` | 12599 | `RE::INPUT_EVENT_TYPE::kMouseMove` |
| `QueueInput` | 12607 | `RE::INPUT_EVENT_TYPE::kThumbstick`, `RE::INPUT_DEVICE::kVivePrimary`, `RE::INPUT_DEVICE::kWMRSecondary`, `RE::InputEvent`, `RE::BSEventNotifyControl::kContinue` |
| `GamepadSink` | 12638 | `RE::BSTEventSink`, `RE::InputEvent` |
| `ProcessEvent` | 12645 | `RE::BSEventNotifyControl`, `RE::InputEvent`, `RE::BSTEventSource`, `RE::BSEventNotifyControl::kContinue`, `RE::INPUT_EVENT_TYPE::kButton`, `RE::INPUT_DEVICE::kGamepad`, `SKSE::InputMap::GamepadMaskToKeycode`, `RE::INPUT_DEVICE::kMouse`, `RE::BSWin32MouseDevice::Key::kLeftButton`, `RE::INPUT_EVENT_TYPE::kMouseMove`, `RE::INPUT_EVENT_TYPE::kThumbstick` |
| `MenuSink` | 12699 | `RE::BSTEventSink`, `RE::MenuOpenCloseEvent` |
| `ProcessEvent` | 12702 | `RE::BSEventNotifyControl`, `RE::MenuOpenCloseEvent`, `RE::BSTEventSource`, `RE::UI::GetSingleton`, `RE::MainMenu::MENU_NAME`, `RE::LoadingMenu::MENU_NAME` |
| `GetTickCount64` | 12715 | `RE::CursorMenu::MENU_NAME`, `REL::Module::IsVR`, `RE::BSEventNotifyControl::kContinue` |
| `CursorMenuWatchdog` | 12746 | `RE::UI::GetSingleton`, `RE::UIMessageQueue::GetSingleton`, `RE::CursorMenu::MENU_NAME`, `RE::UI_MESSAGE_TYPE::kShow`, `REL::Module::IsVR`, `RE::MenuCursor::GetSingleton`, `RE::BSWin32KeyboardDevice` |
| `Hook_KeyboardPoll` | 12879 | `RE::BSWin32KeyboardDevice`, `REX::W32::IDirectInputDevice8A`, `REX::W32::DIDEVICEOBJECTDATA` |
| `InstallKeyboardMute` | 12942 | `REL::Module::IsVR`, `REL::Relocation`, `RE::VTABLE_BSWin32KeyboardDevice` |
| `RegisterInputSink` | 12965 | `RE::BSInputDeviceManager::GetSingleton`, `RE::UI::GetSingleton` |
| `SetUIModePause` | 13170 | `RE::UI::GetSingleton`, `RE::UI_MENU_FLAGS` |
| `FreezeWorldAvailable` | 13587 | `REL::Module::IsVR` |
| `GamepadAvailable` | 13745 | `REL::Module::IsVR` |

### src/MagelightApi4.cpp (4 uses in 2 places)

| Where | Line | Engine symbols |
|---|---|---|
| `EngineBlocksHotkey` | 1320 | `RE::UI::GetSingleton`, `RE::Console::MENU_NAME`, `RE::ControlMap::GetSingleton` |
| `PostGameTask` | 1640 | `SKSE::GetTaskInterface` |

### src/MagelightPapyrus.cpp (59 uses in 28 places)

| Where | Line | Engine symbols |
|---|---|---|
| `SendModEvent` | 53 | `SKSE::ModCallbackEvent`, `RE::BSFixedString`, `SKSE::GetModCallbackEventSource` |
| `JsToPapyrus` | 85 | `RE::BSFixedString` |
| `GetVersion` | 210 | `RE::StaticFunctionTag`, `RE::BSFixedString` |
| `RegisterMod` | 220 | `RE::StaticFunctionTag`, `RE::BSFixedString` |
| `CreateView` | 225 | `RE::StaticFunctionTag`, `RE::BSFixedString` |
| `FindView` | 306 | `RE::StaticFunctionTag`, `RE::BSFixedString` |
| `DestroyView` | 312 | `RE::StaticFunctionTag` |
| `ShowView` | 317 | `RE::StaticFunctionTag` |
| `IsVisible` | 322 | `RE::StaticFunctionTag` |
| `RequestUIMode` | 328 | `RE::StaticFunctionTag` |
| `ReleaseUIMode` | 335 | `RE::StaticFunctionTag`, `RE::BSFixedString` |
| `GetUIModeView` | 353 | `RE::StaticFunctionTag` |
| `ReloadView` | 358 | `RE::StaticFunctionTag` |
| `Call` | 363 | `RE::StaticFunctionTag`, `RE::BSFixedString` |
| `Eval` | 369 | `RE::StaticFunctionTag`, `RE::BSFixedString` |
| `EvalAsync` | 374 | `RE::StaticFunctionTag`, `RE::BSFixedString` |
| `SetCutout` | 381 | `RE::StaticFunctionTag` |
| `SetHibernate` | 386 | `RE::StaticFunctionTag` |
| `SetFreezeWorld` | 393 | `RE::StaticFunctionTag` |
| `SetCursor` | 401 | `RE::StaticFunctionTag`, `RE::BSFixedString` |
| `ClearCursor` | 433 | `RE::StaticFunctionTag` |
| `PlaySound` | 439 | `RE::StaticFunctionTag`, `RE::BSFixedString` |
| `BindHotkey` | 446 | `RE::StaticFunctionTag` |
| `RegisterListener` | 453 | `RE::StaticFunctionTag`, `RE::BSFixedString` |
| `GetLastError` | 461 | `RE::BSFixedString`, `RE::StaticFunctionTag` |
| `SetNetworkPolicy` | 469 | `RE::StaticFunctionTag`, `RE::BSFixedString` |
| `RegisterFuncs` | 485 | `RE::BSScript::IVirtualMachine` |
| `Register` | 527 | `SKSE::GetPapyrusInterface` |

### src/main.cpp (12 uses in 3 places)

| Where | Line | Engine symbols |
|---|---|---|
| `(file scope)` | 0 | `SKSE::StructCompatibility::Independent`, `SKSE::VersionIndependence::AddressLibrary` |
| `InitializeLogging` | 65 | `SKSE::stl::report_and_fail` |
| `OnSKSEMessage` | 91 | `SKSE::MessagingInterface::Message`, `SKSE::MessagingInterface::kInputLoaded:`, `SKSE::MessagingInterface::kDataLoaded:`, `SKSE::MessagingInterface::kPreLoadGame:`, `SKSE::MessagingInterface::kPostLoadGame:`, `SKSE::MessagingInterface::kNewGame:`, `SKSE::LoadInterface`, `SKSE::Init`, `SKSE::GetMessagingInterface` |

### src/MagelightSound.cpp (11 uses in 3 places)

| Where | Line | Engine symbols |
|---|---|---|
| `Builtin` | 18 | `RE::FormID` |
| `Resolve` | 53 | `RE::FormID`, `RE::TESDataHandler::GetSingleton`, `RE::FormType::SoundRecord` |
| `Play` | 76 | `RE::FormID`, `RE::BSAudioManager::GetSingleton` |

### src/MagelightSysInfo.cpp (6 uses in 2 places)

| Where | Line | Engine symbols |
|---|---|---|
| `LogPlatform` | 160 | `SKSE::LoadInterface`, `REL::Module::IsVR`, `REL::Module::IsAE`, `REL::Version::unpack`, `REL::Module::get` |
| `LogGraphicsAdapters` | 180 | `RE::BSGraphics::Renderer::GetRendererDataSingleton` |

### src/MagelightGameTask.h (2 uses in 2 places)

| Where | Line | Engine symbols |
|---|---|---|
| `Run` | 83 | `SKSE::GetTaskInterface` |
| `Post` | 125 | `SKSE::GetTaskInterface` |

### src/MagelightSysInfo.h (1 uses in 1 places)

| Where | Line | Engine symbols |
|---|---|---|
| `(file scope)` | 0 | `SKSE::LoadInterface` |

Total: 346 engine uses.
