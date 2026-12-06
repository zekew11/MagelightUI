// Phase 0.4 spike: menus and cursor on Fallout 4 AE 1.11.240 (PortingPlan.md 0.4, docs/FO4_RESEARCH.md).
//
// Registers an engine menu "MagelightFocus" whose movie is Interface/MagelightFocus.swf (a minimal
// ActionScript 3 SWF, spikes/fo4/0.4-menus/swf/make_swf.py), and lets the tester:
//   F7  open / close it, through UIMessageQueue::AddMessage (kShow 1 / kHide 3);
//   F8  cycle the flag set the next open uses (cursor, +dontHide, +pause, +pause+freezeBG,
//       +pause+freezePause, +assignCursor);
//   F11 cycle how CursorMenu is hidden while it is open (none, menuCanBeVisible = false at +0x61,
//       its movie's SetVisible(false), slot 9), applied after CursorMenu's own AdvanceMovie.
// It records CursorMenu's messages and advances, the menu stack, UI's mode / pause / freeze counters,
// MenuCursor's fields, and the Windows cursor (shown, clip, SetCursorPos / ShowCursor / ClipCursor).
//
// The menu object is built without CommonLibF4's IMenu (its inline functions carry Old-Gen ids):
// the game's IMenu constructor runs on our memory, then the object gets copies of the game's IMenu
// vtables (with their RTTI locators) with four slots of ours: the deleting destructor (primary and
// input subobject), ProcessMessage and AdvanceMovie, each forwarding to the game's. Throwaway.

#undef WINVER
#undef _WIN32_WINNT
#define WINVER 0x0A00
#define _WIN32_WINNT 0x0A00
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>

#include <malloc.h>

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "spike.h"

namespace
{
	mg::MenuSpikeConfig g_cfg{};

	void Log(const char* a_fmt, ...) noexcept
	{
		char line[1024];
		va_list args;
		va_start(args, a_fmt);
		std::vsnprintf(line, sizeof(line), a_fmt, args);
		va_end(args);
		if (g_cfg.log) {
			g_cfg.log(line);
		}
	}

	const char* MainTag() noexcept { return GetCurrentThreadId() == g_cfg.mainThreadId ? " MAIN" : ""; }

	// ---- guarded reads --------------------------------------------------------------------

	bool ReadPtr(std::uintptr_t a, std::uintptr_t* o) noexcept
	{
		__try { *o = *reinterpret_cast<const std::uintptr_t*>(a); return true; }
		__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
	}
	bool ReadU32(std::uintptr_t a, std::uint32_t* o) noexcept
	{
		__try { *o = *reinterpret_cast<const std::uint32_t*>(a); return true; }
		__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
	}
	bool ReadU16(std::uintptr_t a, std::uint16_t* o) noexcept
	{
		__try { *o = *reinterpret_cast<const std::uint16_t*>(a); return true; }
		__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
	}
	bool ReadU8(std::uintptr_t a, std::uint8_t* o) noexcept
	{
		__try { *o = *reinterpret_cast<const std::uint8_t*>(a); return true; }
		__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
	}
	bool CopyStr(std::uintptr_t a, char* o, std::size_t n) noexcept
	{
		__try {
			const char* s = reinterpret_cast<const char*>(a);
			std::size_t i = 0;
			for (; i + 1 < n && s[i]; ++i) {
				o[i] = s[i];
			}
			o[i] = '\0';
			return true;
		} __except (EXCEPTION_EXECUTE_HANDLER) {
			o[0] = '\0';
			return false;
		}
	}

	bool RttiShortName(std::uintptr_t a_object, char* a_out, std::size_t a_size) noexcept
	{
		__try {
			const auto vtable = *reinterpret_cast<const std::uintptr_t* const*>(a_object);
			const auto col = reinterpret_cast<const std::uint8_t*>(vtable[-1]);
			if (*reinterpret_cast<const std::uint32_t*>(col) != 1) {
				return false;
			}
			const char* name = reinterpret_cast<const char*>(g_cfg.base + *reinterpret_cast<const std::uint32_t*>(col + 0x0C) + 0x10);
			if (name[0] == '.' && name[1] == '?' && name[2] == 'A') {
				name += 4;
			}
			std::size_t i = 0;
			for (; i + 1 < a_size && name[i] && !(name[i] == '@' && name[i + 1] == '@'); ++i) {
				a_out[i] = name[i];
			}
			a_out[i] = '\0';
			return true;
		} __except (EXCEPTION_EXECUTE_HANDLER) {
			return false;
		}
	}

