// The Papyrus tier on Fallout 4 (MagelightPapyrus.h, docs/PAPYRUS.md; MagelightPapyrus.cpp is Skyrim's, kept unbuilt
// for upstream merges). The same natives on the same script (papyrus/Magelight.psc), with the same rules: Papyrus has no
// caller identity, so a script acts only on script-owned mods with a storage jar of their own, and their views.
//
// Binding (docs/FO4_RESEARCH.md 0.7): F4SE's Papyrus interface calls RegisterFuncs with the VM, and each native is
// bound with CommonLibF4's IVirtualMachine::BindNativeMethod, a global's first argument being std::monostate. Only
// RE/Bethesda/BSScriptUtil.h (and ActiveEffect.h, which it needs) is included, never RE/Fallout.h (its load-time relocations fail the plugin on AE); every
// game id that path reaches is one 0.7 checked (overlay patch 0003 for the game heap). Strings arrive through the
// string pool, so an argument equal but for case to a pooled string arrives in the pool's spelling (0.7).
//
// Events (PortingPlan.md D7, docs/FO4_RESEARCH.md D7): Fallout 4 has no SKSE ModEvent, so they ride F4SE's external
// events. A script calls F4SE's RegisterForExternalEvent("Magelight_<Event>", "Callback") (kept in F4SE's cosave);
// every host event and JS-to-Papyrus message goes through DeliverToScripts on the game thread, which walks F4SE's
// GetExternalEventRegistrations and calls each callback with the VM's DispatchMethodCall, giving
// (string strArg, int view): the Skyrim tier's event names, strArg and view. A callback with other parameters is
// accepted by the VM and never runs (the d7-events spike). The VM is the one F4SE passes to RegisterFuncs, checked
// by Game::CheckPapyrusVm (GameVM::GetSingleton has no AE id).

#include <F4SE/F4SE.h>
#include <RE/Bethesda/ActiveEffect.h>   // BSScriptUtil.h names ActiveEffect without including it
#include <RE/Bethesda/BSScriptUtil.h>
#include <RE/Bethesda/FunctionArgs.h>       // Old-Gen: the game's own argument functor (shad0wshayd3, MIT)
#include <RE/Bethesda/SendPapyrusEvent.h>   // Old-Gen: DispatchMethodCallOG

#include "Game.h"
#include "Magelight.h"
#include "MagelightGameTask.h"
#include "MagelightApi4.h"
#include "MagelightPapyrus.h"
#include "PathTextCore.h"   // after CommonLib, which must precede windows.h

#include <atomic>
#include <cctype>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <variant>

namespace Magelight::Papyrus {

    using namespace MAGELIGHT_API;

    namespace {

        constexpr const char* kScript = "Magelight";

        using Str_t = RE::BSFixedString;

        std::string Lower(std::string s)
        {
            for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return s;
        }

        Layer ParseLayer(const std::string& s)
        {
            const std::string l = Lower(s);
            if (l == "hud") return Layer::Hud;
            if (l == "popup") return Layer::Popup;
            if (l == "system") return Layer::System;
            return Layer::Panel;
        }

        Anchor ParseAnchor(const std::string& s)
        {
            const std::string l = Lower(s);
            if (l == "top-right" || l == "topright") return Anchor::TopRight;
            if (l == "bottom-left" || l == "bottomleft") return Anchor::BottomLeft;
            if (l == "bottom-right" || l == "bottomright") return Anchor::BottomRight;
            return Anchor::TopLeft;
        }

        // The VM F4SE passed to RegisterFuncs, once Game::CheckPapyrusVm accepted it; null: events are not delivered.
        std::atomic<RE::BSScript::IVirtualMachine*> s_vm{ nullptr };

        struct Delivery
        {
            RE::BSScript::IVirtualMachine* vm;
            const std::string*             str;
            std::int32_t                   view;
            int                            found = 0;
            int                            accepted = 0;
            DWORD                          fault = 0;   // the first fault a dispatch raised (0: none)
        };

