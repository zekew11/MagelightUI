// The game seam over CommonLibSSE-NG (src/Game.h, docs/FO4_SEAM.md). A scaffold: the host moves behind the seam
// one area at a time with this file compiled and run in Skyrim, then GameFO4.cpp replaces it (D4: no binary for
// both games) and this file is deleted.

#include "Game.h"
#include "MagelightGameTask.h"

#include <atomic>
#include <climits>
#include <cstring>
#include <unordered_set>
#include <utility>

namespace Magelight::Game
{
    namespace
    {
        constexpr int kFocusMenuDepth = 10;    // above SA's carrier (0), below the Cursor Menu
        constexpr int kOverlayMenuDepth = 9;   // over the game's menus and HUD, under the focus menu
    }
    int FocusMenuDepth() noexcept { return kFocusMenuDepth; }

    bool HasTaskQueue() noexcept { return SKSE::GetTaskInterface() != nullptr; }

    bool AddTask(std::function<void()> fn)
    {
        auto* ti = SKSE::GetTaskInterface();
        if (!ti) return false;
        ti->AddTask(std::move(fn));
        return true;
    }

    bool AddStartupTask(std::function<void()> fn) { return AddTask(std::move(fn)); }

    bool IsVR() noexcept { return REL::Module::IsVR(); }

    const wchar_t* ExtenderFolder() noexcept { return L"SKSE"; }

    IDXGISwapChain* SwapChain() noexcept
    {
        auto* data = RE::BSGraphics::Renderer::GetRendererDataSingleton();
        return data ? reinterpret_cast<IDXGISwapChain*>(data->renderWindows[0].swapChain) : nullptr;
    }

    ID3D11Device* RendererDevice() noexcept
    {
        auto* data = RE::BSGraphics::Renderer::GetRendererDataSingleton();
        return data ? reinterpret_cast<ID3D11Device*>(data->forwarder) : nullptr;
    }

    ID3D11RenderTargetView* FramebufferRtv() noexcept
    {
        auto* data = RE::BSGraphics::Renderer::GetRendererDataSingleton();
        return data ? reinterpret_cast<ID3D11RenderTargetView*>(data->renderTargets[RE::RENDER_TARGETS::kFRAMEBUFFER].RTV)
                    : nullptr;
    }

    std::uint32_t AdapterIndex() noexcept
    {
        const auto* data = RE::BSGraphics::Renderer::GetRendererDataSingleton();
        return data ? static_cast<std::uint32_t>(data->uiAdapter) : UINT32_MAX;
    }

    void ShowHUDMessage(const char* text) { RE::SendHUDMessage::ShowHUDMessage(text); }

    const char* MenuName(Menu menu) noexcept
    {
        switch (menu) {
        case Menu::kHUD:     return RE::HUDMenu::MENU_NAME.data();
        case Menu::kMain:    return RE::MainMenu::MENU_NAME.data();
        case Menu::kLoading: return RE::LoadingMenu::MENU_NAME.data();
        case Menu::kConsole: return RE::Console::MENU_NAME.data();
        case Menu::kCursor:  return RE::CursorMenu::MENU_NAME.data();
        }
        return "";
    }

    bool IsMenuOpen(Menu menu) { return IsMenuOpen(MenuName(menu)); }

    bool IsMenuOpen(std::string_view name)
    {
        auto* ui = RE::UI::GetSingleton();
        return ui && ui->IsMenuOpen(name);
    }

    bool InputMenuOpen() { return false; }
    void RunHeldTasks() {}
    float DefaultCursorDeltaScale() { return 1.0f; }   // Skyrim's input menus pause: the pause count gates them
    bool CursorFollowsMouseUnderPage() { return true; }

    bool GameIsPaused()
    {
        auto* ui = RE::UI::GetSingleton();
        return ui && ui->GameIsPaused();
    }

    std::uint32_t PauseCount()
    {
        auto* ui = RE::UI::GetSingleton();
        return ui ? ui->numPausesGame : 0;
    }

    std::uint32_t TextEntryCount()
    {
        auto* cm = RE::ControlMap::GetSingleton();
        return cm ? cm->GetRuntimeData().textEntryCount : 0;
    }

    bool PlayerInLoadedCell()
    {
        auto* pc = RE::PlayerCharacter::GetSingleton();
        return pc && pc->GetParentCell() && pc->Is3DLoaded();
    }

    // Main::threadID: 0x28 flat, 0x20 VR (VR's Main has one event-sink base fewer).
    std::uint32_t EngineMainThreadId()
    {
        auto* main = RE::Main::GetSingleton();
        return main ? REL::RelocateMember<std::uint32_t>(main, 0x28, 0x20) : 0;
    }

    bool ReadPlayerSummary(PlayerSummary& out)
    {
        auto* pc = RE::PlayerCharacter::GetSingleton();
        if (!pc) return false;
        if (const char* n = pc->GetDisplayFullName()) out.name = n;
        out.gold = pc->GetGoldAmount();
        out.level = static_cast<int>(pc->GetLevel());
        if (auto* avo = pc->AsActorValueOwner()) {
            out.health = static_cast<int>(avo->GetActorValue(RE::ActorValue::kHealth));
            out.healthMax = static_cast<int>(avo->GetPermanentActorValue(RE::ActorValue::kHealth));
        }
        if (auto* l = pc->GetCurrentLocation()) {
            if (l->GetName()) out.location = l->GetName();
        }
        if (out.location.empty()) {
            if (auto* cell = pc->GetParentCell()) {
                if (cell->GetFullName()) out.location = cell->GetFullName();
            }
        }
        return true;
    }

    namespace
    {
        // The menu registered under `name`, or nullptr; the map entry read in place.
        const RE::IMenu* MenuNamed(RE::UI* ui, std::string_view name)
        {
            const auto it = ui->menuMap.find(RE::BSFixedString(name));
            return it != ui->menuMap.end() ? it->second.menu.get() : nullptr;
        }