	// A BSFixedString field's text (see the 0.3 probe): entry at the field, shallow entries forward.
	void FixedString(std::uintptr_t a_field, char* a_out, std::size_t a_size) noexcept
	{
		a_out[0] = '\0';
		std::uintptr_t e = 0;
		if (!ReadPtr(a_field, &e) || !e) {
			return;
		}
		for (int hops = 0; hops < 8; ++hops) {
			std::uint16_t flags = 0;
			if (!ReadU16(e + 0x08, &flags)) {
				return;
			}
			if (!(flags & 0x4000)) {
				break;
			}
			if (!ReadPtr(e, &e) || !e) {
				return;
			}
		}
		CopyStr(e + 0x18, a_out, a_size);
	}

	std::uintptr_t Deref(std::uintptr_t a_global) noexcept
	{
		std::uintptr_t p = 0;
		return a_global && ReadPtr(a_global, &p) ? p : 0;
	}

	// The menu stack, bottom to top, each as RttiName or RttiName(menuName) when they differ, with
	// its depth and flags when a_detail.
	void DescribeMenus(char* a_out, std::size_t a_size, bool a_detail = false) noexcept
	{
		a_out[0] = '\0';
		const std::uintptr_t ui = Deref(g_cfg.uiSingleton);
		std::uintptr_t data = 0;
		std::uint32_t  size = 0;
		if (!ui || !ReadPtr(ui + 0x190, &data) || !ReadU32(ui + 0x1A0, &size) || size > 24) {
			std::snprintf(a_out, a_size, "[?]");
			return;
		}
		std::size_t used = 0;
		auto put = [&](const char* t) {
			const auto n = std::strlen(t);
			if (used + n + 1 < a_size) {
				std::memcpy(a_out + used, t, n);
				used += n;
				a_out[used] = '\0';
			}
		};
		put("[");
		for (std::uint32_t i = 0; i < size; ++i) {
			std::uintptr_t menu = 0;
			char rtti[64] = "?", name[64] = "";
			if (ReadPtr(data + i * 8, &menu) && menu) {
				RttiShortName(menu, rtti, sizeof(rtti));
				FixedString(menu + 0x50, name, sizeof(name));
			}
			if (i) {
				put(" > ");
			}
			put(name[0] && std::strcmp(name, rtti) != 0 ? name : rtti);
			if (a_detail && menu) {
				std::uint32_t flags = 0;
				std::uint8_t  depth = 0;
				std::uint32_t ctx = 0;
				ReadU32(menu + 0x58, &flags);
				ReadU8(menu + 0x64, &depth);
				ReadU32(menu + 0x68, &ctx);
				char d[64];
				std::snprintf(d, sizeof(d), "{d%u f0x%X c%u}", depth, flags, ctx);
				put(d);
			}
		}
		put("]");
	}

	bool PatchPointer(void** a_slot, void* a_hook, void** a_orig) noexcept
	{
		DWORD old = 0;
		if (!VirtualProtect(a_slot, sizeof(void*), PAGE_EXECUTE_READWRITE, &old)) {
			return false;
		}
		if (a_orig) {
			*a_orig = *a_slot;
		}
		InterlockedExchangePointer(a_slot, a_hook);
		VirtualProtect(a_slot, sizeof(void*), old, &old);
		return true;
	}

