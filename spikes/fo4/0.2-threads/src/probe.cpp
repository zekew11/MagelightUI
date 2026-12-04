// Phase 0.2 spike: which thread presents, in which game state (PortingPlan.md 0.2).
//
// Hooks IDXGISwapChain::Present (vtable 8) and IDXGISwapChain1::Present1 (vtable 22) on the
// renderer's window-0 swapchain, found through the RendererData singleton (AE id 2704429,
// verified in 0.1) once the game has created it. Each frame it reads the UI menu stack
// (UI +0x190: BSTArray<Ptr<IMenu>>, data at +0x00, size at +0x10, alandtse's layout) and names
// every menu by its RTTI, so a frame's context is known without calling any engine function.
//
// Throwaway. Every read of game memory is SEH-guarded; a frame allocates nothing; a log line
// is written only when (thread, menu stack) changes, plus a summary every 5 s.

// CommonLibF4 defines WINVER / _WIN32_WINNT 0x0601 for every target that links it; this file
// includes no CommonLib header and needs Windows 8+ APIs (GetCurrentThreadStackLimits) and
// Windows 10's GetThreadDescription.
#undef WINVER
#undef _WIN32_WINNT
#define WINVER 0x0A00
#define _WIN32_WINNT 0x0A00
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <dxgi1_2.h>

#include <atomic>
#include <cstdio>
#include <cstdarg>
#include <cstring>

#include "probe.h"

namespace
{
	constexpr std::size_t kRendererWindow0SwapChain = 0x58 + 0x18;  // renderWindow[0].swapChain
	constexpr std::size_t kUiMenuStack = 0x190;                      // UI::menuStack (BSTArray)
	constexpr std::size_t kUiMenuMode = 0x1E0;                       // UI::menuMode
	constexpr std::size_t kUiFreezeFrameMenuBG = 0x1EC;
	constexpr std::size_t kUiFreezeFramePause = 0x1F0;
	constexpr std::uint32_t kMaxMenus = 24;
	constexpr int kPresentSlot = 8;
	constexpr int kPresent1Slot = 22;

	mg::ProbeConfig g_cfg{};