        const RE::BSFixedString* MenuNameOf(RE::UI* ui, const RE::IMenu* menu)
        {
            for (const auto& [name, entry] : ui->menuMap) {
                if (entry.menu.get() == menu) return &name;
            }
            return nullptr;
        }

        std::string MenuFlagNames(REX::EnumSet<RE::UI_MENU_FLAGS, std::uint32_t> flags)
        {
            using F = RE::UI_MENU_FLAGS;
            static constexpr std::pair<F, const char*> kNames[] = {
                { F::kPausesGame, "pauses" },          { F::kAlwaysOpen, "alwaysOpen" },
                { F::kUsesCursor, "usesCursor" },      { F::kModal, "modal" },
                { F::kTopmostRenderedMenu, "topmostRendered" }, { F::kCustomRendering, "customRendering" },
                { F::kRendersOffscreenTargets, "offscreenTargets" }, { F::kApplicationMenu, "application" },
                { F::kDontHideCursorWhenTopmost, "keepsCursor" }, { F::kAssignCursorToRenderer, "cursorToRenderer" },
                { F::kSkipRenderDuringFreezeFrameScreenshot, "skipsFreezeCapture" },
            };
            std::string names;
            for (const auto& [flag, label] : kNames) {
                if (!flags.all(flag)) continue;
                if (!names.empty()) names += ',';
                names += label;
            }
            return names;
        }

        class MenuSink final : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
        {
        public:
            static MenuSink* GetSingleton() { static MenuSink s; return &s; }
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* e,
                                                  RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
            {
                if (e && e->menuName.c_str()) GameHost::OnMenuOpenClose(e->menuName.c_str(), e->opening);
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }

    bool FindMenu(std::string_view name, MenuInfo& out)
    {
        auto* ui = RE::UI::GetSingleton();
        const RE::IMenu* m = ui ? MenuNamed(ui, name) : nullptr;
        if (!m) return false;
        out.depth = static_cast<int>(m->depthPriority);
        out.usesMenuContext = m->UsesMenuContext();
        return true;
    }

    std::vector<StackedMenu> MenuStack()
    {
        std::vector<StackedMenu> out;
        auto* ui = RE::UI::GetSingleton();
        if (!ui) return out;
        for (const auto& menu : ui->menuStack) {
            const RE::IMenu* m = menu.get();
            if (!m) continue;
            const RE::BSFixedString* name = MenuNameOf(ui, m);
            out.push_back({ name && name->c_str() ? name->c_str() : "?", static_cast<int>(m->depthPriority) });
        }
        return out;
    }

    void NoteMenuOnce(std::string_view name)
    {
        static std::unordered_set<std::string> seen;
        auto* ui = RE::UI::GetSingleton();
        const RE::IMenu* menu = ui && !name.empty() ? MenuNamed(ui, name) : nullptr;
        if (!menu || !seen.insert(std::string(name)).second) return;
        MgLog::info("Magelight: menu '{}' depth {} flags 0x{:X} [{}]", name, static_cast<int>(menu->depthPriority),
                    menu->menuFlags.underlying(), MenuFlagNames(menu->menuFlags));
    }

    void InstallMenuEvents()
    {
        if (auto* ui = RE::UI::GetSingleton()) ui->AddEventSink(MenuSink::GetSingleton());
    }

    namespace
    {
        // Owning a real IMenu is what makes the engine cooperate with an overlay: the engine drives MenuCursor only
        // while a kUsesCursor menu is topmost, kUsesMenuContext puts input into the menu context, the engine's Cancel
        // user event lands in ProcessMessage, and kPausesGame is a per-open flag.
        class FocusMenu final : public RE::IMenu
        {
        public:
            FocusMenu()
            {
                using F = RE::UI_MENU_FLAGS;
                depthPriority = static_cast<std::int8_t>(kFocusMenuDepth);
                inputContext = RE::UserEvents::INPUT_CONTEXT_ID::kMenuMode;
                menuFlags.set(F::kUsesCursor, F::kUsesMenuContext, F::kDontHideCursorWhenTopmost,
                              F::kCustomRendering, F::kAllowSaving);
                const bool pause = GameHost::FocusMenuOpensPaused();
                if (pause) menuFlags.set(F::kPausesGame);
                // The world freeze opens with the pause it depends on, as the Journal's does. Never
                // kTopmostRenderedMenu: it stops the menus below this one drawing, and the overlay's PostDisplay is
                // the UI-pass composite (the page would fall back to Present, which frame generation drops).
                if (pause && GameHost::FocusMenuOpensFrozen()) {
                    menuFlags.set(F::kFreezeFrameBackground);
                    MgLog::info("Magelight: world freeze ON (focus menu open)");
                }
                if (auto* sm = RE::BSScaleformManager::GetSingleton()) sm->LoadMovie(this, uiMovie, "magelightfocus");
            }

            static RE::IMenu* Create() { return new FocusMenu(); }