	void** FindImport(const char* a_dll, const char* a_name) noexcept
	{
		const auto base = reinterpret_cast<std::uint8_t*>(g_cfg.base);
		const auto dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
		const auto nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
		const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
		for (auto imp = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); imp->Name; ++imp) {
			if (_stricmp(reinterpret_cast<const char*>(base + imp->Name), a_dll) != 0) {
				continue;
			}
			auto names = reinterpret_cast<IMAGE_THUNK_DATA64*>(base + imp->OriginalFirstThunk);
			auto slots = reinterpret_cast<IMAGE_THUNK_DATA64*>(base + imp->FirstThunk);
			for (; names->u1.AddressOfData; ++names, ++slots) {
				if (IMAGE_SNAP_BY_ORDINAL64(names->u1.Ordinal)) {
					continue;
				}
				const auto ibn = reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData);
				if (std::strcmp(reinterpret_cast<const char*>(ibn->Name), a_name) == 0) {
					return reinterpret_cast<void**>(&slots->u1.Function);
				}
			}
		}
		return nullptr;
	}

	// ---- game calls ---------------------------------------------------------------------------

	using Create_t = void* (*)(const void* a_message);
	using RegisterMenu_t = void (*)(void* a_ui, const char* a_name, Create_t a_create, void (*a_staticUpdate)());
	using AddMessage_t = void (*)(void* a_queue, const void* a_menuName, std::uint32_t a_type);
	using LoadMovie_t = bool (*)(void* a_mgr, void* a_menu, void* a_movieField, const char* a_name, const char* a_objPath,
		std::uint32_t a_scaleMode, float a_backgroundAlpha, bool a_unknown);
	using Ctor_t = void* (*)(void*);
	using Dtor_t = void (*)(void*);
	using FixedCtor_t = void* (*)(void*, const char*);
	using ProcessMessage_t = std::uint32_t (*)(void*, void*);
	using AdvanceMovie_t = void (*)(void*, float, std::uint64_t);
	using MovieSetVisible_t = void (*)(void*, bool);
	using MovieGetVisible_t = bool (*)(void*);

	constexpr const char* kMenuName = "MagelightFocus";
	constexpr std::uint32_t kShow = 1, kHide = 3;

	// UI_MENU_FLAGS (alandtse's enum; the bits are checked against the game's menus in the log).
	constexpr std::uint32_t kPausesGame = 1u << 0, kUsesCursor = 1u << 2, kUsesMenuContext = 1u << 3,
							kFreezeFrameBackground = 1u << 5, kDontHideCursorWhenTopmost = 1u << 14,
							kAssignCursorToRenderer = 1u << 16, kAllowSaving = 1u << 11, kFreezeFramePause = 1u << 24;
	constexpr std::uint32_t kBase = kUsesCursor | kUsesMenuContext | kAllowSaving;
	struct Variant
	{
		const char*   name;
		std::uint32_t flags;
	};
	constexpr Variant kVariants[] = {
		{ "cursor", kBase },
		{ "cursor+dontHide", kBase | kDontHideCursorWhenTopmost },
		{ "pause", kBase | kPausesGame },
		{ "pause+freezeBG", kBase | kPausesGame | kFreezeFrameBackground },
		{ "pause+freezePause", kBase | kPausesGame | kFreezeFramePause },
		{ "cursor+assign", kBase | kAssignCursorToRenderer },
	};
	constexpr int kVariantCount = static_cast<int>(sizeof(kVariants) / sizeof(kVariants[0]));
	constexpr std::uint8_t  kDepth = 18;        // kDebug: over the game's menus, under the console (19) and cursor (20)
	constexpr std::uint32_t kInputContext = 1;  // kBasicMenuNav

	std::atomic<int>  g_variant{ 0 };
	std::atomic<int>  g_hideMode{ 0 };
	const char*       kHideNames[3] = { "none", "menuCanBeVisible=false", "movie SetVisible(false)" };
	std::atomic<bool> g_registered{ false };
	std::atomic<bool> g_open{ false };  // between our menu's kShow and kHide
	std::atomic<std::uintptr_t> g_menu{ 0 };

	// our vtables: [0] = the game's RTTI locator, then the slots
	constexpr int kPrimarySlots = 19;  // IMenu 0x00..0x12
	constexpr int kInputSlots = 9;     // BSInputEventUser 0x00..0x08
	void* g_vt[1 + kPrimarySlots]{};
	void* g_vtInput[1 + kInputSlots]{};

	void* MakeFixedString(void* a_storage, const char* a_text) noexcept
	{
		*static_cast<void**>(a_storage) = nullptr;
		return reinterpret_cast<FixedCtor_t>(g_cfg.fixedStringCtor)(a_storage, a_text);
	}
	void FreeFixedString(void* a_storage) noexcept { reinterpret_cast<Dtor_t>(g_cfg.fixedStringDtor)(a_storage); }

	bool QueueMessage(std::uint32_t a_type) noexcept
	{
		const std::uintptr_t queue = Deref(g_cfg.uiMessageQueueSingleton);
		if (!queue) {
			Log("UIMessageQueue singleton is null");
			return false;
		}
		__try {
			alignas(8) unsigned char fs[8];
			MakeFixedString(fs, kMenuName);
			reinterpret_cast<AddMessage_t>(g_cfg.addMessage)(reinterpret_cast<void*>(queue), fs, a_type);
			FreeFixedString(fs);
			return true;
		} __except (EXCEPTION_EXECUTE_HANDLER) {
			Log("AddMessage FAULTED (code 0x%08lX)", GetExceptionCode());
			return false;
		}
	}

	void ApplyVariant(std::uintptr_t a_menu, const char* a_when) noexcept
	{
		const Variant& v = kVariants[g_variant.load()];
		__try {
			*reinterpret_cast<std::uint32_t*>(a_menu + 0x58) =
				(*reinterpret_cast<std::uint32_t*>(a_menu + 0x58) & 0x40u) | v.flags;  // keep kOnStack
			*reinterpret_cast<std::uint8_t*>(a_menu + 0x64) = kDepth;
			*reinterpret_cast<std::uint32_t*>(a_menu + 0x68) = kInputContext;
		} __except (EXCEPTION_EXECUTE_HANDLER) {
		}
		Log("our menu %p: flags set to '%s' 0x%X depth %u context %u (%s)", reinterpret_cast<void*>(a_menu), v.name, v.flags,
			kDepth, kInputContext, a_when);
	}

	// Logs each new thread a hook runs on (up to 32 per hook).
	void NoteThread(std::atomic<std::uint32_t> (&a_seen)[32], const char* a_what) noexcept
	{
		const DWORD tid = GetCurrentThreadId();
		for (auto& slot : a_seen) {
			std::uint32_t v = slot.load(std::memory_order_relaxed);
			if (v == tid) {
				return;
			}
			if (v == 0 && slot.compare_exchange_strong(v, tid)) {
				Log("%s: NEW THREAD %lu%s", a_what, tid, MainTag());
				return;
			}
			if (v == tid) {
				return;
			}
		}
	}

	// ---- our menu's slots ------------------------------------------------------------------------

	void* OurDestroy(void* a_this, std::uint32_t a_flags) noexcept
	{
		Log("our menu %p: destructor (flags %u) thread %lu%s", a_this, a_flags, GetCurrentThreadId(), MainTag());
		g_menu.store(0);
		g_open.store(false);
		reinterpret_cast<Dtor_t>(g_cfg.imenuDtor)(a_this);
		if (a_flags & 1) {
			_aligned_free(a_this);
		}
		return a_this;
	}
	void* OurDestroyFromInput(void* a_input, std::uint32_t a_flags) noexcept
	{
		return OurDestroy(static_cast<char*>(a_input) - 0x10, a_flags);
	}

	std::atomic<std::uint32_t> g_messageThreads[32]{};
	std::uint32_t OurProcessMessage(void* a_this, void* a_message) noexcept
	{
		NoteThread(g_messageThreads, "our menu ProcessMessage");
		std::uint32_t type = 0xFFFFFFFF;
		ReadU32(reinterpret_cast<std::uintptr_t>(a_message) + 0x10, &type);
		const auto menu = reinterpret_cast<std::uintptr_t>(a_this);
		if (type == kShow) {
			ApplyVariant(menu, "kShow");
		}
		const std::uint32_t r = reinterpret_cast<ProcessMessage_t>(g_cfg.imenuProcessMessage)(a_this, a_message);
		if (type == kShow) {
			g_open.store(true);
		} else if (type == kHide) {
			g_open.store(false);
		}
		if (type == 5) {
			return r;  // kScaleformEvent: many per second, not logged
		}
		char name[64], menus[512];
		FixedString(menu + 0x50, name, sizeof(name));
		DescribeMenus(menus, sizeof(menus));
		Log("our menu: ProcessMessage type %u -> %u (menuName '%s') thread %lu%s %s", type, r, name, GetCurrentThreadId(),
			MainTag(), menus);
		return r;
	}

	std::atomic<std::uint64_t> g_ourAdvances{ 0 };
	std::atomic<std::uint32_t> g_ourAdvanceThreads[32]{};
	void OurAdvanceMovie(void* a_this, float a_dt, std::uint64_t a_time) noexcept
	{
		g_ourAdvances.fetch_add(1);
		NoteThread(g_ourAdvanceThreads, "our menu AdvanceMovie");
		reinterpret_cast<AdvanceMovie_t>(g_cfg.imenuAdvanceMovie)(a_this, a_dt, a_time);
	}

	void* CreateOurMenu(const void* a_message) noexcept
	{
		(void)a_message;
		void* mem = _aligned_malloc(0x80, 16);
		if (!mem) {
			return nullptr;
		}
		std::memset(mem, 0, 0x80);
		const auto menu = reinterpret_cast<std::uintptr_t>(mem);
		bool loaded = false;
		__try {
			reinterpret_cast<Ctor_t>(g_cfg.imenuCtor)(mem);
			*reinterpret_cast<void**>(menu) = &g_vt[1];
			*reinterpret_cast<void**>(menu + 0x10) = &g_vtInput[1];
			const std::uintptr_t mgr = Deref(g_cfg.scaleformManagerSingleton);
			loaded = mgr && reinterpret_cast<LoadMovie_t>(g_cfg.loadMovie)(reinterpret_cast<void*>(mgr), mem,
								reinterpret_cast<void*>(menu + 0x40), kMenuName, "root1", 1 /* kShowAll */, 0.0f, false);
		} __except (EXCEPTION_EXECUTE_HANDLER) {
			Log("CreateOurMenu FAULTED (code 0x%08lX)", GetExceptionCode());
		}
		std::uintptr_t movie = 0;
		ReadPtr(menu + 0x40, &movie);
		std::uint32_t refs = 0;
		ReadU32(menu + 0x08, &refs);
		Log("CreateOurMenu %p thread %lu%s: LoadMovie -> %d, movie %p, refcount %u", mem, GetCurrentThreadId(), MainTag(),
			loaded, reinterpret_cast<void*>(movie), refs);
		ApplyVariant(menu, "create");
		g_menu.store(menu);
		return mem;
	}

	bool BuildVtables() noexcept
	{
		__try {
			const auto vt = reinterpret_cast<void* const*>(g_cfg.vtIMenu);
			const auto vti = reinterpret_cast<void* const*>(g_cfg.vtIMenuInput);
			for (int i = -1; i < kPrimarySlots; ++i) {
				g_vt[i + 1] = vt[i];
			}
			for (int i = -1; i < kInputSlots; ++i) {
				g_vtInput[i + 1] = vti[i];
			}
		} __except (EXCEPTION_EXECUTE_HANDLER) {
			return false;
		}
		g_vt[1 + 0] = reinterpret_cast<void*>(&OurDestroy);
		g_vt[1 + 3] = reinterpret_cast<void*>(&OurProcessMessage);
		g_vt[1 + 4] = reinterpret_cast<void*>(&OurAdvanceMovie);
		g_vtInput[1 + 0] = reinterpret_cast<void*>(&OurDestroyFromInput);
		return true;
	}

	bool RegisterOurMenu() noexcept
	{
		const std::uintptr_t ui = Deref(g_cfg.uiSingleton);
		if (!ui) {
			Log("RegisterMenu: UI singleton is null");
			return false;
		}
		__try {
			reinterpret_cast<RegisterMenu_t>(g_cfg.registerMenu)(reinterpret_cast<void*>(ui), kMenuName, &CreateOurMenu, nullptr);
		} __except (EXCEPTION_EXECUTE_HANDLER) {
			Log("RegisterMenu FAULTED (code 0x%08lX)", GetExceptionCode());
			return false;
		}
		Log("RegisterMenu('%s') done on thread %lu%s", kMenuName, GetCurrentThreadId(), MainTag());
		return true;
	}

	// ---- CursorMenu hooks ----------------------------------------------------------------------

	ProcessMessage_t o_cursorProcessMessage = nullptr;
	AdvanceMovie_t   o_cursorAdvanceMovie = nullptr;
	std::atomic<std::uint64_t> g_cursorAdvances{ 0 };
	std::atomic<std::uintptr_t> g_cursorMenu{ 0 };
	std::atomic<std::uint32_t> g_cursorAdvanceThreads[32]{};
	int  g_appliedHide = 0;           // render thread (CursorMenu's AdvanceMovie) only
	bool g_savedCanBeVisible = true;

	std::uint32_t H_CursorProcessMessage(void* a_this, void* a_message) noexcept
	{
		std::uint32_t type = 0xFFFFFFFF;
		ReadU32(reinterpret_cast<std::uintptr_t>(a_message) + 0x10, &type);
		const std::uint32_t r = o_cursorProcessMessage(a_this, a_message);
		g_cursorMenu.store(reinterpret_cast<std::uintptr_t>(a_this));
		if (type == 5) {
			return r;
		}
		char menus[512];
		DescribeMenus(menus, sizeof(menus));
		Log("CursorMenu %p: ProcessMessage type %u -> %u (our menu %s) thread %lu%s %s", a_this, type, r,
			g_open.load() ? "OPEN" : "closed", GetCurrentThreadId(), MainTag(), menus);
		return r;
	}

	void SetMovieVisible(std::uintptr_t a_menu, bool a_visible) noexcept
	{
		std::uintptr_t movie = 0, vtable = 0;
		if (!ReadPtr(a_menu + 0x40, &movie) || !movie || !ReadPtr(movie, &vtable)) {
			return;
		}
		__try {
			const auto vt = reinterpret_cast<void* const*>(vtable);
			const bool before = reinterpret_cast<MovieGetVisible_t>(vt[0x0A])(reinterpret_cast<void*>(movie));
			reinterpret_cast<MovieSetVisible_t>(vt[0x09])(reinterpret_cast<void*>(movie), a_visible);
			const bool after = reinterpret_cast<MovieGetVisible_t>(vt[0x0A])(reinterpret_cast<void*>(movie));
			Log("CursorMenu movie %p: GetVisible %d -> SetVisible(%d) -> GetVisible %d", reinterpret_cast<void*>(movie), before,
				a_visible, after);
		} __except (EXCEPTION_EXECUTE_HANDLER) {
			Log("CursorMenu movie SetVisible FAULTED (code 0x%08lX)", GetExceptionCode());
		}
	}

	void H_CursorAdvanceMovie(void* a_this, float a_dt, std::uint64_t a_time) noexcept
	{
		g_cursorAdvances.fetch_add(1);
		NoteThread(g_cursorAdvanceThreads, "CursorMenu AdvanceMovie");
		o_cursorAdvanceMovie(a_this, a_dt, a_time);
		const auto menu = reinterpret_cast<std::uintptr_t>(a_this);
		g_cursorMenu.store(menu);
		const int want = g_open.load() ? g_hideMode.load() : 0;
		if (want == g_appliedHide) {
			return;
		}
		// undo the old mode, then apply the new one
		if (g_appliedHide == 1) {
			*reinterpret_cast<bool*>(menu + 0x61) = g_savedCanBeVisible;
			Log("CursorMenu: menuCanBeVisible restored to %d", g_savedCanBeVisible);
		} else if (g_appliedHide == 2) {
			SetMovieVisible(menu, true);
		}
		if (want == 1) {
			g_savedCanBeVisible = *reinterpret_cast<bool*>(menu + 0x61);
			*reinterpret_cast<bool*>(menu + 0x61) = false;
			Log("CursorMenu: menuCanBeVisible %d -> 0", g_savedCanBeVisible);
		} else if (want == 2) {
			SetMovieVisible(menu, false);
		}
		g_appliedHide = want;
	}

	// ---- user32 imports: what the game does with the Windows cursor ---------------------------

	using ClipCursor_t = BOOL(WINAPI*)(const RECT*);
	using SetCursorPos_t = BOOL(WINAPI*)(int, int);
	using ShowCursor_t = int(WINAPI*)(BOOL);
	ClipCursor_t   o_ClipCursor = nullptr;
	SetCursorPos_t o_SetCursorPos = nullptr;
	ShowCursor_t   o_ShowCursor = nullptr;
	std::atomic<std::uint64_t> g_clipCalls{ 0 }, g_setPosCalls{ 0 }, g_showCalls{ 0 };
	std::atomic<int> g_clipLogBudget{ 8 }, g_setPosLogBudget{ 8 };

	BOOL WINAPI H_ClipCursor(const RECT* a_rect)
	{
		g_clipCalls.fetch_add(1);
		if (g_clipLogBudget.fetch_sub(1) > 0) {
			if (a_rect) {
				Log("ClipCursor(%ld,%ld,%ld,%ld) our menu %s", a_rect->left, a_rect->top, a_rect->right, a_rect->bottom,
					g_open.load() ? "OPEN" : "closed");
			} else {
				Log("ClipCursor(NULL) our menu %s", g_open.load() ? "OPEN" : "closed");
			}
		}
		return o_ClipCursor(a_rect);
	}
	BOOL WINAPI H_SetCursorPos(int a_x, int a_y)
	{
		g_setPosCalls.fetch_add(1);
		if (g_setPosLogBudget.fetch_sub(1) > 0) {
			Log("SetCursorPos(%d,%d) our menu %s", a_x, a_y, g_open.load() ? "OPEN" : "closed");
		}
		return o_SetCursorPos(a_x, a_y);
	}
	int WINAPI H_ShowCursor(BOOL a_show)
	{
		g_showCalls.fetch_add(1);
		const int r = o_ShowCursor(a_show);
		static std::atomic<int> budget{ 40 };
		if (budget.fetch_sub(1) > 0) {
			Log("ShowCursor(%d) -> %d our menu %s", a_show, r, g_open.load() ? "OPEN" : "closed");
		}
		return r;
	}
	void HookImport(const char* a_name, void* a_hook, void** a_orig) noexcept
	{
		void** slot = FindImport("USER32.dll", a_name);
		Log("import %s: %s", a_name, !slot ? "not found" : PatchPointer(slot, a_hook, a_orig) ? "hooked" : "PATCH FAILED");
	}

	// ---- console feedback ------------------------------------------------------------------------

	using ConsoleAddString_t = void (*)(void*, const char*);

	// Also writes the line to the game's console (open it with ~ to read), so the tester need not
	// read the log. Guarded: an unready console only loses the line.
	void Say(const char* a_fmt, ...) noexcept
	{
		char line[512];
		va_list args;
		va_start(args, a_fmt);
		std::vsnprintf(line, sizeof(line) - 2, a_fmt, args);
		va_end(args);
		Log("%s", line);
		const std::uintptr_t console = Deref(g_cfg.consoleLogSingleton);
		if (!g_cfg.consoleAddString || !console) {
			return;
		}
		strcat_s(line, "\n");
		__try {
			reinterpret_cast<ConsoleAddString_t>(g_cfg.consoleAddString)(reinterpret_cast<void*>(console), line);
		} __except (EXCEPTION_EXECUTE_HANDLER) {
			Log("ConsoleLog::AddString FAULTED (code 0x%08lX)", GetExceptionCode());
		}
	}

	// ---- window procedure: the keys -------------------------------------------------------------

	WNDPROC g_origWndProc = nullptr;

	void OnKey(WPARAM a_vk) noexcept
	{
		char menus[512];
		if (a_vk == VK_F7) {
			if (!g_registered.load()) {
				g_registered.store(RegisterOurMenu());
				if (!g_registered.load()) {
					return;
				}
			}
			const bool open = g_open.load();
			const bool ok = QueueMessage(open ? kHide : kShow);
			DescribeMenus(menus, sizeof(menus), true);
			Log("==== F7: queued %s for %s (variant '%s', hide '%s') -> %d %s", open ? "kHide" : "kShow", kMenuName,
				kVariants[g_variant.load()].name, kHideNames[g_hideMode.load()], ok, menus);
			Say("MgSpike04 F7: %s, flags '%s', cursor hide '%s'", open ? "closing" : "opening", kVariants[g_variant.load()].name,
				kHideNames[g_hideMode.load()]);
		} else if (a_vk == VK_F8) {
			const int next = (g_variant.load() + 1) % kVariantCount;
			g_variant.store(next);
			Log("==== F8: variant '%s' (0x%X) for the next open", kVariants[next].name, kVariants[next].flags);
			Say("MgSpike04 F8: flags '%s' (%d of %d) for the next open", kVariants[next].name, next + 1, kVariantCount);
		} else if (a_vk == VK_F11) {
			const int next = (g_hideMode.load() + 1) % 3;
			g_hideMode.store(next);
			Log("==== F11: CursorMenu hide mode '%s' (%s)", kHideNames[next],
				g_open.load() ? "applies now" : "applies while our menu is open");
			Say("MgSpike04 F11: cursor hide '%s' (%s)", kHideNames[next], g_open.load() ? "applies now" : "applies once the menu is open");
		}
	}

	LRESULT CALLBACK H_WndProc(HWND a_hwnd, UINT a_msg, WPARAM a_wp, LPARAM a_lp)
	{
		if (a_msg == WM_KEYDOWN && !(a_lp & (1 << 30)) && (a_wp == VK_F7 || a_wp == VK_F8 || a_wp == VK_F11)) {
			OnKey(a_wp);
		}
		return CallWindowProcW(g_origWndProc, a_hwnd, a_msg, a_wp, a_lp);
	}

	// ---- monitor: log state on change ----------------------------------------------------------

	struct Snapshot
	{
		char          menus[640];
		std::uint32_t ui[8];       // UI +0x1E0 .. +0x1FC
		std::uint8_t  uiFlags[3];  // UI +0x248 menuSystemVisible, +0x249 closingAllMenus, +0x24A screenshotReady
		std::uint32_t cursor[14];  // MenuCursor +0x20 .. +0x54 (posX +0x24, posY +0x28 compared apart)
		BOOL          winShowing;
		RECT          clip;
		bool          open;
	};

	void Take(Snapshot& s) noexcept
	{
		std::memset(&s, 0, sizeof(s));
		DescribeMenus(s.menus, sizeof(s.menus), true);
		if (const auto ui = Deref(g_cfg.uiSingleton)) {
			for (int i = 0; i < 8; ++i) {
				ReadU32(ui + 0x1E0 + i * 4, &s.ui[i]);
			}
			for (int i = 0; i < 3; ++i) {
				ReadU8(ui + 0x248 + i, &s.uiFlags[i]);
			}
		}
		if (const auto mc = Deref(g_cfg.menuCursorSingleton)) {
			for (int i = 0; i < 14; ++i) {
				ReadU32(mc + 0x20 + i * 4, &s.cursor[i]);
			}
		}
		CURSORINFO ci{ sizeof(ci) };
		s.winShowing = GetCursorInfo(&ci) ? (ci.flags & CURSOR_SHOWING) != 0 : -1;
		GetClipCursor(&s.clip);
		s.open = g_open.load();
	}

	bool SameButPosition(const Snapshot& a, const Snapshot& b) noexcept
	{
		if (std::strcmp(a.menus, b.menus) || std::memcmp(a.ui, b.ui, sizeof(a.ui)) || std::memcmp(a.uiFlags, b.uiFlags, sizeof(a.uiFlags)) ||
			a.winShowing != b.winShowing || a.open != b.open || ((a.open || b.open) && std::memcmp(&a.clip, &b.clip, sizeof(RECT)))) {
			return false;
		}
		for (int i = 0; i < 14; ++i) {
			if (i != 1 && i != 2 && a.cursor[i] != b.cursor[i]) {  // +0x24 / +0x28 = position
				return false;
			}
		}
		return true;
	}

	void LogSnapshot(const Snapshot& s, const char* a_why) noexcept
	{
		Log("STATE (%s) our menu %s; stack %s", a_why, s.open ? "OPEN" : "closed", s.menus);
		Log("  UI +1E0 menuMode %u itemMenuMode %u pauseMenuDisable %u freezeBG(+1EC) %u freezePause(+1F0) %u savingDisabled %u "
			"companion %u largeCache %u | +248 visible %u closingAll %u shotReady %u",
			s.ui[0], s.ui[1], s.ui[2], s.ui[3], s.ui[4], s.ui[5], s.ui[6], s.ui[7], s.uiFlags[0], s.uiFlags[1], s.uiFlags[2]);
		const auto f = [&](int i) { float v; std::memcpy(&v, &s.cursor[i], 4); return v; };
		Log("  MenuCursor +20 %08X pos %d,%d min %d,%d max %d,%d constraints %.2f %.2f %.2f %.2f padSpeed %.2f registered(+50) %u "
			"+54 %08X | Windows cursor showing %d clip %ld,%ld,%ld,%ld",
			s.cursor[0], static_cast<int>(s.cursor[1]), static_cast<int>(s.cursor[2]), static_cast<int>(s.cursor[3]),
			static_cast<int>(s.cursor[4]), static_cast<int>(s.cursor[5]), static_cast<int>(s.cursor[6]), f(7), f(8), f(9), f(10),
			f(11), s.cursor[12], s.cursor[13], s.winShowing, s.clip.left, s.clip.top, s.clip.right, s.clip.bottom);
	}

	DWORD WINAPI Monitor(LPVOID) noexcept
	{
		HWND hwnd = nullptr;
		for (int i = 0; i < 300000 && !hwnd; ++i) {
			std::uintptr_t rd = Deref(g_cfg.rendererSingleton), h = 0;
			if (rd && ReadPtr(rd + 0x58, &h) && h) {
				hwnd = reinterpret_cast<HWND>(h);
				break;
			}
			Sleep(2);
		}
		if (!hwnd) {
			Log("monitor: no game window; keys unavailable");
		} else {
			g_origWndProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&H_WndProc)));
			Log("window %p: window procedure %s. Keys: F7 open/close, F8 flag variant, F11 CursorMenu hide mode", static_cast<void*>(hwnd),
				g_origWndProc ? "subclassed" : "SUBCLASS FAILED");
		}
		static Snapshot last{}, now{};
		Take(last);
		LogSnapshot(last, "start");
		DWORD lastPosLog = GetTickCount();
		std::uint64_t lastCursorAdv = 0, lastOurAdv = 0;
		DWORD lastRate = GetTickCount();
		for (;;) {
			Sleep(50);
			Take(now);
			const DWORD t = GetTickCount();
			if (!SameButPosition(now, last)) {
				LogSnapshot(now, "changed");
				last = now;
				lastPosLog = t;
			} else if (now.open && (now.cursor[1] != last.cursor[1] || now.cursor[2] != last.cursor[2]) && t - lastPosLog >= 1000) {
				Log("  MenuCursor pos %d,%d (Windows cursor showing %d)", static_cast<int>(now.cursor[1]), static_cast<int>(now.cursor[2]),
					now.winShowing);
				last = now;
				lastPosLog = t;
			}
			if (t - lastRate >= 5000) {
				const auto ca = g_cursorAdvances.load(), oa = g_ourAdvances.load();
				if (ca != lastCursorAdv || oa != lastOurAdv || now.open) {
					Log("rates (5 s): CursorMenu advances %llu, our menu advances %llu, ClipCursor %llu, SetCursorPos %llu, ShowCursor %llu",
						static_cast<unsigned long long>(ca - lastCursorAdv), static_cast<unsigned long long>(oa - lastOurAdv),
						static_cast<unsigned long long>(g_clipCalls.exchange(0)), static_cast<unsigned long long>(g_setPosCalls.exchange(0)),
						static_cast<unsigned long long>(g_showCalls.exchange(0)));
				}
				lastCursorAdv = ca;
				lastOurAdv = oa;
				lastRate = t;
				g_clipLogBudget.store(4);  // a few ClipCursor / SetCursorPos lines per 5 s
				g_setPosLogBudget.store(4);
			}
		}
	}
}