        // One call. NG and AE: the VM takes a std::function, which captures the arguments by value (it may outlive
        // this frame). OG: NG changed the parameters, and OG's VM takes the game's own msvc::function, made by the
        // game from a FunctionArgs (CommonLibF4's FunctionArgs.h / SendPapyrusEvent.h); calling OG's VM with a
        // std::function faulted inside it (Phase 10c, 2026-12-06).
        bool DispatchOne(Delivery* d, std::uint64_t handle, const char* script, const char* callback)
        {
            const Str_t obj(script ? script : ""), fn(callback ? callback : "");
            if (REL::Module::IsF4()) {
                ::Papyrus::FunctionArgs args(d->vm, Str_t(*d->str), d->view);
                return ::Papyrus::detail::DispatchMethodCallOG(d->vm, handle, obj, fn, args.get(), nullptr);
            }
            const std::string str = *d->str;
            const std::int32_t view = d->view;
            return d->vm->DispatchMethodCall(
                handle, obj, fn,
                [str, view](RE::BSScrapArray<RE::BSScript::Variable>& out) {
                    out = RE::BSScript::detail::PackVariables(Str_t(str), view);
                    return true;
                },
                nullptr);
        }

        // A C++ exception (an allocation in the argument building) is not a fault: it passes on to OnRegistrant's
        // catch, unwinding DispatchOne's objects as it goes, and ends that call alone.
        int FaultFilter(Delivery* d, DWORD code) noexcept
        {
            constexpr DWORD kMsvcCxxException = 0xE06D7363;
            if (code == kMsvcCxxException) return EXCEPTION_CONTINUE_SEARCH;
            d->fault = code;
            return EXCEPTION_EXECUTE_HANDLER;
        }

        // An SEH frame of its own (no objects with destructors here): a fault in the call ends that call, inside
        // F4SE's callback, so F4SE's frames return normally and give back the registrations lock they hold. A guard
        // further out (the v4 sink's) unwound past them and left it held: the next load waited on it for good.
        // A fault inside the VM is caught on purpose (decided 2026-12-07): the game never crashes for a script
        // delivery. The VM may hold one of its own locks the fault skipped, so DeliverToScripts stops every later
        // delivery; a hang of the game's own Papyrus threads on such a lock is the risk that choice accepts.
        // Not noexcept: a C++ exception goes through it (FaultFilter).
        int GuardedDispatch(Delivery* d, std::uint64_t handle, const char* script, const char* callback)
        {
            __try {
                return DispatchOne(d, handle, script, callback) ? 1 : 0;
            } __except (FaultFilter(d, GetExceptionCode())) {
                return -1;
            }
        }

        // F4SE calls this for each registration of the event, inside GetExternalEventRegistrations (its lock held):
        // nothing here may throw or fault back into F4SE.
        void F4SEAPI OnRegistrant(std::uint64_t handle, const char* script, const char* callback, void* data) noexcept
        {
            auto* d = static_cast<Delivery*>(data);
            ++d->found;
            if (d->fault) return;   // one fault: no more calls in this delivery
            try {
                if (GuardedDispatch(d, handle, script, callback) > 0) ++d->accepted;
            } catch (...) {}
        }

        // Game thread. The one place host events reach scripts: `name` is the event (Magelight_<Event>,
        // Magelight_JS_<listener>, Magelight_JSResult / Magelight_JSError), `str` its strArg and `view` the view id.
        // Each event name's first delivery is logged, with how many scripts it reached.
        void DeliverToScripts(const std::string& name, const std::string& str, std::int32_t view)
        {
            auto* const vm = s_vm.load();
            const auto* papyrus = F4SE::GetPapyrusInterface();
            if (!vm || !papyrus) {
                static std::atomic<bool> s_said{ false };
                if (!s_said.exchange(true))
                    MgLog::warn("Magelight[papyrus]: '{}' not delivered - the Papyrus VM was not accepted (see above); "
                                "no host event reaches scripts this session (logged once)", name);
                return;
            }
            Delivery d{ vm, &str, view };
            papyrus->GetExternalEventRegistrations(name, &d, OnRegistrant);
            if (d.fault) {
                // Past F4SE's lock. The VM may hold state the fault left behind, so no later event is delivered.
                s_vm.store(nullptr);
                MgLog::error("Magelight[papyrus]: calling a script for '{}' faulted (0x{:08X}) - host events no longer reach "
                             "scripts this session", name, d.fault);
                return;
            }
            static std::mutex s_mx;
            static std::set<std::string> s_logged;
            {
                std::lock_guard<std::mutex> lk(s_mx);
                if (s_logged.size() >= 256 || !s_logged.insert(name).second) return;
            }
            MgLog::info("Magelight[papyrus]: first '{}' (view {}): {} script(s) registered, {} call(s) dispatched", name, view,
                        d.found, d.accepted);
        }

