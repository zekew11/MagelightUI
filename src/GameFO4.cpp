// The game seam over CommonLibF4 (src/Game.h, docs/FO4_SEAM.md): Fallout 4 Anniversary 1.11.240, Next-Gen 1.10.984
// and Old-Gen 1.10.163, flat (PortingPlan.md D1; VR is D3). Every area of the seam is real but the cursor pin; the stubs left are the
// per-game no-ops.
//
// Rules: every engine address the host uses is a RuntimeId below, with its AE, NG and OG ids (a vtable has one id on
// all three) and where it came from (the address library, our disassembly, the ng-ids / og-ids spikes, an MIT
// source: never a GPL fork), resolved through REL::IDDB::try_id2offset for the running runtime. A code address's
// first bytes are checked at its first use (OG's own prologue where it differs), never through a CommonLibF4 inline
// function whose id is one runtime's only. A missing id or a failed check turns that feature off with a log line.
// Never include RE/Fallout.h (see cmake/PCH.h).

#include "EventPoolCore.h"
#include "Game.h"
#include "GamepadCore.h"
#include "MagelightGameTask.h"
#include "PathTextCore.h"

#include <algorithm>
#include <atomic>
#include <climits>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <initializer_list>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include <malloc.h>

#include <d3d11.h>
#include <dxgi.h>

#include <MinHook.h>

namespace Magelight::Game
{
    namespace
    {
        // ── Engine addresses (AE 1.11.240, NG 1.10.984, OG 1.10.163; docs/FO4_RESEARCH.md names each source) ──
        // Singletons are data, so there is no prologue to check: the id must resolve, and every read through it is
        // SEH-guarded (a wrong layout reads as "not there", never as a fault in the host).
        // Every address but a vtable is a RuntimeId: AE's (the Anniversary address library's own ids where an address
        // moved, else NG's), NG's and OG's. The NG ids that differ from AE's were found in game by spikes/fo4/ng-ids
        // (Handoff.md, Phase 10b), the OG ones checked or found in game by spikes/fo4/og-ids (Phase 10c). The vtable ids
        // are the same on all three. Six functions start differently on OG; ResolveCode takes OG's prologue for them.
        struct RuntimeId
        {
            std::uint64_t ae;
            std::uint64_t ng;
            std::uint64_t og;
        };
        // Old-Gen: 1.10.163 (the only OG build this plugin declares); 1.11.x is AE, any other 1.10 build NG.
        bool IsOG() noexcept
        {
            static const bool s_og = [] {
                const auto v = REL::Module::get().version();
                return v[1] == 10 && v[2] <= 163;
            }();
            return s_og;
        }
        std::uint64_t ForRuntime(RuntimeId id) noexcept { return IsOG() ? id.og : REL::Module::IsAE() ? id.ae : id.ng; }

        constexpr RuntimeId kRendererDataId{ 2704429, 2704429, 1235449 };   // BSGraphics::RendererData*, 0.1 / 0.2 / 0.6
        constexpr RuntimeId kUiId{ 4796314, 2689028, 548587 };       // UI*, 0.2 / 0.4

        constexpr std::size_t kRdDevice = 0x48;              // RendererData::device (ID3D11Device*), 0.1
        constexpr std::size_t kRdWindow0SwapChain = 0x58 + 0x18;   // renderWindow[0].swapChain, 0.2
        // renderWindow[0].swapChainRenderTarget.rtView (RendererWindow +0x20, RenderTarget +0x10; CommonLibF4's layout,
        // whose +0x48 / +0x58+0x18 Phase 2 confirmed): the back buffer's view, the target the UI pass draws into (0.6).
        constexpr std::size_t kRdWindow0BackRtv = 0x58 + 0x20 + 0x10;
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
        constexpr RuntimeId kMemoryManagerGetId{ 4471522, 2193197, 343176 };
        constexpr RuntimeId kMemAllocateId{ 2267872, 2267872, 652767 };
        constexpr RuntimeId kMemDeallocateId{ 2267874, 2267874, 1582181 };

        // The address of an id's slot, or 0 (logged once per id).
        std::uintptr_t Resolve(const char* what, std::uint64_t id) noexcept
        {
            try {
                if (const auto off = REL::IDDB::get().try_id2offset(id)) return REL::Module::get().base() + *off;
                MgLog::error("Magelight: Fallout 4 seam: {} (id {}) is not in the address library - off", what, id);
            } catch (...) {}
            return 0;
        }

        std::uintptr_t Resolve(const char* what, RuntimeId id) noexcept { return Resolve(what, ForRuntime(id)); }

        std::uintptr_t RendererDataSlot() noexcept
        {
            static const std::uintptr_t s_slot = Resolve("RendererData", kRendererDataId);
            return s_slot;
        }

        std::uintptr_t UiSlot() noexcept
        {
            static const std::uintptr_t s_slot = Resolve("UI", ForRuntime(kUiId));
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

        // Replaces a vtable slot; the previous target, or null when the slot could not be written.
        void* PatchSlotRaw(std::uintptr_t vtable, int slot, void* hook) noexcept
        {
            auto** at = reinterpret_cast<void**>(vtable) + slot;
            DWORD old = 0;
            if (!VirtualProtect(at, sizeof(void*), PAGE_READWRITE, &old)) return nullptr;
            void* prev = InterlockedExchangePointer(at, hook);
            VirtualProtect(at, sizeof(void*), old, &old);
            return prev;
        }

        // Hooks one vtable slot: the original is stored in `orig` before the slot goes live (the engine's job threads
        // may call it at once), a slot already holding `hook` is refused, and a slot that changed between the read and
        // the write gets back what it held. False (orig null) when it is not hooked.
        template <class Fn>
        bool HookSlot(std::uintptr_t vtable, int slot, void* hook, Fn& orig) noexcept
        {
            auto** at = reinterpret_cast<void**>(vtable) + slot;
            void* current = nullptr;
            __try {
                current = *at;
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return false;
            }
            if (!current || current == hook) return false;
            orig = reinterpret_cast<Fn>(current);
            if (void* const prev = PatchSlotRaw(vtable, slot, hook); prev != current) {
                if (prev) PatchSlotRaw(vtable, slot, prev);
                orig = nullptr;
                return false;
            }
            return true;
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
            std::uint32_t flags[kMaxMenus] = {};   // IMenu +0x58
            std::uint8_t depth[kMaxMenus] = {};    // IMenu +0x64
            std::uint32_t count = 0;
        };

        void ReadFixedString(std::uintptr_t entry, char* out, std::size_t size) noexcept;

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
                if (!ReadPtr(data + i * sizeof(void*), menu) || !menu) continue;
                // The class, which is the menu's name for the engine's own (0.2). Magelight's menus are the game's
                // IMenu with copied vtables, so their class reads IMenu (the 2026-12-05 run): theirs is the menuName
                // field (IMenu +0x50) Magelight wrote.
                char* name = out.name[out.count];
                if (!RttiName(menu, name, 64)) continue;
                if (std::strcmp(name, "IMenu") == 0) {
                    std::uintptr_t nameEntry = 0;
                    if (ReadPtr(menu + 0x50, nameEntry) && nameEntry) ReadFixedString(nameEntry, name, 64);
                    if (!name[0]) std::memcpy(name, "IMenu", 6);
                }
                std::uint32_t flags = 0, depthWord = 0;
                ReadU32(menu + 0x58, flags);
                ReadU32(menu + 0x64, depthWord);
                out.flags[out.count] = flags;
                out.depth[out.count] = static_cast<std::uint8_t>(depthWord & 0xFF);
                ++out.count;
            }
            return true;
        }

        // ── The menu open/close events ──

        // Where a jump another plugin patched over a function's start goes, or 0 when the code does not start with
        // one of the patches hook libraries write: jmp rel32 (E9), mov rax, imm64; jmp rax (48 B8 .. FF E0),
        // mov r11, imm64; jmp r11 (49 BB .. 41 FF E3), jmp [rip+0] with the address after it (FF 25 00000000).
        std::uintptr_t PatchedJumpTarget(std::uintptr_t at) noexcept
        {
            __try {
                const auto* c = reinterpret_cast<const std::uint8_t*>(at);
                if (c[0] == 0xE9) return at + 5 + static_cast<std::intptr_t>(*reinterpret_cast<const std::int32_t*>(c + 1));
                if (c[0] == 0x48 && c[1] == 0xB8 && c[10] == 0xFF && c[11] == 0xE0)
                    return *reinterpret_cast<const std::uintptr_t*>(c + 2);
                if (c[0] == 0x49 && c[1] == 0xBB && c[10] == 0x41 && c[11] == 0xFF && c[12] == 0xE3)
                    return *reinterpret_cast<const std::uintptr_t*>(c + 2);
                if (c[0] == 0xFF && c[1] == 0x25 && *reinterpret_cast<const std::int32_t*>(c + 2) == 0)
                    return *reinterpret_cast<const std::uintptr_t*>(c + 6);
            } __except (EXCEPTION_EXECUTE_HANDLER) {
            }
            return 0;
        }

