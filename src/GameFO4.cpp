// The game seam over CommonLibF4 (src/Game.h, docs/FO4_SEAM.md): Fallout 4 AE 1.11.x (PortingPlan.md D1).
//
// Real so far: the task queue and the runtime facts (Phase 1); the renderer's swapchain and device, the menu stack and
// the menu open/close events (Phase 2). Everything else answers "not available" and says once in the log which phase brings it.
//
// Rules for what comes (PortingPlan.md section 2.2): every engine address the host uses is listed in kIds below with
// its AE id, its NG id where known and where it came from (the address library, our disassembly, an MIT source:
// never a GPL fork), resolved through REL::IDDB::try_id2offset and checked at load, never through a CommonLibF4
// inline function whose id is NG- or OG-only. A missing id or a failed check turns that feature off with a log line.
// Never include RE/Fallout.h (see cmake/PCH.h).

#include "Game.h"

#include <atomic>
#include <climits>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <utility>

#include <d3d11.h>
#include <dxgi.h>

namespace Magelight::Game
{
    namespace
    {
        // Each area that is not here yet logs once, the first time the host asks for it.
        enum class Later : std::uint8_t { kRenderer, kFeedback, kMenus, kEngineEnd, kControls, kCursor, kInput, kCount };

        void NotYet(Later area) noexcept
        {
            static std::atomic<bool> s_said[static_cast<int>(Later::kCount)]{};
            if (s_said[static_cast<int>(area)].exchange(true)) return;
            static constexpr const char* kWhat[] = {
                "the engine's framebuffer target (the UI-pass composite): Phase 8",
                "HUD messages: Phase 7",
                "Magelight's own engine menus: Phase 3",
                "the engine's end-of-frame hook: Phase 8",
                "the game controls and the text-entry count: Phase 3 / 4",
                "the game's cursor: Phase 3",
                "input (the sinks, the keyboard mute, the pad): Phase 4 / 5",
            };
            try {
                MgLog::info("Magelight: Fallout 4 seam: {} - not yet", kWhat[static_cast<int>(area)]);
            } catch (...) {}
        }

        // ── Engine addresses (AE 1.11.240; docs/FO4_RESEARCH.md names each source) ──
        // Singletons are data, so there is no prologue to check: the id must resolve, and every read through it is
        // SEH-guarded (a wrong layout reads as "not there", never as a fault in the host).
        constexpr std::uint64_t kRendererDataId = 2704429;   // BSGraphics::RendererData*, 0.1 / 0.2 / 0.6
        constexpr std::uint64_t kUiId = 4796314;             // UI*, 0.2 / 0.4

        constexpr std::size_t kRdDevice = 0x48;              // RendererData::device (ID3D11Device*), 0.1
        constexpr std::size_t kRdWindow0SwapChain = 0x58 + 0x18;   // renderWindow[0].swapChain, 0.2
        constexpr std::size_t kUiMenuStack = 0x190;          // UI::menuStack, BSTArray<Ptr<IMenu>>: data +0, size +0x10, 0.2
        constexpr std::uint32_t kMaxMenus = 32;              // more than this is a wrong read, not a menu stack