        // Game thread (CallbackThread::GameThread). `user` is the mod's slug from SlugHandle (mods do not
        // unregister from Papyrus).
        void PapyrusEvent(const EventData* ev, void* user)
        {
            const std::string& modId = *static_cast<const std::string*>(user);
            const char* name = nullptr;
            switch (ev->type) {
            case Event::ViewDomReady:   name = "ViewDomReady"; break;
            case Event::ViewLoadFailed: name = "ViewLoadFailed"; break;
            case Event::ViewReloaded:   name = "ViewReloaded"; break;
            case Event::ViewDestroyed:  name = "ViewDestroyed"; break;
            case Event::UIModeEntered:  name = "UIModeEntered"; break;
            case Event::UIModeExited:   name = "UIModeExited"; break;
            case Event::FocusDenied:    name = "FocusDenied"; break;
            case Event::DisplayResized: name = "DisplayResized"; break;
            case Event::RenderDead:     name = "RenderDead"; break;
            case Event::UIModeRefused:  name = "UIModeRefused"; break;
            default: return;   // console spam and reserved events stay native-only
            }
            std::string str = modId;
            if (ev->detail && *ev->detail) { str += '|'; str += ev->detail; }
            DeliverToScripts(std::string("Magelight_") + name, str, static_cast<std::int32_t>(ev->view));
        }

        // Render thread (JS context) -> game thread. `user` is the listener's name from NameHandle.
        void JsToPapyrus(ViewId view, const char* argument, void* user)
        {
            const std::string name = *static_cast<const std::string*>(user);
            const std::string arg = argument ? argument : "";
            Magelight::GameTask::Post([name, arg, view]() {
                DeliverToScripts("Magelight_JS_" + name, arg, static_cast<std::int32_t>(view));
            });
        }

        std::string Str(const Str_t& s) { return s.empty() ? std::string() : std::string(s.c_str()); }

        // Render thread -> game thread -> Magelight_JSResult / Magelight_JSError.
        void EvalToPapyrus(ViewId view, const char* result, const char* exception, void* user)
        {
            std::unique_ptr<std::string> token(static_cast<std::string*>(user));
            const std::string tok = token ? *token : "";
            const std::string r = result ? result : "";
            const std::string e = exception ? exception : "";
            Magelight::GameTask::Post([tok, r, e, view]() {
                if (e.empty()) DeliverToScripts("Magelight_JSResult", tok + "|" + r, static_cast<std::int32_t>(view));
                else DeliverToScripts("Magelight_JSError", tok + "|" + e, static_cast<std::int32_t>(view));
            });
        }

        // One string per slug for the session: PapyrusEvent's `user`, which a mod keeps, and which every
        // CreateView would otherwise allocate anew.
        std::string* SlugHandle(const std::string& modId)
        {
            static std::mutex s_mx;
            static std::map<std::string, std::string> s_handles;   // lowercase slug -> first spelling
            std::lock_guard<std::mutex> lk(s_mx);
            return &s_handles.try_emplace(Lower(modId), modId).first->second;
        }

        // One string per listener name for the session, never freed: a listener re-registered on every load
        // replaces the old `user` without freeing it, so a fresh allocation per call would leak.
        std::string* NameHandle(const std::string& name)
        {
            static std::mutex s_mx;
            static std::map<std::string, std::string> s_handles;   // exact spelling (JS names are case-sensitive)
            std::lock_guard<std::mutex> lk(s_mx);
            return &s_handles.try_emplace(name, name).first->second;
        }

        // Each refusal is logged once per native and target (a slug, a view, a policy word), not per call: a script
        // retrying on every load must not flood the log, and each distinct refusal still gets its line. Capped so a
        // script cycling through targets cannot grow the set forever.
        void RefuseOnce(const std::string& key, const std::string& msg)
        {
            static std::mutex s_mx;
            static std::set<std::string> s_logged;
            {
                std::lock_guard<std::mutex> lk(s_mx);
                if (s_logged.size() >= 256 || !s_logged.insert(Lower(key)).second) return;
            }
            MgLog::warn("Magelight[papyrus]: {} (logged once)", msg);
        }