            RE::UI_MESSAGE_RESULTS ProcessMessage(RE::UIMessage& msg) override
            {
                if (msg.type == RE::UI_MESSAGE_TYPE::kUserEvent) {
                    if (auto* d = static_cast<RE::BSUIMessageData*>(msg.data)) {
                        if (d->fixedStr == "Cancel") {
                            GameHost::OnFocusMenuCancel();
                            return RE::UI_MESSAGE_RESULTS::kHandled;
                        }
                        // Every other menu-mode user event (Backspace, Enter, arrows, F-keys: the controlmap's 0x10
                        // group) is the page's business and was already delivered through the window proc. Swallowed
                        // here so it cannot fall through to whatever engine menu sits beneath (field 2026-09-03: the
                        // cursor froze right after Backspace).
                        static std::unordered_set<std::string> s_seen;
                        const std::string ev = d->fixedStr.c_str() ? d->fixedStr.c_str() : "";
                        if (s_seen.insert(ev).second)
                            MgLog::info("Magelight: menu user event '{}' swallowed by the focus menu", ev);
                        return RE::UI_MESSAGE_RESULTS::kHandled;
                    }
                } else if (msg.type == RE::UI_MESSAGE_TYPE::kScaleformEvent) {
                    // SimpleIME types its IME's result as Scaleform char events (it frees the event after the frame,
                    // so it is only read here). Scaleform's GFxCharEvent, which CommonLib does not declare: the UTF-16
                    // unit follows the 4-byte event type.
                    const auto* d = static_cast<const RE::BSUIScaleformData*>(msg.data);
                    if (d && d->scaleformEvent && d->scaleformEvent->type == RE::GFxEvent::EventType::kCharEvent) {
                        std::uint32_t code = 0;
                        std::memcpy(&code, reinterpret_cast<const std::byte*>(d->scaleformEvent) + sizeof(RE::GFxEvent),
                                    sizeof(code));
                        if (GameHost::OnFocusMenuChar(code)) return RE::UI_MESSAGE_RESULTS::kHandled;
                    }
                } else if (msg.type == RE::UI_MESSAGE_TYPE::kHide) {
                    GameHost::OnFocusMenuHide();
                }
                return RE::IMenu::ProcessMessage(msg);
            }

            void PostDisplay() override {}   // kCustomRendering: nothing to draw

            // Skyrim VR object layout (0.17.2): IMenu is 0x30 bytes on SE/AE but 0x40 on VR, which keeps unk30, unk34
            // and a BSFixedString menuName at 0x38 on every menu; CommonLibSSE-NG's cross-runtime build leaves them out
            // of the struct. An object allocated at the SE size hands the VR engine garbage past its end (a crash
            // reading menuName on the first open in the headset, 2026-09-03). On SE they are dead weight.
            REX::EnumSet<RE::UI_MENU_Unk09, std::uint32_t> vrUnk30{ RE::UI_MENU_Unk09::kNone };   // 30
            std::byte                                      vrUnk34{ 1 };                          // 34
            RE::BSFixedString                              vrMenuName{ kFocusMenuName };          // 38
        };
        static_assert(sizeof(FocusMenu) == 0x40, "FocusMenu must match the VR IMenu size (0x40)");

        // The carrier: an invisible menu that exists for its PostDisplay. It takes no input: user events and
        // Scaleform events (the mouse and the keys a menu's movie reads) pass on to the menus below it.
        class OverlayMenu final : public RE::IMenu
        {
        public:
            OverlayMenu()
            {
                using F = RE::UI_MENU_FLAGS;
                depthPriority = static_cast<std::int8_t>(kOverlayMenuDepth);
                // kAssignCursorToRenderer, as the HUD has: when a menu closes, the engine keeps or hides the cursor by
                // the topmost menu without it, and this menu (no kUsesCursor) would hide the cursor of the Journal or
                // the Inventory under it.
                menuFlags.set(F::kAllowSaving, F::kAssignCursorToRenderer);
                // Out of the capture the world freeze shows as its background, or a translucent page would show its
                // own stale copy under itself.
                if (GameHost::OverlaySkipsFreezeCapture()) menuFlags.set(F::kSkipRenderDuringFreezeFrameScreenshot);
                if (auto* sm = RE::BSScaleformManager::GetSingleton()) sm->LoadMovie(this, uiMovie, "magelightfocus");
                GameHost::OnOverlayLifetime(true);
            }

            ~OverlayMenu() override { GameHost::OnOverlayLifetime(false); }

            static RE::IMenu* Create() { return new OverlayMenu(); }

            RE::UI_MESSAGE_RESULTS ProcessMessage(RE::UIMessage& msg) override
            {
                // IMenu::ProcessMessage feeds a Scaleform event to this menu's own movie and answers handled, which
                // would take the mouse and keys from every menu under it (the Tween, Stats and Level Up menus).
                if (msg.type == RE::UI_MESSAGE_TYPE::kUserEvent || msg.type == RE::UI_MESSAGE_TYPE::kScaleformEvent)
                    return RE::UI_MESSAGE_RESULTS::kPassOn;
                return RE::IMenu::ProcessMessage(msg);
            }

            void PostDisplay() override { GameHost::OnOverlayPostDisplay(); }

            // VR object layout: see FocusMenu.
            REX::EnumSet<RE::UI_MENU_Unk09, std::uint32_t> vrUnk30{ RE::UI_MENU_Unk09::kNone };   // 30
            std::byte                                      vrUnk34{ 1 };                          // 34
            RE::BSFixedString                              vrMenuName{ kOverlayMenuName };        // 38
        };
        static_assert(sizeof(OverlayMenu) == 0x40, "OverlayMenu must match the VR IMenu size (0x40)");

        RE::GPtr<RE::IMenu> LiveFocusMenu()
        {
            auto* ui = RE::UI::GetSingleton();
            return ui ? ui->GetMenu(kFocusMenuName) : RE::GPtr<RE::IMenu>{};
        }
    }

    bool RegisterMenu(OwnMenu menu)
    {
        auto* ui = RE::UI::GetSingleton();
        if (!ui) return false;
        if (menu == OwnMenu::kFocus) ui->Register(kFocusMenuName, FocusMenu::Create);
        else ui->Register(kOverlayMenuName, OverlayMenu::Create);
        return true;
    }

    bool QueueMenu(std::string_view name, bool show)
    {
        auto* q = RE::UIMessageQueue::GetSingleton();
        if (!q) return false;
        q->AddMessage(name, show ? RE::UI_MESSAGE_TYPE::kShow : RE::UI_MESSAGE_TYPE::kHide, nullptr);
        return true;
    }

