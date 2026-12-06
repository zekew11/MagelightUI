// NG spike (Phase 10b, Handoff.md "Next-Gen 1.10.984"): checks, read only, what the seam (src/GameFO4.cpp) relies on,
// on the runtime it runs in. Built for Next-Gen 1.10.984 and Anniversary 1.11.240: on AE it must find the seam's own
// AE ids, which is how the method itself is checked.
//
// At load (main thread): each code id's first bytes in memory (the NG exe's .text is Steam-DRM encrypted on disk, so
// this is where they can be read) against the prologue the seam checks on AE.
// 10 s after kGameDataReady (the main menu) and 5 s after each kPostLoadGame (in game), on a thread of its own:
//   - each singleton slot: the object's RTTI class (NG candidates from CommonLibF4 for UI, UIMessageQueue, ControlMap);
//   - a scan of the image's .data for pointers to (or objects of) the classes the seam reads, each hit with the id the
//     loaded Address Library gives its slot (the offset is logged; ids are mapped offline), to find the NG ids of BSScaleformManager, BSInputEnableManager and
//     MenuCursor (absent from the NG bin under every id known);
//   - the struct fields the seam reads: UI's menu stack (+0x190) and pause / freeze counts (+0x1E0 / +0x1EC),
//     ControlMap's text-entry count (+0x140), MenuCursor's position (+0x24 / +0x28), RendererData's window 0
//     swapchain (+0x58+0x18) and back-buffer view (+0x58+0x20+0x10).
// Every read is under SEH. Nothing is written, hooked or called in the game. Log: My Games\Fallout4\F4SE\MgSpikeNG.log.

#include "F4SE/F4SE.h"
#include "REL/REL.h"

#include <Windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <format>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace logger = F4SE::log;

namespace
{
	struct CodeId
	{
		const char*               what;
		std::uint64_t             id;
		std::vector<std::uint8_t> prologue;   // the seam's AE check
	};

	// The seam's ResolveCode calls (ids shared by AE and NG, or the NG candidate where noted).
	const std::vector<CodeId>& CodeIds()
	{
		static const std::vector<CodeId> s = {
			{ "MemoryManager getter (AE 4471522)", 4471522, { 0x40, 0x53, 0x48, 0x83, 0xEC, 0x20 } },
			{ "MemoryManager getter (NG candidate, CommonLibF4)", 2193197, { 0x40, 0x53, 0x48, 0x83, 0xEC, 0x20 } },
			{ "MemoryManager::Allocate", 2267872, { 0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x6C, 0x24, 0x18 } },
			{ "MemoryManager::Deallocate", 2267874, { 0x48, 0x85, 0xD2, 0x0F, 0x84 } },
			{ "SendHUDMessage::ShowHUDMessage", 2222440, { 0x48, 0x83, 0xEC, 0x58, 0xC6, 0x44, 0x24, 0x28, 0x00, 0x44, 0x88, 0x4C, 0x24, 0x20 } },
			{ "UIUtils::PlayMenuSound", 2249707, { 0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83, 0xEC, 0x50, 0x48, 0x8B, 0xD9 } },
			{ "UI::RegisterMenu", 2284766, { 0x48, 0x89, 0x5C, 0x24, 0x10, 0x56, 0x57, 0x41, 0x56, 0x48, 0x83, 0xEC, 0x40 } },
			{ "UIMessageQueue::AddMessage", 2284929, { 0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57 } },
			{ "BSScaleformManager::LoadMovie", 2287422, { 0x48, 0x8B, 0xC4, 0x4C, 0x89, 0x40, 0x18, 0x48, 0x89, 0x50, 0x10, 0x48, 0x89, 0x48, 0x08, 0x55 } },
			{ "IMenu::IMenu", 2287369, { 0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x33, 0xFF } },
			{ "IMenu::~IMenu", 2287370, { 0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x20 } },
			{ "IMenu deleting dtor (vtable slot 0)", 2287397, {} },
			{ "IMenu input dtor thunk", 2287396, { 0x48, 0x83, 0xE9, 0x10, 0xE9 } },
			{ "IMenu::ProcessMessage", 2287371, {} },
			{ "IMenu::AdvanceMovie", 2287372, {} },
			{ "BSFixedString(const char*)", 2268666, { 0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0xC7, 0x01, 0x00, 0x00, 0x00, 0x00 } },
			{ "~BSFixedString", 2268670, { 0xE9 } },
			{ "BSGraphics::Renderer::Present", 2276834, { 0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xD9, 0xB9, 0x01, 0x00, 0x00, 0x00 } },
			{ "BSInputEnableManager::AllocateNewLayer", 2268244, { 0x4C, 0x8B, 0xDC, 0x49, 0x89, 0x5B, 0x08, 0x4D, 0x89, 0x43, 0x18, 0x57 } },
			{ "BSInputEnableManager::EnableUserEvent", 2268263, { 0x4C, 0x8B, 0xDC, 0x49, 0x89, 0x5B, 0x08, 0x45, 0x88, 0x4B, 0x20, 0x45, 0x89, 0x43, 0x18 } },
			{ "VirtualMachine::DispatchMethodCall", 2315167, {} },
		};
		return s;
	}