        void RefusePluginMod(const char* native, const std::string& modId)
        {
            RefuseOnce(std::string(native) + "|mod|" + modId,
                       std::string(native) + "('" + modId + "') refused - that mod is registered by a plugin; "
                       "scripts may act only on mods a script registered or a manifest declares");
        }

        void RefusePluginJar(const char* native, const std::string& what, const std::string& jar)
        {
            RefuseOnce(std::string(native) + "|jar|" + what,
                       std::string(native) + "(" + what + ") refused - its storage jar ('" + jar + "') is one a plugin's "
                       "pages also use; scripts may act only on mods with a jar of their own");
        }

        // Papyrus has no caller identity, so a script may act only on views of script-owned mods in a jar of their
        // own. A view that no longer exists is refused silently.
        bool ScriptMayDrive(std::int32_t view, const char* native)
        {
            if (view <= 0) return false;
            const ViewId id = static_cast<ViewId>(view);
            std::string jar;
            const Api4::ScriptAccess a = Api4::ScriptAccessOfView(id, &jar);
            if (a == Api4::ScriptAccess::Allowed) return true;
            const std::string what = "view " + std::to_string(view);
            if (a == Api4::ScriptAccess::PluginJar) {
                RefusePluginJar(native, what, jar);
            } else if (Magelight::IsViewValid(id)) {
                RefuseOnce(std::string(native) + "|view|" + std::to_string(view),
                           std::string(native) + "(" + what + ") refused - the view belongs to a plugin; "
                           "scripts may act only on views of mods a script registered or a manifest declares");
            }
            return false;
        }

        // The mod for a slug: the script's own mod, an adopted manifest mod (its views become the script's) or a
        // fresh Papyrus registration. A plugin's slug, or a mod in a jar a plugin uses, is refused (0).
        ModId EnsureMod(const std::string& modId, const std::string& displayName, const char* native)
        {
            if (modId.empty()) return 0;
            std::string jar;
            // Checked before registering: adopting a manifest mod in a plugin's jar would take it away from the DLL
            // that is meant to adopt it.
            if (const ModId known = Api4::FindMod(modId.c_str());
                known && Api4::ScriptAccessOfMod(known, &jar) == Api4::ScriptAccess::PluginJar) {
                RefusePluginJar(native, "'" + modId + "'", jar);
                return 0;
            }
            ModId id = 0;
            const Result r = Api4::RegisterModEx(modId.c_str(), displayName.empty() ? modId.c_str() : displayName.c_str(),
                                                 0, CallbackThread::GameThread, &PapyrusEvent, nullptr,
                                                 SlugHandle(modId), nullptr, &id, true);
            if (r == Result::Ok) {
                if (Api4::ScriptAccessOfMod(id, &jar) == Api4::ScriptAccess::Allowed) return id;
                RefusePluginJar(native, "'" + modId + "'", jar);
                return 0;
            }
            if (r == Result::Denied) { RefusePluginMod(native, modId); return 0; }
            MgLog::warn("Magelight[papyrus]: {}('{}') refused ({})", native, modId, static_cast<int>(r));
            return 0;
        }

        // ── natives ─────────────────────────────────────────────────────

        std::int32_t GetVersion(std::monostate)
        {
            return static_cast<std::int32_t>(PackVersion(PLUGIN_VERSION_MAJOR, PLUGIN_VERSION_MINOR, PLUGIN_VERSION_PATCH));
        }

        Str_t GetVersionString(std::monostate) { return Str_t(PLUGIN_VERSION); }

        bool IsReady(std::monostate) { return !Magelight::IsRenderDead(); }
        void LogMemoryUsage(std::monostate) { Magelight::RequestMemoryReport(); }

        bool RegisterMod(std::monostate, Str_t modId, Str_t displayName)
        {
            return EnsureMod(Str(modId), Str(displayName), "RegisterMod") != 0;
        }