    bool FocusMenuPauses()
    {
        const auto m = LiveFocusMenu();
        return m && m->menuFlags.all(RE::UI_MENU_FLAGS::kPausesGame);
    }

    bool FocusMenuFrozen()
    {
        const auto m = LiveFocusMenu();
        return m && m->menuFlags.all(RE::UI_MENU_FLAGS::kFreezeFrameBackground);
    }

    bool SetFocusMenuFrozen(bool frozen)
    {
        const auto m = LiveFocusMenu();
        if (!m) return false;
        if (frozen) m->menuFlags.set(RE::UI_MENU_FLAGS::kFreezeFrameBackground);
        else m->menuFlags.reset(RE::UI_MENU_FLAGS::kFreezeFrameBackground);
        return true;
    }

    namespace
    {
        using EngineEndFn = void (*)(std::uint32_t);
        EngineEndFn s_engineEndNext = nullptr;

        void EngineEndThunk(std::uint32_t a)
        {
            s_engineEndNext(a);
            GameHost::OnEngineFrameEnd();
        }
    }

    bool InstallEngineEndHook()
    {
        if (REL::Module::IsVR()) return false;
        if (s_engineEndNext) return true;
        const std::uintptr_t site = REL::RelocationID(75461, 77246).address() + 0x9;
        if (*reinterpret_cast<const std::uint8_t*>(site) != 0xE8) return false;
        SKSE::AllocTrampoline(32);
        s_engineEndNext = reinterpret_cast<EngineEndFn>(
            SKSE::GetTrampoline().write_call<5>(site, reinterpret_cast<std::uintptr_t>(&EngineEndThunk)));
        return true;
    }

    // The engine's input-context stack, bottom to top, in ControlMap's numbering (0 gameplay, 1 menu mode); the top
    // one names the user events the engine gives buttons. For the gamepad trace only: read without a lock, in the
    // input dispatch that reads the same array to name the batch's events (a menu push can tear it, never crash it).
    std::string InputContextStackText()
    {
        auto* cm = RE::ControlMap::GetSingleton();
        if (!cm) return "none";
        std::string s;
        for (const auto c : cm->GetRuntimeData().contextPriorityStack) {
            if (!s.empty()) s += ',';
            s += std::to_string(static_cast<int>(c));
        }
        return s.empty() ? "empty" : s;
    }

    // The control set UI mode suspends (true) or gives back (false). The suspend is storeState=false, a transient
    // toggle that can never bake into a save; Console stays reachable as an escape hatch. Fighting is suspended only
    // without the focus menu: the engine sheathes drawn weapons and puts readied spells away the moment
    // fighting goes off, and the focus menu's menu context already keeps attack and block from the game. The
    // suspend takes only the controls that are on, and the give-back turns on only what it took
    // (s_suspendedControls), so a control another mod switched off before UI mode stays off after it. An entry
    // while a controls hold still has them adds to the set rather than replacing it: they are off by then.
    // The game also keeps copies of the controls that it writes back later, and a copy made while UI mode holds them
    // has them off. The shared one (sitting, crafting menus, the player's life state): the give-back turns them on in
    // it too (storeState=true) when it was made or changed during the hold, never in one from before it, which may
    // have them off for a reason of its own. The free camera's own copy: WatchControls. All of it game thread.
    namespace
    {
    using ControlBits = std::underlying_type_t<RE::ControlMap::UEFlag>;
    std::atomic<ControlBits> s_suspendedControls{ 0 };
    std::atomic<ControlBits> s_freeCamCopyTaken{ 0 };   // the controls a free camera's copy has off because of a hold
    bool        s_freeCamOnAtHold = false;              // a free camera is on, and the hold has seen it
    ControlBits s_storedAtHold = 0;                     // the shared copy as the hold found it

    // Flat only: VR has no free camera state.
    bool FreeCameraOn()
    {
        if (REL::Module::IsVR()) return false;
        const auto* cam = RE::PlayerCamera::GetSingleton();
        return cam && cam->IsInFreeCameraMode();
    }

    }

    void SuspendControls(bool suspend, bool withFighting)
    {
        auto* cm = RE::ControlMap::GetSingleton();
        if (!cm) return;
        using UEFlag = RE::ControlMap::UEFlag;
        auto& rt = cm->GetRuntimeData();
        if (suspend) {
            // Scoped enum without a free operator| — combine the bits directly.
            auto bits = std::to_underlying(UEFlag::kMovement) | std::to_underlying(UEFlag::kLooking) |
                        std::to_underlying(UEFlag::kActivate) | std::to_underlying(UEFlag::kMenu) |
                        std::to_underlying(UEFlag::kPOVSwitch) | std::to_underlying(UEFlag::kWheelZoom);
            if (withFighting) bits |= std::to_underlying(UEFlag::kFighting);
            const auto enabled = rt.enabledControls.underlying();
            const auto take = bits & enabled;
            ControlBits owed = 0;
            if (!s_suspendedControls.load()) {
                s_freeCamOnAtHold = FreeCameraOn();
                s_storedAtHold = rt.storedControls.underlying();
                // A free camera that has already written back a copy from an earlier hold left these off: this hold
                // owes them, so its give-back turns them on.
                if (!s_freeCamOnAtHold) owed = s_freeCamCopyTaken.exchange(0) & bits & ~enabled;
            }
            s_suspendedControls.fetch_or(take | owed);
            if (take) cm->ToggleControls(static_cast<UEFlag>(take), false, false);
        } else if (const auto taken = s_suspendedControls.exchange(0)) {
            // A free camera started during the hold copied them off: WatchControls gives them back at its exit.
            if (FreeCameraOn()) {
                if (!s_freeCamOnAtHold) s_freeCamCopyTaken.fetch_or(taken);
            } else {
                s_freeCamCopyTaken.fetch_and(~taken);   // given back here
            }
            const auto stored = static_cast<ControlBits>(rt.storedControls.underlying());
            const bool intoCopy = stored != std::to_underlying(UEFlag::kInvalid) && stored != s_storedAtHold;
            cm->ToggleControls(static_cast<UEFlag>(taken), true, intoCopy);
        }
    }

