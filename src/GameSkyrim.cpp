// The game seam over CommonLibSSE-NG (src/Game.h, docs/FO4_SEAM.md). A scaffold: the host moves behind the seam
// one area at a time with this file compiled and run in Skyrim, then GameFO4.cpp replaces it (D4: no binary for
// both games) and this file is deleted.

#include "Game.h"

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
}