	struct SlotId
	{
		const char*   what;
		std::uint64_t id;
	};
	// Singleton pointer slots: the seam's AE ids, and CommonLibF4's NG ids where it names one.
	constexpr SlotId kSlots[] = {
		{ "UI (AE)", 4796314 }, { "UI (NG candidate)", 2689028 },
		{ "UIMessageQueue (AE)", 4796377 }, { "UIMessageQueue (NG candidate)", 2689091 },
		{ "ControlMap (AE)", 4799307 }, { "ControlMap (NG candidate)", 2692014 },
		{ "BSScaleformManager (AE)", 4796889 }, { "BSInputEnableManager (AE)", 4796297 }, { "MenuCursor (AE)", 4803837 },
		{ "RendererData (shared)", 2704429 },
	};

	// The classes the scan looks for (decorated RTTI names).
	constexpr const char* kScanClasses[] = {
		".?AVBSScaleformManager@@", ".?AVBSInputEnableManager@@", ".?AVMenuCursor@@",
		".?AVUI@@", ".?AVUIMessageQueue@@", ".?AVControlMap@@",
	};

	std::uintptr_t g_base = 0, g_end = 0;
	std::uintptr_t g_dataBegin = 0, g_dataEnd = 0, g_rdataBegin = 0, g_rdataEnd = 0;
	std::atomic<int> g_pass{ 0 };
	std::mutex g_hitsLock;
	std::uintptr_t g_menuCursor = 0;   // the MenuCursor object the scan found (its slot's target, or in place)
	std::vector<std::pair<std::string, std::uintptr_t>> g_objects;   // class -> object in place (first hit), for the pointer search
	std::uintptr_t g_textBegin = 0, g_textEnd = 0;

	// ── Call sites: `mov rcx, [rip+d]` within 48 bytes before an E8 call to a target ──
	struct CallHit
	{
		int            target;
		std::uintptr_t slot;
	};
	int FindCalls(std::uintptr_t begin, std::uintptr_t end, const std::uintptr_t* targets, int nTargets, CallHit* out, int maxOut) noexcept
	{
		int n = 0;
		__try {
			const auto* b = reinterpret_cast<const std::uint8_t*>(begin);
			const std::size_t len = end - begin;
			for (std::size_t i = 64; i + 5 <= len && n < maxOut; ++i) {
				if (b[i] != 0xE8) continue;
				const std::int32_t rel = *reinterpret_cast<const std::int32_t*>(b + i + 1);
				const std::uintptr_t dest = begin + i + 5 + static_cast<std::intptr_t>(rel);
				int t = -1;
				for (int k = 0; k < nTargets; ++k) {
					if (targets[k] == dest) t = k;
				}
				if (t < 0) continue;
				for (std::size_t back = 7; back <= 48; ++back) {
					const std::size_t j = i - back;
					if (b[j] == 0x48 && b[j + 1] == 0x8B && b[j + 2] == 0x0D) {
						const std::int32_t d = *reinterpret_cast<const std::int32_t*>(b + j + 3);
						out[n++] = { t, begin + j + 7 + static_cast<std::intptr_t>(d) };
						break;
					}
				}
			}
		} __except (EXCEPTION_EXECUTE_HANDLER) {
			return -n - 1;
		}
		return n;
	}

