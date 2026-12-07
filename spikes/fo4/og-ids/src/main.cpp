// OG spike (Phase 10c, Handoff.md "Old-Gen 1.10.163"): checks, read only, the Old-Gen candidates for the seam's
// addresses (src/GameFO4.cpp). The OG exe's .text is Steam-DRM encrypted on disk, so code is read here, in memory.
// Built against CommonLibF4 (NG ids only, which this spike never calls) and loaded by F4SE 0.6.23, which calls
// F4SEPlugin_Query then F4SEPlugin_Load (no F4SEPlugin_Version, no preload).
//
// At load (main thread):
//   - CODE: each candidate's first 48 bytes (compared offline with the AE function's), and the AE prologue the
//     seam checks where it is known;
//   - VREF: the functions that load IMenu's vtable or its input subobject's (`lea r, [rip+d]`): IMenu's ctor and
//     dtor, which no library names for OG;
//   - SIG: Renderer::Present's AE prologue anywhere in .text, with each hit's function start;
//   - VSLOT: the vtable slots the seam hooks or checks (VM 0x2C..0x30, keyboard Poll, the receivers, CursorMenu).
// 10 s after kGameDataReady and 5 s after each kPostLoadGame, on a thread of its own: SLOT (each singleton's RTTI),
// the .data SCAN for the seam's classes (the first two passes), CALL (the slot loaded before each call to the
// manager functions, the first pass), FIELD (UI's stack with each menu's name at IMenu +0x50, the pause / freeze
// counts, ControlMap's text entry, MenuCursor, RendererData's swapchain), and in the second pass WATCH.
// Every read is under SEH. Nothing is written, hooked or called in the game. Log: My Games\Fallout4\F4SE\MgSpikeOG.log.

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
		std::vector<std::uint8_t> prologue;   // the seam's AE check, where it is known
	};

	// OG candidates: CommonLibF4's OG ids (RelocationID's first, or a bare ID in a header it did not port), F4SE
	// 0.6.23's 1.10.163 offsets mapped through the OG bin, and the vtable slots' targets in the OG bin.
	const std::vector<CodeId>& CodeIds()
	{
		static const std::vector<CodeId> s = {
			{ "MemoryManager getter (CLF4 343176)", 343176, { 0x40, 0x53, 0x48, 0x83, 0xEC, 0x20 } },
			{ "MemoryManager::Allocate (CLF4 652767)", 652767, { 0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x6C, 0x24, 0x18 } },
			{ "MemoryManager::Deallocate (CLF4 1582181)", 1582181, { 0x48, 0x85, 0xD2, 0x0F, 0x84 } },
			{ "SendHUDMessage::ShowHUDMessage (CLF4 1163005)", 1163005, { 0x48, 0x83, 0xEC, 0x58, 0xC6, 0x44, 0x24, 0x28, 0x00, 0x44, 0x88, 0x4C, 0x24, 0x20 } },
			{ "UIUtils::PlayMenuSound (CLF4 1227993)", 1227993, { 0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83, 0xEC, 0x50, 0x48, 0x8B, 0xD9 } },
			{ "UI::RegisterMenu (CLF4, F4SE 1519575)", 1519575, { 0x48, 0x89, 0x5C, 0x24, 0x10, 0x56, 0x57, 0x41, 0x56, 0x48, 0x83, 0xEC, 0x40 } },
			{ "UIMessageQueue::AddMessage (CLF4 1182019)", 1182019, { 0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57 } },
			{ "BSScaleformManager::LoadMovie (CLF4, F4SE 1526234)", 1526234, { 0x48, 0x8B, 0xC4, 0x4C, 0x89, 0x40, 0x18, 0x48, 0x89, 0x50, 0x10, 0x48, 0x89, 0x48, 0x08, 0x55 } },
			{ "IMenu deleting dtor (vtable slot 0, 42932)", 42932, {} },
			{ "IMenu input dtor thunk (input slot 0, 505153)", 505153, { 0x48, 0x83, 0xE9, 0x10, 0xE9 } },
			{ "IMenu::ProcessMessage (slot 3, F4SE 819719)", 819719, {} },
			{ "IMenu::AdvanceMovie (slot 4, F4SE 1165196)", 1165196, {} },
			{ "BSFixedString(const char*) (F4SE 640273)", 640273, { 0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0xC7, 0x01, 0x00, 0x00, 0x00, 0x00 } },
			{ "BSStringPool release (F4SE, CLF4 1204430)", 1204430, {} },
			{ "BSInputEnableManager::AllocateNewLayer (CLF4 537494)", 537494, { 0x4C, 0x8B, 0xDC, 0x49, 0x89, 0x5B, 0x08, 0x4D, 0x89, 0x43, 0x18, 0x57 } },
			{ "BSInputEnableManager::EnableUserEvent (CLF4 1432984)", 1432984, { 0x4C, 0x8B, 0xDC, 0x49, 0x89, 0x5B, 0x08, 0x45, 0x88, 0x4B, 0x20, 0x45, 0x89, 0x43, 0x18 } },
			{ "VirtualMachine::DispatchMethodCall (slot 0x2E, 1392276)", 1392276, {} },
		};
		return s;
	}

	struct SlotId
	{
		const char*   what;
		std::uint64_t id;
	};
	constexpr SlotId kSlots[] = {
		{ "UI (CLF4, F4SE 548587)", 548587 }, { "UIMessageQueue (CLF4, F4SE 82123)", 82123 },
		{ "ControlMap (CLF4 325206)", 325206 }, { "BSScaleformManager (CLF4, F4SE 106578)", 106578 },
		{ "BSInputEnableManager (CLF4 781703)", 781703 }, { "MenuCursor (CLF4 695696)", 695696 },
		{ "RendererData (CLF4 1235449)", 1235449 },
	};
	constexpr std::uint64_t kOgUi = 548587, kOgControlMap = 325206, kOgMenuCursor = 695696, kOgRendererData = 1235449;

	// Vtables: the same ids on OG as on NG and AE (checked offline against the OG bin's RTTI).
	constexpr std::uint64_t kVtIMenu = 1345832, kVtIMenuInput = 986550, kVtVm = 614600, kVtKeyboard = 553595,
							kVtMenuControls = 897854, kVtPlayerControls = 1410640, kVtCursorMenu = 245579;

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


	// The start of the function holding a code address (its unwind entry, following chained entries back to the primary).
	std::uintptr_t FunctionStart(std::uintptr_t pc)
	{
		DWORD64 imageBase = 0;
		auto* rf = RtlLookupFunctionEntry(pc, &imageBase, nullptr);
		for (int guard = 0; rf && guard < 8; ++guard) {
			const auto* ui = reinterpret_cast<const std::uint8_t*>(imageBase + rf->UnwindData);
			if (!(ui[0] >> 3 & 0x4)) break;   // UNW_FLAG_CHAININFO
			const std::uint8_t codes = ui[2];
			auto* chained = reinterpret_cast<const RUNTIME_FUNCTION*>(ui + 4 + 2 * ((codes + 1) & ~1));
			rf = const_cast<RUNTIME_FUNCTION*>(chained);
		}
		return rf ? static_cast<std::uintptr_t>(imageBase + rf->BeginAddress) : 0;
	}

	// ── At load: code ───────────────────────────────────────────────────────────────────────────────
	void CheckCode()
	{
		int pass = 0, fail = 0, absent = 0;
		for (const auto& c : CodeIds()) {
			const auto a = Resolve(c.id);
			if (!a) {
				logger::info("CODE {:56} id {:8} ABSENT", c.what, c.id);
				++absent;
				continue;
			}
			std::uint8_t b[48]{};
			ReadBytes(*a, b, sizeof(b));
			const char* verdict = "--  ";
			if (!c.prologue.empty()) {
				const bool ok = std::memcmp(b, c.prologue.data(), c.prologue.size()) == 0;
				verdict = ok ? "PASS" : "DIFF";
				ok ? ++pass : ++fail;
			}
			logger::info("CODE {:56} id {:8} +0x{:07X} {} {}", c.what, c.id, *a - g_base, verdict, Hex(b, sizeof(b)));
		}
		logger::info("CODE summary: {} same prologue as AE, {} differ, {} absent (bytes logged for the offline compare)", pass, fail, absent);
	}

	// Each `lea r64, [rip+d]` in .text whose target is one of the vtables, with its function's start.
	void FindVtableRefs()
	{
		struct Vt
		{
			const char*   what;
			std::uint64_t id;
		};
		static constexpr Vt kVts[] = { { "IMenu", kVtIMenu }, { "IMenu input subobject", kVtIMenuInput } };
		for (const auto& v : kVts) {
			const auto vt = Resolve(v.id);
			if (!vt) continue;
			std::map<std::uintptr_t, int> fns;
			int refs = 0;
			for (std::uintptr_t a = g_textBegin; a + 7 <= g_textEnd; ++a) {
				std::uint8_t b[7];
				if (!ReadBytes(a, b, 7)) { a += 0xFFF; continue; }
				if ((b[0] != 0x48 && b[0] != 0x4C) || b[1] != 0x8D || (b[2] & 0xC7) != 0x05) continue;
				std::int32_t d;
				std::memcpy(&d, b + 3, 4);
				if (a + 7 + static_cast<std::intptr_t>(d) != *vt) continue;
				++refs;
				++fns[FunctionStart(a)];
			}
			logger::info("VREF {} vtable +0x{:07X}: {} lea refs in {} functions", v.what, *vt - g_base, refs, fns.size());
			for (const auto& [fn, n] : fns) {
				std::uint8_t b[32]{};
				if (fn) ReadBytes(fn, b, sizeof(b));
				logger::info("VREF   fn +0x{:07X} x{} {}", fn ? fn - g_base : 0, n, Hex(b, sizeof(b)));
			}
		}
	}

	// Renderer::Present's AE prologue (push rbx; sub rsp,20h; mov rbx,rcx; mov ecx,1) anywhere in .text.
	void FindPresent()
	{
		static constexpr std::uint8_t kSig[] = { 0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xD9, 0xB9, 0x01, 0x00, 0x00, 0x00 };
		int hits = 0;
		for (std::uintptr_t a = g_textBegin; a + sizeof(kSig) <= g_textEnd; ++a) {
			std::uint8_t b[sizeof(kSig)];
			if (!ReadBytes(a, b, sizeof(b))) { a += 0xFFF; continue; }
			if (std::memcmp(b, kSig, sizeof(kSig)) != 0) continue;
			std::uint8_t more[64]{};
			ReadBytes(a, more, sizeof(more));
			const auto fn = FunctionStart(a);
			logger::info("SIG  Present prologue at +0x{:07X} (function start +0x{:07X}) {}", a - g_base, fn ? fn - g_base : 0, Hex(more, sizeof(more)));
			if (++hits >= 20) break;
		}
		logger::info("SIG  Present prologue: {} hits", hits);
	}

	// The vtable slots the seam hooks or checks: each target's offset and first bytes.
	void DumpVtableSlots()
	{
		struct S
		{
			const char*   what;
			std::uint64_t vt;
			int           first, last;
		};
		static constexpr S kS[] = {
			{ "VirtualMachine", kVtVm, 0x2C, 0x30 }, { "BSPCKeyboardDevice (Poll = 1)", kVtKeyboard, 0, 2 },
			{ "MenuControls (receiver 0)", kVtMenuControls, 0, 1 }, { "PlayerControls (receiver 0)", kVtPlayerControls, 0, 1 },
			{ "CursorMenu (AdvanceMovie = 4)", kVtCursorMenu, 3, 4 }, { "IMenu", kVtIMenu, 0, 18 }, { "IMenu input", kVtIMenuInput, 0, 8 },
		};
		for (const auto& s : kS) {
			const auto vt = Resolve(s.vt);
			if (!vt) continue;
			logger::info("VSLOT {} vtable +0x{:07X} {}", s.what, *vt - g_base, VtableClass(*vt));
			for (int k = s.first; k <= s.last; ++k) {
				std::uintptr_t fn = 0;
				ReadQ(*vt + 8 * k, fn);
				std::uint8_t b[24]{};
				if (fn) ReadBytes(fn, b, sizeof(b));
				logger::info("VSLOT   [0x{:02X}] +0x{:07X} {}", k, fn ? fn - g_base : 0, Hex(b, sizeof(b)));
			}
		}
	}

	// ── Later: singletons, the scan, the calls, the fields ──────────────────────────────────────────
	std::uintptr_t SlotObject(std::uint64_t id)
	{
		if (const auto slot = Resolve(id)) {
			std::uintptr_t obj = 0;
			if (ReadQ(*slot, obj) && obj) return obj;
		}
		return 0;
	}

	void CheckSlots()
	{
		for (const auto& s : kSlots) {
			const auto slot = Resolve(s.id);
			if (!slot) {
				logger::info("SLOT {:40} id {:8} ABSENT", s.what, s.id);
				continue;
			}
			std::uintptr_t obj = 0;
			ReadQ(*slot, obj);
			const auto cls = obj ? ObjectClass(obj) : std::string{};
			logger::info("SLOT {:40} id {:8} +0x{:07X} -> 0x{:X} {}", s.what, s.id, *slot - g_base, obj,
				obj ? (cls.empty() ? std::string("(no vtable / not RTTI)") : cls) : std::string("(null)"));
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
			{ "UI::RegisterMenu (rcx = UI)", 1519575 },
			{ "UIMessageQueue::AddMessage (rcx = queue)", 1182019 },
			{ "BSScaleformManager::LoadMovie (rcx = manager)", 1526234 },
			{ "BSInputEnableManager::AllocateNewLayer (rcx = manager)", 537494 },
			{ "BSInputEnableManager::EnableUserEvent (rcx = manager)", 1432984 },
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

	// A BSFixedString's text: the pool entry's string at +0x18 (the seam's ReadFixedString), here without its flags.
	std::string EntryText(std::uintptr_t entry)
	{
		char s[64]{};
		if (!entry || !ReadBytes(entry + 0x18, reinterpret_cast<std::uint8_t*>(s), sizeof(s) - 1)) return "?";
		for (char& c : s) {
			if (c && (c < 0x20 || c > 0x7E)) c = '?';
		}
		return s;
	}

	void CheckFields()
	{
		if (const auto ui = SlotObject(kOgUi)) {
			std::uintptr_t data = 0;
			std::uint32_t size = 0, pause = 0, freeze = 0;
			ReadQ(ui + 0x190, data);
			ReadU32(ui + 0x190 + 0x10, size);
			ReadU32(ui + 0x1E0, pause);
			ReadU32(ui + 0x1EC, freeze);
			logger::info("FIELD UI menu stack (+0x190): {} menus; pause count (+0x1E0) {}, freeze count (+0x1EC) {}", size, pause, freeze);
			for (std::uint32_t i = 0; i < size && i < 40 && data; ++i) {
				std::uintptr_t menu = 0, name = 0, movie = 0;
				std::uint32_t flags = 0, depth = 0;
				ReadQ(data + 8 * i, menu);
				if (menu) {
					ReadQ(menu + 0x50, name);
					ReadQ(menu + 0x40, movie);
					ReadU32(menu + 0x58, flags);
					ReadU32(menu + 0x60, depth);
				}
				logger::info("FIELD   menu {}: {} name (+0x50) '{}' movie (+0x40) 0x{:X}; +0x58 0x{:X}, +0x60 0x{:X}", i,
					menu ? ObjectClass(menu) : std::string("(null)"), EntryText(name), movie, flags, depth);
			}
		} else {
			logger::info("FIELD UI: no object");
		}
		if (const auto cm = SlotObject(kOgControlMap)) {
			std::uint32_t v = 0;
			ReadU32(cm + 0x140, v);
			logger::info("FIELD ControlMap text-entry count (+0x140, low byte): {}", v & 0xFF);
		}
		if (const auto cursor = SlotObject(kOgMenuCursor)) {
			std::uint32_t x = 0, y = 0;
			ReadU32(cursor + 0x24, x);
			ReadU32(cursor + 0x28, y);
			logger::info("FIELD MenuCursor 0x{:X} position (+0x24, +0x28): {}, {}", cursor, x, y);
		}
		if (const auto rd = SlotObject(kOgRendererData)) {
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

	// In game: 40 s of the fields the player can move.
	void Watch()
	{
		logger::info("WATCH 40 s: open and close the console, then the Pip-Boy, then the Pause Menu");
		const auto ui = SlotObject(kOgUi);
		const auto cm = SlotObject(kOgControlMap);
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
				std::uintptr_t data = 0, menu = 0, name = 0;
				if (ui && now[2] && ReadQ(ui + 0x190, data) && ReadQ(data + 8 * (now[2] - 1), menu)) {
					ReadQ(menu + 0x50, name);
					top = ObjectClass(menu) + " '" + EntryText(name) + "'";
				}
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
			if (n == 1 || n == 2) Scan();
			if (n == 1) FindCallSlots();
			CheckFields();
			if (n == 2) Watch();
			logger::info("=== pass {} done ===", n);
		}).detach();
	}

	void OnMessage(F4SE::MessagingInterface::Message* m)
	{
		if (!m) return;
		logger::info("message {} on thread {}", m->type, GetCurrentThreadId());
		if (m->type == F4SE::MessagingInterface::kGameDataReady && m->data) Later("main menu, 10 s after kGameDataReady", 10);
		if (m->type == F4SE::MessagingInterface::kPostLoadGame && m->data) Later("in game, 5 s after kPostLoadGame", 5);
	}
}

// F4SE 0.7.x reads this; 0.6.23 does not (CommonLibF4's Init reads the name and version from it).
F4SE_EXPORT constinit auto F4SEPlugin_Version = []() noexcept {
	F4SE::PluginVersionData data{};
	data.PluginVersion({ 0, 1, 0, 0 });
	data.PluginName("MgSpikeOG");
	data.AuthorName("Magelight FO4 port");
	data.UsesAddressLibrary(true);
	data.UsesSigScanning(false);
	data.IsLayoutDependent(true);
	data.HasNoStructUse(false);
	data.CompatibleVersions({ F4SE::RUNTIME_1_10_163 });
	return data;
}();

// F4SE 0.6.23 loads a plugin through this (0.7.x never calls it): runtime 1.10.163 only.
F4SE_EXPORT bool F4SEPlugin_Query(const F4SE::QueryInterface* a_f4se, F4SE::PluginInfo* a_info)
{
	a_info->infoVersion = F4SE::PluginInfo::kVersion;
	a_info->name = "MgSpikeOG";
	a_info->version = 1;
	return !a_f4se->IsEditor() && a_f4se->RuntimeVersion() == F4SE::RUNTIME_1_10_163;
}

F4SE_PLUGIN_LOAD(const F4SE::LoadInterface* a_f4se)
{
	F4SE::Init(a_f4se);
	const auto& module = REL::Module::get();
	g_base = module.base();
	logger::info("MgSpikeOG loaded: game {} F4SE {} base 0x{:X} thread {}", module.version().string(), a_f4se->F4SEVersion().string(),
		g_base, GetCurrentThreadId());
	FindSections();
	CheckCode();
	DumpVtableSlots();
	FindVtableRefs();
	FindPresent();
	if (const auto* messaging = F4SE::GetMessagingInterface()) messaging->RegisterListener(OnMessage);
	return true;
}