        // The code at an id, checked against its first bytes; 0 (logged) when either fails. A function another
        // plugin hooked at its start (Buffout 4's MemoryManager patch puts a jump over Allocate and Deallocate) is
        // taken as it is, logged with the module the jump goes to: the game calls it through that hook too. Never
        // for a prologue that starts with a jump of its own (~BSFixedString on AE): there it is the check. Never for
        // a function the seam detours (ResolveDetourTarget): a second detour over another mod's is untested.
        std::uintptr_t ResolveCodeImpl(const char* what, std::uint64_t id, std::initializer_list<std::uint8_t> prologue,
            bool callThroughHook) noexcept
        {
            const std::uintptr_t at = Resolve(what, id);
            if (!at) return 0;
            std::size_t i = 0;
            for (const std::uint8_t b : prologue) {
                if (reinterpret_cast<const std::uint8_t*>(at)[i] != b) {
                    const std::uintptr_t target = callThroughHook ? PatchedJumpTarget(at) : 0;
                    if (target && *prologue.begin() != 0xE9) {
                        wchar_t path[MAX_PATH]{};
                        HMODULE mod = nullptr;
                        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                                   GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                reinterpret_cast<LPCWSTR>(target), &mod))
                            GetModuleFileNameW(mod, path, MAX_PATH);
                        const wchar_t* name = std::wcsrchr(path, L'\\');
                        try {
                            MgLog::info("Magelight: Fallout 4 seam: {} (id {}) is hooked at its start (a jump to {:#x} in "
                                        "{}) - called through the hook", what, id, target,
                                path[0] ? PathText::ToUtf8(std::filesystem::path(name ? name + 1 : path)) : std::string("no module"));
                        } catch (...) {}
                        return at;
                    }
                    try {
                        MgLog::error("Magelight: Fallout 4 seam: {} (id {}) does not start as expected (byte {}) - off", what, id, i);
                    } catch (...) {}
                    return 0;
                }
                ++i;
            }
            return at;
        }
        std::uintptr_t ResolveCode(const char* what, std::uint64_t id, std::initializer_list<std::uint8_t> prologue) noexcept
        {
            return ResolveCodeImpl(what, id, prologue, true);
        }
        // A function the seam detours itself: its own prologue only, never another mod's hook (engine mode is refused).
        std::uintptr_t ResolveDetourTarget(const char* what, RuntimeId id, std::initializer_list<std::uint8_t> prologue) noexcept
        {
            return ResolveCodeImpl(what, ForRuntime(id), prologue, false);
        }
        std::uintptr_t ResolveCode(const char* what, RuntimeId id, std::initializer_list<std::uint8_t> prologue) noexcept
        {
            return ResolveCode(what, ForRuntime(id), prologue);
        }
        // A function whose first bytes differ on OG (the same function, compiled by an older toolset).
        std::uintptr_t ResolveCode(const char* what, RuntimeId id, std::initializer_list<std::uint8_t> prologue,
            std::initializer_list<std::uint8_t> ogPrologue) noexcept
        {
            return ResolveCode(what, ForRuntime(id), IsOG() ? ogPrologue : prologue);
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
                h.get = reinterpret_cast<MemGet_t>(ResolveCode("MemoryManager::GetSingleton", ForRuntime(kMemoryManagerGetId),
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

    // F4SE usually drains its task queue on the main thread, but during a quick load (no loading screen) it drained it
    // on another thread (2026-12-06: kPreLoadGame's and kPostLoadGame's tasks ran there). A task that finds itself off
    // the main thread is held and run by RunHeldTasks at the main thread's next frame. It is never handed back to F4SE:
    // F4SE drains until its queue is empty, so a task that posts itself again spins that thread (invariant 1).
    namespace
    {
        std::atomic<DWORD> s_taskMainThread{ 0 };
        std::mutex s_heldTasksLock;
        std::vector<std::function<void()>> s_heldTasks;
        std::atomic<bool> s_anyHeldTask{ false };
    }

    // MainFO4.cpp, at plugin load (F4SE's load thread is the main thread, 0.2).
    void SetTaskMainThread(DWORD id) noexcept { s_taskMainThread.store(id); }

    namespace
    {
        // hold false: a task F4SE drains off the main thread runs there (AddStartupTask).
        bool PostTask(std::function<void()> fn, bool hold)
        {
            const auto* ti = F4SE::GetTaskInterface();
            if (!ti) return false;
            ti->AddTask([fn = std::move(fn), hold]() mutable {
                const DWORD main = s_taskMainThread.load();
                if (!main || GetCurrentThreadId() == main) {
                    // In order: a task held earlier runs before this one (a UI-mode enter and exit posted back to
                    // back would otherwise run exit first when only the enter was held).
                    if (main && s_anyHeldTask.load()) RunHeldTasks();
                    fn();
                    return;
                }
                if (!hold) {
                    MgLog::warn("Magelight: F4SE ran a startup task on thread {}, not the main thread; run there "
                                "(nothing runs a held task before the Present hook exists)", GetCurrentThreadId());
                    fn();
                    return;
                }
                static std::atomic<int> s_left{ 8 };
                if (s_left.fetch_sub(1) > 0)
                    MgLog::info("Magelight: F4SE ran a task on thread {}; held for the main thread's next frame",
                        GetCurrentThreadId());
                std::lock_guard<std::mutex> lk(s_heldTasksLock);
                s_heldTasks.push_back(std::move(fn));
                s_anyHeldTask.store(true);
            });
            return true;
        }
    }

    bool AddTask(std::function<void()> fn) { return PostTask(std::move(fn), true); }
    bool AddStartupTask(std::function<void()> fn) { return PostTask(std::move(fn), false); }

    void RunHeldTasks()
    {
        if (!s_anyHeldTask.load()) return;
        std::vector<std::function<void()>> batch;
        {
            std::lock_guard<std::mutex> lk(s_heldTasksLock);
            batch.swap(s_heldTasks);
            s_anyHeldTask.store(false);
        }
        for (auto& job : batch) {
            try {
                job();
            } catch (...) {
                MgLog::error("Magelight: a held game task threw - skipped");
            }
        }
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

    // The target the game's UI draws into: on Fallout 4 the back buffer's own view, which the engine keeps with the
    // window (0.6: PostDisplay runs with it bound). The engine's pointer, checked as a live render target view.
    ID3D11RenderTargetView* FramebufferRtv() noexcept
    {
        std::uintptr_t rtv = 0;
        const std::uintptr_t rd = Singleton(RendererDataSlot());
        if (!rd || !ReadPtr(rd + kRdWindow0BackRtv, rtv)) return nullptr;
        return static_cast<ID3D11RenderTargetView*>(CheckedInterface(rtv, __uuidof(ID3D11RenderTargetView)));
    }

    std::uint32_t AdapterIndex() noexcept { return UINT32_MAX; }

    // ── Feedback (Phase 7; docs/FO4_RESEARCH.md 0.8, both run in game there) ─────────────────────────────────

    namespace
    {
        // SendHUDMessage::ShowHUDMessage(message, sound, throttle, warning) and UIUtils::PlayMenuSound(editorID):
        // powerof3's ids (MIT) as hints, disassembled and called in 0.8. Prologues as 0.8 checked them.
        constexpr RuntimeId kShowHUDMessageId{ 2222440, 2222440, 1163005 };
        constexpr RuntimeId kPlayMenuSoundId{ 2249707, 2249707, 1227993 };

        using ShowHUDMessage_t = void (*)(const char* message, const char* sound, bool throttle, bool warning);
        using PlayMenuSound_t = void (*)(const char* editorId);

        std::uintptr_t ShowHUDMessageFn() noexcept
        {
            static const std::uintptr_t s_fn = ResolveCode("SendHUDMessage::ShowHUDMessage", kShowHUDMessageId,
                { 0x48, 0x83, 0xEC, 0x58, 0xC6, 0x44, 0x24, 0x28, 0x00, 0x44, 0x88, 0x4C, 0x24, 0x20 },
                { 0x40, 0x53, 0x48, 0x83, 0xEC, 0x50, 0xC6, 0x44, 0x24, 0x28, 0x00, 0x44, 0x88, 0x4C, 0x24, 0x20 });
            return s_fn;
        }

        std::uintptr_t PlayMenuSoundFn() noexcept
        {
            static const std::uintptr_t s_fn = ResolveCode("UIUtils::PlayMenuSound", kPlayMenuSoundId,
                { 0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83, 0xEC, 0x50, 0x48, 0x8B, 0xD9 });
            return s_fn;
        }

        bool CallShowHUDMessage(std::uintptr_t fn, const char* text) noexcept
        {
            __try {
                // No sound; throttled, so the same notice sent twice at once shows once (0.8).
                reinterpret_cast<ShowHUDMessage_t>(fn)(text, "", true, false);
                return true;
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return false;
            }
        }

        bool CallPlayMenuSound(std::uintptr_t fn, const char* editorId) noexcept
        {
            __try {
                reinterpret_cast<PlayMenuSound_t>(fn)(editorId);
                return true;
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return false;
            }
        }
    }

    void ShowHUDMessage(const char* text)
    {
        if (!text || !*text) return;
        const std::uintptr_t fn = ShowHUDMessageFn();
        if (!fn) return;
        if (!CallShowHUDMessage(fn, text)) MgLog::error("Magelight: ShowHUDMessage faulted (the message was: {})", text);
    }

    bool PlayMenuSound(const char* editorId)
    {
        if (!editorId || !*editorId) return false;
        const std::uintptr_t fn = PlayMenuSoundFn();
        if (!fn) return false;
        if (CallPlayMenuSound(fn, editorId)) return true;
        MgLog::error("Magelight[sound]: PlayMenuSound('{}') faulted", editorId);
        return false;
    }

    // ── Papyrus events (D7; docs/FO4_RESEARCH.md D7, run in the d7-events spike) ────────────────────────────

    namespace
    {
        // BSScript::Internal::VirtualMachine's vtable and its slot 0x2E target, DispatchMethodCall(handle, objName,
        // funcName, args, callback): the AE ids of +0x28FB520 (0.7) and +0x211CEB0 (D7), found by offset in the AE bin.
        constexpr std::uint64_t kVtPapyrusVmId = 614600;
        constexpr RuntimeId kVmDispatchMethodCallId{ 2315167, 2315167, 1392276 };
        constexpr int kSlotDispatchMethodCall = 0x2E;

        bool ReadVmSlot(const void* vm, std::uintptr_t& vtable, std::uintptr_t& slot) noexcept
        {
            __try {
                vtable = *static_cast<const std::uintptr_t*>(vm);
                slot = reinterpret_cast<const std::uintptr_t*>(vtable)[kSlotDispatchMethodCall];
                return true;
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return false;
            }
        }
    }

    bool CheckPapyrusVm(const void* vm) noexcept
    {
        if (!vm) return false;
        const std::uintptr_t wantVt = Resolve("Papyrus VM vtable", kVtPapyrusVmId);
        const std::uintptr_t wantSlot = Resolve("VirtualMachine::DispatchMethodCall", kVmDispatchMethodCallId);
        std::uintptr_t vt = 0, slot = 0;
        const bool read = ReadVmSlot(vm, vt, slot);
        const bool ok = read && wantVt && wantSlot && vt == wantVt && slot == wantSlot;
        try {
            if (ok) MgLog::info("Magelight[papyrus]: the VM's DispatchMethodCall is where expected (slot 0x2E)");
            else MgLog::error("Magelight[papyrus]: the VM is not the one expected (vtable {:#x}, slot 0x2E {:#x}; want {:#x}, "
                              "{:#x}) - host events will not reach scripts", vt, slot, wantVt, wantSlot);
        } catch (...) {}
        return ok;
    }

    // ── Game state and the menu stack (Phase 3: UI 4796314, its menu stack at +0x190, pause count +0x1E0;
    //    ControlMap 4799307, text-entry count +0x140) ────────────────────────────────────────────────────

    namespace
    {
        constexpr std::uint32_t kStackFlagUsesMenuContext = 1u << 3;   // UI_MENU_FLAGS::kUsesMenuContext (0.4)
    }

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

    // UI's pause count (+0x1E0, alandtse's "menuMode"): the open menus with kPausesGame (0.4, confirmed: 1 with ours
    // pausing, 0 for a cursor menu without it, 1 at the main menu and loading screens). The two freeze counts follow
    // it at +0x1EC (kFreezeFrameBackground) and +0x1F0 (kFreezeFramePause).
    namespace
    {
        constexpr std::size_t kUiPauseCount = 0x1E0, kUiFreezeBgCount = 0x1EC;
    }

    std::uint32_t PauseCount()
    {
        const std::uintptr_t ui = Singleton(UiSlot());
        std::uint32_t n = 0;
        return ui && ReadU32(ui + kUiPauseCount, n) ? n : 0;
    }

    bool GameIsPaused() { return PauseCount() > 0; }
    // ControlMap's text-entry count (0.8): a byte at +0x140 of the singleton (4799307). The console raises it while it
    // is open, and while it is above 0 the game's keyboard controls stop. ControlMap::SetTextEntryMode has no AE id;
    // it is `inc byte [rcx+0x140]` on true and a `dec` floored at 0 on false, which SetTextEntry writes itself.
    namespace
    {
        constexpr RuntimeId kControlMapId{ 4799307, 2692014, 325206 };
        constexpr std::size_t kTextEntryCount = 0x140;

        std::uintptr_t ControlMapObject() noexcept
        {
            static const std::uintptr_t s_slot = Resolve("ControlMap", ForRuntime(kControlMapId));
            return Singleton(s_slot);
        }
    }

    std::uint32_t TextEntryCount()
    {
        const std::uintptr_t cm = ControlMapObject();
        if (!cm) return 0;
        __try {
            return *reinterpret_cast<const std::uint8_t*>(cm + kTextEntryCount);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return 0;
        }
    }
    bool PlayerInLoadedCell() { return false; }
    // 0: no checked field. A nonzero answer would let ResolveMainThread move s_mainThreadId, and the task queue's own
    // record (SetTaskMainThread, set once by MainFO4.cpp) must then move with it, or tasks run off the frame's thread.
    std::uint32_t EngineMainThreadId() { return 0; }
    bool ReadPlayerSummary(PlayerSummary&) { return false; }
    bool FindMenu(std::string_view name, MenuInfo& out)
    {
        MenuNames stack;
        if (!ReadMenuStack(stack)) return false;
        for (std::uint32_t i = 0; i < stack.count; ++i) {
            if (name != stack.name[i]) continue;
            out.depth = stack.depth[i];
            out.usesMenuContext = (stack.flags[i] & kStackFlagUsesMenuContext) != 0;
            return true;
        }
        return false;
    }

    std::vector<StackedMenu> MenuStack()
    {
        MenuNames stack;
        std::vector<StackedMenu> out;
        if (!ReadMenuStack(stack)) return out;
        out.reserve(stack.count);
        for (std::uint32_t i = 0; i < stack.count; ++i) out.push_back({ stack.name[i], stack.depth[i] });
        return out;
    }

    // Each menu's depth and flags, logged the first time it opens: what the input gate below decides on.
    void NoteMenuOnce(std::string_view name)
    {
        static std::mutex s_lock;
        static std::vector<std::string> s_seen;
        MenuNames stack;
        if (!ReadMenuStack(stack)) return;
        for (std::uint32_t i = 0; i < stack.count; ++i) {
            if (name != stack.name[i]) continue;
            std::lock_guard<std::mutex> lk(s_lock);
            if (std::find(s_seen.begin(), s_seen.end(), name) != s_seen.end()) return;
            s_seen.emplace_back(name);
            MgLog::info("Magelight: menu '{}' first seen: depth {}, flags 0x{:X}", name, stack.depth[i], stack.flags[i]);
            return;
        }
    }

    // Fallout 4's own menus that take the player's input mostly do not pause (the Pip-Boy, terminals, containers,
    // barter, the workshop), so the pause count that gates hotkeys on Skyrim misses them (invariant 15). Any open
    // menu with kUsesMenuContext counts, but for Magelight's own, the cursor's and the Main Menu (whose own pause
    // already gates every page but a main-menu one there).
    bool InputMenuOpen()
    {
        MenuNames stack;
        if (!ReadMenuStack(stack)) return false;
        for (std::uint32_t i = 0; i < stack.count; ++i) {
            const std::string_view n = stack.name[i];
            if (n == kFocusMenuName || n == kOverlayMenuName || n == MenuName(Menu::kCursor) || n == MenuName(Menu::kMain))
                continue;
            if (stack.flags[i] & kStackFlagUsesMenuContext) return true;
        }
        return false;
    }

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
        // The game heap is needed only when the sink list must grow, which depends on how many sinks registered first
        // (Old-Gen, 2026-12-07: once in two launches): resolved here every launch, so its check (or the hook it runs
        // through, Buffout 4's MemoryManager patch) is in the log before it is needed.
        if (Heap().get)
            MgLog::info("Magelight: the game heap (MemoryManager Allocate / Deallocate) resolved");
        else
            MgLog::error("Magelight: the game heap did not resolve - menu events go off if the sink list must grow");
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
    //
    // CommonLibF4's IMenu cannot be derived from on AE (its inline virtuals call Old-Gen ids), so a menu is 0x80 bytes
    // of our own: the game's IMenu constructor runs on them, then the object gets copies of the game's two IMenu
    // vtables (with their RTTI locators, so it reports as IMenu) in which a few slots are ours (docs/FO4_RESEARCH.md
    // 0.4 and 0.6). Every open builds a new menu and every close destroys it; the engine runs both, and the messages,
    // on its UI job threads (0.4), so nothing here assumes the main thread.

    namespace
    {
        // ── Addresses (AE / NG / OG; each found or checked in 0.4 / 0.6, prologues and slots checked at first use) ──
        constexpr RuntimeId kRegisterMenuId{ 2284766, 2284766, 1519575 };        // UI::RegisterMenu(UI*, const char*, create, staticUpdate)
        constexpr RuntimeId kAddMessageId{ 2284929, 2284929, 1182019 };          // UIMessageQueue::AddMessage(queue, const BSFixedString&, type)
        constexpr RuntimeId kUiMessageQueueId{ 4796377, 2689091, 82123 };    // UIMessageQueue*
        constexpr RuntimeId kScaleformManagerId{ 4796889, 2689600, 106578 };  // BSScaleformManager*
        constexpr RuntimeId kLoadMovieId{ 2287422, 2287422, 1526234 };           // LoadMovie(mgr, menu, Ptr<Movie>&, name, objPath, scaleMode, alpha, bool)
        constexpr RuntimeId kIMenuCtorId{ 2287369, 2287369, 660909 };
        constexpr RuntimeId kIMenuDtorId{ 2287370, 2287370, 1444883 };           // non-deleting
        constexpr RuntimeId kIMenuDeletingDtorId{ 2287397, 2287397, 42932 };   // primary slot 0 (checked, then replaced)
        constexpr RuntimeId kIMenuInputDtorThunkId{ 2287396, 2287396, 505153 }; // input subobject slot 0 (checked, then replaced)
        constexpr RuntimeId kIMenuProcessMessageId{ 2287371, 2287371, 819719 }; // slot 3
        constexpr RuntimeId kIMenuAdvanceMovieId{ 2287372, 2287372, 1165196 };   // slot 4
        constexpr std::uint64_t kVtIMenuId = 1345832;             // 19 slots
        constexpr std::uint64_t kVtIMenuInputId = 986550;         // 9 slots (BSInputEventUser)
        constexpr RuntimeId kFixedStringCtorId{ 2268666, 2268666, 640273 };     // BSFixedString(const char*)
        constexpr RuntimeId kFixedStringDtorId{ 2268670, 2268670, 1204430 };     // ~BSFixedString

        constexpr int kPrimarySlots = 19, kInputSlots = 9;
        constexpr int kSlotDtor = 0, kSlotProcessMessage = 3, kSlotPostDisplay = 6;

        // IMenu (0x70, alandtse's layout, read in 0.4): input subobject +0x10, uiMovie +0x40, menuName +0x50,
        // menuFlags +0x58, menuCanBeVisible +0x61, depth (a byte) +0x64, inputContext +0x68. Ours adds which menu at +0x70.
        constexpr std::size_t kMenuAlloc = 0x80;
        constexpr std::size_t kMenuInputSub = 0x10, kMenuMovie = 0x40, kMenuFlags = 0x58, kMenuDepth = 0x64,
                              kMenuInputContext = 0x68, kMenuKind = 0x70;
        // UIMessage: type +0x10. BSUIMessageData (a user event): the event's name, a BSFixedString, at +0x20.
        constexpr std::size_t kMsgType = 0x10, kMsgUserEventName = 0x20;
        constexpr std::uint32_t kMsgShow = 1, kMsgHide = 3, kMsgUserEvent = 6;
        constexpr std::uint32_t kResultHandled = 0, kResultPassOn = 2;

        // UI_MENU_FLAGS as 0.4 / 0.6 checked them. Never bit 14 (alandtse's kDontHideCursorWhenTopmost): on Fallout 4
        // it gives no Cursor Menu, and the mouse turns the camera (0.4).
        constexpr std::uint32_t kFlagPausesGame = 1u << 0, kFlagUsesCursor = 1u << 2, kFlagUsesMenuContext = 1u << 3,
                                kFlagFreezeFrameBackground = 1u << 5, kFlagAllowSaving = 1u << 11,
                                kFlagCustomRendering = 1u << 15, kFlagAssignCursorToRenderer = 1u << 16,
                                kFlagSkipFreezeCapture = 1u << 25;
        // Depths on Fallout 4's scale (0.4: HUD 5? Pip-Boy 8, Pause Menu 11, console 19, Cursor Menu 20). The focus
        // menu at 18 (kDebug) as 0.4 ran it, the carrier just under it as 0.6 ran it. The host compares FindMenu's
        // depths with FocusMenuDepth().
        constexpr std::uint8_t kFo4FocusDepth = 18, kFo4OverlayDepth = 17;
        constexpr std::uint32_t kInputContextBasicMenuNav = 1;   // 0.4: Tab did nothing over it

        using Create_t = void* (*)(const void* message);
        using RegisterMenu_t = void (*)(void* ui, const char* name, Create_t create, void (*staticUpdate)());
        using AddMessage_t = void (*)(void* queue, const void* name, std::uint32_t type);
        using LoadMovie_t = bool (*)(void* mgr, void* menu, void* movieField, const char* name, const char* objPath,
                                     std::uint32_t scaleMode, float alpha, bool unknown);
        using Ctor_t = void* (*)(void*);
        using Dtor_t = void (*)(void*);
        using FixedCtor_t = void* (*)(void*, const char*);
        using ProcessMessage_t = std::uint32_t (*)(void*, void*);

        struct MenuApi
        {
            bool ok = false;
            std::uintptr_t queueSlot = 0, scaleformSlot = 0;
            RegisterMenu_t registerMenu = nullptr;
            AddMessage_t addMessage = nullptr;
            LoadMovie_t loadMovie = nullptr;
            Ctor_t ctor = nullptr;
            Dtor_t dtor = nullptr;
            FixedCtor_t fixedCtor = nullptr;
            Dtor_t fixedDtor = nullptr;
            ProcessMessage_t processMessage = nullptr;
            // Our vtables: [0] the game's RTTI locator, then the slots. One pair per menu kind.
            void* vt[2][1 + kPrimarySlots]{};
            void* vtInput[2][1 + kInputSlots]{};
        };

        MenuApi& MenuApiRaw() noexcept
        {
            static MenuApi s_api;
            return s_api;
        }

        bool SlotIs(const char* what, std::uintptr_t vtable, int slot, std::uintptr_t expected) noexcept
        {
            if (!vtable || !expected) return false;
            std::uintptr_t got = 0;
            if (ReadPtr(vtable + slot * sizeof(void*), got) && got == expected) return true;
            try {
                MgLog::error("Magelight: Fallout 4 seam: {} slot {} is not the expected function - off", what, slot);
            } catch (...) {}
            return false;
        }

        bool CopyVtable(std::uintptr_t source, int slots, void** out) noexcept
        {
            __try {
                const auto vt = reinterpret_cast<void* const*>(source);
                for (int i = -1; i < slots; ++i) out[i + 1] = vt[i];
                return true;
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return false;
            }
        }

        void* MenuDestroy(void* self, std::uint32_t flags) noexcept;
        void* MenuDestroyFromInput(void* input, std::uint32_t flags) noexcept;
        std::uint32_t FocusProcessMessage(void* self, void* message) noexcept;
        std::uint32_t OverlayProcessMessage(void* self, void* message) noexcept;
        void OverlayPostDisplay(void* self) noexcept;

        const MenuApi& Menus() noexcept;
    }

    namespace
    {
        const MenuApi& Menus() noexcept
        {
            static const bool s_ready = [] {
                MenuApi& a = MenuApiRaw();
                a.queueSlot = Resolve("UIMessageQueue", ForRuntime(kUiMessageQueueId));
                a.scaleformSlot = Resolve("BSScaleformManager", ForRuntime(kScaleformManagerId));
                a.registerMenu = reinterpret_cast<RegisterMenu_t>(ResolveCode("UI::RegisterMenu", kRegisterMenuId,
                    { 0x48, 0x89, 0x5C, 0x24, 0x10, 0x56, 0x57, 0x41, 0x56, 0x48, 0x83, 0xEC, 0x40 },
                    { 0x40, 0x53, 0x56, 0x57, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xEC, 0x50 }));
                a.addMessage = reinterpret_cast<AddMessage_t>(ResolveCode("UIMessageQueue::AddMessage", kAddMessageId,
                    { 0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57 },
                    { 0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x48, 0x89, 0x7C, 0x24, 0x20 }));
                a.loadMovie = reinterpret_cast<LoadMovie_t>(ResolveCode("BSScaleformManager::LoadMovie", kLoadMovieId,
                    { 0x48, 0x8B, 0xC4, 0x4C, 0x89, 0x40, 0x18, 0x48, 0x89, 0x50, 0x10, 0x48, 0x89, 0x48, 0x08, 0x55 },
                    { 0x48, 0x8B, 0xC4, 0x4C, 0x89, 0x40, 0x18, 0x48, 0x89, 0x48, 0x08, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x57 }));
                a.ctor = reinterpret_cast<Ctor_t>(ResolveCode("IMenu::IMenu", kIMenuCtorId,
                    { 0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x33, 0xFF }));
                a.dtor = reinterpret_cast<Dtor_t>(ResolveCode("IMenu::~IMenu", kIMenuDtorId,
                    { 0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x20 }));
                a.fixedCtor = reinterpret_cast<FixedCtor_t>(ResolveCode("BSFixedString(const char*)", kFixedStringCtorId,
                    { 0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0xC7, 0x01, 0x00, 0x00, 0x00, 0x00 },
                    { 0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xD9, 0x48, 0xC7, 0x01, 0x00, 0x00, 0x00, 0x00 }));
                a.fixedDtor = reinterpret_cast<Dtor_t>(ResolveCode("~BSFixedString", kFixedStringDtorId, { 0xE9 },
                    { 0x40, 0x56, 0x48, 0x83, 0xEC, 0x40, 0x48, 0x83, 0x39, 0x00 }));
                const std::uintptr_t vt = Resolve("IMenu vtable", kVtIMenuId);
                const std::uintptr_t vti = Resolve("IMenu input vtable", kVtIMenuInputId);
                const std::uintptr_t process = Resolve("IMenu::ProcessMessage", kIMenuProcessMessageId);
                bool ok = a.queueSlot && a.scaleformSlot && a.registerMenu && a.addMessage && a.loadMovie && a.ctor &&
                          a.dtor && a.fixedCtor && a.fixedDtor && process;
                ok = ok && SlotIs("IMenu vtable", vt, kSlotDtor, Resolve("IMenu deleting dtor", kIMenuDeletingDtorId));
                ok = ok && SlotIs("IMenu vtable", vt, kSlotProcessMessage, process);
                ok = ok && SlotIs("IMenu vtable", vt, 4, Resolve("IMenu::AdvanceMovie", kIMenuAdvanceMovieId));
                ok = ok && SlotIs("IMenu input vtable", vti, kSlotDtor, Resolve("IMenu input dtor thunk", kIMenuInputDtorThunkId));
                for (int k = 0; ok && k < 2; ++k)
                    ok = CopyVtable(vt, kPrimarySlots, a.vt[k]) && CopyVtable(vti, kInputSlots, a.vtInput[k]);
                if (!ok) {
                    MgLog::error("Magelight: Fallout 4 seam: an engine menu address failed its check - no engine menus");
                    return false;
                }
                a.processMessage = reinterpret_cast<ProcessMessage_t>(process);
                for (int k = 0; k < 2; ++k) {
                    a.vt[k][1 + kSlotDtor] = reinterpret_cast<void*>(&MenuDestroy);
                    a.vtInput[k][1 + kSlotDtor] = reinterpret_cast<void*>(&MenuDestroyFromInput);
                }
                a.vt[static_cast<int>(OwnMenu::kFocus)][1 + kSlotProcessMessage] = reinterpret_cast<void*>(&FocusProcessMessage);
                a.vt[static_cast<int>(OwnMenu::kOverlay)][1 + kSlotProcessMessage] = reinterpret_cast<void*>(&OverlayProcessMessage);
                a.vt[static_cast<int>(OwnMenu::kOverlay)][1 + kSlotPostDisplay] = reinterpret_cast<void*>(&OverlayPostDisplay);
                a.processMessage = reinterpret_cast<ProcessMessage_t>(process);
                a.ok = true;
                return true;
            }();
            (void)s_ready;
            return MenuApiRaw();
        }

        // The open focus menu (between its construction and its destruction), for the pause and freeze reads.
        std::atomic<std::uintptr_t> s_liveFocusMenu{ 0 };

        bool WriteMenuFields(std::uintptr_t menu, OwnMenu kind, std::uint32_t flags, std::uint8_t depth,
                             std::uint32_t inputContext) noexcept
        {
            __try {
                *reinterpret_cast<std::uint32_t*>(menu + kMenuFlags) = flags;
                *reinterpret_cast<std::uint8_t*>(menu + kMenuDepth) = depth;
                if (inputContext != UINT32_MAX) *reinterpret_cast<std::uint32_t*>(menu + kMenuInputContext) = inputContext;
                *reinterpret_cast<std::uint8_t*>(menu + kMenuKind) = static_cast<std::uint8_t>(kind);
                return true;
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return false;
            }
        }

        // Builds our menu object: the game's IMenu constructor, our vtables, then the blank movie.
        void* BuildMenu(OwnMenu kind, bool& loaded) noexcept
        {
            loaded = false;
            const MenuApi& a = Menus();
            if (!a.ok) return nullptr;
            void* mem = _aligned_malloc(kMenuAlloc, 16);
            if (!mem) return nullptr;
            std::memset(mem, 0, kMenuAlloc);
            const auto menu = reinterpret_cast<std::uintptr_t>(mem);
            const int k = static_cast<int>(kind);
            __try {
                a.ctor(mem);
                *reinterpret_cast<void**>(menu) = const_cast<void**>(&a.vt[k][1]);
                *reinterpret_cast<void**>(menu + kMenuInputSub) = const_cast<void**>(&a.vtInput[k][1]);
                std::uintptr_t mgr = 0;
                if (ReadPtr(a.scaleformSlot, mgr) && mgr)
                    loaded = a.loadMovie(reinterpret_cast<void*>(mgr), mem, reinterpret_cast<void*>(menu + kMenuMovie),
                                         "magelightfocus", "root1", 1, 0.0f, false);
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                loaded = false;
            }
            return mem;
        }

        void* CreateFocusMenu(const void*) noexcept
        {
            bool loaded = false;
            void* mem = BuildMenu(OwnMenu::kFocus, loaded);
            if (!mem) return nullptr;
            std::uint32_t flags = kFlagUsesCursor | kFlagUsesMenuContext | kFlagAllowSaving;
            bool pause = false, freeze = false;
            try {
                pause = GameHost::FocusMenuOpensPaused();
                freeze = pause && GameHost::FocusMenuOpensFrozen();   // the freeze only with the pause it depends on
            } catch (...) {}
            if (pause) flags |= kFlagPausesGame;
            if (freeze) flags |= kFlagFreezeFrameBackground;
            const auto menu = reinterpret_cast<std::uintptr_t>(mem);
            WriteMenuFields(menu, OwnMenu::kFocus, flags, kFo4FocusDepth, kInputContextBasicMenuNav);
            s_liveFocusMenu.store(menu);
            try {
                MgLog::info("Magelight: focus menu built (flags 0x{:X}{}{}, movie {}) on thread {}", flags,
                    pause ? ", pauses" : "", freeze ? ", world freeze" : "", loaded ? "loaded" : "NOT loaded",
                    GetCurrentThreadId());
            } catch (...) {}
            return mem;
        }

        void* CreateOverlayMenu(const void*) noexcept
        {
            bool loaded = false;
            void* mem = BuildMenu(OwnMenu::kOverlay, loaded);
            if (!mem) return nullptr;
            // kCustomRendering: the movie is not drawn, PostDisplay still runs (0.6). kAssignCursorToRenderer, as
            // Skyrim's carrier: the engine keeps or hides the cursor by the topmost menu without it.
            std::uint32_t flags = kFlagAllowSaving | kFlagAssignCursorToRenderer | kFlagCustomRendering;
            try {
                if (GameHost::OverlaySkipsFreezeCapture()) flags |= kFlagSkipFreezeCapture;
            } catch (...) {}
            WriteMenuFields(reinterpret_cast<std::uintptr_t>(mem), OwnMenu::kOverlay, flags, kFo4OverlayDepth, UINT32_MAX);
            try {
                GameHost::OnOverlayLifetime(true);
            } catch (...) {}
            return mem;
        }

        OwnMenu KindOf(void* self) noexcept
        {
            std::uint8_t k = 0;
            __try {
                k = *reinterpret_cast<const std::uint8_t*>(reinterpret_cast<std::uintptr_t>(self) + kMenuKind);
            } __except (EXCEPTION_EXECUTE_HANDLER) {
            }
            return k == static_cast<std::uint8_t>(OwnMenu::kOverlay) ? OwnMenu::kOverlay : OwnMenu::kFocus;
        }

        void* MenuDestroy(void* self, std::uint32_t flags) noexcept
        {
            const OwnMenu kind = KindOf(self);
            if (kind == OwnMenu::kFocus) {
                auto expected = reinterpret_cast<std::uintptr_t>(self);
                s_liveFocusMenu.compare_exchange_strong(expected, 0);
            } else {
                try {
                    GameHost::OnOverlayLifetime(false);
                } catch (...) {}
            }
            Menus().dtor(self);
            if (flags & 1) _aligned_free(self);
            return self;
        }

        void* MenuDestroyFromInput(void* input, std::uint32_t flags) noexcept
        {
            return MenuDestroy(static_cast<char*>(input) - kMenuInputSub, flags);
        }

        std::uint32_t MessageType(void* message) noexcept
        {
            std::uint32_t type = UINT32_MAX;
            ReadU32(reinterpret_cast<std::uintptr_t>(message) + kMsgType, type);
            return type;
        }

        // A user event's name, when the message is a BSUIMessageData (its RTTI says so; the name field is only read then).
        bool UserEventName(void* message, char* out, std::size_t size) noexcept
        {
            out[0] = '\0';
            char cls[64];
            if (!RttiName(reinterpret_cast<std::uintptr_t>(message), cls, sizeof(cls)) || std::strcmp(cls, "BSUIMessageData") != 0)
                return false;
            std::uintptr_t entry = 0;
            if (!ReadPtr(reinterpret_cast<std::uintptr_t>(message) + kMsgUserEventName, entry) || !entry) return false;
            ReadFixedString(entry, out, size);
            return out[0] != '\0';
        }

        std::uint32_t FocusProcessMessage(void* self, void* message) noexcept
        {
            const std::uint32_t type = MessageType(message);
            if (type == kMsgUserEvent) {
                char ev[64];
                const bool named = UserEventName(message, ev, sizeof(ev));
                try {
                    if (named && std::strcmp(ev, "Cancel") == 0) {
                        GameHost::OnFocusMenuCancel();
                        return kResultHandled;
                    }
                    // Every other menu-mode user event is the page's business (the window procedure delivers keys) and
                    // is kept from the menus below (invariant 17's reason, Skyrim's focus menu).
                    static std::mutex s_seenMutex;
                    static std::vector<std::string> s_seen;
                    const std::string name = named ? ev : "(unnamed)";
                    std::lock_guard lk(s_seenMutex);
                    if (std::find(s_seen.begin(), s_seen.end(), name) == s_seen.end()) {
                        s_seen.push_back(name);
                        MgLog::info("Magelight: menu user event '{}' swallowed by the focus menu", name);
                    }
                } catch (...) {}
                return kResultHandled;
            }
            if (type == kMsgHide) {
                try {
                    GameHost::OnFocusMenuHide();
                } catch (...) {}
            }
            return Menus().processMessage(self, message);
        }

        std::uint32_t OverlayProcessMessage(void* self, void* message) noexcept
        {
            // IMenu::ProcessMessage feeds a Scaleform event to this menu's movie and answers handled, which would take
            // the mouse and keys from every menu under it: pass them on (Skyrim's carrier).
            const std::uint32_t type = MessageType(message);
            if (type == kMsgUserEvent || type == 5 /* kScaleformEvent */) return kResultPassOn;
            return Menus().processMessage(self, message);
        }

        void OverlayPostDisplay(void*) noexcept
        {
            try {
                GameHost::OnOverlayPostDisplay();
            } catch (...) {}
        }

        bool ReadLiveFocusFlags(std::uint32_t& flags) noexcept
        {
            const std::uintptr_t menu = s_liveFocusMenu.load();
            return menu && ReadU32(menu + kMenuFlags, flags);
        }

        bool QueueMenuRaw(const MenuApi& a, const char* name, std::uint32_t type) noexcept
        {
            std::uintptr_t queue = 0;
            if (!ReadPtr(a.queueSlot, queue) || !queue) return false;
            __try {
                alignas(8) unsigned char fs[8] = {};
                a.fixedCtor(fs, name);
                a.addMessage(reinterpret_cast<void*>(queue), fs, type);
                a.fixedDtor(fs);
                return true;
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return false;
            }
        }

        bool RegisterMenuRaw(const MenuApi& a, const char* name, Create_t create) noexcept
        {
            const std::uintptr_t ui = Singleton(UiSlot());
            if (!ui) return false;
            __try {
                a.registerMenu(reinterpret_cast<void*>(ui), name, create, nullptr);
                return true;
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return false;
            }
        }
    }

    bool RegisterMenu(OwnMenu menu)
    {
        const MenuApi& a = Menus();
        if (!a.ok) return false;
        const bool focus = menu == OwnMenu::kFocus;
        const char* name = focus ? kFocusMenuName : kOverlayMenuName;
        if (!RegisterMenuRaw(a, name, focus ? &CreateFocusMenu : &CreateOverlayMenu)) {
            MgLog::error("Magelight: Fallout 4 seam: registering '{}' failed", name);
            return false;
        }
        return true;
    }

    bool QueueMenu(std::string_view name, bool show)
    {
        const MenuApi& a = Menus();
        if (!a.ok) return false;
        const std::string n(name);
        return QueueMenuRaw(a, n.c_str(), show ? kMsgShow : kMsgHide);
    }

    bool FocusMenuPauses()
    {
        std::uint32_t flags = 0;
        return ReadLiveFocusFlags(flags) && (flags & kFlagPausesGame);
    }

    bool FocusMenuFrozen()
    {
        std::uint32_t flags = 0;
        return ReadLiveFocusFlags(flags) && (flags & kFlagFreezeFrameBackground);
    }

    // The pause or the freeze of the open focus menu, changed in place (invariant 18). The engine counts a menu's
    // kPausesGame / kFreezeFrameBackground when it opens and takes the count back by the flag it sees when it closes
    // (0.4: both counts back to 0 at the close), so a flag changed in place moves its count by hand, as Skyrim's
    // numPausesGame. Game thread; the counts are UI's, which the job threads read.
    namespace
    {
        bool FlipFocusFlag(std::uint32_t flag, std::size_t uiCount, bool on) noexcept
        {
            const std::uintptr_t menu = s_liveFocusMenu.load();
            const std::uintptr_t ui = Singleton(UiSlot());
            if (!menu || !ui) return false;
            __try {
                auto& flags = *reinterpret_cast<std::uint32_t*>(menu + kMenuFlags);
                auto& count = *reinterpret_cast<std::uint32_t*>(ui + uiCount);
                const bool has = (flags & flag) != 0;
                if (on && !has) {
                    flags |= flag;
                    ++count;
                } else if (!on && has) {
                    flags &= ~flag;
                    if (count > 0) --count;
                }
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return false;
            }
            return true;
        }
    }

    bool SetFocusMenuFrozen(bool frozen)
    {
        const bool ok = FlipFocusFlag(kFlagFreezeFrameBackground, kUiFreezeBgCount, frozen);
        std::uint32_t n = 0;
        if (const std::uintptr_t ui = Singleton(UiSlot()); ok && ui && ReadU32(ui + kUiFreezeBgCount, n))
            MgLog::info("Magelight: focus menu freeze -> {} (freeze count {})", frozen, n);
        return ok;
    }

    bool SetFocusMenuPause(bool pause) { return FlipFocusFlag(kFlagPausesGame, kUiPauseCount, pause); }

    // ── The engine's end of frame (Phase 8) ──────────────────────────────────
    //
    // BSGraphics::Renderer::Present(Renderer*) (AE id 2276834, found by our disassembly): it skips the frame when the
    // Renderer's first byte (skipNextPresent) is set, else calls renderWindow's swapchain Present with RendererData's
    // presentInterval, again while it answers DXGI_ERROR_WAS_STILL_DRAWING. Every frame the engine shows passes it (five
    // callers: the main loop's and the loading screens' among them), after the UI pass and before any Present hook, so
    // the host's engine-mode composite runs at its entry, ahead of the original. A MinHook detour on its entry, made
    // only when the prologue is the one disassembled: another mod's detour there turns engine mode off with a log line.

    namespace
    {
        constexpr RuntimeId kRendererPresentId{ 2276834, 2276834, 700869 };
        using RendererPresent_t = void (*)(void* renderer);
        RendererPresent_t s_rendererPresentNext = nullptr;

        void Hook_RendererPresent(void* renderer)
        {
            GameHost::OnEngineFrameEnd();
            s_rendererPresentNext(renderer);
        }
    }

    bool InstallEngineEndHook()
    {
        static bool s_installed = false;
        if (s_installed) return true;
        // push rbx; sub rsp, 20h; mov rbx, rcx; mov ecx, 1
        const std::uintptr_t fn = ResolveDetourTarget("BSGraphics::Renderer::Present", kRendererPresentId,
            { 0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xD9, 0xB9, 0x01, 0x00, 0x00, 0x00 });
        if (!fn) return false;
        const MH_STATUS init = MH_Initialize();
        if (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) {
            MgLog::error("Magelight: Fallout 4 seam: MinHook did not start ({}) - no engine end-of-frame hook", static_cast<int>(init));
            return false;
        }
        void* target = reinterpret_cast<void*>(fn);
        MH_STATUS st = MH_CreateHook(target, reinterpret_cast<void*>(&Hook_RendererPresent),
                                     reinterpret_cast<void**>(&s_rendererPresentNext));
        if (st == MH_OK) st = MH_EnableHook(target);
        if (st != MH_OK) {
            MgLog::error("Magelight: Fallout 4 seam: BSGraphics::Renderer::Present could not be hooked ({})", static_cast<int>(st));
            return false;
        }
        s_installed = true;
        MgLog::info("Magelight: Fallout 4 seam: the engine's end of frame is BSGraphics::Renderer::Present (+{:#x})",
                    fn - REL::Module::get().base());
        return true;
    }

    // ── Controls and text entry (Phase 3: one input-enable layer, 0.5; the text-entry count, 0.8) ────────────
    //
    // Fallout 4 has no ToggleControls with a shared saved copy (invariant 6's Skyrim form): each client holds a layer
    // of BSInputEnableManager and a user event is on only while every layer has it on (0.5). Magelight takes one layer
    // the first time UI mode holds the controls and keeps it for the session (the release has no AE id). Its own layer
    // turns off only its own bits, so another mod's layer is untouched by construction, and the give-back turns on
    // exactly what the hold turned off. A save load sets every layer all-on (0.5), as ForceExitUIMode's give-back does.
    // The free camera's forced flags win over every layer, as Skyrim's free camera does: left alone.
    namespace
    {
        constexpr RuntimeId kInputEnableManagerId{ 4796297, 2689007, 781703 };
        constexpr RuntimeId kAllocateNewLayerId{ 2268244, 2268244, 537494 };
        constexpr RuntimeId kEnableUserEventId{ 2268263, 2268263, 1432984 };
        constexpr std::uint32_t kSenderMenu = 2;      // SENDER_ID::kMenu
        constexpr std::uint32_t kLayerPool = 100;     // the manager's layers, made at startup (0.5)

        // USER_EVENT_FLAG (alandtse): Movement 0x1, Looking 0x2, Activate 0x4, Menu 0x8, Console 0x10, POVSwitch 0x20,
        // Fighting 0x40, Sneaking 0x80, MainFour 0x100 (the Pip-Boy), WheelZoom 0x200, Jumping 0x400, VATS 0x800.
        // Console is left on: it does not gate the console key (0.5), which the keyboard mute keeps from the game.
        constexpr std::uint32_t kHeldEvents = 0x1 | 0x2 | 0x4 | 0x8 | 0x20 | 0x80 | 0x100 | 0x200 | 0x400 | 0x800;
        constexpr std::uint32_t kFighting = 0x40;

        using AllocateNewLayer_t = bool (*)(void* mgr, std::uintptr_t* layer, const char* debugName);
        using EnableUserEvent_t = bool (*)(void* mgr, std::uint32_t layerId, std::uint32_t flags, bool enable,
                                           std::uint32_t sender);

        struct ControlsApi
        {
            std::uintptr_t managerSlot = 0;
            AllocateNewLayer_t allocate = nullptr;
            EnableUserEvent_t enableUser = nullptr;
            bool ok = false;
        };

        const ControlsApi& Controls()
        {
            static const ControlsApi s_api = [] {
                ControlsApi a;
                a.managerSlot = Resolve("BSInputEnableManager", ForRuntime(kInputEnableManagerId));
                a.allocate = reinterpret_cast<AllocateNewLayer_t>(ResolveCode("BSInputEnableManager::AllocateNewLayer",
                    kAllocateNewLayerId, { 0x4C, 0x8B, 0xDC, 0x49, 0x89, 0x5B, 0x08, 0x4D, 0x89, 0x43, 0x18, 0x57 }));
                a.enableUser = reinterpret_cast<EnableUserEvent_t>(ResolveCode("BSInputEnableManager::EnableUserEvent",
                    kEnableUserEventId, { 0x4C, 0x8B, 0xDC, 0x49, 0x89, 0x5B, 0x08, 0x45, 0x88, 0x4B, 0x20, 0x45, 0x89, 0x43, 0x18 }));
                a.ok = a.managerSlot && a.allocate && a.enableUser;
                if (!a.ok) MgLog::error("Magelight: Fallout 4 seam: the input-enable layer is unavailable - game controls stay on in UI mode");
                return a;
            }();
            return s_api;
        }

        std::uintptr_t s_layer = 0;             // BSTSmartPointer<BSInputEnableLayer>: the object (id +0, refCount +4)
        std::uint32_t s_layerId = UINT32_MAX;
        std::uint32_t s_taken = 0;              // the events this hold turned off on our layer. Game thread.

        bool TakeLayer(std::uintptr_t mgr) noexcept
        {
            if (s_layerId != UINT32_MAX) return true;
            static bool s_failed = false;
            if (s_failed) return false;
            bool ok = false;
            __try {
                ok = Controls().allocate(reinterpret_cast<void*>(mgr), &s_layer, "Magelight");
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                ok = false;
            }
            std::uint32_t id = UINT32_MAX;
            if (ok && s_layer) ReadU32(s_layer, id);
            if (!ok || id >= kLayerPool) {
                s_failed = true;
                MgLog::error("Magelight: Fallout 4 seam: no input-enable layer (allocate {}, id {}) - game controls stay on", ok, id);
                return false;
            }
            s_layerId = id;
            MgLog::info("Magelight: input-enable layer {} taken for UI mode", id);
            return true;
        }

        bool EnableUser(std::uintptr_t mgr, std::uint32_t flags, bool enable) noexcept
        {
            __try {
                return Controls().enableUser(reinterpret_cast<void*>(mgr), s_layerId, flags, enable, kSenderMenu);
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return false;
            }
        }
    }

    // Fighting always: the focus menu's context maps the mouse's buttons to its own events, but not the pad's triggers,
    // X and RB, which stay PrimaryAttack, SecondaryAttack, ReadyWeapon and Melee (2026-12-30).
    void SuspendControls(bool suspend, bool /*withFighting*/)
    {
        if (!Controls().ok) return;
        const std::uintptr_t mgr = Singleton(Controls().managerSlot);
        if (!mgr) return;
        if (suspend) {
            const std::uint32_t bits = kHeldEvents | kFighting;
            const std::uint32_t add = bits & ~s_taken;
            if (!add || !TakeLayer(mgr)) return;
            if (EnableUser(mgr, add, false)) s_taken |= add;
            else MgLog::warn("Magelight: input-enable layer {}: turning off 0x{:X} failed", s_layerId, add);
        } else if (s_taken) {
            const std::uint32_t give = s_taken;
            s_taken = 0;
            if (!EnableUser(mgr, give, true))
                MgLog::warn("Magelight: input-enable layer {}: turning 0x{:X} back on failed", s_layerId, give);
        }
    }

    bool ControlsWorkPending() { return false; }   // no shared copy to watch (0.5)
    void WatchControls() {}
    void ForgetControlCopies() {}
    void SetTextEntry(bool on)
    {
        const std::uintptr_t cm = ControlMapObject();
        if (!cm) return;
        __try {
            auto& count = *reinterpret_cast<std::uint8_t*>(cm + kTextEntryCount);
            if (on) {
                if (count < 0xFF) ++count;
            } else if (count > 0) {
                --count;
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
    std::string InputContextStackText() { return "none"; }

    // ── The game's cursor (Phase 3: CursorMenu 245579 slots 3 and 4, menuCanBeVisible; 0.4) ─────────────────

    // The game's cursor (0.4): CursorMenu is rebuilt on every open, and its sprite stops drawing when the menu cannot be
    // visible (menuCanBeVisible, IMenu +0x61). The engine skips a menu that cannot be visible with no Scaleform call, so
    // the byte is written in CursorMenu's AdvanceMovie (vtable 245579 slot 4, IMenu's own, not overridden), after the
    // game's advance, on whichever job thread advances it; the hide is applied again to each new CursorMenu.
    namespace
    {
        constexpr std::uint64_t kVtCursorMenuId = 245579;
        constexpr std::size_t kMenuCanBeVisible = 0x61;
        using AdvanceMovie_t = void (*)(void* menu, float dt, std::uint64_t time);
        AdvanceMovie_t s_origCursorAdvance = nullptr;
        std::atomic<std::uintptr_t> s_hiddenCursorMenu{ 0 };   // the CursorMenu we last hid (compared, never read)

        void SetMenuVisible(void* menu, bool visible) noexcept
        {
            __try {
                *(reinterpret_cast<std::uint8_t*>(menu) + kMenuCanBeVisible) = visible ? 1 : 0;
            } __except (EXCEPTION_EXECUTE_HANDLER) {
            }
        }

        void Hook_CursorAdvanceMovie(void* menu, float dt, std::uint64_t time)
        {
            s_origCursorAdvance(menu, dt, time);
            bool held = false;
            try {
                held = GameHost::CursorHeldByPage();
            } catch (...) {}
            const auto self = reinterpret_cast<std::uintptr_t>(menu);
            if (held) {
                SetMenuVisible(menu, false);
                s_hiddenCursorMenu.store(self);
            } else if (s_hiddenCursorMenu.load() == self) {
                SetMenuVisible(menu, true);   // only a menu we hid is shown again
                s_hiddenCursorMenu.store(0);
            }
        }
    }

    bool InstallCursorHide()
    {
        if (s_origCursorAdvance) return true;
        const std::uintptr_t vt = Resolve("CursorMenu vtable", kVtCursorMenuId);
        const std::uintptr_t advance = Resolve("IMenu::AdvanceMovie", kIMenuAdvanceMovieId);
        if (!vt || !SlotIs("CursorMenu vtable", vt, 4, advance)) return false;
        return HookSlot(vt, 4, reinterpret_cast<void*>(&Hook_CursorAdvanceMovie), s_origCursorAdvance);
    }
    bool InstallCursorDrawSkip() { return false; }
    bool InstallCursorPin() { return false; }
    bool CursorHiddenInAdvance() { return s_origCursorAdvance != nullptr; }
    void MarkCursorMovieStale() {}
    void HideVanillaCursor(bool) {}
    const void* HiddenCursorMovie() { return reinterpret_cast<const void*>(s_hiddenCursorMenu.load()); }

    std::string DescribeCursorSprite(bool* shows, const void** movie)
    {
        if (shows) *shows = false;
        if (movie) *movie = nullptr;
        return s_origCursorAdvance ? "hidden in CursorMenu's update (menuCanBeVisible)" : "not hidden";
    }


    // ── Input (Phase 3: the receivers' hooks and MenuCursor; the keyboard mute; the pad, Phase 5) ──────
    //
    // Fallout 4 has no event source on the device manager (0.3): each frame it hands one InputEvent queue to each
    // receiver's PerformInputProcessing (vtable slot 0): the poll, then PlayerControls, then MenuControls > UI (0.3f).
    // The pad stage runs inside the first of the two calls after a poll, before it (EventPool::PadStageRound): ahead of
    // every game handler, F4SE's too, as Skyrim's prepended sink. The main stage runs after PlayerControls' call, as Skyrim's appended sink (after the
    // game's own handling), or after MenuControls' while no world exists (EventPool::MainStageRound). Both on whichever thread the input job lands on (0.3: job threads in game, main in menus).

    namespace
    {
        constexpr RuntimeId kMenuCursorId{ 4803837, 2696546, 695696 };       // MenuCursor*, 0.4
        constexpr std::size_t kCursorPosX = 0x24, kCursorPosY = 0x28;   // int32, back-buffer pixels (0.4: max 3440,1440)
        constexpr std::uint64_t kVtMenuControlsId = 897854;       // receiver at +0x00, 0.3 (hooked there)
        constexpr std::uint64_t kVtPlayerControlsId = 1410640;    // receiver at +0x00, 0.3 (hooked there)

        // InputEvent (alandtse's layout, read in 0.3): device +0x08, type +0x10, next +0x18. IDEvent: user event name
        // +0x28 (BSFixedString), idCode +0x30. ButtonEvent: value +0x38, heldDownSecs +0x3C. MouseMoveEvent: dx +0x38,
        // dy +0x3C. ThumbstickEvent: x +0x38, y +0x3C (floats), its idCode the stick. A key's idCode is the Windows
        // virtual key (0.3), not a DirectInput scancode as on Skyrim; a pad button's is its XInput mask, a trigger's 9
        // or 10 (0.3e).
        constexpr std::size_t kEvDevice = 0x08, kEvType = 0x10, kEvNext = 0x18, kEvUserEvent = 0x28, kEvId = 0x30,
                              kEvValue = 0x38, kEvHeld = 0x3C;
        constexpr std::uint32_t kEvButton = 0, kEvMouseMove = 1, kEvThumbstick = 4;
        constexpr std::uint32_t kDevKeyboard = 0, kDevMouse = 1, kDevGamepad = 2;
        constexpr std::uint32_t kLeftStickId = 0xB, kRightStickId = 0xC;
        constexpr int kMaxEvents = 256;   // a longer chain is a wrong read, not a frame's input

        using Perform_t = void (*)(void* receiver, void* head);
        Perform_t s_origMenuControls = nullptr;
        Perform_t s_origPlayerControls = nullptr;

        // The host's key code: the DirectInput scancode, extended keys in the 0x80 range (PeekHotkey's rule).
        // MapVirtualKey does not mark the navigation keys extended (Page Up comes back as the keypad's 9, 0x49), so the
        // keys whose DirectInput code is in the 0x80 range are listed (the 2026-12-05 run: Page Up never matched).
        std::uint32_t ScancodeOfVirtualKey(std::uint32_t vk) noexcept
        {
            switch (vk) {
            case VK_PRIOR: return 0xC9;
            case VK_NEXT: return 0xD1;
            case VK_END: return 0xCF;
            case VK_HOME: return 0xC7;
            case VK_LEFT: return 0xCB;
            case VK_UP: return 0xC8;
            case VK_RIGHT: return 0xCD;
            case VK_DOWN: return 0xD0;
            case VK_INSERT: return 0xD2;
            case VK_DELETE: return 0xD3;
            case VK_DIVIDE: return 0xB5;
            case VK_RCONTROL: return 0x9D;
            case VK_RMENU: return 0xB8;
            case VK_LWIN: return 0xDB;
            case VK_RWIN: return 0xDC;
            case VK_APPS: return 0xDD;
            case VK_SNAPSHOT: return 0xB7;
            case VK_NUMLOCK: return 0x45;
            case VK_PAUSE: return 0xC5;
            default: break;
            }
            const UINT sc = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC_EX);
            if (!sc) return 0;
            return (sc & 0xFF) | (((sc >> 8) == 0xE0 || (sc >> 8) == 0xE1) ? 0x80u : 0u);
        }

        MouseButton MouseButtonOf(std::uint32_t id) noexcept
        {
            switch (id) {
            case 0: return MouseButton::kLeft;   // 0.3: the left button
            case 1: return MouseButton::kRight;
            case 2: return MouseButton::kMiddle;
            case 3: return MouseButton::kBack;
            case 4: return MouseButton::kForward;
            case 0x800: return MouseButton::kWheelUp;
            case 0x900: return MouseButton::kWheelDown;
            default: return MouseButton::kOther;
            }
        }

        struct RawEvent
        {
            std::uint32_t device = 0, type = UINT32_MAX, id = 0;
            float value = 0, held = 0;
            std::int32_t dx = 0, dy = 0;
            std::uintptr_t next = 0;
            char userEvent[48] = {};
        };

        bool ReadEvent(std::uintptr_t ev, RawEvent& out) noexcept
        {
            __try {
                out.device = *reinterpret_cast<const std::uint32_t*>(ev + kEvDevice);
                out.type = *reinterpret_cast<const std::uint32_t*>(ev + kEvType);
                out.next = *reinterpret_cast<const std::uintptr_t*>(ev + kEvNext);
                if (out.type == kEvButton || out.type == kEvThumbstick) {   // a stick: x and y
                    out.id = *reinterpret_cast<const std::uint32_t*>(ev + kEvId);
                    out.value = *reinterpret_cast<const float*>(ev + kEvValue);
                    out.held = *reinterpret_cast<const float*>(ev + kEvHeld);
                } else if (out.type == kEvMouseMove) {
                    out.dx = *reinterpret_cast<const std::int32_t*>(ev + kEvValue);
                    out.dy = *reinterpret_cast<const std::int32_t*>(ev + kEvHeld);
                }
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return false;
            }
            if (out.type == kEvButton) {
                std::uintptr_t entry = 0;
                if (ReadPtr(ev + kEvUserEvent, entry) && entry) ReadFixedString(entry, out.userEvent, sizeof(out.userEvent));
            }
            return true;
        }

        InputEvent Translate(const RawEvent& r)
        {
            InputEvent out;
            out.device = static_cast<int>(r.device);
            if (r.type == kEvButton) {
                out.value = r.value;
                out.held = r.held;
                out.down = r.value != 0.0f && r.held == 0.0f;
                out.up = r.value == 0.0f && r.held != 0.0f;
                out.pressed = r.value != 0.0f;
                out.userEvent = r.userEvent[0] ? r.userEvent : nullptr;
                if (r.device == kDevKeyboard) {
                    out.kind = InputEvent::Kind::kKey;
                    out.code = ScancodeOfVirtualKey(r.id);
                } else if (r.device == kDevMouse) {
                    out.kind = InputEvent::Kind::kMouseButton;
                    out.code = static_cast<std::uint32_t>(MouseButtonOf(r.id));
                } else if (r.device == kDevGamepad) {
                    out.kind = InputEvent::Kind::kPadButton;
                    out.code = Gamepad::ToSkseKeycode(Gamepad::FromXInputMask(r.id));
                }
            } else if (r.type == kEvThumbstick && r.device == kDevGamepad && (r.id == kLeftStickId || r.id == kRightStickId)) {
                out.kind = InputEvent::Kind::kPadStick;
                out.x = r.value;
                out.y = r.held;
                out.leftStick = r.id == kLeftStickId;
            } else if (r.type == kEvMouseMove) {
                out.kind = InputEvent::Kind::kMouseMove;
                out.dx = r.dx;
                out.dy = r.dy;
            }
            return out;
        }

        // Takes an event out of the batch: typed kNone (7), which no handler reads. Zeroed alone, an event still opened
        // the Pause Menu, and its release closed it (2026-12-05). It stays in the queue's list, and GiveBackEvents
        // returns its type at a later batch: the slot is one of a fixed pool, lost for good otherwise (EventPoolCore.h).
        EventPool::Ledger s_lentEvents;   // the input dispatch, one at a time
        EventPool::MainStageRound s_mainRound;   // as above
        EventPool::PadStageRound s_padRound;     // as above: the pad stage
        EventPool::PressOnce s_keyPresses;       // as above: the main stage's keyboard presses

        bool PressSeenBefore(std::uintptr_t ev, const RawEvent& r) noexcept
        {
            if (r.type != kEvButton || r.device != kDevKeyboard || r.value == 0.0f || r.held != 0.0f) return false;
            std::uint32_t time = 0;
            return ReadU32(ev + EventPool::kTime, time) && s_keyPresses.Repeated(time);
        }

        void DropEvent(std::uintptr_t ev, std::uint32_t type) noexcept
        {
            __try {
                s_lentEvents.Take(ev);
                if (type == kEvButton || type == kEvThumbstick) {
                    *reinterpret_cast<float*>(ev + kEvValue) = 0.0f;
                    *reinterpret_cast<float*>(ev + kEvHeld) = 0.0f;
                } else if (type == kEvMouseMove) {
                    *reinterpret_cast<std::int32_t*>(ev + kEvValue) = 0;
                    *reinterpret_cast<std::int32_t*>(ev + kEvHeld) = 0;
                }
            } __except (EXCEPTION_EXECUTE_HANDLER) {
            }
        }

        int GiveBackEvents(std::uintptr_t head) noexcept
        {
            __try {
                return s_lentEvents.GiveBack(head);
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return 0;
            }
        }

        // The pool holds 30 button events: a line past that many shows in a log that they come back.
        void NoteGivenBack(int n)
        {
            static int s_total = 0, s_next = 1;
            s_total += n;
            if (s_total < s_next) return;
            MgLog::info("Magelight: input - {} event(s) taken out so far, each slot given back to the game's pool", s_total);
            s_next = s_total < 30 ? 31 : s_total * 2;
        }

        ULONGLONG UnmutedAt() noexcept;

        // The pad (0.3e). The device manager polls a BSPCGamepadDeviceHandler, whose vtable has one id on all three
        // runtimes; it owns the pad's device (a BSPCGamepadDevice), which it makes on a connect and frees on the next
        // one. So the state is read right after its Poll, on the thread that polls, and never through a pointer kept.
        constexpr std::uint64_t kVtPadHandlerId = 503682, kVtPadDeviceId = 1194768;
        constexpr std::size_t kPadUserIndex = 0x0C, kPadConnected = 0xAC;   // both classes: IsConnected (slot 3) reads them
        constexpr std::size_t kPadPeer = 0xB0;          // the handler's device, and the device's handler
        constexpr std::size_t kPadXInput = 0xE4;        // BSPCGamepadDevice: XINPUT_GAMEPAD of the state last read
        using PadPoll_t = void (*)(void* handler, float dt);
        PadPoll_t s_origPadPoll = nullptr;
        std::uintptr_t s_padDeviceVtable = 0;           // set before the hook goes live
        std::atomic<bool> s_padHookFailed{ false };
        std::atomic<bool> s_padConnected{ false }, s_padStateRead{ false };
        std::atomic<std::uint32_t> s_padButtons{ 0 };   // buttons, then the two triggers
        std::atomic<std::uint64_t> s_padSticks{ 0 };    // lx, ly, rx, ry

        // Connected as the game's own IsConnected says; `state` when the device is the kind whose layout is known.
        bool ReadPad(std::uintptr_t handler, bool& state, std::uint32_t& buttons, std::uint64_t& sticks) noexcept
        {
            state = false;
            __try {
                if (!*reinterpret_cast<const std::uint8_t*>(handler + kPadConnected) ||
                    *reinterpret_cast<const std::int32_t*>(handler + kPadUserIndex) == -1)
                    return false;
                const auto device = *reinterpret_cast<const std::uintptr_t*>(handler + kPadPeer);
                if (!device) return false;
                if (*reinterpret_cast<const std::uintptr_t*>(device) == s_padDeviceVtable &&
                    *reinterpret_cast<const std::uintptr_t*>(device + kPadPeer) == handler) {
                    buttons = *reinterpret_cast<const std::uint32_t*>(device + kPadXInput);
                    sticks = *reinterpret_cast<const std::uint64_t*>(device + kPadXInput + 4);
                    state = true;
                }
                return true;
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                state = false;
                return false;
            }
        }

        Gamepad::PadSource s_padSource;   // the device poll, one at a time

        // Which handlers the game polls, each once: one on AE, two on OG (0.3e).
        void NotePadHandler(void* handler, bool connected) noexcept
        {
            static void* s_seen[4] = {};
            for (void*& h : s_seen) {
                if (h == handler) return;
                if (h) continue;
                h = handler;
                try {
                    MgLog::info("Magelight: gamepad handler {} polled ({:p}, {})", &h - s_seen + 1, handler,
                                connected ? "with a pad" : "no pad");
                } catch (...) {}
                return;
            }
        }

        void Hook_PadPoll(void* handler, float dt)
        {
            s_origPadPoll(handler, dt);
            s_padRound.Polled();
            bool state = false;
            std::uint32_t buttons = 0;
            std::uint64_t sticks = 0;
            const bool connected = ReadPad(reinterpret_cast<std::uintptr_t>(handler), state, buttons, sticks);
            NotePadHandler(handler, connected);
            if (!s_padSource.Polled(reinterpret_cast<std::uintptr_t>(handler), connected)) return;
            s_padButtons.store(buttons);
            s_padSticks.store(sticks);
            s_padStateRead.store(state);
            if (s_padConnected.exchange(connected) == connected) return;
            try {
                if (!connected) MgLog::info("Magelight: gamepad disconnected");
                else if (state) MgLog::info("Magelight: gamepad connected");
                else MgLog::warn("Magelight: gamepad connected, but its device is not the XInput one: a button held as a "
                                 "page opens is not known to be held");
            } catch (...) {}
        }

        // Once a session: the first pad button's press must be in the state read, or the layout is wrong on this
        // runtime (read from AE's code; NG and OG are encrypted on disk).
        void CheckPadState(const RawEvent& r)
        {
            static bool s_checked = false;   // the input dispatch, one at a time
            if (s_checked || r.type != kEvButton || r.device != kDevGamepad || r.value == 0.0f || r.held != 0.0f ||
                Gamepad::FromXInputMask(r.id) == Gamepad::Control::None || r.id == 9 || r.id == 10 || !s_padStateRead.load())
                return;
            s_checked = true;
            const std::uint32_t buttons = s_padButtons.load() & 0xFFFF;
            if (buttons & r.id) MgLog::info("Magelight: gamepad state read (button 0x{:X} in 0x{:X})", r.id, buttons);
            else MgLog::warn("Magelight: gamepad button 0x{:X} pressed, but the state read says 0x{:X}", r.id, buttons);
        }

        void InstallPadPoll()
        {
            s_padDeviceVtable = Resolve("BSPCGamepadDevice vtable", kVtPadDeviceId);
            const std::uintptr_t vt = Resolve("BSPCGamepadDeviceHandler vtable", kVtPadHandlerId);
            if (s_padDeviceVtable && vt && HookSlot(vt, 1, reinterpret_cast<void*>(&Hook_PadPoll), s_origPadPoll)) return;
            s_padHookFailed.store(true);
            MgLog::error("Magelight: Fallout 4 seam: the gamepad's poll could not be hooked - no gamepad on pages");
        }

        // The closing key (2026-12-05): a tap that ended before the device's Poll resumed was still emitted then, as a
        // press and a release ('Pause', the Pause Menu), so the "only the net change" of 0.3b does not always hold. A
        // keyboard press in the first kSwallowAfterMs after the mute ends is the close's own key (or one typed into the
        // page with it): it and its release are taken out of the queue before any receiver, in the pad stage.
        constexpr ULONGLONG kSwallowAfterMs = 300;
        std::atomic<std::uint64_t> s_swallowed[4] = {};   // virtual keys whose release is still to be taken out

        bool SwallowAfterUnmute(const RawEvent& r) noexcept
        {
            if (r.type != kEvButton || r.device != kDevKeyboard || r.id > 0xFF) return false;
            auto& word = s_swallowed[r.id >> 6];
            const std::uint64_t bit = std::uint64_t{ 1 } << (r.id & 63);
            const bool press = r.value != 0.0f && r.held == 0.0f;
            const ULONGLONG at = UnmutedAt();
            if (press && at && GetTickCount64() - at < kSwallowAfterMs) {
                word.fetch_or(bit);
                return true;
            }
            if (!(word.load() & bit)) return false;
            if (r.value == 0.0f) word.fetch_and(~bit);
            return true;
        }

        void RunStage(GameHost::InputStage stage, void* head) noexcept
        {
            try {
                GameTask::Scope pumpScope;   // posts from the host's handling go through the pump (MagelightGameTask.h)
                // The host may skip a batch (the pad stage with Magelight.json "gamepad" false); the closing key's
                // swallow after the mute is the seam's own and runs either way, or that key opens the Pause Menu.
                const bool hostBatch = GameHost::BeginInputBatch(stage, head == nullptr);
                const bool padStage = stage == GameHost::InputStage::kPad;
                if (!hostBatch && !padStage) return;
                auto ev = reinterpret_cast<std::uintptr_t>(head);
                for (int i = 0; ev && i < kMaxEvents; ++i) {
                    RawEvent r;
                    if (!ReadEvent(ev, r)) break;
                    if (!padStage && PressSeenBefore(ev, r)) { ev = r.next; continue; }
                    if (padStage) {
                        std::uint32_t time = 0;
                        if (ReadU32(ev + EventPool::kTime, time) && !s_padRound.Fresh(time)) { ev = r.next; continue; }
                        CheckPadState(r);
                    }
                    const bool swallow = padStage && SwallowAfterUnmute(r);
                    if (swallow || (hostBatch && GameHost::OnInputEvent(stage, Translate(r))))
                        DropEvent(ev, r.type);
                    ev = r.next;
                }
                if (hostBatch) GameHost::EndInputBatch(stage);
            } catch (...) {
            }
        }

        void Hook_MenuControlsPerform(void* receiver, void* head)
        {
            // Here and not in the pad stage: only an event from before MenuControls' own batch has been through both.
            if (const int n = GiveBackEvents(reinterpret_cast<std::uintptr_t>(head))) {
                try { NoteGivenBack(n); } catch (...) {}
            }
            if (s_padRound.BeforeMenuControls()) RunStage(GameHost::InputStage::kPad, head);
            s_origMenuControls(receiver, head);
            if (s_mainRound.AfterMenuControls()) RunStage(GameHost::InputStage::kMain, head);
        }

        void Hook_PlayerControlsPerform(void* receiver, void* head)
        {
            if (s_padRound.BeforePlayerControls()) {
                static bool s_noted = false;   // the input dispatch, one at a time
                if (!s_noted) {
                    s_noted = true;
                    try { MgLog::info("Magelight: input - PlayerControls comes first after a poll: the pad stage runs before it"); } catch (...) {}
                }
                RunStage(GameHost::InputStage::kPad, head);
            }
            s_origPlayerControls(receiver, head);
            if (s_mainRound.AfterPlayerControls()) RunStage(GameHost::InputStage::kMain, head);
        }

        std::uintptr_t MenuCursorObject() noexcept
        {
            static const std::uintptr_t s_slot = Resolve("MenuCursor", ForRuntime(kMenuCursorId));
            return Singleton(s_slot);
        }
    }

    bool CursorPosition(float& x, float& y)
    {
        const std::uintptr_t c = MenuCursorObject();
        std::uint32_t px = 0, py = 0;
        if (!c || !ReadU32(c + kCursorPosX, px) || !ReadU32(c + kCursorPosY, py)) return false;
        x = static_cast<float>(static_cast<std::int32_t>(px));
        y = static_cast<float>(static_cast<std::int32_t>(py));
        return true;
    }

    // MenuCursor does not move under the mouse while a page holds it (the hide stops its menu), so the host's cursor
    // runs on raw deltas at this scale throughout; 1.0 was a little slow (the 2026-12-06 run): doubled.
    float DefaultCursorDeltaScale() { return 2.0f; }
    bool CursorFollowsMouseUnderPage() { return false; }

    void SetCursorPosition(float x, float y)
    {
        const std::uintptr_t c = MenuCursorObject();
        if (!c) return;
        __try {
            *reinterpret_cast<std::int32_t*>(c + kCursorPosX) = static_cast<std::int32_t>(x);
            *reinterpret_cast<std::int32_t*>(c + kCursorPosY) = static_cast<std::int32_t>(y);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }

    int CursorShowCount() { return INT_MIN; }
    bool MouseIsBackground() { return false; }
    PadState ReadGamepad()
    {
        PadState s;
        s.connected = s_padConnected.load();
        if (!s.connected) return s;
        const std::uint32_t b = s_padButtons.load();
        const std::uint64_t t = s_padSticks.load();
        s.buttons = static_cast<std::uint16_t>(b);
        s.leftTrigger = static_cast<std::uint8_t>(b >> 16);
        s.rightTrigger = static_cast<std::uint8_t>(b >> 24);
        s.lx = static_cast<std::int16_t>(t);
        s.ly = static_cast<std::int16_t>(t >> 16);
        s.rx = static_cast<std::int16_t>(t >> 32);
        s.ry = static_cast<std::int16_t>(t >> 48);
        return s;
    }
    bool HasGamepadLayer() noexcept { return !s_padHookFailed.load(); }
    int FocusMenuDepth() noexcept { return kFo4FocusDepth; }

    bool InstallInput()
    {
        static bool s_installed = false;
        if (s_installed) return true;
        const std::uintptr_t menuControls = Resolve("MenuControls vtable", kVtMenuControlsId);
        const std::uintptr_t playerControls = Resolve("PlayerControls vtable", kVtPlayerControlsId);
        if (!menuControls || !playerControls) return false;
        // Both or neither: a slot left hooked by a half-done install would, at the next try, hand back our own hook
        // as the original and recurse on the first input batch. Each original is stored before its slot goes live
        // (the input job may already run), and a slot that already holds a hook of ours is refused.
        // (Another mod's hook in a slot is fine: we chain to it.)
        void* const menuHook = reinterpret_cast<void*>(&Hook_MenuControlsPerform);
        void* const playerHook = reinterpret_cast<void*>(&Hook_PlayerControlsPerform);
        std::uintptr_t menuRead = 0, playerRead = 0;
        if (!ReadPtr(menuControls, menuRead) || !ReadPtr(playerControls, playerRead)) return false;
        void* const menuOrig = reinterpret_cast<void*>(menuRead);
        void* const playerOrig = reinterpret_cast<void*>(playerRead);
        if (!menuOrig || !playerOrig || menuOrig == menuHook || menuOrig == playerHook || playerOrig == menuHook ||
            playerOrig == playerHook) {
            MgLog::error("Magelight: Fallout 4 seam: the input receivers' slot 0 is empty or already ours ({:p}, {:p}) "
                         "- no input stages", menuOrig, playerOrig);
            return false;
        }
        s_origMenuControls = reinterpret_cast<Perform_t>(menuOrig);
        s_origPlayerControls = reinterpret_cast<Perform_t>(playerOrig);
        // A slot that changed between the read and the write gets back what it held (nullptr: not written).
        if (void* const prev = PatchSlotRaw(menuControls, 0, menuHook); prev != menuOrig) {
            if (prev) PatchSlotRaw(menuControls, 0, prev);
            MgLog::error("Magelight: Fallout 4 seam: MenuControls could not be hooked - no input stages");
            return false;
        }
        if (void* const prev = PatchSlotRaw(playerControls, 0, playerHook); prev != playerOrig) {
            if (prev) PatchSlotRaw(playerControls, 0, prev);
            PatchSlotRaw(menuControls, 0, menuOrig);   // no half-installed stages
            MgLog::error("Magelight: Fallout 4 seam: PlayerControls could not be hooked - no input stages");
            return false;
        }
        s_installed = true;
        InstallPadPoll();
        MgLog::info("Magelight: input - the pad stage runs before the first receiver after a poll, the main stage after PlayerControls, "
                    "or after MenuControls while no world exists");
        return true;
    }

    // The keyboard mute (invariant 17; 0.3b). BSPCKeyboardDevice's Poll (vtable 553595 slot 1) turns the state the
    // window procedure buffered from WM_INPUT into button events; skipped, no keyboard event reaches any receiver,
    // while the state keeps updating, so the first Poll after emits only the net change. A key still down then would
    // arrive as a press (the Escape that closed a page opened the Pause Menu, 2026-12-05), so the skip goes on after
    // UI mode until no key is down, at most kMuteTailMs.
    namespace
    {
        constexpr std::uint64_t kVtKeyboardDeviceId = 553595;
        constexpr ULONGLONG kMuteTailMs = 1500;
        using Poll_t = void (*)(void* device, float dt);
        Poll_t s_origKeyboardPoll = nullptr;
        std::atomic<ULONGLONG> s_mutedUntil{ 0 };   // 0: no tail; else the tail's last moment
        std::atomic<bool> s_wasMuted{ false };
        std::atomic<ULONGLONG> s_unmutedAt{ 0 };    // when the mute last ended (SwallowAfterUnmute)

        bool AnyKeyDown() noexcept
        {
            for (int vk = 0x08; vk <= 0xFE; ++vk) {
                if (vk >= VK_OEM_ATTN && vk <= VK_OEM_BACKTAB) continue;   // Japanese mode keys: one of a pair stays down
                if (GetAsyncKeyState(vk) & 0x8000) return true;
            }
            return false;
        }

        bool PollSkipped() noexcept
        {
            bool muted = false;
            try {
                muted = GameHost::KeyboardMuted();
            } catch (...) {}
            if (muted) {
                s_wasMuted.store(true);
                return true;
            }
            const ULONGLONG now = GetTickCount64();
            if (s_wasMuted.exchange(false)) {
                s_mutedUntil.store(now + kMuteTailMs);
                s_unmutedAt.store(now);
            }
            const ULONGLONG until = s_mutedUntil.load();
            if (!until) return false;
            if (now < until && AnyKeyDown()) return true;
            s_mutedUntil.store(0);
            return false;
        }

        ULONGLONG UnmutedAt() noexcept { return s_unmutedAt.load(); }

        void Hook_KeyboardPoll(void* device, float dt)
        {
            if (PollSkipped()) return;
            s_origKeyboardPoll(device, dt);
            GameHost::OnUnmutedPoll();
        }
    }

    bool InstallKeyboardMute()
    {
        if (s_origKeyboardPoll) return true;
        const std::uintptr_t vt = Resolve("BSPCKeyboardDevice vtable", kVtKeyboardDeviceId);
        if (!vt) return false;
        return HookSlot(vt, 1, reinterpret_cast<void*>(&Hook_KeyboardPoll), s_origKeyboardPoll);
    }
}