	// ── SEH reads (no C++ objects in these frames) ───────────────────────────────────────────────────
	bool ReadQ(std::uintptr_t a, std::uintptr_t& out) noexcept
	{
		if (a < 0x10000) return false;
		__try {
			out = *reinterpret_cast<const std::uintptr_t*>(a);
			return true;
		} __except (EXCEPTION_EXECUTE_HANDLER) {
			return false;
		}
	}
	bool ReadU32(std::uintptr_t a, std::uint32_t& out) noexcept
	{
		if (a < 0x10000) return false;
		__try {
			out = *reinterpret_cast<const std::uint32_t*>(a);
			return true;
		} __except (EXCEPTION_EXECUTE_HANDLER) {
			return false;
		}
	}
	bool ReadBytes(std::uintptr_t a, std::uint8_t* out, std::size_t n) noexcept
	{
		__try {
			std::memcpy(out, reinterpret_cast<const void*>(a), n);
			return true;
		} __except (EXCEPTION_EXECUTE_HANDLER) {
			return false;
		}
	}

	bool InImage(std::uintptr_t a) { return a >= g_base && a < g_end; }
	bool InRdata(std::uintptr_t a) { return a >= g_rdataBegin && a < g_rdataEnd; }

	// The decorated class name of the RTTI behind a vtable, or "" when it is not one.
	std::string VtableClass(std::uintptr_t vt)
	{
		if (!InRdata(vt)) return {};
		std::uintptr_t col = 0;
		if (!ReadQ(vt - 8, col) || !InRdata(col)) return {};
		std::uint32_t sig = 0, td = 0;
		if (!ReadU32(col, sig) || sig != 1 || !ReadU32(col + 12, td)) return {};
		char name[128]{};
		if (!ReadBytes(g_base + td + 16, reinterpret_cast<std::uint8_t*>(name), sizeof(name) - 1)) return {};
		if (name[0] != '.' || name[1] != '?') return {};
		return name;
	}

	// The class of the object a pointer points to.
	std::string ObjectClass(std::uintptr_t obj)
	{
		std::uintptr_t vt = 0;
		return ReadQ(obj, vt) ? VtableClass(vt) : std::string{};
	}

	std::optional<std::uintptr_t> Resolve(std::uint64_t id)
	{
		if (const auto off = REL::IDDB::get().try_id2offset(id)) return g_base + *off;
		return std::nullopt;
	}

	std::string Hex(const std::uint8_t* b, std::size_t n)
	{
		std::string s;
		for (std::size_t i = 0; i < n; ++i) s += std::format("{:02X}", b[i]);
		return s;
	}