	using Present_t = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
	using Present1_t = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*);
	Present_t  g_origPresent = nullptr;
	Present1_t g_origPresent1 = nullptr;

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

	// ---- guarded reads ---------------------------------------------------------------

	bool ReadPtr(std::uintptr_t a_address, std::uintptr_t* a_out) noexcept
	{
		__try {
			*a_out = *reinterpret_cast<const std::uintptr_t*>(a_address);
			return true;
		} __except (EXCEPTION_EXECUTE_HANDLER) {
			return false;
		}
	}

	bool ReadU32(std::uintptr_t a_address, std::uint32_t* a_out) noexcept
	{
		__try {
			*a_out = *reinterpret_cast<const std::uint32_t*>(a_address);
			return true;
		} __except (EXCEPTION_EXECUTE_HANDLER) {
			return false;
		}
	}

	// The decorated RTTI name of a polymorphic object, without the ".?AV" prefix and "@@" suffix.
	bool RttiShortName(std::uintptr_t a_object, char* a_out, std::size_t a_size) noexcept
	{
		__try {
			const auto vtable = *reinterpret_cast<const std::uintptr_t* const*>(a_object);
			const auto col = reinterpret_cast<const std::uint8_t*>(vtable[-1]);
			if (*reinterpret_cast<const std::uint32_t*>(col) != 1) {
				return false;
			}
			const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
			const char* name = reinterpret_cast<const char*>(base + *reinterpret_cast<const std::uint32_t*>(col + 0x0C) + 0x10);
			if (name[0] == '.' && name[1] == '?' && name[2] == 'A' && (name[3] == 'V' || name[3] == 'U')) {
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

	// "[MainMenu > CursorMenu] mode=1 ffBG=0 ffPause=0", or why it could not be read.
	void DescribeMenus(char* a_out, std::size_t a_size) noexcept
	{
		a_out[0] = '\0';
		std::uintptr_t ui = 0;
		if (!ReadPtr(g_cfg.uiSingleton, &ui) || !ui) {
			std::snprintf(a_out, a_size, "[UI not created]");
			return;
		}
		std::uintptr_t data = 0;
		std::uint32_t  size = 0;
		if (!ReadPtr(ui + kUiMenuStack, &data) || !ReadU32(ui + kUiMenuStack + 0x10, &size)) {
			std::snprintf(a_out, a_size, "[menu stack unreadable]");
			return;
		}
		std::size_t used = 0;
		auto put = [&](const char* a_text) {
			const auto n = std::strlen(a_text);
			if (used + n + 1 < a_size) {
				std::memcpy(a_out + used, a_text, n);
				used += n;
				a_out[used] = '\0';
			}
		};
		put("[");
		if (size > kMaxMenus) {
			char tmp[64];
			std::snprintf(tmp, sizeof(tmp), "implausible size %u", size);
			put(tmp);
		} else {
			for (std::uint32_t i = 0; i < size; ++i) {
				std::uintptr_t menu = 0;
				char name[96] = "?";
				if (ReadPtr(data + i * sizeof(void*), &menu) && menu) {
					if (!RttiShortName(menu, name, sizeof(name))) {
						std::snprintf(name, sizeof(name), "<no rtti %p>", reinterpret_cast<void*>(menu));
					}
				}
				if (i) {
					put(" > ");
				}
				put(name);
			}
		}
		put("]");
		std::uint32_t mode = 0, ffBG = 0, ffPause = 0;
		ReadU32(ui + kUiMenuMode, &mode);
		ReadU32(ui + kUiFreezeFrameMenuBG, &ffBG);
		ReadU32(ui + kUiFreezeFramePause, &ffPause);
		char tail[96];
		std::snprintf(tail, sizeof(tail), " mode=%u ffBG=%u ffPause=%u", mode, ffBG, ffPause);
		put(tail);
	}

	// ---- per-thread bookkeeping ------------------------------------------------------

	struct ThreadSlot
	{
		std::atomic<std::uint32_t> id{ 0 };
		std::atomic<std::uint64_t> frames{ 0 };
		std::uint64_t              reported{ 0 };
	};
	ThreadSlot g_threads[16];

	ThreadSlot* SlotFor(std::uint32_t a_tid, bool* a_isNew) noexcept
	{
		*a_isNew = false;
		for (auto& s : g_threads) {
			auto id = s.id.load(std::memory_order_acquire);
			if (id == a_tid) {
				return &s;
			}
			if (id == 0) {
				std::uint32_t expected = 0;
				if (s.id.compare_exchange_strong(expected, a_tid)) {
					*a_isNew = true;
					return &s;
				}
				if (expected == a_tid) {
					return &s;
				}
			}
		}
		return nullptr;
	}

	void DescribeThread(std::uint32_t a_tid, char* a_out, std::size_t a_size) noexcept
	{
		a_out[0] = '\0';
		const HANDLE h = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, a_tid);
		if (!h) {
			return;
		}
		PWSTR desc = nullptr;
		if (SUCCEEDED(GetThreadDescription(h, &desc)) && desc) {
			WideCharToMultiByte(CP_UTF8, 0, desc, -1, a_out, static_cast<int>(a_size), nullptr, nullptr);
			LocalFree(desc);
		}
		CloseHandle(h);
	}

	std::atomic<std::uint64_t> g_frame{ 0 };
	std::atomic<ULONGLONG>     g_lastSummary{ 0 };
	SRWLOCK                    g_stateLock = SRWLOCK_INIT;
	std::uint32_t              g_lastThread = 0;
	char                       g_lastMenus[512] = "";

	void OnPresent(const char* a_which) noexcept
	{
		const auto tid = GetCurrentThreadId();
		const auto frame = g_frame.fetch_add(1, std::memory_order_relaxed) + 1;

		bool isNew = false;
		if (auto slot = SlotFor(tid, &isNew)) {
			slot->frames.fetch_add(1, std::memory_order_relaxed);
		}
		if (isNew) {
			char name[128];
			DescribeThread(tid, name, sizeof(name));
			Log("NEW PRESENT THREAD %u%s (%s) via %s at frame %llu", tid,
				tid == g_cfg.mainThreadId ? " = MAIN" : " (not main)", name[0] ? name : "unnamed", a_which,
				static_cast<unsigned long long>(frame));
			mg::LogStackFacts(g_cfg.log, "  presenting thread");
		}

		char menus[512];
		DescribeMenus(menus, sizeof(menus));
		AcquireSRWLockExclusive(&g_stateLock);
		const bool changed = tid != g_lastThread || std::strcmp(menus, g_lastMenus) != 0;
		if (changed) {
			g_lastThread = tid;
			std::memcpy(g_lastMenus, menus, sizeof(g_lastMenus));
		}
		ReleaseSRWLockExclusive(&g_stateLock);
		if (changed) {
			Log("frame %llu  thread %u%s  %s  %s", static_cast<unsigned long long>(frame), tid,
				tid == g_cfg.mainThreadId ? " MAIN" : "", a_which, menus);
		}

		const auto now = GetTickCount64();
		auto last = g_lastSummary.load(std::memory_order_relaxed);
		if (now - last >= 5000 && g_lastSummary.compare_exchange_strong(last, now)) {
			char line[512];
			int  used = std::snprintf(line, sizeof(line), "summary (5 s):");
			for (auto& s : g_threads) {
				const auto id = s.id.load(std::memory_order_acquire);
				if (!id) {
					break;
				}
				const auto total = s.frames.load(std::memory_order_relaxed);
				used += std::snprintf(line + used, sizeof(line) - used, "  thread %u%s: %llu frames", id,
					id == g_cfg.mainThreadId ? " MAIN" : "", static_cast<unsigned long long>(total - s.reported));
				s.reported = total;
				if (used >= static_cast<int>(sizeof(line))) {
					break;
				}
			}
			Log("%s", line);
		}
	}

	HRESULT STDMETHODCALLTYPE HookPresent(IDXGISwapChain* a_this, UINT a_sync, UINT a_flags)
	{
		if (!(a_flags & DXGI_PRESENT_TEST)) {
			OnPresent("Present");
		}
		return g_origPresent(a_this, a_sync, a_flags);
	}

	HRESULT STDMETHODCALLTYPE HookPresent1(IDXGISwapChain1* a_this, UINT a_sync, UINT a_flags, const DXGI_PRESENT_PARAMETERS* a_params)
	{
		if (!(a_flags & DXGI_PRESENT_TEST)) {
			OnPresent("Present1");
		}
		return g_origPresent1(a_this, a_sync, a_flags, a_params);
	}

	bool PatchSlot(void** a_vtable, int a_slot, void* a_hook, void** a_orig) noexcept
	{
		DWORD old = 0;
		if (!VirtualProtect(&a_vtable[a_slot], sizeof(void*), PAGE_EXECUTE_READWRITE, &old)) {
			return false;
		}
		*a_orig = a_vtable[a_slot];
		InterlockedExchangePointer(&a_vtable[a_slot], a_hook);
		VirtualProtect(&a_vtable[a_slot], sizeof(void*), old, &old);
		return true;
	}

	void ModuleOf(const void* a_address, char* a_out, std::size_t a_size) noexcept
	{
		HMODULE mod = nullptr;
		a_out[0] = '\0';
		if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
				static_cast<LPCWSTR>(a_address), &mod)) {
			wchar_t path[MAX_PATH];
			if (GetModuleFileNameW(mod, path, MAX_PATH)) {
				const wchar_t* file = wcsrchr(path, L'\\');
				WideCharToMultiByte(CP_UTF8, 0, file ? file + 1 : path, -1, a_out, static_cast<int>(a_size), nullptr, nullptr);
			}
		}
	}

	DWORD WINAPI Watcher(LPVOID) noexcept
	{
		Log("watcher thread %u: waiting for the renderer's swapchain", GetCurrentThreadId());
		const auto start = GetTickCount64();
		std::uintptr_t swapChain = 0;
		for (;;) {
			std::uintptr_t rd = 0;
			if (ReadPtr(g_cfg.rendererSingleton, &rd) && rd && ReadPtr(rd + kRendererWindow0SwapChain, &swapChain) && swapChain) {
				break;
			}
			if (GetTickCount64() - start > 10 * 60 * 1000) {
				Log("watcher: no swapchain after 10 minutes; giving up");
				return 0;
			}
			Sleep(2);
		}
		Log("watcher: swapchain %p appeared %llu ms after the watcher started", reinterpret_cast<void*>(swapChain),
			static_cast<unsigned long long>(GetTickCount64() - start));

		auto* sc = reinterpret_cast<IDXGISwapChain*>(swapChain);
		DXGI_SWAP_CHAIN_DESC desc{};
		if (SUCCEEDED(sc->GetDesc(&desc))) {
			Log("swapchain desc: %ux%u fmt=%d buffers=%u swapEffect=%d flags=0x%X windowed=%d usage=0x%X",
				desc.BufferDesc.Width, desc.BufferDesc.Height, desc.BufferDesc.Format, desc.BufferCount,
				desc.SwapEffect, desc.Flags, desc.Windowed, desc.BufferUsage);
			DWORD pid = 0;
			const DWORD wndThread = GetWindowThreadProcessId(desc.OutputWindow, &pid);
			char name[128];
			DescribeThread(wndThread, name, sizeof(name));
			Log("game window %p belongs to thread %u%s (%s)", static_cast<void*>(desc.OutputWindow), wndThread,
				wndThread == g_cfg.mainThreadId ? " = MAIN" : " (not main)", name[0] ? name : "unnamed");
		}

		void** vtable = *reinterpret_cast<void***>(swapChain);
		char module[MAX_PATH];
		ModuleOf(vtable[kPresentSlot], module, sizeof(module));
		Log("Present lives in %s; vtable %p", module[0] ? module : "?", static_cast<void*>(vtable));

		IDXGISwapChain1* sc1 = nullptr;
		const bool has1 = SUCCEEDED(sc->QueryInterface(__uuidof(IDXGISwapChain1), reinterpret_cast<void**>(&sc1))) && sc1;
		const bool ok = PatchSlot(vtable, kPresentSlot, reinterpret_cast<void*>(&HookPresent), reinterpret_cast<void**>(&g_origPresent));
		bool ok1 = false;
		if (has1) {
			void** vtable1 = *reinterpret_cast<void***>(sc1);
			ok1 = PatchSlot(vtable1, kPresent1Slot, reinterpret_cast<void*>(&HookPresent1), reinterpret_cast<void**>(&g_origPresent1));
			sc1->Release();
		}
		Log("hooked Present: %d, Present1: %s", ok ? 1 : 0, has1 ? (ok1 ? "1" : "0") : "no IDXGISwapChain1");
		return 0;
	}
}