        std::int32_t CreateView(std::monostate, Str_t modId, Str_t name, Str_t htmlPath, std::int32_t x, std::int32_t y,
                                std::int32_t w, std::int32_t h, Str_t layer, Str_t anchor, bool clickThrough, bool startVisible)
        {
            const std::string slug = Str(modId);
            const ModId mod = EnsureMod(slug, "", "CreateView");
            if (!mod) return 0;
            std::string path = Str(htmlPath);
            const bool absolute = path.size() > 1 && path[1] == ':';
            if (absolute) {
                // The script tier stays inside the game install: an absolute page outside the game root would pin its
                // whole parent folder as page-readable (PageRootFor). The C++ tier keeps unrestricted absolute paths.
                if (!Magelight::PathIsUnderGameRoot(Magelight::PathText::FromUtf8(path))) {
                    MgLog::warn("Magelight[papyrus]: CreateView('{}') - absolute htmlPath outside the game root refused: {}",
                        slug, path);
                    return 0;
                }
            } else {
                // Not drive-lettered does not mean relative: a root-relative, UNC or /-rooted path has a root
                // component, and path::operator/ REPLACES the base with it; a ".." would escape the mod folder.
                const std::filesystem::path rel = Magelight::PathText::FromUtf8(path);
                if (rel.has_root_name() || rel.has_root_directory()) {
                    MgLog::warn("Magelight[papyrus]: CreateView('{}') - htmlPath is neither drive-lettered nor relative, refused: {}",
                        slug, path);
                    return 0;
                }
                for (const auto& comp : rel) {
                    if (comp == "..") {
                        MgLog::warn("Magelight[papyrus]: CreateView('{}') - relative htmlPath with '..' refused: {}",
                            slug, path);
                        return 0;
                    }
                }
                // Papyrus mods use the manifest layout: Data/Magelight/<modId>/<path>. A page that is not there is
                // refused rather than passed on: the host would resolve it against its own runtime folder.
                const auto modDir = Magelight::GameRootPath() / L"Data" / L"Magelight" / Magelight::PathText::FromUtf8(slug);
                const auto inMod = modDir / rel;
                std::error_code ec;
                if (!std::filesystem::is_regular_file(inMod, ec)) {
                    MgLog::warn("Magelight[papyrus]: CreateView('{}') - no page at Data/Magelight/{}/{}, refused",
                        slug, slug, path);
                    return 0;
                }
                if (!Magelight::PathIsUnderDir(inMod, modDir)) {
                    MgLog::warn("Magelight[papyrus]: CreateView('{}') - htmlPath resolved outside Data/Magelight/{}, refused: {}",
                        slug, slug, path);
                    return 0;
                }
                path = Magelight::PathText::ToUtf8(inMod);
            }
            const std::string vname = Str(name);
            ViewDesc vd{};
            vd.size = sizeof(ViewDesc);
            vd.name = vname.c_str();
            vd.htmlPath = path.c_str();
            vd.anchor = ParseAnchor(Str(anchor));
            vd.x = x; vd.y = y; vd.w = w; vd.h = h;
            vd.fullscreen = (w <= 0 && h <= 0);
            vd.clickThrough = clickThrough;
            vd.startVisible = startVisible;
            vd.layer = ParseLayer(Str(layer));
            ViewId id = 0;
            if (Api4::CreateViewEx(mod, &vd, &id) != Result::Ok) {
                MgLog::warn("Magelight[papyrus]: CreateView('{}'/'{}') - {}", slug, vname, Api4::LastErrorText(mod));
                return 0;
            }
            return static_cast<std::int32_t>(id);
        }

        std::int32_t FindView(std::monostate, Str_t modId, Str_t name)
        {
            const ModId mod = Api4::FindMod(Str(modId).c_str());
            return mod ? static_cast<std::int32_t>(Api4::FindViewByName(mod, Str(name).c_str())) : 0;
        }

        void DestroyView(std::monostate, std::int32_t view)
        {
            if (ScriptMayDrive(view, "DestroyView")) Api4::DestroyView(static_cast<ViewId>(view));
        }

        void ShowView(std::monostate, std::int32_t view, bool show)
        {
            if (ScriptMayDrive(view, "ShowView")) Magelight::ShowView(static_cast<ViewId>(view), show);
        }

        bool IsVisible(std::monostate, std::int32_t view)
        {
            Magelight::ViewInfo info;
            return view > 0 && Magelight::GetViewInfo(static_cast<ViewId>(view), info) && info.visible;
        }

        bool RequestUIMode(std::monostate, std::int32_t view, bool pauseGame)
        {
            GameTask::Scope pumpScope;   // a main-thread native (MagelightGameTask.h)
            if (!ScriptMayDrive(view, "RequestUIMode")) return false;
            return Api4::RequestUIMode(static_cast<ViewId>(view), pauseGame ? kUIModeFlagPause : kUIModeFlagNone) == Result::Ok;
        }