    // The free camera copies the controls on entry and writes the copy back on exit (OStim turns it on for its
    // scenes), so one that starts while UI mode holds them would turn them off again after UI mode gave them back.
    // Notes such an entry while the hold lasts; once the camera has left, the hold gives those controls back, or
    // with UI mode gone this turns on the ones still off. A camera that leaves during the hold also wrote back the
    // controls from before it: the page holds again the ones that came back on, and drops the ones its copy had off
    // for another reason. Game thread; GameBookkeeping posts it a few times a second while there is work.
    void WatchControls()
    {
        auto* cm = RE::ControlMap::GetSingleton();
        if (!cm) return;
        const bool freeCam = FreeCameraOn();
        if (const auto held = s_suspendedControls.load()) {
            if (freeCam && !s_freeCamOnAtHold) {
                s_freeCamCopyTaken.fetch_or(held);
                s_freeCamOnAtHold = true;
            } else if (!freeCam && s_freeCamOnAtHold) {
                s_freeCamOnAtHold = false;
                const auto enabled = cm->GetRuntimeData().enabledControls.underlying();
                const auto owed = s_freeCamCopyTaken.exchange(0);
                const auto keep = (held & (enabled | owed)) | (owed & ~enabled);
                s_suspendedControls.store(keep);
                if (const auto relive = keep & enabled)
                    cm->ToggleControls(static_cast<RE::ControlMap::UEFlag>(relive), false, false);
            }
            return;
        }
        if (freeCam) return;
        if (const auto taken = s_freeCamCopyTaken.exchange(0)) {
            const auto off = taken & ~cm->GetRuntimeData().enabledControls.underlying();
            if (off) {
                cm->ToggleControls(static_cast<RE::ControlMap::UEFlag>(off), true, true);
                MgLog::info("Magelight: controls 0x{:X} given back after the free camera's exit (its copy was "
                                "made while a page held them)", off);
            }
        }
    }

    bool ControlsWorkPending() { return s_suspendedControls.load() || s_freeCamCopyTaken.load(); }

    void ForgetControlCopies() { s_freeCamCopyTaken.store(0); }

    void SetTextEntry(bool on)
    {
        if (auto* cm = RE::ControlMap::GetSingleton()) cm->AllowTextInput(on);
    }

    namespace
    {
        // The cursor movie last hidden while a page holds the mouse (the AdvanceMovie hook, or the fallback
        // HideVanillaCursor), compared, never read: the hook shows that movie again afterwards, and the fallback's
        // watchdog warns when it draws again, while a rebuilt Cursor Menu (a new movie, shown) is only hidden again.
        std::atomic<const void*> s_hiddenCursorMovie{ nullptr };
        // The Cursor Menu reopened, so the movie the hook sees may be a new one at the old address.
        std::atomic<bool> s_cursorRootStale{ false };

        // VR: the root shows again (another writer: SeverActions before 1.6.1 restores it when its own page closes,
        // even with another mod's page up). Read every 15th advance, on the advance's own thread.
        bool CursorRootShown(RE::GFxMovieView* movie)
        {
            static std::uint32_t s_n = 0;
            if (!REL::Module::IsVR() || ++s_n % 15) return false;
            RE::GFxValue visible;
            return movie->GetVariable(&visible, "_root._visible") && visible.IsBool() && visible.GetBool();
        }
        void SetCursorRootHidden(RE::GFxMovieView* movie, bool hide)
        {
            if (!REL::Module::IsVR()) return;
            movie->SetVariableDouble("_root._alpha", hide ? 0.0 : 100.0);
            movie->SetVariable("_root._visible", RE::GFxValue(!hide));
        }

        // The Cursor Menu's own AdvanceMovie hides its movie while a page holds UI mode and shows it again after, as
        // PrismaUI does, so the movie's state is only changed where the game updates it, never from a task (a mod
        // reads it from its input hook, and two threads in the movie at once crash). The hide is set after the
        // advance: the game shows the movie again earlier in the frame, and nothing between the advance and the
        // menu's PostDisplay does. PrismaUI's own hook on this slot sets visibility before its call through, so ours
        // is last in either order. On VR the root is made transparent too, once per movie (the engine never resets
        // the root), as SeverActions 4.5 does for its own pages, the one hide of the VR quill known to work.
        using CursorAdvanceMovieFn = void (*)(RE::IMenu*, float, std::uint32_t);
        CursorAdvanceMovieFn s_origCursorAdvanceMovie = nullptr;
        void Hook_CursorAdvanceMovie(RE::IMenu* self, float interval, std::uint32_t currentTime)
        {
            if (s_origCursorAdvanceMovie) s_origCursorAdvanceMovie(self, interval, currentTime);
            RE::GFxMovieView* movie = self ? self->uiMovie.get() : nullptr;
            if (!movie) return;
            if (GameHost::CursorHeldByPage()) {
                if (movie->GetVisible()) movie->SetVisible(false);
                const bool stale = s_cursorRootStale.exchange(false);
                if (s_hiddenCursorMovie.exchange(movie) != movie || stale || CursorRootShown(movie))
                    SetCursorRootHidden(movie, true);
            } else if (s_hiddenCursorMovie.load() == movie) {
                movie->SetVisible(true);
                SetCursorRootHidden(movie, false);
                s_hiddenCursorMovie.store(nullptr);
            }
        }

