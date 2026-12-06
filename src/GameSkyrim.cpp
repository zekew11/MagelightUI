// The game seam over CommonLibSSE-NG (src/Game.h, docs/FO4_SEAM.md). A scaffold: the host moves behind the seam
// one area at a time with this file compiled and run in Skyrim, then GameFO4.cpp replaces it (D4: no binary for
// both games) and this file is deleted.

#include "Game.h"

#include <atomic>
#include <cstring>
#include <unordered_set>
#include <utility>

namespace Magelight::Game
{
    bool HasTaskQueue() noexcept { return SKSE::GetTaskInterface() != nullptr; }

    bool AddTask(std::function<void()> fn)
    {
        auto* ti = SKSE::GetTaskInterface();
        if (!ti) return false;
        ti->AddTask(std::move(fn));
        return true;
    }

    bool IsVR() noexcept { return REL::Module::IsVR(); }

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
            const auto stored = rt.storedControls.underlying();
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