        // The menu open/close events (Phase 2, pulled forward from Phase 3: s_mainMenuOpen needs them). UI's
        // BSTEventSource<MenuOpenCloseEvent> base is at +0x18 (alandtse's layout, MIT; the menu stack at +0x190 of the
        // same layout is checked on AE): BSSpinLock +0 (owning thread, count), BSTArray sinks +0x08, pending registers
        // +0x20, pending unregisters +0x38 (each data +0, capacity +8, size +0x10), notifying (int8) +0x50.
        // MenuOpenCloseEvent: BSFixedString menuName +0, bool opening +8. A BSStringPool entry: flags (uint16) +8,
        // kShallow 1 << 14 (then +0x10 is the entry it points to), kWide 1 << 15; its characters follow it at +0x18.
        constexpr std::size_t kUiMenuOpenCloseSource = 0x18;
        constexpr std::size_t kEsSinks = 0x08, kEsPendingRegisters = 0x20, kEsNotifying = 0x50;
        constexpr std::uint32_t kMaxSinks = 1024;            // more than this is a wrong read, not a sink list
        // The game heap, for growing the sink array (the engine frees and grows it with the same heap): MemoryManager's
        // getter (AE 4471522, 0.7 patch 0003), Allocate(mgr, size, alignment, alignmentRequired) 2267872 and
        // Deallocate(mgr, mem, alignmentRequired) 2267874 (NG ids the AE bin keeps; 0.7). Prologues: id_check.py.
        constexpr std::uint64_t kMemoryManagerGetId = 4471522;
        constexpr std::uint64_t kMemAllocateId = 2267872;
        constexpr std::uint64_t kMemDeallocateId = 2267874;

        // The address of an id's slot, or 0 (logged once per id).
        std::uintptr_t Resolve(const char* what, std::uint64_t id) noexcept
        {
            try {
                if (const auto off = REL::IDDB::get().try_id2offset(id)) return REL::Module::get().base() + *off;
                MgLog::error("Magelight: Fallout 4 seam: {} (id {}) is not in the address library - off", what, id);
            } catch (...) {}
            return 0;
        }

        std::uintptr_t RendererDataSlot() noexcept
        {
            static const std::uintptr_t s_slot = Resolve("RendererData", kRendererDataId);
            return s_slot;
        }

        std::uintptr_t UiSlot() noexcept
        {
            static const std::uintptr_t s_slot = Resolve("UI", kUiId);
            return s_slot;
        }

        bool ReadPtr(std::uintptr_t address, std::uintptr_t& out) noexcept
        {
            if (!address) return false;
            __try {
                out = *reinterpret_cast<const std::uintptr_t*>(address);
                return true;
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return false;
            }
        }

        bool ReadU32(std::uintptr_t address, std::uint32_t& out) noexcept
        {
            if (!address) return false;
            __try {
                out = *reinterpret_cast<const std::uint32_t*>(address);
                return true;
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return false;
            }
        }

        // The singleton's object, or 0 while the engine has not made it.
        std::uintptr_t Singleton(std::uintptr_t slot) noexcept
        {
            std::uintptr_t obj = 0;
            return ReadPtr(slot, obj) ? obj : 0;
        }

        // An interface pointer the engine holds, checked: it must answer QueryInterface for iid. The reference that
        // takes is given back at once; the engine's own keeps the object alive.
        void* CheckedInterface(std::uintptr_t candidate, const IID& iid) noexcept
        {
            if (!candidate) return nullptr;
            __try {
                void* out = nullptr;
                auto* unk = reinterpret_cast<IUnknown*>(candidate);
                if (FAILED(unk->QueryInterface(iid, &out)) || !out) return nullptr;
                static_cast<IUnknown*>(out)->Release();
                return unk;   // the engine's pointer: a wrapper (ENB) may answer QueryInterface with another object
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return nullptr;
            }
        }

        // An object's class name from its RTTI (".?AVMainMenu@@" -> "MainMenu"), for any module: x64 RTTI offsets are
        // image-relative, and the complete-object locator gives its own offset (pSelf, +0x14) to find the image base.
        bool RttiName(std::uintptr_t object, char* out, std::size_t size) noexcept
        {
            out[0] = '\0';
            __try {
                const auto vtable = *reinterpret_cast<const std::uintptr_t* const*>(object);
                const auto col = vtable[-1];
                if (*reinterpret_cast<const std::uint32_t*>(col) != 1) return false;   // x64 COL signature
                const auto base = col - *reinterpret_cast<const std::uint32_t*>(col + 0x14);
                const char* name = reinterpret_cast<const char*>(base + *reinterpret_cast<const std::uint32_t*>(col + 0x0C) + 0x10);
                if (name[0] == '.' && name[1] == '?' && name[2] == 'A' && (name[3] == 'V' || name[3] == 'U')) name += 4;
                std::size_t i = 0;
                for (; i + 1 < size && name[i] && !(name[i] == '@' && name[i + 1] == '@'); ++i) out[i] = name[i];
                out[i] = '\0';
                return i > 0;
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                out[0] = '\0';
                return false;
            }
        }