        // The game draws its cursor in the Cursor Menu's PostDisplay (a kCustomRendering menu).
        using CursorPostDisplayFn = void (*)(RE::IMenu*);
        CursorPostDisplayFn s_origCursorPostDisplay = nullptr;
        void Hook_CursorPostDisplay(RE::IMenu* self)
        {
            if (GameHost::SkipCursorDraw()) return;
            if (s_origCursorPostDisplay) s_origCursorPostDisplay(self);
        }

        // Only kHide is refused, as PrismaUI does for its own focus; kForceHide always passes.
        using CursorProcessMessageFn = RE::UI_MESSAGE_RESULTS (*)(RE::IMenu*, RE::UIMessage&);
        CursorProcessMessageFn s_origCursorProcessMessage = nullptr;
        RE::UI_MESSAGE_RESULTS Hook_CursorProcessMessage(RE::IMenu* self, RE::UIMessage& msg)
        {
            if (msg.type == RE::UI_MESSAGE_TYPE::kHide && GameHost::KeepCursorMenuOpen())
                return RE::UI_MESSAGE_RESULTS::kIgnore;
            return s_origCursorProcessMessage ? s_origCursorProcessMessage(self, msg) : RE::UI_MESSAGE_RESULTS::kPassOn;
        }
    }

    bool InstallCursorHide()
    {
        if (s_origCursorAdvanceMovie) return true;
        REL::Relocation<std::uintptr_t> vtbl{ RE::VTABLE_CursorMenu[0] };
        s_origCursorAdvanceMovie = reinterpret_cast<CursorAdvanceMovieFn>(vtbl.write_vfunc(0x5, &Hook_CursorAdvanceMovie));
        return s_origCursorAdvanceMovie != nullptr;
    }

    bool InstallCursorDrawSkip()
    {
        if (REL::Module::IsVR()) return false;
        if (s_origCursorPostDisplay) return true;
        REL::Relocation<std::uintptr_t> vtbl{ RE::VTABLE_CursorMenu[0] };
        s_origCursorPostDisplay = reinterpret_cast<CursorPostDisplayFn>(vtbl.write_vfunc(0x6, &Hook_CursorPostDisplay));
        return s_origCursorPostDisplay != nullptr;
    }

    bool InstallCursorPin()
    {
        if (s_origCursorProcessMessage) return true;
        REL::Relocation<std::uintptr_t> vtbl{ RE::VTABLE_CursorMenu[0] };
        s_origCursorProcessMessage =
            reinterpret_cast<CursorProcessMessageFn>(vtbl.write_vfunc(0x4, &Hook_CursorProcessMessage));
        return s_origCursorProcessMessage != nullptr;
    }

    bool CursorHiddenInAdvance() { return s_origCursorAdvanceMovie != nullptr; }

    void MarkCursorMovieStale() { s_cursorRootStale.store(true); }

    const void* HiddenCursorMovie() { return s_hiddenCursorMovie.load(); }

    // The CursorMenu stays open while UI mode is on (it drives the MenuCursor position) but its sprite must not draw.
    // The sprite is the menu's movie, whose root is made transparent (flat only): the engine re-shows the movie itself
    // every frame, which made GFxMovieView::SetVisible blink, but never touches the root's own _alpha/_visible, and a
    // reskinned cursor movie hides the same way. Never MenuCursor::SetCursorVisibility here: its show is a forced
    // ShowCursor(TRUE) loop, not a restore of the earlier state.
    void HideVanillaCursor(bool hide)
    {
        if (REL::Module::IsVR() || CursorHiddenInAdvance()) return;
        if (!hide) s_hiddenCursorMovie.store(nullptr);
        if (auto* ui = RE::UI::GetSingleton()) {
            if (const auto menu = ui->GetMenu(RE::CursorMenu::MENU_NAME); menu && menu->uiMovie) {
                menu->uiMovie->SetVariableDouble("_root._alpha", hide ? 0.0 : 100.0);
                menu->uiMovie->SetVariable("_root._visible", RE::GFxValue(!hide));
                if (hide) s_hiddenCursorMovie.store(menu->uiMovie.get());
            }
        }
    }

    // The Cursor Menu open or not, its depth, whether its movie is hidden (the movie's visible flag with the
    // AdvanceMovie hook; its root's _alpha and _visible with the fallback) and the movie it loads (a cursor replacer
    // names its own). With the hook it reads no ActionScript variable: a task must not.
    std::string DescribeCursorSprite(bool* shows, const void** movie)
    {
        if (shows) *shows = false;
        if (movie) *movie = nullptr;
        auto* ui = RE::UI::GetSingleton();
        const auto menu = ui ? ui->GetMenu(RE::CursorMenu::MENU_NAME) : nullptr;
        if (!menu) return "no Cursor Menu";
        const bool open = ui->IsMenuOpen(RE::CursorMenu::MENU_NAME);
        const int depth = static_cast<int>(menu->depthPriority);
        if (!menu->uiMovie) return fmt::format("{}, depth {}, no movie", open ? "open" : "closed", depth);
        const auto* def = menu->uiMovie->GetMovieDef();
        const char* url = def ? def->GetFileURL() : nullptr;
        const bool skipped = GameHost::CursorDrawSkipped();
        if (CursorHiddenInAdvance()) {
            const bool shown = menu->uiMovie->GetVisible();
            const bool drawnNow = open && shown;
            if (shows) *shows = drawnNow;
            if (movie) *movie = menu->uiMovie.get();
            const char* hookState = skipped ? (drawnNow ? "shown but not drawn (skipGameCursor)" : "hidden, not drawn (skipGameCursor)")
                                            : (drawnNow ? "DRAWN" : "hidden");
            return fmt::format("{}, depth {}, {} (movie visible {}), movie '{}'", open ? "open" : "closed", depth,
                               hookState, shown, url ? url : "?");
        }
        const double alpha = menu->uiMovie->GetVariableDouble("_root._alpha");
        RE::GFxValue v;
        const bool visible = menu->uiMovie->GetVariable(&v, "_root._visible") && v.IsBool() && v.GetBool();
        const bool drawn = open && visible && alpha > 0.0;
        if (shows) *shows = drawn;
        if (movie) *movie = menu->uiMovie.get();
        // With skipGameCursor the sprite's own state does not matter: its draw is skipped.
        const char* state = skipped ? (drawn ? "shown but not drawn (skipGameCursor)" : "hidden, not drawn (skipGameCursor)")
                                    : (drawn ? "DRAWN" : "hidden");
        return fmt::format("{}, depth {}, {} (_alpha {:.0f}, _visible {}), movie '{}'", open ? "open" : "closed", depth,
                           state, alpha, visible, url ? url : "?");
    }