        bool ReleaseUIMode(std::monostate, Str_t modId)
        {
            GameTask::Scope pumpScope;   // a main-thread native (MagelightGameTask.h)
            const std::string slug = Str(modId);
            const ModId mod = Api4::FindMod(slug.c_str());
            if (!mod) return false;
            std::string jar;
            switch (Api4::ScriptAccessOfMod(mod, &jar)) {
            case Api4::ScriptAccess::Allowed:   break;
            case Api4::ScriptAccess::PluginMod: RefusePluginMod("ReleaseUIMode", slug); return false;
            case Api4::ScriptAccess::PluginJar: RefusePluginJar("ReleaseUIMode", "'" + slug + "'", jar); return false;
            default:                            return false;
            }
            return Api4::ReleaseUIMode(mod) == Result::Ok;
        }

        bool IsUIModeActive(std::monostate) { return Magelight::IsUIModeActive(); }

        std::int32_t GetUIModeView(std::monostate)
        {
            return Magelight::IsUIModeActive() ? static_cast<std::int32_t>(Magelight::GetUIModeView()) : 0;
        }

        void ReloadView(std::monostate, std::int32_t view)
        {
            if (ScriptMayDrive(view, "ReloadView")) Api4::ReloadView(static_cast<ViewId>(view));
        }

        void Call(std::monostate, std::int32_t view, Str_t function, Str_t argument)
        {
            if (!function.empty() && ScriptMayDrive(view, "Call"))
                Magelight::InteropCall(static_cast<ViewId>(view), function.c_str(), Str(argument));
        }

        void Eval(std::monostate, std::int32_t view, Str_t script)
        {
            if (!script.empty() && ScriptMayDrive(view, "Eval")) Magelight::InvokeJS(static_cast<ViewId>(view), Str(script));
        }

        void EvalAsync(std::monostate, std::int32_t view, Str_t script, Str_t token)
        {
            GameTask::Scope pumpScope;   // a main-thread native (MagelightGameTask.h)
            if (script.empty() || !ScriptMayDrive(view, "EvalAsync")) return;
            Magelight::EvalJS(static_cast<ViewId>(view), Str(script), &EvalToPapyrus, new std::string(Str(token)));
        }

        void SetCutout(std::monostate, std::int32_t view, std::int32_t x, std::int32_t y, std::int32_t w, std::int32_t h)
        {
            if (ScriptMayDrive(view, "SetCutout")) Api4::SetViewCutout(static_cast<ViewId>(view), x, y, w, h);
        }

        void SetHibernate(std::monostate, std::int32_t view, std::int32_t idleMs)
        {
            if (idleMs >= 0 && ScriptMayDrive(view, "SetHibernate"))
                Api4::SetViewHibernate(static_cast<ViewId>(view), static_cast<std::uint32_t>(idleMs));
        }

        bool SetFreezeWorld(std::monostate, std::int32_t view, bool freeze)
        {
            if (!ScriptMayDrive(view, "SetFreezeWorld")) return false;
            return Api4::SetViewFreezeWorld(static_cast<ViewId>(view), freeze) == Result::Ok;
        }

        // One state of the view's own cursor ("arrow", "pointer", "text"); imagePath relative to the view's folder
        // (no absolute path from a script), "" clears the state, "none" (arrow) = the page draws its own.
        bool SetCursor(std::monostate, std::int32_t view, Str_t state, Str_t imagePath, float hotX, float hotY,
                       std::int32_t height, bool press)
        {
            if (!ScriptMayDrive(view, "SetCursor")) return false;
            const std::string st = Lower(Str(state));
            int idx = -1;
            if (st == "arrow" || st == "default") idx = 0;
            else if (st == "pointer" || st == "hand") idx = 1;
            else if (st == "text") idx = 2;
            const std::string path = Str(imagePath);
            if (idx < 0) {
                RefuseOnce("SetCursor|state|" + st, "SetCursor(view " + std::to_string(view) + ", '" + Str(state) +
                           "') refused - the state is \"arrow\", \"pointer\" or \"text\"");
                return false;
            }
            if (!path.empty() && path.size() > 1 && path[1] == ':') {
                RefuseOnce("SetCursor|abs|" + std::to_string(view), "SetCursor(view " + std::to_string(view) +
                           ") refused - a script's image path is relative to the mod folder");
                return false;
            }
            MAGELIGHT_API::CursorDesc d{};
            d.size = sizeof(d);
            d.state = static_cast<std::uint32_t>(idx);
            d.imagePath = path.c_str();
            d.hotspotX = hotX;
            d.hotspotY = hotY;
            d.height = static_cast<float>(height);
            d.pressShrink = press;
            return Api4::SetViewCursor(static_cast<ViewId>(view), &d) == Result::Ok;
        }