namespace mg
{
	std::uint32_t ThreadId() noexcept { return GetCurrentThreadId(); }

	void StartMenuSpike(const MenuSpikeConfig& a_config) noexcept
	{
		g_cfg = a_config;
		if (!BuildVtables()) {
			Log("could not copy the IMenu vtables; spike off");
			return;
		}
		Log("our IMenu vtables built: primary %p (RTTI locator %p), input %p", static_cast<void*>(&g_vt[1]), g_vt[0],
			static_cast<void*>(&g_vtInput[1]));

		auto cursorVt = reinterpret_cast<void**>(g_cfg.vtCursorMenu);
		Log("CursorMenu::ProcessMessage (slot 3) %s", PatchPointer(cursorVt + 3, reinterpret_cast<void*>(&H_CursorProcessMessage),
														  reinterpret_cast<void**>(&o_cursorProcessMessage)) ? "hooked" : "PATCH FAILED");
		Log("CursorMenu::AdvanceMovie (slot 4) %s", PatchPointer(cursorVt + 4, reinterpret_cast<void*>(&H_CursorAdvanceMovie),
														reinterpret_cast<void**>(&o_cursorAdvanceMovie)) ? "hooked" : "PATCH FAILED");

		HookImport("ClipCursor", reinterpret_cast<void*>(&H_ClipCursor), reinterpret_cast<void**>(&o_ClipCursor));
		HookImport("SetCursorPos", reinterpret_cast<void*>(&H_SetCursorPos), reinterpret_cast<void**>(&o_SetCursorPos));
		HookImport("ShowCursor", reinterpret_cast<void*>(&H_ShowCursor), reinterpret_cast<void**>(&o_ShowCursor));

		if (const HANDLE h = CreateThread(nullptr, 0, &Monitor, nullptr, 0, nullptr)) {
			CloseHandle(h);
		}
	}
}