        // The menu stack, bottom to top, by class name. The UI's job threads change it (0.4) and no lock of the
        // engine's guards it, so this is a snapshot that can be a frame stale; a torn read is skipped, never a fault.
        struct MenuNames
        {
            char name[kMaxMenus][64];
            std::uint32_t count = 0;
        };

        bool ReadMenuStack(MenuNames& out) noexcept
        {
            out.count = 0;
            const std::uintptr_t ui = Singleton(UiSlot());
            std::uintptr_t data = 0;
            std::uint32_t size = 0;
            if (!ui || !ReadPtr(ui + kUiMenuStack, data) || !ReadU32(ui + kUiMenuStack + 0x10, size)) return false;
            if (size > kMaxMenus || (size && !data)) return false;
            for (std::uint32_t i = 0; i < size; ++i) {
                std::uintptr_t menu = 0;
                if (ReadPtr(data + i * sizeof(void*), menu) && menu && RttiName(menu, out.name[out.count], 64)) ++out.count;
            }
            return true;
        }

        // ── The menu open/close events ──

        // The code at an id, checked against its first bytes; 0 (logged) when either fails.
        std::uintptr_t ResolveCode(const char* what, std::uint64_t id, std::initializer_list<std::uint8_t> prologue) noexcept
        {
            const std::uintptr_t at = Resolve(what, id);
            if (!at) return 0;
            std::size_t i = 0;
            for (const std::uint8_t b : prologue) {
                if (reinterpret_cast<const std::uint8_t*>(at)[i] != b) {
                    try {
                        MgLog::error("Magelight: Fallout 4 seam: {} (id {}) does not start as expected (byte {}) - off", what, id, i);
                    } catch (...) {}
                    return 0;
                }
                ++i;
            }
            return at;
        }

        using MemGet_t = void* (*)();
        using MemAllocate_t = void* (*)(void* mgr, std::size_t size, std::uint32_t alignment, bool alignmentRequired);
        using MemDeallocate_t = void (*)(void* mgr, void* mem, bool alignmentRequired);

        struct GameHeap
        {
            MemGet_t get = nullptr;
            MemAllocate_t allocate = nullptr;
            MemDeallocate_t deallocate = nullptr;
        };

        const GameHeap& Heap() noexcept
        {
            static const GameHeap s_heap = [] {
                GameHeap h;
                h.get = reinterpret_cast<MemGet_t>(ResolveCode("MemoryManager::GetSingleton", kMemoryManagerGetId,
                    { 0x40, 0x53, 0x48, 0x83, 0xEC, 0x20 }));
                h.allocate = reinterpret_cast<MemAllocate_t>(ResolveCode("MemoryManager::Allocate", kMemAllocateId,
                    { 0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x6C, 0x24, 0x18 }));
                h.deallocate = reinterpret_cast<MemDeallocate_t>(ResolveCode("MemoryManager::Deallocate", kMemDeallocateId,
                    { 0x48, 0x85, 0xD2, 0x0F, 0x84 }));
                if (!h.get || !h.allocate || !h.deallocate) h = {};
                return h;
            }();
            return s_heap;
        }

        // The engine's BSSpinLock, taken as its own inline code does (the count from 0 to 1, then the owner; the owner
        // may take it again). Never held across anything but the reads and writes of one sink list.
        struct SpinLockRaw
        {
            volatile std::uint32_t owner;
            volatile std::uint32_t count;
        };

