// Phase 0.6 spike: the composite hook on Fallout 4 AE 1.11.240 (PortingPlan.md 0.6, docs/FO4_RESEARCH.md).
//
// Skyrim draws Magelight's views inside the game's UI pass: an invisible carrier menu's PostDisplay, which the
// engine calls inside its UI render with the UI's render target bound (src/Magelight.cpp, UiPassComposite).
// On Fallout 4, IMenu::PreDisplay / PostDisplay (slots 5 / 6) are empty stubs and no vanilla menu checked
// overrides them, so whether the engine calls them, on which thread and with which target bound, is the question.
//
// Registers a carrier menu "MagelightOverlay" (movie Interface/MagelightFocus.swf, the 0.4 marker SWF; no cursor,
// input context kNone) built as in 0.4, with our PreDisplay / PostDisplay, and hooks IDXGISwapChain::Present:
//   F7  open / close the carrier;
//   F8  cycle its flags for the next open (plain, +kCustomRendering, +kRendersUnderPauseMenu|kAdvancesUnderPauseMenu,
//       +kRendersOffscreenTargets);
//   F11 cycle what is drawn: nothing; a MAGENTA block from PostDisplay (into whatever target is bound there);
//       a GREEN block at Present (into the back buffer); both. Drawn with ID3D11DeviceContext1::ClearView: no
//       shaders, no state touched.
// Logged: each hook's threads, call counts per 5 s against Presents, and (rate-limited) the bound render target
// in PostDisplay: size, format, samples, whether it is the back buffer, the viewport, a depth target. Throwaway.