	void FindSections()
	{
		const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(g_base);
		const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(g_base + dos->e_lfanew);
		g_end = g_base + nt->OptionalHeader.SizeOfImage;
		const auto* sec = IMAGE_FIRST_SECTION(nt);
		for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++sec) {
			char name[9]{};
			std::memcpy(name, sec->Name, 8);
			const std::uintptr_t b = g_base + sec->VirtualAddress, e = b + sec->Misc.VirtualSize;
			if (!std::strcmp(name, ".data")) { g_dataBegin = b; g_dataEnd = e; }
			if (!std::strcmp(name, ".rdata")) { g_rdataBegin = b; g_rdataEnd = e; }
			if (!std::strcmp(name, ".text")) { g_textBegin = b; g_textEnd = e; }
			logger::info("  section {:8} +0x{:X} .. +0x{:X}", name, sec->VirtualAddress, sec->VirtualAddress + sec->Misc.VirtualSize);
		}
	}

	// ── At load: code ───────────────────────────────────────────────────────────────────────────────
	void CheckCode()
	{
		int pass = 0, fail = 0, absent = 0;
		for (const auto& c : CodeIds()) {
			const auto a = Resolve(c.id);
			if (!a) {
				logger::info("CODE {:52} id {:8} ABSENT", c.what, c.id);
				++absent;
				continue;
			}
			std::uint8_t b[24]{};
			ReadBytes(*a, b, sizeof(b));
			const char* verdict = "--  ";
			if (!c.prologue.empty()) {
				const bool ok = std::memcmp(b, c.prologue.data(), c.prologue.size()) == 0;
				verdict = ok ? "PASS" : "FAIL";
				ok ? ++pass : ++fail;
			}
			logger::info("CODE {:52} id {:8} +0x{:07X} {} {}", c.what, c.id, *a - g_base, verdict, Hex(b, sizeof(b)));
		}
		logger::info("CODE summary: {} pass, {} fail, {} absent (-- = no prologue to compare; bytes logged)", pass, fail, absent);
	}

	// ── Later: singletons, the scan, the fields ─────────────────────────────────────────────────────
	void CheckSlots()
	{
		for (const auto& s : kSlots) {
			const auto slot = Resolve(s.id);
			if (!slot) {
				logger::info("SLOT {:32} id {:8} ABSENT", s.what, s.id);
				continue;
			}
			std::uintptr_t obj = 0;
			ReadQ(*slot, obj);
			const auto cls = obj ? ObjectClass(obj) : std::string{};
			logger::info("SLOT {:32} id {:8} +0x{:07X} -> 0x{:X} {}", s.what, s.id, *slot - g_base, obj,
				obj ? (cls.empty() ? std::string("(no vtable / not RTTI)") : cls) : std::string("(null)"));
		}
	}

	void Scan()
	{
		int hits = 0;
		const auto t0 = std::chrono::steady_clock::now();
		for (std::uintptr_t a = g_dataBegin; a + 8 <= g_dataEnd; a += 8) {
			std::uintptr_t q = 0;
			if (!ReadQ(a, q) || q < 0x10000) continue;
			std::string cls;
			const char* how = nullptr;
			if (InRdata(q)) {
				cls = VtableClass(q);   // an object held in place
				how = "object in place";
			} else if (!InImage(q) && (q & 7) == 0 && q < 0x7FF000000000) {
				cls = ObjectClass(q);   // a pointer slot
				how = "pointer slot";
			}
			if (cls.empty()) continue;
			for (const char* want : kScanClasses) {
				if (cls == want) {
					logger::info("SCAN {:28} {:15} at +0x{:07X} (its id: map the offset offline)", cls, how, a - g_base);
					std::lock_guard lock(g_hitsLock);
					if (cls == ".?AVMenuCursor@@" && !g_menuCursor) g_menuCursor = InRdata(q) ? a : q;
					const std::uintptr_t obj = InRdata(q) ? a : q;
					bool seen = false;
					for (const auto& o : g_objects) seen = seen || o.first == cls;
					if (!seen) g_objects.emplace_back(cls, obj);
					++hits;
				}
			}
		}
		const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
		logger::info("SCAN done: {} hits in {} ms (.data +0x{:X} .. +0x{:X})", hits, ms, g_dataBegin - g_base, g_dataEnd - g_base);
	}

	// Pointer slots: qwords in .data that hold the address of an object the scan found, or of the objects the
	// UIMessageQueue / ControlMap candidates point to (no RTTI to scan for).
	std::uintptr_t SlotObject(std::uint64_t ngId, std::uint64_t aeId);
	void FindPointerSlots()
	{
		std::vector<std::pair<std::string, std::uintptr_t>> want;
		{
			std::lock_guard lock(g_hitsLock);
			want = g_objects;
		}
		if (const auto o = SlotObject(2689091, 4796377)) want.emplace_back("UIMessageQueue object (via its candidate slot)", o);
		if (const auto o = SlotObject(2692014, 4799307)) want.emplace_back("ControlMap object (via its candidate slot)", o);
		for (const auto& [cls, obj] : want) {
			int hits = 0;
			for (std::uintptr_t a = g_dataBegin; a + 8 <= g_dataEnd; a += 8) {
				std::uintptr_t q = 0;
				if (ReadQ(a, q) && q == obj) {
					logger::info("PTR  {:46} object +0x{:07X} <- slot at +0x{:07X}", cls, obj - g_base, a - g_base);
					++hits;
				}
			}
			if (!hits) logger::info("PTR  {:46} object +0x{:07X} <- no slot in .data", cls, obj - g_base);
		}
	}

	void FindCallSlots()
	{
		struct Fn
		{
			const char*   what;
			std::uint64_t id;
		};
		static constexpr Fn kFns[] = {
			{ "UI::RegisterMenu (rcx = UI)", 2284766 },
			{ "UIMessageQueue::AddMessage (rcx = queue)", 2284929 },
			{ "BSScaleformManager::LoadMovie (rcx = manager)", 2287422 },
			{ "BSInputEnableManager::AllocateNewLayer (rcx = manager)", 2268244 },
			{ "BSInputEnableManager::EnableUserEvent (rcx = manager)", 2268263 },
		};
		constexpr int kN = static_cast<int>(std::size(kFns));
		std::uintptr_t targets[kN]{};
		for (int k = 0; k < kN; ++k) targets[k] = Resolve(kFns[k].id).value_or(0);
		static CallHit hits[20000];
		const int n = FindCalls(g_textBegin, g_textEnd, targets, kN, hits, static_cast<int>(std::size(hits)));
		if (n < 0) logger::info("CALL the .text walk faulted after {} hits", -n - 1);
		const int count = n < 0 ? -n - 1 : n;
		for (int k = 0; k < kN; ++k) {
			std::map<std::uintptr_t, int> tally;
			int calls = 0;
			for (int i = 0; i < count; ++i) {
				if (hits[i].target == k) {
					++calls;
					if (hits[i].slot >= g_dataBegin && hits[i].slot < g_dataEnd) ++tally[hits[i].slot];
				}
			}
			std::vector<std::pair<int, std::uintptr_t>> top;
			for (const auto& [slot, c] : tally) top.emplace_back(c, slot);
			std::sort(top.rbegin(), top.rend());
			std::string line;
			for (std::size_t i = 0; i < top.size() && i < 3; ++i) line += std::format(" +0x{:07X} x{}", top[i].second - g_base, top[i].first);
			logger::info("CALL {:58} {} calls with a mov rcx,[rip+d] before;{}", kFns[k].what, calls, line.empty() ? " none" : line);
		}
	}

	std::uintptr_t SlotObject(std::uint64_t ngId, std::uint64_t aeId)
	{
		for (const auto id : { ngId, aeId }) {
			if (const auto slot = Resolve(id)) {
				std::uintptr_t obj = 0;
				if (ReadQ(*slot, obj) && obj) return obj;
			}
		}
		return 0;
	}

	void CheckFields()
	{
		if (const auto ui = SlotObject(2689028, 4796314)) {
			std::uintptr_t data = 0;
			std::uint32_t size = 0, pause = 0, freeze = 0;
			ReadQ(ui + 0x190, data);
			ReadU32(ui + 0x190 + 0x10, size);
			ReadU32(ui + 0x1E0, pause);
			ReadU32(ui + 0x1EC, freeze);
			logger::info("FIELD UI menu stack (+0x190): {} menus; pause count (+0x1E0) {}, freeze count (+0x1EC) {}", size, pause, freeze);
			for (std::uint32_t i = 0; i < size && i < 40 && data; ++i) {
				std::uintptr_t menu = 0;
				ReadQ(data + 8 * i, menu);
				logger::info("FIELD   menu {}: {}", i, menu ? ObjectClass(menu) : std::string("(null)"));
			}
		} else {
			logger::info("FIELD UI: no object");
		}
		if (const auto cm = SlotObject(2692014, 4799307)) {
			std::uint32_t v = 0;
			ReadU32(cm + 0x140, v);
			logger::info("FIELD ControlMap text-entry count (+0x140, low byte): {}", v & 0xFF);
		}
		std::uintptr_t cursor = 0;
		{
			std::lock_guard lock(g_hitsLock);
			cursor = g_menuCursor;
		}
		if (cursor) {
			std::uint32_t x = 0, y = 0;
			ReadU32(cursor + 0x24, x);
			ReadU32(cursor + 0x28, y);
			logger::info("FIELD MenuCursor 0x{:X} position (+0x24, +0x28): {}, {} (back-buffer pixels on AE)", cursor, x, y);
		} else {
			logger::info("FIELD MenuCursor: no scan hit");
		}
		if (const auto rd = SlotObject(2704429, 2704429)) {
			std::uintptr_t sc = 0, rtv = 0, scVt = 0, rtvVt = 0;
			ReadQ(rd + 0x58 + 0x18, sc);
			ReadQ(rd + 0x58 + 0x20 + 0x10, rtv);
			ReadQ(sc, scVt);
			ReadQ(rtv, rtvVt);
			auto module = [](std::uintptr_t a) {
				HMODULE m = nullptr;
				wchar_t path[MAX_PATH]{};
				if (a && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
							 reinterpret_cast<LPCWSTR>(a), &m) && GetModuleFileNameW(m, path, MAX_PATH)) {
					std::wstring w(path);
					const auto slash = w.find_last_of(L"\\/");
					std::string s;
					for (const auto ch : w.substr(slash + 1)) s += static_cast<char>(ch);
					return s;
				}
				return std::string("?");
			};
			logger::info("FIELD RendererData 0x{:X}: window 0 swapchain (+0x70) 0x{:X} vtable in {}; back-buffer view (+0x88) 0x{:X} vtable in {}",
				rd, sc, module(scVt), rtv, module(rtvVt));
		}
	}

	// In game: 40 s of the fields the player can move (the console raises text entry, the Pip-Boy pauses or not).
	void Watch()
	{
		logger::info("WATCH 40 s: open and close the console, then the Pip-Boy, then the Pause Menu");
		const auto ui = SlotObject(2689028, 4796314);
		const auto cm = SlotObject(2692014, 4799307);
		std::uint32_t last[3] = { 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF };
		for (int t = 0; t < 160; ++t) {
			std::uint32_t now[3]{};
			if (cm) ReadU32(cm + 0x140, now[0]);
			now[0] &= 0xFF;
			if (ui) {
				ReadU32(ui + 0x1E0, now[1]);
				ReadU32(ui + 0x190 + 0x10, now[2]);
			}
			if (std::memcmp(now, last, sizeof(now)) != 0) {
				std::string top;
				std::uintptr_t data = 0, menu = 0;
				if (ui && now[2] && ReadQ(ui + 0x190, data) && ReadQ(data + 8 * (now[2] - 1), menu)) top = ObjectClass(menu);
				logger::info("WATCH t={:5.2f}s text entry {}, pause count {}, {} menus, top {}", t * 0.25, now[0], now[1], now[2], top);
				std::memcpy(last, now, sizeof(now));
			}
			std::this_thread::sleep_for(std::chrono::milliseconds(250));
		}
		logger::info("WATCH done");
	}

	void Later(const char* when, int delaySeconds)
	{
		std::thread([when, delaySeconds] {
			std::this_thread::sleep_for(std::chrono::seconds(delaySeconds));
			const int n = ++g_pass;
			logger::info("=== pass {} ({}) ===", n, when);
			CheckSlots();
			if (n == 1 || n == 2) Scan();   // the main menu and the first load
			if (n == 1) {
				FindPointerSlots();
				FindCallSlots();
			}
			CheckFields();
			if (n == 2) Watch();
			logger::info("=== pass {} done ===", n);
		}).detach();
	}

	void OnMessage(F4SE::MessagingInterface::Message* m)
	{
		if (!m) return;
		if (m->type == F4SE::MessagingInterface::kGameDataReady && m->data) Later("main menu, 10 s after kGameDataReady", 10);
		if (m->type == F4SE::MessagingInterface::kPostLoadGame && m->data) Later("in game, 5 s after kPostLoadGame", 5);
	}
}

F4SE_EXPORT constinit auto F4SEPlugin_Version = []() noexcept {
	F4SE::PluginVersionData data{};
	data.PluginVersion({ 0, 2, 0, 0 });
	data.PluginName("MgSpikeNG");
	data.AuthorName("Magelight FO4 port");
	data.UsesAddressLibrary(true);
	data.UsesSigScanning(false);
	data.IsLayoutDependent(true);
	data.HasNoStructUse(false);
	data.CompatibleVersions({ F4SE::RUNTIME_1_10_984, F4SE::RUNTIME_1_11_240 });
	return data;
}();

F4SE_PLUGIN_LOAD(const F4SE::LoadInterface* a_f4se)
{
	F4SE::Init(a_f4se);
	const auto& module = REL::Module::get();
	g_base = module.base();
	logger::info("MgSpikeNG loaded: game {} F4SE {} IsAE={} base 0x{:X}", module.version().string(), a_f4se->F4SEVersion().string(),
		REL::Module::IsAE(), g_base);
	FindSections();
	CheckCode();
	if (const auto* messaging = F4SE::GetMessagingInterface()) messaging->RegisterListener(OnMessage);
	return true;
}