        void LockEngineSpin(SpinLockRaw* lock) noexcept
        {
            const DWORD me = GetCurrentThreadId();
            if (lock->owner == me) {
                InterlockedIncrement(reinterpret_cast<volatile LONG*>(&lock->count));
                return;
            }
            for (std::uint32_t spins = 0;; ++spins) {
                if (InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(&lock->count), 1, 0) == 0) {
                    lock->owner = me;
                    return;
                }
                if (spins < 10000) YieldProcessor(); else Sleep(spins < 20000 ? 0 : 1);
            }
        }

        void UnlockEngineSpin(SpinLockRaw* lock) noexcept
        {
            if (lock->count == 1) {
                lock->owner = 0;
                InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(&lock->count), 0, 1);
            } else {
                InterlockedDecrement(reinterpret_cast<volatile LONG*>(&lock->count));
            }
        }

        struct SinkArrayRaw
        {
            void** data;
            std::uint32_t capacity;
            std::uint32_t pad0C;
            std::uint32_t size;
            std::uint32_t pad14;
        };

        bool SaneSinkArray(const SinkArrayRaw& a) noexcept
        {
            return a.size <= a.capacity && a.capacity <= kMaxSinks && (a.capacity == 0 || a.data);
        }

        // Appends p to a sink array, growing it on the game heap as BSTArray does (capacity doubled, at least 4).
        bool AppendSink(SinkArrayRaw* a, void* p) noexcept
        {
            for (std::uint32_t i = 0; i < a->size; ++i)
                if (a->data[i] == p) return true;
            if (a->size == a->capacity) {
                const GameHeap& heap = Heap();
                void* mgr = heap.get ? heap.get() : nullptr;
                if (!mgr) return false;
                const std::uint32_t cap = a->capacity ? a->capacity * 2 : 4;
                auto** grown = static_cast<void**>(heap.allocate(mgr, cap * sizeof(void*), 0, false));
                if (!grown) return false;
                if (a->size) std::memcpy(grown, a->data, a->size * sizeof(void*));
                void** old = a->data;
                a->data = grown;
                a->capacity = cap;
                if (old) heap.deallocate(mgr, old, false);
            }
            a->data[a->size++] = p;
            return true;
        }

        // A string pool entry's characters, copied (empty for a wide or unreadable one).
        void ReadFixedString(std::uintptr_t entry, char* out, std::size_t size) noexcept
        {
            out[0] = '\0';
            __try {
                for (int hops = 0; entry && hops < 8; ++hops) {
                    const auto flags = *reinterpret_cast<const std::uint16_t*>(entry + 0x08);
                    if (!(flags & (1u << 14))) break;
                    entry = *reinterpret_cast<const std::uintptr_t*>(entry + 0x10);
                }
                if (!entry || (*reinterpret_cast<const std::uint16_t*>(entry + 0x08) & (1u << 15))) return;
                const char* s = reinterpret_cast<const char*>(entry + 0x18);
                std::size_t i = 0;
                for (; i + 1 < size && s[i]; ++i) out[i] = s[i];
                out[i] = '\0';
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                out[0] = '\0';
            }
        }

        // Our sink: the engine calls slot 1, ProcessEvent(const MenuOpenCloseEvent&, BSTEventSource*), and expects
        // BSEventNotifyControl (0 = continue). Slot 0 is the destructor, as in BSTEventSink. Never freed: the engine
        // keeps the pointer to the end of the process.
        struct MenuEventSink
        {
            virtual ~MenuEventSink() = default;
            virtual std::uint32_t ProcessEvent(const void* event, void* source);
        };

        bool ReadMenuEvent(const void* event, char* name, std::size_t size, bool& opening) noexcept
        {
            name[0] = '\0';
            __try {
                const auto base = reinterpret_cast<std::uintptr_t>(event);
                const auto entry = *reinterpret_cast<const std::uintptr_t*>(base);
                opening = *reinterpret_cast<const bool*>(base + 0x08);
                ReadFixedString(entry, name, size);
                return name[0] != '\0';
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return false;
            }
        }

        std::uint32_t MenuEventSink::ProcessEvent(const void* event, void*)
        {
            char name[64];
            bool opening = false;
            if (event && ReadMenuEvent(event, name, sizeof(name), opening)) {
                try {
                    GameHost::OnMenuOpenClose(name, opening);
                } catch (...) {}
            }
            return 0;
        }

        // Registers the sink under the source's lock: into the sink list, or the pending list while the source is
        // notifying (it moves those into the list at its next event), as BSTEventSource::RegisterSink does.
        enum class SinkResult : std::uint8_t { kAdded, kNoUi, kBadLayout, kNoHeap, kFault };

        SinkResult AddMenuSink(std::uintptr_t source, void* sink, std::uint32_t& sinksBefore) noexcept
        {
            bool locked = false;
            auto* lock = reinterpret_cast<SpinLockRaw*>(source);
            __try {
                auto* sinks = reinterpret_cast<SinkArrayRaw*>(source + kEsSinks);
                auto* pending = reinterpret_cast<SinkArrayRaw*>(source + kEsPendingRegisters);
                const auto notifying = *reinterpret_cast<const std::int8_t*>(source + kEsNotifying);
                if (lock->count > 64 || !SaneSinkArray(*sinks) || !SaneSinkArray(*pending) || notifying < 0 || notifying > 16)
                    return SinkResult::kBadLayout;
                LockEngineSpin(lock);
                locked = true;
                sinksBefore = sinks->size;
                const bool ok = AppendSink(*reinterpret_cast<volatile std::int8_t*>(source + kEsNotifying) ? pending : sinks, sink);
                locked = false;
                UnlockEngineSpin(lock);
                return ok ? SinkResult::kAdded : SinkResult::kNoHeap;
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                if (locked) UnlockEngineSpin(lock);   // never leave the engine's lock held
                return SinkResult::kFault;
            }
        }

        // The classes of the sinks already registered, for the log: the engine's menus and other mods' sinks, which
        // shows the layout read is the sink list. Each entry is a BSTEventSink subobject, so its RTTI names the class.
        bool ReadSinkArray(std::uintptr_t at, SinkArrayRaw& out) noexcept
        {
            __try {
                out = *reinterpret_cast<const SinkArrayRaw*>(at);
                return true;
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return false;
            }
        }

        void LogMenuSinkClasses(std::uintptr_t source) noexcept
        {
            SinkArrayRaw a{};
            if (!ReadSinkArray(source + kEsSinks, a) || !SaneSinkArray(a)) return;
            char line[512];
            std::size_t used = 0;
            line[0] = '\0';
            const std::uint32_t shown = a.size < 8 ? a.size : 8;
            for (std::uint32_t i = 0; i < shown; ++i) {
                std::uintptr_t sink = 0;
                char name[64];
                if (!ReadPtr(reinterpret_cast<std::uintptr_t>(a.data + i), sink) || !sink || !RttiName(sink, name, sizeof(name)))
                    { name[0] = '?'; name[1] = 0; }
                const int n = std::snprintf(line + used, sizeof(line) - used, "%s%s", i ? ", " : "", name);
                if (n < 0 || used + n >= sizeof(line)) break;
                used += n;
            }
            try {
                MgLog::info("Magelight: menu events - {} sink(s) were registered ({}{})", a.size, line, a.size > shown ? ", ..." : "");
            } catch (...) {}
        }
    }

    // ── Tasks ───────────────────────────────────────────────────────────────

    bool HasTaskQueue() noexcept { return F4SE::GetTaskInterface() != nullptr; }

    bool AddTask(std::function<void()> fn)
    {
        const auto* ti = F4SE::GetTaskInterface();
        if (!ti) return false;
        ti->AddTask(std::move(fn));
        return true;
    }

    // ── Runtime facts ───────────────────────────────────────────────────────

    bool IsVR() noexcept { return false; }   // Fallout 4 VR is Phase 11 (D3)

    const wchar_t* ExtenderFolder() noexcept { return L"F4SE"; }

    // ── Renderer (Phase 2) ──────────────────────────────────────────────────

    IDXGISwapChain* SwapChain() noexcept
    {
        std::uintptr_t sc = 0;
        const std::uintptr_t rd = Singleton(RendererDataSlot());
        if (!rd || !ReadPtr(rd + kRdWindow0SwapChain, sc)) return nullptr;
        return static_cast<IDXGISwapChain*>(CheckedInterface(sc, __uuidof(IDXGISwapChain)));
    }

    ID3D11Device* RendererDevice() noexcept
    {
        std::uintptr_t dev = 0;
        const std::uintptr_t rd = Singleton(RendererDataSlot());
        if (!rd || !ReadPtr(rd + kRdDevice, dev)) return nullptr;
        return static_cast<ID3D11Device*>(CheckedInterface(dev, __uuidof(ID3D11Device)));
    }

    // The engine's framebuffer target is for the UI-pass and engine composites (Phase 8); drawing at Present needs none.
    ID3D11RenderTargetView* FramebufferRtv() noexcept { return nullptr; }

    std::uint32_t AdapterIndex() noexcept { return UINT32_MAX; }

    // ── Feedback (Phase 7: ShowHUDMessage AE 2222440, docs/FO4_RESEARCH.md 0.8) ─────────────────────────────

    void ShowHUDMessage(const char*) { NotYet(Later::kFeedback); }

    // ── Game state and the menu stack (Phase 3: UI 4796314, its menu stack at +0x190, pause count +0x1E0;
    //    ControlMap 4799307, text-entry count +0x140) ────────────────────────────────────────────────────

    const char* MenuName(Menu menu) noexcept
    {
        switch (menu) {
        case Menu::kHUD:     return "HUDMenu";
        case Menu::kMain:    return "MainMenu";
        case Menu::kLoading: return "LoadingMenu";
        case Menu::kConsole: return "Console";
        case Menu::kCursor:  return "CursorMenu";
        }
        return "";
    }

    bool IsMenuOpen(Menu menu) { return IsMenuOpen(MenuName(menu)); }

    // Fallout 4's menus are named by their class here: for the engine's own the class name is the menu name
    // (MainMenu, LoadingMenu, HUDMenu, Console, CursorMenu: 0.2's stacks).
    bool IsMenuOpen(std::string_view name)
    {
        MenuNames stack;
        if (!ReadMenuStack(stack)) return false;
        for (std::uint32_t i = 0; i < stack.count; ++i)
            if (name == stack.name[i]) return true;
        return false;
    }

    bool GameIsPaused() { return false; }
    std::uint32_t PauseCount() { return 0; }
    std::uint32_t TextEntryCount() { return 0; }
    bool PlayerInLoadedCell() { return false; }
    bool ReadPlayerSummary(PlayerSummary&) { return false; }
    bool FindMenu(std::string_view, MenuInfo&) { return false; }
    std::vector<StackedMenu> MenuStack()
    {
        MenuNames stack;
        std::vector<StackedMenu> out;
        if (!ReadMenuStack(stack)) return out;
        out.reserve(stack.count);
        for (std::uint32_t i = 0; i < stack.count; ++i) out.push_back({ stack.name[i], 0 });   // depth: Phase 3
        return out;
    }
    void NoteMenuOnce(std::string_view) {}

    // The menu open/close events: our sink on UI's event source (see kUiMenuOpenCloseSource). Called at kInputLoaded
    // and kGameDataReady (RegisterInputSink); it registers once, as soon as the UI exists. The menus already open
    // then (the Main Menu, at kGameDataReady) are reported as opening from the stack, after the sink is in, so an
    // event for one of them that comes meanwhile only repeats what the host is told.
    void InstallMenuEvents()
    {
        static std::atomic<bool> s_done{ false };
        if (s_done.load()) return;
        const std::uintptr_t ui = Singleton(UiSlot());
        if (!ui) {
            MgLog::info("Magelight: menu events - no UI yet; registering at the next chance");
            return;
        }
        s_done.store(true);
        const std::uintptr_t source = ui + kUiMenuOpenCloseSource;
        LogMenuSinkClasses(source);
        static MenuEventSink* const s_sink = new MenuEventSink();   // never freed (see MenuEventSink)
        std::uint32_t before = 0;
        switch (AddMenuSink(source, s_sink, before)) {
        case SinkResult::kAdded:
            MgLog::info("Magelight: menu events - sink registered on UI +0x{:X} after {} other(s)", kUiMenuOpenCloseSource, before);
            break;
        case SinkResult::kBadLayout:
            MgLog::error("Magelight: menu events - UI +0x{:X} does not read as an event source; menu events off", kUiMenuOpenCloseSource);
            return;
        case SinkResult::kNoHeap:
            MgLog::error("Magelight: menu events - the game heap could not grow the sink list; menu events off");
            return;
        default:
            MgLog::error("Magelight: menu events - fault registering the sink; menu events off");
            return;
        }
        MenuNames stack;
        if (!ReadMenuStack(stack)) return;
        for (std::uint32_t i = 0; i < stack.count; ++i) {
            MgLog::info("Magelight: menu events - '{}' was already open", stack.name[i]);
            GameHost::OnMenuOpenClose(stack.name[i], true);
        }
    }

    // ── Magelight's own engine menus (Phase 3: the game's IMenu with copied vtables, an AS3 movie; 0.4) ──────

    bool RegisterMenu(OwnMenu)
    {
        NotYet(Later::kMenus);
        return false;
    }

    bool QueueMenu(std::string_view, bool)
    {
        NotYet(Later::kMenus);
        return false;
    }

    bool FocusMenuPauses() { return false; }
    bool FocusMenuFrozen() { return false; }
    bool SetFocusMenuFrozen(bool) { return false; }
    bool SetFocusMenuPause(bool) { return false; }

    // ── The engine's end of frame (Phase 8) ──────────────────────────────────

    bool InstallEngineEndHook()
    {
        NotYet(Later::kEngineEnd);
        return false;
    }

    // ── Controls and text entry (Phase 3: one input-enable layer, 0.5; the text-entry count, 0.8) ────────────

    void SuspendControls(bool, bool) { NotYet(Later::kControls); }
    bool ControlsWorkPending() { return false; }
    void WatchControls() {}
    void ForgetControlCopies() {}
    void SetTextEntry(bool) { NotYet(Later::kControls); }
    std::string InputContextStackText() { return "none"; }

    // ── The game's cursor (Phase 3: CursorMenu 245579 slots 3 and 4, menuCanBeVisible; 0.4) ─────────────────

    bool InstallCursorHide()
    {
        NotYet(Later::kCursor);
        return false;
    }
    bool InstallCursorDrawSkip() { return false; }
    bool InstallCursorPin() { return false; }
    bool CursorHiddenInAdvance() { return false; }
    void MarkCursorMovieStale() {}
    void HideVanillaCursor(bool) {}
    const void* HiddenCursorMovie() { return nullptr; }

    std::string DescribeCursorSprite(bool* shows, const void** movie)
    {
        if (shows) *shows = false;
        if (movie) *movie = nullptr;
        return "not read (Phase 3)";
    }

    // ── Input (Phase 4 / 5: the device manager's sinks, BSPCKeyboardDevice::Poll 553595 slot 1; 0.3, 0.3b) ────

    bool CursorPosition(float&, float&) { return false; }
    void SetCursorPosition(float, float) {}
    int CursorShowCount() { return INT_MIN; }
    bool MouseIsBackground() { return false; }
    PadState ReadGamepad() { return {}; }

    bool InstallInput()
    {
        NotYet(Later::kInput);
        return false;
    }

    bool InstallKeyboardMute() { return false; }
}