#undef WINVER
#undef _WIN32_WINNT
#define WINVER 0x0A00
#define _WIN32_WINNT 0x0A00
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <d3d11_1.h>
#include <dxgi.h>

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


	// ---- the carrier menu ------------------------------------------------------------------------

	using Create_t = void* (*)(const void* a_message);
	using RegisterMenu_t = void (*)(void* a_ui, const char* a_name, Create_t a_create, void (*a_staticUpdate)());
	using AddMessage_t = void (*)(void* a_queue, const void* a_menuName, std::uint32_t a_type);
	using LoadMovie_t = bool (*)(void* a_mgr, void* a_menu, void* a_movieField, const char* a_name, const char* a_objPath,
		std::uint32_t a_scaleMode, float a_bgAlpha, bool a_unk);
	using Ctor_t = void* (*)(void*);
	using Dtor_t = void (*)(void*);
	using FixedCtor_t = void* (*)(void*, const char*);
	using ProcessMessage_t = std::uint32_t (*)(void*, void*);
	using AdvanceMovie_t = void (*)(void*, float, std::uint64_t);

	constexpr const char* kMenuName = "MagelightOverlay";
	constexpr const char* kMovieName = "MagelightFocus";  // Interface/MagelightFocus.swf (0.4's marker)
	constexpr std::uint32_t kShow = 1, kHide = 3;

	constexpr std::uint32_t kAllowSaving = 1u << 11, kRendersOffscreenTargets = 1u << 12, kCustomRendering = 1u << 15,
							kAdvancesUnderPauseMenu = 1u << 20, kRendersUnderPauseMenu = 1u << 21;
	struct Variant
	{
		const char*   name;
		std::uint32_t flags;
	};
	constexpr Variant kVariants[] = {
		{ "plain", kAllowSaving },
		{ "customRendering", kAllowSaving | kCustomRendering },
		{ "underPause", kAllowSaving | kRendersUnderPauseMenu | kAdvancesUnderPauseMenu },
		{ "offscreenTargets", kAllowSaving | kRendersOffscreenTargets },
	};
	constexpr int kVariantCount = static_cast<int>(sizeof(kVariants) / sizeof(kVariants[0]));
	constexpr std::uint8_t  kDepth = 18;           // kDebug: over the game's menus, under the console (19) and cursor (20)
	constexpr std::uint32_t kInputContext = 0x22;  // kNone: the carrier takes no input

	std::atomic<int>  g_variant{ 0 };
	std::atomic<bool> g_registered{ false };
	std::atomic<bool> g_open{ false };
	std::atomic<std::uintptr_t> g_menu{ 0 };

	constexpr int kPrimarySlots = 19;
	constexpr int kInputSlots = 9;
	void* g_vt[1 + kPrimarySlots]{};
	void* g_vtInput[1 + kInputSlots]{};

	void ApplyVariant(std::uintptr_t a_menu, const char* a_when) noexcept
	{
		const Variant& v = kVariants[g_variant.load()];
		__try {
			*reinterpret_cast<std::uint32_t*>(a_menu + 0x58) = (*reinterpret_cast<std::uint32_t*>(a_menu + 0x58) & 0x40u) | v.flags;
			*reinterpret_cast<std::uint8_t*>(a_menu + 0x64) = kDepth;
			*reinterpret_cast<std::uint32_t*>(a_menu + 0x68) = kInputContext;
		} __except (EXCEPTION_EXECUTE_HANDLER) {
		}
		Log("carrier %p: flags '%s' 0x%X depth %u context 0x%X (%s)", reinterpret_cast<void*>(a_menu), v.name, v.flags, kDepth,
			kInputContext, a_when);
	}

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

	using Display_t = void (*)(void*);
	Display_t o_preDisplay = nullptr, o_postDisplay = nullptr;
	void OurPreDisplay(void* a_this) noexcept;
	void OurPostDisplay(void* a_this) noexcept;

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
								reinterpret_cast<void*>(menu + 0x40), kMovieName, "root1", 1 /* kShowAll */, 0.0f, false);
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
		o_preDisplay = reinterpret_cast<Display_t>(g_vt[1 + 5]);
		o_postDisplay = reinterpret_cast<Display_t>(g_vt[1 + 6]);
		g_vt[1 + 5] = reinterpret_cast<void*>(&OurPreDisplay);
		g_vt[1 + 6] = reinterpret_cast<void*>(&OurPostDisplay);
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

	// ---- Direct3D: the device, Present, the blocks ------------------------------------------------

	constexpr std::size_t kRendererWindow0SwapChain = 0x58 + 0x18;  // 0.2: renderWindow[0].swapChain
	using Present_t = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
	Present_t o_present = nullptr;

	ID3D11Device*         g_device = nullptr;
	ID3D11DeviceContext*  g_context = nullptr;
	ID3D11DeviceContext1* g_context1 = nullptr;
	std::atomic<std::uintptr_t> g_backBuffer{ 0 };  // identity only, no reference held
	std::atomic<std::uint32_t>  g_presentThread{ 0 };
	std::atomic<std::uint64_t>  g_presents{ 0 }, g_pre{ 0 }, g_post{ 0 }, g_postOffThread{ 0 }, g_postNoTarget{ 0 },
		g_postBackBuffer{ 0 }, g_postOther{ 0 }, g_postSameFrame{ 0 };
	std::atomic<std::uint64_t>  g_lastPostFrame{ ~0ull };
	std::atomic<int>            g_drawMode{ 0 };  // 0 none, 1 UI pass, 2 Present, 3 both
	const char*                 kDrawNames[4] = { "nothing", "MAGENTA from PostDisplay (UI pass)", "GREEN at Present", "both" };
	std::atomic<int>            g_detailBudget{ 0 };
	std::atomic<std::uint32_t>  g_preThreads[32]{}, g_postThreads[32]{}, g_presentThreads[32]{};

	D3D11_RECT Block(UINT a_w, UINT a_h, float a_x0, float a_x1) noexcept
	{
		return D3D11_RECT{ static_cast<LONG>(a_w * a_x0), static_cast<LONG>(a_h * 0.30f), static_cast<LONG>(a_w * a_x1),
			static_cast<LONG>(a_h * 0.55f) };
	}

	void DescribeTarget(const char* a_where) noexcept
	{
		ID3D11RenderTargetView* rtvs[8]{};
		ID3D11DepthStencilView* dsv = nullptr;
		g_context->OMGetRenderTargets(8, rtvs, &dsv);
		int bound = 0;
		for (auto* r : rtvs) {
			bound += r != nullptr;
		}
		D3D11_TEXTURE2D_DESC td{};
		ID3D11Resource* res = nullptr;
		if (rtvs[0]) {
			rtvs[0]->GetResource(&res);
			ID3D11Texture2D* tex = nullptr;
			if (res && SUCCEEDED(res->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&tex)))) {
				tex->GetDesc(&td);
				tex->Release();
			}
		}
		D3D11_VIEWPORT vp[2]{};
		UINT nvp = 2;
		g_context->RSGetViewports(&nvp, vp);
		D3D11_TEXTURE2D_DESC dd{};
		if (dsv) {
			ID3D11Resource* dres = nullptr;
			dsv->GetResource(&dres);
			ID3D11Texture2D* dtex = nullptr;
			if (dres && SUCCEEDED(dres->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&dtex)))) {
				dtex->GetDesc(&dd);
				dtex->Release();
			}
			if (dres) {
				dres->Release();
			}
		}
		char menus[512];
		DescribeMenus(menus, sizeof(menus));
		Log("%s: frame %llu thread %lu%s, %d target(s) bound; rt0 %p %ux%u fmt %d samples %u%s; depth %s %ux%u fmt %d; "
			"viewports %u: %.0f,%.0f %.0fx%.0f; menus %s",
			a_where, static_cast<unsigned long long>(g_presents.load()), GetCurrentThreadId(), MainTag(), bound,
			static_cast<void*>(res), td.Width, td.Height, td.Format, td.SampleDesc.Count,
			res && reinterpret_cast<std::uintptr_t>(res) == g_backBuffer.load() ? " = BACK BUFFER" : (res ? " (not the back buffer)" : ""),
			dsv ? "bound" : "none", dd.Width, dd.Height, dd.Format, nvp, vp[0].TopLeftX, vp[0].TopLeftY, vp[0].Width, vp[0].Height, menus);
		if (res) {
			res->Release();
		}
		for (auto* r : rtvs) {
			if (r) {
				r->Release();
			}
		}
		if (dsv) {
			dsv->Release();
		}
	}

	void PostDisplayWork() noexcept
	{
		ID3D11RenderTargetView* rtv = nullptr;
		g_context->OMGetRenderTargets(1, &rtv, nullptr);
		if (!rtv) {
			g_postNoTarget.fetch_add(1);
			return;
		}
		ID3D11Resource* res = nullptr;
		rtv->GetResource(&res);
		(reinterpret_cast<std::uintptr_t>(res) == g_backBuffer.load() ? g_postBackBuffer : g_postOther).fetch_add(1);
		const int mode = g_drawMode.load();
		if ((mode == 1 || mode == 3) && g_context1) {
			D3D11_TEXTURE2D_DESC td{};
			ID3D11Texture2D* tex = nullptr;
			if (res && SUCCEEDED(res->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&tex)))) {
				tex->GetDesc(&td);
				tex->Release();
				const float magenta[4] = { 1.0f, 0.0f, 1.0f, 1.0f };
				const D3D11_RECT r = Block(td.Width, td.Height, 0.10f, 0.35f);
				g_context1->ClearView(rtv, magenta, &r, 1);
			}
		}
		if (res) {
			res->Release();
		}
		rtv->Release();
	}

	void OurPreDisplay(void* a_this) noexcept
	{
		g_pre.fetch_add(1);
		NoteThread(g_preThreads, "carrier PreDisplay");
		o_preDisplay(a_this);
	}

	void OurPostDisplay(void* a_this) noexcept
	{
		g_post.fetch_add(1);
		NoteThread(g_postThreads, "carrier PostDisplay");
		o_postDisplay(a_this);
		const auto frame = g_presents.load();
		if (g_lastPostFrame.exchange(frame) == frame) {
			g_postSameFrame.fetch_add(1);  // more than one PostDisplay between two Presents
		}
		if (!g_context || GetCurrentThreadId() != g_presentThread.load()) {
			g_postOffThread.fetch_add(1);  // never touch the immediate context off the render thread
			return;
		}
		__try {
			if (g_detailBudget.load() > 0) {
				g_detailBudget.fetch_sub(1);
				DescribeTarget("PostDisplay");
			}
			PostDisplayWork();
		} __except (EXCEPTION_EXECUTE_HANDLER) {
			Log("PostDisplay work FAULTED (code 0x%08lX)", GetExceptionCode());
		}
	}

	void PresentWork(IDXGISwapChain* a_sc) noexcept
	{
		if (!g_device) {
			if (SUCCEEDED(a_sc->GetDevice(__uuidof(ID3D11Device), reinterpret_cast<void**>(&g_device)))) {
				g_device->GetImmediateContext(&g_context);
				g_context->QueryInterface(__uuidof(ID3D11DeviceContext1), reinterpret_cast<void**>(&g_context1));
				Log("device %p, immediate context %p, Context1 %p", static_cast<void*>(g_device), static_cast<void*>(g_context),
					static_cast<void*>(g_context1));
			}
		}
		ID3D11Texture2D* bb = nullptr;
		if (FAILED(a_sc->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&bb))) || !bb) {
			return;
		}
		g_backBuffer.store(reinterpret_cast<std::uintptr_t>(static_cast<ID3D11Resource*>(bb)));
		const int mode = g_drawMode.load();
		if ((mode == 2 || mode == 3) && g_context1) {
			D3D11_TEXTURE2D_DESC td{};
			bb->GetDesc(&td);
			ID3D11RenderTargetView* rtv = nullptr;
			static bool logged = false;
			const HRESULT hr = g_device->CreateRenderTargetView(bb, nullptr, &rtv);
			if (!logged) {
				logged = true;
				Log("Present: back buffer %p %ux%u fmt %d, CreateRenderTargetView -> 0x%08lX", static_cast<void*>(bb), td.Width,
					td.Height, td.Format, static_cast<unsigned long>(hr));
			}
			if (rtv) {
				const float green[4] = { 0.0f, 1.0f, 0.0f, 1.0f };
				const D3D11_RECT r = Block(td.Width, td.Height, 0.40f, 0.65f);
				g_context1->ClearView(rtv, green, &r, 1);
				rtv->Release();
			}
		}
		bb->Release();
	}

	HRESULT STDMETHODCALLTYPE H_Present(IDXGISwapChain* a_sc, UINT a_sync, UINT a_flags)
	{
		g_presentThread.store(GetCurrentThreadId());
		NoteThread(g_presentThreads, "Present");
		__try {
			PresentWork(a_sc);
		} __except (EXCEPTION_EXECUTE_HANDLER) {
			Log("Present work FAULTED (code 0x%08lX)", GetExceptionCode());
		}
		g_presents.fetch_add(1);
		return o_present(a_sc, a_sync, a_flags);
	}

	void HookPresent() noexcept
	{
		std::uintptr_t sc = 0;
		for (int i = 0; i < 300000; ++i) {
			const std::uintptr_t rd = Deref(g_cfg.rendererSingleton);
			if (rd && ReadPtr(rd + kRendererWindow0SwapChain, &sc) && sc) {
				break;
			}
			Sleep(2);
		}
		if (!sc) {
			Log("no swapchain; Present not hooked");
			return;
		}
		void** vt = *reinterpret_cast<void***>(sc);
		Log("swapchain %p: Present (slot 8) %s", reinterpret_cast<void*>(sc),
			PatchPointer(vt + 8, reinterpret_cast<void*>(&H_Present), reinterpret_cast<void**>(&o_present)) ? "hooked" : "PATCH FAILED");
	}

	// ---- keys ------------------------------------------------------------------------------------

	WNDPROC g_origWndProc = nullptr;

	void OnKey(WPARAM a_vk) noexcept
	{
		if (a_vk == VK_F7) {
			if (!g_registered.load()) {
				g_registered.store(RegisterOurMenu());
				if (!g_registered.load()) {
					return;
				}
			}
			const bool open = g_open.load();
			const bool ok = QueueMessage(open ? kHide : kShow);
			if (!open) {
				g_detailBudget.store(3);
			}
			Log("==== F7: queued %s (flags '%s', draw '%s') -> %d", open ? "kHide" : "kShow", kVariants[g_variant.load()].name,
				kDrawNames[g_drawMode.load()], ok);
			Say("MgSpike06 F7: %s the carrier, flags '%s', draw '%s'", open ? "closing" : "opening", kVariants[g_variant.load()].name,
				kDrawNames[g_drawMode.load()]);
		} else if (a_vk == VK_F8) {
			const int next = (g_variant.load() + 1) % kVariantCount;
			g_variant.store(next);
			Log("==== F8: flags '%s' (0x%X) for the next open", kVariants[next].name, kVariants[next].flags);
			Say("MgSpike06 F8: flags '%s' (%d of %d) for the next open", kVariants[next].name, next + 1, kVariantCount);
		} else if (a_vk == VK_F11) {
			const int next = (g_drawMode.load() + 1) % 4;
			g_drawMode.store(next);
			g_detailBudget.store(2);
			Log("==== F11: draw '%s'", kDrawNames[next]);
			Say("MgSpike06 F11: draw '%s'", kDrawNames[next]);
		}
	}

	LRESULT CALLBACK H_WndProc(HWND a_hwnd, UINT a_msg, WPARAM a_wp, LPARAM a_lp)
	{
		if (a_msg == WM_KEYDOWN && !(a_lp & (1 << 30)) && (a_wp == VK_F7 || a_wp == VK_F8 || a_wp == VK_F11)) {
			OnKey(a_wp);
		}
		return CallWindowProcW(g_origWndProc, a_hwnd, a_msg, a_wp, a_lp);
	}

	DWORD WINAPI Monitor(LPVOID) noexcept
	{
		HookPresent();
		HWND hwnd = nullptr;
		for (int i = 0; i < 300000 && !hwnd; ++i) {
			std::uintptr_t rd = Deref(g_cfg.rendererSingleton), h = 0;
			if (rd && ReadPtr(rd + 0x58, &h) && h) {
				hwnd = reinterpret_cast<HWND>(h);
				break;
			}
			Sleep(2);
		}
		if (hwnd) {
			g_origWndProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&H_WndProc)));
			Log("window %p: window procedure %s. Keys: F7 carrier open/close, F8 its flags, F11 what is drawn", static_cast<void*>(hwnd),
				g_origWndProc ? "subclassed" : "SUBCLASS FAILED");
		}
		char last[640] = "", now[640];
		std::uint64_t p0 = 0, pre0 = 0, post0 = 0, off0 = 0, none0 = 0, bb0 = 0, oth0 = 0, same0 = 0;
		DWORD lastRate = GetTickCount();
		for (;;) {
			Sleep(100);
			DescribeMenus(now, sizeof(now), true);
			if (std::strcmp(now, last) != 0) {
				Log("STACK %s (carrier %s)", now, g_open.load() ? "OPEN" : "closed");
				strcpy_s(last, now);
				if (g_open.load()) {
					g_detailBudget.store(2);  // the target under a new stack
				}
			}
			const DWORD t = GetTickCount();
			if (t - lastRate >= 5000) {
				const auto p = g_presents.load(), pre = g_pre.load(), post = g_post.load(), off = g_postOffThread.load(),
						   none = g_postNoTarget.load(), bb = g_postBackBuffer.load(), oth = g_postOther.load(), same = g_postSameFrame.load();
				if (g_open.load() || post != post0) {
					Log("rates (5 s): Present %llu, PreDisplay %llu, PostDisplay %llu (off the Present thread %llu, no target %llu, "
						"back buffer %llu, other target %llu, 2nd+ in a frame %llu), draw '%s'",
						p - p0, pre - pre0, post - post0, off - off0, none - none0, bb - bb0, oth - oth0, same - same0, kDrawNames[g_drawMode.load()]);
					if (g_open.load()) {
						g_detailBudget.store(1);
					}
				}
				p0 = p, pre0 = pre, post0 = post, off0 = off, none0 = none, bb0 = bb, oth0 = oth, same0 = same;
				lastRate = t;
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
		Log("carrier vtables built: primary %p, input %p; IMenu PreDisplay %p PostDisplay %p", static_cast<void*>(&g_vt[1]),
			static_cast<void*>(&g_vtInput[1]), reinterpret_cast<void*>(o_preDisplay), reinterpret_cast<void*>(o_postDisplay));
		if (const HANDLE h = CreateThread(nullptr, 0, &Monitor, nullptr, 0, nullptr)) {
			CloseHandle(h);
		}
	}
}