    // ── Input ───────────────────────────────────────────────────────────────

    bool CursorPosition(float& x, float& y)
    {
        auto* mc = RE::MenuCursor::GetSingleton();
        if (!mc) return false;
        const auto& rd = mc->GetRuntimeData();
        x = rd.cursorPosX;
        y = rd.cursorPosY;
        return true;
    }

    void SetCursorPosition(float x, float y)
    {
        if (auto* mc = RE::MenuCursor::GetSingleton()) {
            auto& rd = mc->GetRuntimeData();
            rd.cursorPosX = x;
            rd.cursorPosY = y;
        }
    }

    int CursorShowCount()
    {
        const auto* mc = RE::MenuCursor::GetSingleton();
        return mc ? mc->GetRuntimeData().showCursorCount : INT_MIN;
    }

    bool MouseIsBackground()
    {
        auto* devices = RE::BSInputDeviceManager::GetSingleton();
        return devices && devices->IsMouseBackground();
    }

    bool HasGamepadLayer() noexcept { return true; }

    PadState ReadGamepad()
    {
        PadState s;
        auto* mgr = RE::BSInputDeviceManager::GetSingleton();
        s.connected = mgr && mgr->IsGamepadConnected() && mgr->IsGamepadEnabled();
        if (s.connected) {
            if (auto* pad = skyrim_cast<RE::BSWin32GamepadDevice*>(mgr->GetGamepad())) {
                const auto& g = pad->GetRuntimeData().currentState.gamepad;
                s.buttons = g.buttons;
                s.leftTrigger = g.leftTrigger;
                s.rightTrigger = g.rightTrigger;
                s.lx = g.thumbLX; s.ly = g.thumbLY; s.rx = g.thumbRX; s.ry = g.thumbRY;
            }
        }
        return s;
    }

    namespace
    {
        bool IsVrDevice(int dev)
        {
            return dev >= static_cast<int>(RE::INPUT_DEVICE::kVivePrimary) &&
                   dev <= static_cast<int>(RE::INPUT_DEVICE::kWMRSecondary);
        }

        InputEvent Translate(RE::InputEvent* e)
        {
            InputEvent out;
            const auto type = e->GetEventType();
            if (type == RE::INPUT_EVENT_TYPE::kButton) {
                const auto* b = e->AsButtonEvent();
                if (!b) return out;
                const int dev = static_cast<int>(b->GetDevice());
                out.device = dev;
                out.code = b->GetIDCode();
                out.value = b->Value();
                out.held = b->HeldDuration();
                out.down = b->IsDown();
                out.up = b->IsUp();
                out.pressed = b->IsPressed();
                out.userEvent = b->QUserEvent().c_str();
                if (b->GetDevice() == RE::INPUT_DEVICE::kKeyboard) {
                    out.kind = InputEvent::Kind::kKey;
                } else if (b->GetDevice() == RE::INPUT_DEVICE::kMouse) {
                    using MK = RE::BSWin32MouseDevice::Key;
                    out.kind = InputEvent::Kind::kMouseButton;
                    switch (b->GetIDCode()) {
                    case MK::kLeftButton:   out.code = static_cast<std::uint32_t>(MouseButton::kLeft); break;
                    case MK::kRightButton:  out.code = static_cast<std::uint32_t>(MouseButton::kRight); break;
                    case MK::kMiddleButton: out.code = static_cast<std::uint32_t>(MouseButton::kMiddle); break;
                    case MK::kButton3:      out.code = static_cast<std::uint32_t>(MouseButton::kBack); break;   // DIMOUSESTATE2 order
                    case MK::kButton4:      out.code = static_cast<std::uint32_t>(MouseButton::kForward); break;
                    case MK::kWheelUp:      out.code = static_cast<std::uint32_t>(MouseButton::kWheelUp); break;
                    case MK::kWheelDown:    out.code = static_cast<std::uint32_t>(MouseButton::kWheelDown); break;
                    default:                out.code = static_cast<std::uint32_t>(MouseButton::kOther); break;
                    }
                } else if (b->GetDevice() == RE::INPUT_DEVICE::kGamepad) {
                    out.kind = InputEvent::Kind::kPadButton;
                    out.code = SKSE::InputMap::GamepadMaskToKeycode(b->GetIDCode());
                } else if (IsVrDevice(dev)) {
                    out.kind = InputEvent::Kind::kVrButton;
                    out.vrMenuButton = b->GetIDCode() == RE::BSOpenVRControllerDevice::Keys::kBY;
                    out.vrTrigger = b->GetIDCode() == RE::BSOpenVRControllerDevice::Keys::kTrigger;
                }
            } else if (type == RE::INPUT_EVENT_TYPE::kMouseMove) {
                out.kind = InputEvent::Kind::kMouseMove;
                if (const auto* mm = e->AsMouseMoveEvent()) {
                    out.dx = mm->mouseInputX;
                    out.dy = mm->mouseInputY;
                }
            } else if (type == RE::INPUT_EVENT_TYPE::kThumbstick) {
                if (const auto* ts = e->AsThumbstickEvent()) {
                    const int dev = static_cast<int>(ts->GetDevice());
                    out.device = dev;
                    out.x = ts->xValue;
                    out.y = ts->yValue;
                    out.leftStick = ts->IsLeft();
                    if (ts->GetDevice() == RE::INPUT_DEVICE::kGamepad) out.kind = InputEvent::Kind::kPadStick;
                    else if (IsVrDevice(dev)) out.kind = InputEvent::Kind::kVrStick;
                }
            }
            return out;
        }