        void ClearCursor(std::monostate, std::int32_t view)
        {
            if (ScriptMayDrive(view, "ClearCursor")) Api4::SetViewCursor(static_cast<ViewId>(view), nullptr);
        }

        // 1.11.0: the player picked a script's row in the mod list (SetLauncherEntry with openEvent). Game thread;
        // `user` is the mod's slug from SlugHandle. Fallout 4 has no mod events: F4SE's external event
        // Magelight_LauncherOpen, (strArg = the modId, view).
        void LauncherOpenToPapyrus(ViewId view, void* user)
        {
            DeliverToScripts("Magelight_LauncherOpen", *static_cast<const std::string*>(user),
                             static_cast<std::int32_t>(view));
        }

        // A row for the view in the host's mod list (papyrus/Magelight.psc). iconPath is relative to the mod folder.
        bool SetLauncherEntry(std::monostate, std::int32_t view, Str_t title, Str_t iconPath, bool pauseGame,
                              bool openEvent)
        {
            if (!ScriptMayDrive(view, "SetLauncherEntry")) return false;
            const ViewId id = static_cast<ViewId>(view);
            const std::string what = "SetLauncherEntry(view " + std::to_string(view) + ")";
            const std::string icon = Str(iconPath);
            std::string iconAbs;
            if (!icon.empty()) {
                std::filesystem::path file;
                std::string why;
                if (!Magelight::ResolveViewFile(id, icon, false, file, &why)) {
                    RefuseOnce("SetLauncherEntry|icon|" + std::to_string(view), what + " refused - icon: " + why);
                    return false;
                }
                // A missing icon leaves the row with a drawn letter tile, as a manifest's does.
                std::error_code ec;
                if (!std::filesystem::is_regular_file(file, ec))
                    RefuseOnce("SetLauncherEntry|noicon|" + std::to_string(view), what + ": no icon at '" + icon +
                               "' in the mod folder - the row shows a letter tile");
                iconAbs = Magelight::PathText::ToUtf8(file);
            }
            const std::string slug = Api4::ModIdOfView(id);
            if (slug.empty()) return false;
            MAGELIGHT_API::LauncherEntryDesc d{};
            d.size = sizeof(d);
            d.flags = pauseGame ? MAGELIGHT_API::kLauncherFlagPause : 0;
            const std::string text = Str(title);
            d.title = text.c_str();
            d.iconPath = iconAbs.empty() ? nullptr : iconAbs.c_str();
            if (openEvent) {
                d.open = &LauncherOpenToPapyrus;
                d.user = SlugHandle(slug);
            }
            if (Api4::SetViewLauncherEntry(id, &d) == Result::Ok) return true;
            RefuseOnce("SetLauncherEntry|view|" + std::to_string(view),
                       what + " refused - " + Api4::LastErrorText(Api4::FindMod(slug.c_str())));
            return false;
        }

        void ClearLauncherEntry(std::monostate, std::int32_t view)
        {
            if (ScriptMayDrive(view, "ClearLauncherEntry")) Api4::SetViewLauncherEntry(static_cast<ViewId>(view), nullptr);
        }

        // A UI sound through the game's audio (MagelightSoundFO4.cpp names the sounds).
        void PlaySound(std::monostate, std::int32_t view, Str_t name)
        {
            GameTask::Scope pumpScope;   // a main-thread native (MagelightGameTask.h)
            if (!name.empty() && ScriptMayDrive(view, "PlaySound"))
                Api4::PlayUISound(static_cast<ViewId>(view), name.c_str());
        }

        bool BindHotkey(std::monostate, std::int32_t view, std::int32_t dxScancode, std::int32_t action)
        {
            if (dxScancode < 0 || action < 0 || !ScriptMayDrive(view, "BindHotkey")) return false;
            return Api4::BindHotkey(static_cast<ViewId>(view), static_cast<std::uint32_t>(dxScancode),
                                    static_cast<std::uint32_t>(action)) == Result::Ok;
        }