namespace mg
{
	std::uint32_t ThreadId() noexcept { return GetCurrentThreadId(); }

	void LogStackFacts(LogFn a_log, const char* a_who) noexcept
	{
		char line[512];
		const auto base = reinterpret_cast<const std::uint8_t*>(GetModuleHandleW(nullptr));
		const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
		const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
		ULONG_PTR low = 0, high = 0;
		GetCurrentThreadStackLimits(&low, &high);
		ULONG guarantee = 0;
		SetThreadStackGuarantee(&guarantee);  // 0 in, the current guarantee out
		std::snprintf(line, sizeof(line),
			"%s: thread %u stack %llu KB (0x%llX-0x%llX), guarantee %lu KB; exe PE stack reserve %llu KB commit %llu KB",
			a_who, GetCurrentThreadId(), static_cast<unsigned long long>((high - low) / 1024),
			static_cast<unsigned long long>(low), static_cast<unsigned long long>(high), guarantee / 1024,
			static_cast<unsigned long long>(nt->OptionalHeader.SizeOfStackReserve / 1024),
			static_cast<unsigned long long>(nt->OptionalHeader.SizeOfStackCommit / 1024));
		if (a_log) {
			a_log(line);
		}
	}

	void StartPresentProbe(const ProbeConfig& a_config) noexcept
	{
		g_cfg = a_config;
		if (const HANDLE h = CreateThread(nullptr, 0, &Watcher, nullptr, 0, nullptr)) {
			CloseHandle(h);
		} else {
			Log("could not start the watcher thread: %lu", GetLastError());
		}
	}

	void LogMenuStack(const char* a_tag) noexcept
	{
		char menus[512];
		DescribeMenus(menus, sizeof(menus));
		Log("%s: thread %u%s  %s", a_tag, GetCurrentThreadId(), GetCurrentThreadId() == g_cfg.mainThreadId ? " MAIN" : "", menus);
	}
}