        template <GameHost::InputStage Stage>
        class InputStageSink final : public RE::BSTEventSink<RE::InputEvent*>
        {
        public:
            static InputStageSink* GetSingleton()
            {
                static InputStageSink sink;
                return &sink;
            }
            RE::BSEventNotifyControl ProcessEvent(RE::InputEvent* const* a_events,
                                                  RE::BSTEventSource<RE::InputEvent*>*) override
            {
                GameTask::Scope pumpScope;   // posts from the host's handling go through the pump (MagelightGameTask.h)
                if (!a_events || !GameHost::BeginInputBatch(Stage, *a_events == nullptr))
                    return RE::BSEventNotifyControl::kContinue;
                // An unlinked event is relinked out of the engine's chain in place: no sink after this one sees it.
                RE::InputEvent* prev = nullptr;
                for (auto* e = *a_events; e;) {
                    RE::InputEvent* next = e->next;
                    if (GameHost::OnInputEvent(Stage, Translate(e))) {
                        if (prev) prev->next = next;
                        else *const_cast<RE::InputEvent**>(a_events) = next;
                    } else {
                        prev = e;
                    }
                    e = next;
                }
                GameHost::EndInputBatch(Stage);
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        using KeyboardPollFn = void (*)(RE::BSWin32KeyboardDevice*, float);
        KeyboardPollFn s_origKeyboardPoll = nullptr;

        // While muted, the engine's poll is skipped but never idle: the engine reads DirectInput's buffered queue (ten
        // at a time) and applies it to curState, so a skipped read leaves every key typed into a page queued, and the
        // first real poll after replayed the lot into the game (field 2026-09-06). The queue is drained here and each
        // event applied to both state arrays: the engine's held-key picture stays truthful, its unmute diff has
        // nothing to fire, and no button event is generated for a key typed into a page. (0.27.0)
        void Hook_KeyboardPoll(RE::BSWin32KeyboardDevice* self, float dt)
        {
            if (GameHost::KeyboardMuted()) {
                if (!self) return;
                GameHost::OnMutedPollBegin();
                auto& rd = self->GetRuntimeData();
                if (auto* dev = reinterpret_cast<REX::W32::IDirectInputDevice8A*>(rd.dInputDevice)) {
                    REX::W32::DIDEVICEOBJECTDATA buf[32];
                    for (int guard = 0; guard < 16; ++guard) {
                        std::uint32_t n = 32;
                        const auto hr = dev->GetDeviceData(sizeof(REX::W32::DIDEVICEOBJECTDATA), buf, &n, 0);
                        GameHost::OnKeyDeviceRead(static_cast<std::int32_t>(hr));
                        if (hr < 0 || n == 0) break;   // not acquired / input lost: nothing to drain
                        for (std::uint32_t i = 0; i < n; ++i) {
                            const std::uint32_t k = buf[i].ofs;
                            if (k >= 0x100) continue;
                            const bool down = (buf[i].data & 0x80) != 0;
                            rd.curState[k] = rd.prevState[k] = down ? 0x80 : 0;
                            GameHost::OnMutedKey(static_cast<std::uint8_t>(k), down);
                        }
                        if (n < 32) break;
                    }
                }
                GameHost::OnMutedPollEnd();
                return;
            }
            if (s_origKeyboardPoll) s_origKeyboardPoll(self, dt);
            GameHost::OnUnmutedPoll();
        }
    }

    bool InstallInput()
    {
        static bool s_registered = false;
        if (s_registered) return true;
        auto* mgr = RE::BSInputDeviceManager::GetSingleton();
        if (!mgr) return false;
        mgr->AddEventSink(InputStageSink<GameHost::InputStage::kMain>::GetSingleton());
        mgr->PrependEventSink(InputStageSink<GameHost::InputStage::kPad>::GetSingleton());   // ahead of MenuControls and PlayerControls
        s_registered = true;
        return true;
    }

    bool InstallKeyboardMute()
    {
        if (REL::Module::IsVR()) return false;
        if (s_origKeyboardPoll) return true;
        REL::Relocation<std::uintptr_t> vtbl{ RE::VTABLE_BSWin32KeyboardDevice[0] };
        s_origKeyboardPoll = reinterpret_cast<KeyboardPollFn>(vtbl.write_vfunc(0x2, &Hook_KeyboardPoll));
        return s_origKeyboardPoll != nullptr;
    }

    bool SetFocusMenuPause(bool pause)
    {
        auto* ui = RE::UI::GetSingleton();
        const auto m = LiveFocusMenu();
        if (!ui || !m) return false;
        using F = RE::UI_MENU_FLAGS;
        const bool has = m->menuFlags.all(F::kPausesGame);
        if (pause && !has) {
            m->menuFlags.set(F::kPausesGame);
            ++ui->numPausesGame;
        } else if (!pause && has) {
            m->menuFlags.reset(F::kPausesGame);
            if (ui->numPausesGame > 0) --ui->numPausesGame;
        }
        return true;
    }
}