        bool RegisterListener(std::monostate, std::int32_t view, Str_t name)
        {
            if (name.empty() || !ScriptMayDrive(view, "RegisterListener")) return false;
            const ViewId id = static_cast<ViewId>(view);
            if (!Magelight::IsViewValid(id)) return false;
            return Magelight::RegisterJSListenerEx(id, name.c_str(), &JsToPapyrus, NameHandle(name.c_str()));
        }

        Str_t GetLastError(std::monostate, Str_t modId)
        {
            const ModId mod = Api4::FindMod(Str(modId).c_str());
            return Str_t(mod ? Api4::LastErrorText(mod) : std::string());
        }

        // "file" or "loopback" for a script-owned mod (registered here if it is not yet); internet reach ("any") is
        // a plugin's call.
        bool SetNetworkPolicy(std::monostate, Str_t modId, Str_t policy)
        {
            const std::string slug = Str(modId);
            const std::string p = Lower(Str(policy));
            NetworkPolicy np = NetworkPolicy::FileOnly;
            if (p == "loopback") {
                np = NetworkPolicy::LoopbackOnly;
            } else if (p != "file") {
                RefuseOnce("SetNetworkPolicy|policy|" + slug + "|" + p, "SetNetworkPolicy('" + slug + "', '" + Str(policy) +
                           "') refused - a script may choose \"file\" or \"loopback\"; internet reach needs the mod's DLL");
                return false;
            }
            const ModId mod = EnsureMod(slug, "", "SetNetworkPolicy");
            return mod && Api4::SetNetworkPolicy(mod, np) == Result::Ok;
        }

        // F4SE calls this on a thread of its own once the VM exists (0.7). BindNativeMethod logs a failed bind
        // itself, as a warning through F4SE's log, which is Magelight.log.
        bool F4SEAPI RegisterFuncs(RE::BSScript::IVirtualMachine* vm)
        {
            if (!vm) return false;
            if (Game::CheckPapyrusVm(vm)) s_vm = vm;
            int registered = 0;
            const auto reg = [&](std::string_view name, auto fn) {
                vm->BindNativeMethod(kScript, name, fn);
                ++registered;
            };
            reg("GetVersion", GetVersion);
            reg("GetVersionString", GetVersionString);
            reg("IsReady", IsReady);
            reg("RegisterMod", RegisterMod);
            reg("CreateView", CreateView);
            reg("FindView", FindView);
            reg("DestroyView", DestroyView);
            reg("ShowView", ShowView);
            reg("IsVisible", IsVisible);
            reg("RequestUIMode", RequestUIMode);
            reg("ReleaseUIMode", ReleaseUIMode);
            reg("IsUIModeActive", IsUIModeActive);
            reg("GetUIModeView", GetUIModeView);
            reg("ReloadView", ReloadView);
            reg("Call", Call);
            reg("Eval", Eval);
            reg("EvalAsync", EvalAsync);
            reg("BindHotkey", BindHotkey);
            reg("SetCutout", SetCutout);
            reg("SetHibernate", SetHibernate);
            reg("SetFreezeWorld", SetFreezeWorld);
            reg("SetCursor", SetCursor);
            reg("ClearCursor", ClearCursor);
            reg("RegisterListener", RegisterListener);
            reg("GetLastError", GetLastError);
            reg("PlaySound", PlaySound);
            reg("SetNetworkPolicy", SetNetworkPolicy);
            reg("LogMemoryUsage", LogMemoryUsage);
            reg("SetLauncherEntry", SetLauncherEntry);
            reg("ClearLauncherEntry", ClearLauncherEntry);
            MgLog::info("Magelight[papyrus]: {} natives bound on script '{}' (thread {})", registered, kScript,
                        static_cast<unsigned long>(::GetCurrentThreadId()));
            return true;
        }

    }  // namespace

    void Register()
    {
        const auto* papyrus = F4SE::GetPapyrusInterface();
        if (papyrus && papyrus->Register(RegisterFuncs)) return;
        MgLog::warn("Magelight[papyrus]: no Papyrus interface - script natives unavailable");
    }

}  // namespace Magelight::Papyrus
