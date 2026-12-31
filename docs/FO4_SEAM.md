# The game seam

Every engine call the host makes goes through `src/Game.h` (PortingPlan.md decision D4), so `Magelight.cpp` and the
other host files keep only game-agnostic logic and their diff against upstream stays small. This file is the seam's
reference: its shape, the per-runtime addresses, and how the host was moved behind it (Phase 1.4, kept as history).

## Shape

- **`src/Game.h`**: the interface, engine-free (no `RE::`, `SKSE::`, `F4SE::`, `REL::` in it). Two directions:
  - `namespace Game`: what the host asks of the engine (open the focus menu, suspend controls, the text-entry
    flag, the swapchain, a HUD message, ...). Value types only (`enum class`, small structs, `std::string_view`).
  - `namespace GameHost`: what the engine tells the host (Cancel reached the focus menu, the game closed it, a
    menu opened, an input event, the overlay's PostDisplay ...). Declared in `Game.h`, defined in the host.
- **`src/GameFO4.cpp`**: the Fallout 4 implementation, and every engine address the host uses, as a `RuntimeId`
  with its AE, NG and OG ids (vtables keep one id on all three), and its source (section 2.2's rules: resolved for
  the running runtime, a code address's first bytes checked at its first use, OG's own where they differ; a failure
  turns that feature off with a log line). The table is below. The engine-facing classes live here: the focus and overlay menus (IMenu
  subclasses), the input sinks, the keyboard-device hook, the CursorMenu hooks. They translate engine messages
  into `GameHost` calls and hold no host policy.
- **`src/GameSkyrim.cpp`** (temporary scaffold): the same interface over CommonLibSSE-NG, filled first, so each
  step of moving the host behind the seam is compiled, and run in Skyrim if needed, before Fallout 4 replaces it.
  Not built since the switch to Fallout 4 (D4: no single binary for both games); kept in the tree, with `main.cpp`,
  `MagelightPapyrus.cpp`, `MagelightSound.cpp` and `src/MagelightVR/`, so upstream changes still merge.
- **Logging** goes through `MgLog::info / warn / error` (`src/GameLog.h`, a namespace alias of the extender's logger; not `Log`, which `MagelightFonts.cpp` uses),
  so the 519 `SKSE::log::` calls changed by a mechanical rename (done, step 1).
- **Papyrus** and **sounds** are per-game files (`MagelightPapyrusFO4.cpp`, `MagelightSoundFO4.cpp`; Skyrim's
  `MagelightPapyrus.cpp`, `MagelightSound.cpp`): natives are engine-typed by nature. Fallout 4 binds them with
  `BindNativeMethod` (0.7) and delivers host events as F4SE external events (D7). The plugin entry is per-game too
  (`MainFO4.cpp`, Skyrim's `main.cpp`).
- **What is not real on Fallout 4 yet:** the cursor pin (`InstallCursorPin`). The other stubs in `GameFO4.cpp` are Skyrim-only features
  (the cursor draw skip, the free-camera copy) that have no Fallout 4 counterpart.

## Addresses on the three runtimes

`GameFO4.cpp` is the source of truth; this table is what the spikes found (Handoff.md, Phases 10b / 10c). A
`RuntimeId` is `{ ae, ng, og }`, chosen by the game's version (OG 1.10.163, NG 1.10.984, AE 1.11.240). AE's id is
the Anniversary address library's own where an address moved, else NG's (one number in the AE / NG column).

| Seam | AE / NG | OG | How it was checked |
|---|---|---|---|
| RendererData slot | 2704429 | 1235449 | swapchain (+0x70) in dxgi, back view (+0x88) in d3d11 |
| UI slot | 4796314 / 2689028 | 548587 | RTTI UI, F4SE; stack +0x190, pause +0x1E0, names at IMenu +0x50 |
| MemoryManager getter | 4471522 / 2193197 | 343176 | AE prologue |
| Allocate / Deallocate | 2267872 / 2267874 | 652767 / 1582181 | AE prologues |
| ShowHUDMessage | 2222440 | 1163005 | same body, one more push (OG prologue) |
| PlayMenuSound | 2249707 | 1227993 | AE prologue |
| DispatchMethodCall (VM slot 0x2E) | 2315167 | 1392276 | same frame; OG takes the game's own argument functor |
| ControlMap slot | 4799307 / 2692014 | 325206 | text entry +0x140 rose with the console |
| RegisterMenu | 2284766 | 1519575 | F4SE; same TLS shape (OG prologue) |
| AddMessage | 2284929 | 1182019 | its calls load the queue slot (OG prologue) |
| UIMessageQueue slot | 4796377 / 2689091 | 82123 | F4SE; AddMessage's calls |
| BSScaleformManager slot | 4796889 / 2689600 | 106578 | RTTI, F4SE; all 31 LoadMovie calls load it |
| LoadMovie | 2287422 | 1526234 | F4SE; same shape (OG prologue) |
| IMenu ctor / dtor | 2287369 / 2287370 | 660909 / 1444883 | the only two functions that load IMenu's vtable |
| IMenu deleting dtor, input thunk | 2287397 / 2287396 | 42932 / 505153 | vtable slots |
| IMenu ProcessMessage / AdvanceMovie | 2287371 / 2287372 | 819719 / 1165196 | slots 3 / 4, F4SE; CursorMenu slot 4 the same |
| BSFixedString(const char*) | 2268666 | 640273 | F4SE; same ops reordered (OG prologue) |
| ~BSFixedString | 2268670 | 1204430 | AE's is a `jmp` to release; OG's release has its own prologue |
| Renderer::Present | 2276834 | 700869 | AE prologue at 5 places; the one whose body matches AE's |
| BSInputEnableManager slot | 4796297 / 2689007 | 781703 | all 21 AllocateNewLayer and 47 EnableUserEvent calls load it |
| AllocateNewLayer / EnableUserEvent | 2268244 / 2268263 | 537494 / 1432984 | AE prologues |
| MenuCursor slot | 4803837 / 2696546 | 695696 | RTTI; position +0x24 / +0x28 |

Vtables, one id on all three: IMenu 1345832 (19 slots), IMenu input 986550, CursorMenu 245579 (slot 4 hooked),
MenuControls 897854 and PlayerControls 1410640 (slot 0 hooked), BSPCKeyboardDevice 553595 (slot 1, Poll),
BSPCGamepadDeviceHandler 503682 (slot 1, Poll: the pad is read right after it), BSPCGamepadDevice 1194768 (compared
only, `docs/FO4_RESEARCH.md` 0.3e), the
Papyrus VM 614600 (slot 0x2E checked). Six functions have an OG prologue of their own: ShowHUDMessage,
RegisterMenu, AddMessage, LoadMovie and the BSFixedString constructor and destructor.

## Areas, in the order they moved (Phase 1.4, history)

Each step left the Skyrim build compiling (and its behaviour unchanged); `tools/engine_uses.py` shows what is
left. The last column is what Phase 1 planned for `GameFO4.cpp` (Phase 0 findings, `docs/FO4_RESEARCH.md`); every
"stub" there has since been made real but the cursor pin.

| # | Area | Host sites (Magelight.cpp unless named) | Seam (`Game::` / `GameHost::`) | Fallout 4 (Phase 1) |
|---|---|---|---|---|
| 1 | Logging (done) | 519 `SKSE::log::` calls, 15 files | `MgLog::` alias | F4SE's spdlog logger |
| 2 | Plugin entry, messages, tasks (done) | `main.cpp`, `MagelightGameTask.h`, `MagelightApi4.cpp` PostGameTask | `Game::HasTaskQueue()`, `Game::AddTask(fn)`; `main.cpp` is per-game (its messages already call plain `Magelight::` functions) | F4SE messaging and task interface (real) |
| 3 | Runtime facts (done) | `IsVR` (27 sites), `MagelightSysInfo.cpp` | `Game::IsVR()` (false on Fallout 4); `main.cpp` writes the game line, `SysInfo::LogPlatform(line)` | real |
| 4 | Renderer (done) | `EngineDevice`, `EngineFramebufferRtv`, `InstallHook`, `LogGraphicsAdapters` | `Game::SwapChain()`, `Game::RendererDevice()`, `Game::FramebufferRtv()`, `Game::AdapterIndex()` | RendererData (0.1, 0.2): swapchain real; framebuffer stub |
| 5 | Feedback (done) | `MagelightSound.cpp`, `SetUIModeImpl` / `AfterCompose` HUD messages | `Game::ShowHUDMessage(text)`; `MagelightSound.cpp` becomes per-game (its header is already engine-free; Fallout 4 plays by EditorID) | 0.8: `PlayMenuSound`, `ShowHUDMessage` (real or stub) |
| 6 | Game state, menu queries (done) | `FrameWork`, `MenuSink`, `CheckFocusMenuClosed`, `HotkeyOpenBlocked` (Api4), `OnRequestPageData`, `LogMenusOverPages`, `NoteMenuForGamepad`, `ResolveMainThread` | `Game::IsMenuOpen`, `GameIsPaused`, `PauseCount`, `TextEntryCount`, `PlayerInLoadedCell`, `ReadPlayerSummary`, `FindMenu`, `MenuStack`, `NoteMenuOnce`, `InstallMenuEvents`; `GameHost::OnMenuOpenClose`, `EngineMainThreadId` | UI menu stack (0.4) |
| 7 | Engine menus (done) | `MagelightFocusMenu`, `MagelightOverlayMenu`, `RegisterFocusMenu`, `RegisterOverlayMenu`, `SyncOverlayMenu`, `NoteUiPassState`, `TakeImeHostChar`, `SetUIModePause`, freeze | `Game::RegisterMenu(OwnMenu)`, `QueueMenu(name, show)`, `FocusMenuPauses / FocusMenuFrozen`, `SetFocusMenuFrozen`, `SetFocusMenuPause`; `GameHost::FocusMenuOpensPaused / Frozen`, `OnFocusMenuCancel / Char / Hide`, `OverlaySkipsFreezeCapture`, `OnOverlayLifetime`, `OnOverlayPostDisplay`. The IMenu classes live in the seam | 0.4 / 0.6: IMenu with copied vtables; Phase 1 stub |
| 8 | Engine end-of-frame (done) | `InstallEngineEndHook` | `Game::InstallEngineEndHook()`, `GameHost::OnEngineFrameEnd()` | none (0.6: Phase 8) |
| 9 | Cursor (done) | `Hook_Cursor*`, `Install*Cursor*`, `HideVanillaCursor`, `FocusMenuHoldsCursor`, `DescribeCursorSprite`, `SampleCursorState`, `PackCursorPos`, `CursorMenuWatchdog` | `Game::InstallCursorHide / DrawSkip / Pin`, `CursorHiddenInAdvance`, `MarkCursorMovieStale`, `HideVanillaCursor`, `HiddenCursorMovie`, `DescribeCursorSprite`; `GameHost::CursorHeldByPage`, `SkipCursorDraw`, `CursorDrawSkipped`, `KeepCursorMenuOpen` | 0.4: CursorMenu slots 3 / 4, `menuCanBeVisible`; Phase 1 stub |
| 10 | Controls, text entry (done) | `SetGameControlsSuspended`, `WatchFreeCameraCopy`, `FreeCameraOn`, `EndControlsHold`, `InputContextStackText`, `FollowFieldTextEntry` | `Game::SuspendControls(suspend, withFighting)`, `ControlsWorkPending`, `WatchControls`, `ForgetControlCopies`, `SetTextEntry(bool)`, `InputContextStackText`; the Skyrim control bookkeeping (stored copies, free camera) lives in the seam | 0.5 layers, 0.8 `ControlMap +0x140`; Phase 1 stub |
| 11 | Input (done) | `InputSink`, `GamepadSink`, `QueueInput`, `BeginGamepadBatch`, `EndGamepadBatch`, `Hook_KeyboardPoll`, `InstallKeyboardMute`, `RegisterInputSink`, `PackCursorPos` | `Game::InstallInput`, `InstallKeyboardMute`, `CursorPosition / SetCursorPosition`, `ReadGamepad`, `InputEvent`; `GameHost::BeginInputBatch / OnInputEvent / EndInputBatch` (two stages: pad, main), `KeyboardMuted`, `OnMutedPollBegin / OnKeyDeviceRead / OnMutedKey / OnMutedPollEnd`, `CursorFollowsMouseUnderPage`; `GameHost::OnUnmutedPoll` | 0.3 / 0.3b: device manager, `BSPCKeyboardDevice::Poll`; Phase 1 stub |
| 12 | Papyrus | `MagelightPapyrus.cpp` | per-game file | Phase 7 (stub in Phase 1) |

**Status:** all twelve areas are done (1-11 on 2026-12-05, Papyrus in Phase 7). `Magelight.cpp`, `MagelightApi4.cpp`,
`MagelightSysInfo.cpp`, `MagelightGameTask.h`, `MagelightManifest.cpp` and `MagelightDevWatch.cpp` make no engine call
and get the extender's headers only through `GameLog.h`. Per-game files on Fallout 4: `MainFO4.cpp`, `GameFO4.cpp`,
`MagelightPapyrusFO4.cpp`, `MagelightSoundFO4.cpp`, `GameLog.h` and `cmake/PCH.h`; Skyrim's (`main.cpp`,
`GameSkyrim.cpp`, `MagelightPapyrus.cpp`, `MagelightSound.cpp`) stay in the tree, not built.

Skyrim VR code (`src/MagelightVR/`, the VR keyboard device, `IsVR` branches) leaves the build in step 1.2 (`MG_VR
OFF`); its sites call `Game::IsVR()`, which is false on Fallout 4, until Phase 11.

## Inventory at the start (2026-12-05, history)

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
