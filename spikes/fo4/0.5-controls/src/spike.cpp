// Phase 0.5 spike: controls through input-enable layers on Fallout 4 AE 1.11.240 (PortingPlan.md 0.5,
// docs/FO4_RESEARCH.md).
//
// Fallout 4 has no ToggleControls with a shared saved copy (Skyrim, invariant 6): each client allocates
// a layer from BSInputEnableManager and turns user events off on it; an event is on only while every
// layer has it on. This spike allocates two layers on first use, "MagelightSpike" and
// "MagelightSpikeOtherMod" (standing in for another mod), and lets the tester:
//   F7  turn the Magelight layer's set off / back on;
//   F8  cycle the set (gameplay; gameplay+menu+console; all user events + all other events),
//       re-applied at once if the layer is on;
//   F11 turn the other-mod layer's Movement + Jumping off / back on.
// Every change of the manager's state is logged (combined flags, every layer with a reference, its flags
// and debug name: other mods' and the game's own layers too) and each key also prints to the console.
// Layers are never released (the release, BSInputEnableLayer::DecRef, has no AE id yet). Throwaway.

#undef WINVER
#undef _WIN32_WINNT
#define WINVER 0x0A00
#define _WIN32_WINNT 0x0A00
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "spike.h"

namespace
{
	mg::ControlsSpikeConfig g_cfg{};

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

	// ---- guarded reads ------------------------------------------------------------------------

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
	std::uintptr_t Deref(std::uintptr_t a_global) noexcept
	{
		std::uintptr_t p = 0;
		return a_global && ReadPtr(a_global, &p) ? p : 0;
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

	// A BSFixedString field's text (0.3 probe): entry at the field, shallow entries forward via +0x00.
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

	void DescribeMenus(char* a_out, std::size_t a_size) noexcept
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
			char name[64] = "?";
			if (ReadPtr(data + i * 8, &menu) && menu) {
				RttiShortName(menu, name, sizeof(name));
			}
			if (i) {
				put(" > ");
			}
			put(name);
		}
		put("]");
	}

	// ---- console --------------------------------------------------------------------------------

	using ConsoleAddString_t = void (*)(void*, const char*);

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

	// ---- input-enable layers ----------------------------------------------------------------

	using AllocateNewLayer_t = bool (*)(void* a_mgr, void* a_smartPtr, const char* a_debugName);
	using EnableEvent_t = bool (*)(void* a_mgr, std::uint32_t a_layerID, std::uint32_t a_flags, bool a_enable, std::uint32_t a_sender);

	// USER_EVENT_FLAG (alandtse): Movement 0x1, Looking 0x2, Activate 0x4, Menu 0x8, Console 0x10, POVSwitch 0x20,
	// Fighting 0x40, Sneaking 0x80, MainFour 0x100, WheelZoom 0x200, Jumping 0x400, VATS 0x800.
	constexpr std::uint32_t kGameplayEvents = 0xFE7;  // all but Menu and Console
	constexpr std::uint32_t kAllEvents = 0xFFFFFFFF;
	constexpr std::uint32_t kSenderMenu = 2;          // SENDER_ID::kMenu

	struct Set
	{
		const char*   name;
		std::uint32_t user;
		std::uint32_t other;
	};
	constexpr Set kSets[] = {
		{ "gameplay (all but Menu, Console)", kGameplayEvents, 0 },
		{ "gameplay+menu+console (all user events)", kAllEvents, 0 },
		{ "all user events + all other events", kAllEvents, kAllEvents },
	};
	constexpr int kSetCount = static_cast<int>(sizeof(kSets) / sizeof(kSets[0]));
	constexpr std::uint32_t kOtherModEvents = 0x401;  // Movement + Jumping

	struct Layer
	{
		const char*    debugName;
		std::uintptr_t ptr = 0;  // BSTSmartPointer<BSInputEnableLayer>: the layer object (layerID +0, refCount +4)
		std::uint32_t  id = 0xFFFFFFFF;
		bool           on = false;
		Set            applied{};
	};
	Layer g_ours{ "MagelightSpike" };
	Layer g_other{ "MagelightSpikeOtherMod" };
	std::atomic<int> g_set{ 0 };

	bool Allocate(Layer& a_layer) noexcept
	{
		if (a_layer.ptr) {
			return true;
		}
		const std::uintptr_t mgr = Deref(g_cfg.inputEnableSingleton);
		if (!mgr) {
			Say("MgSpike05: BSInputEnableManager singleton is null");
			return false;
		}
		bool ok = false;
		__try {
			ok = reinterpret_cast<AllocateNewLayer_t>(g_cfg.allocateNewLayer)(reinterpret_cast<void*>(mgr), &a_layer.ptr, a_layer.debugName);
		} __except (EXCEPTION_EXECUTE_HANDLER) {
			Log("AllocateNewLayer FAULTED (code 0x%08lX)", GetExceptionCode());
		}
		std::uint32_t refs = 0;
		if (a_layer.ptr) {
			ReadU32(a_layer.ptr, &a_layer.id);
			ReadU32(a_layer.ptr + 4, &refs);
		}
		Say("MgSpike05: AllocateNewLayer('%s') -> %d, layer %p id %u refCount %u", a_layer.debugName, ok,
			reinterpret_cast<void*>(a_layer.ptr), a_layer.id, refs);
		return ok && a_layer.ptr;
	}

	bool Enable(const Layer& a_layer, std::uint32_t a_user, std::uint32_t a_other, bool a_enable) noexcept
	{
		const std::uintptr_t mgr = Deref(g_cfg.inputEnableSingleton);
		bool u = true, o = true;
		__try {
			if (a_user) {
				u = reinterpret_cast<EnableEvent_t>(g_cfg.enableUserEvent)(reinterpret_cast<void*>(mgr), a_layer.id, a_user, a_enable, kSenderMenu);
			}
			if (a_other) {
				o = reinterpret_cast<EnableEvent_t>(g_cfg.enableOtherEvent)(reinterpret_cast<void*>(mgr), a_layer.id, a_other, a_enable, kSenderMenu);
			}
		} __except (EXCEPTION_EXECUTE_HANDLER) {
			Log("EnableUserEvent / EnableOtherEvent FAULTED (code 0x%08lX)", GetExceptionCode());
			return false;
		}
		Log("layer %u '%s': %s user 0x%X -> %d, other 0x%X -> %d (thread %lu%s)", a_layer.id, a_layer.debugName,
			a_enable ? "ENABLE" : "DISABLE", a_user, u, a_other, o, GetCurrentThreadId(), MainTag());
		return u && o;
	}

	// ---- manager state ------------------------------------------------------------------------

	struct LayerRow
	{
		std::uint32_t user, other, refs;
		char          name[48];
	};
	struct State
	{
		std::uint32_t cachedUser, cachedOther, forcedUser, forcedOther;
		std::uint32_t layerCount, wrapperCount, nameCount;
		std::uint8_t  inSaveLoad;
		int           rows;
		int           index[64];
		LayerRow      row[64];
	};

	void Take(State& s) noexcept
	{
		std::memset(&s, 0, sizeof(s));
		const std::uintptr_t mgr = Deref(g_cfg.inputEnableSingleton);
		if (!mgr) {
			return;
		}
		ReadU32(mgr + 0x118, &s.cachedUser);
		ReadU32(mgr + 0x11C, &s.cachedOther);
		ReadU32(mgr + 0x120, &s.forcedUser);
		ReadU32(mgr + 0x124, &s.forcedOther);
		std::uintptr_t layers = 0, wrappers = 0, names = 0;
		ReadPtr(mgr + 0x130, &layers);
		ReadU32(mgr + 0x140, &s.layerCount);
		ReadPtr(mgr + 0x148, &wrappers);
		ReadU32(mgr + 0x158, &s.wrapperCount);
		ReadPtr(mgr + 0x160, &names);
		ReadU32(mgr + 0x170, &s.nameCount);
		ReadU8(mgr + 0x178, &s.inSaveLoad);
		const std::uint32_t n = s.layerCount < 512 ? s.layerCount : 512;
		for (std::uint32_t i = 0; i < n && s.rows < 64; ++i) {
			LayerRow r{};
			ReadU32(layers + i * 8, &r.user);
			ReadU32(layers + i * 8 + 4, &r.other);
			std::uintptr_t w = 0;
			if (i < s.wrapperCount && ReadPtr(wrappers + i * 8, &w) && w) {
				ReadU32(w + 4, &r.refs);
			}
			if (i < s.nameCount) {
				FixedString(names + i * 8, r.name, sizeof(r.name));
			}
			// a layer in use: referenced, or holding anything off
			if (r.refs > 0 || r.user != 0xFFFFFFFF || r.other != 0xFFFFFFFF) {
				s.index[s.rows] = static_cast<int>(i);
				s.row[s.rows++] = r;
			}
		}
	}

	bool Same(const State& a, const State& b) noexcept
	{
		if (a.cachedUser != b.cachedUser || a.cachedOther != b.cachedOther || a.forcedUser != b.forcedUser || a.forcedOther != b.forcedOther ||
			a.layerCount != b.layerCount || a.wrapperCount != b.wrapperCount || a.inSaveLoad != b.inSaveLoad || a.rows != b.rows) {
			return false;
		}
		for (int i = 0; i < a.rows; ++i) {
			if (a.index[i] != b.index[i] || a.row[i].user != b.row[i].user || a.row[i].other != b.row[i].other ||
				a.row[i].refs != b.row[i].refs || std::strcmp(a.row[i].name, b.row[i].name) != 0) {
				return false;
			}
		}
		return true;
	}

	void LogState(const State& s, const char* a_why) noexcept
	{
		char menus[384];
		DescribeMenus(menus, sizeof(menus));
		Log("STATE (%s): combined user 0x%08X other 0x%08X, forced user 0x%08X other 0x%08X, layers %u (wrappers %u, names %u), "
			"inSaveLoad %u, menus %s",
			a_why, s.cachedUser, s.cachedOther, s.forcedUser, s.forcedOther, s.layerCount, s.wrapperCount, s.nameCount, s.inSaveLoad, menus);
		for (int i = 0; i < s.rows; ++i) {
			const auto& r = s.row[i];
			Log("  layer %3d user 0x%08X other 0x%08X refs %u '%s'%s", s.index[i], r.user, r.other, r.refs, r.name,
				(r.user != 0xFFFFFFFF || r.other != 0xFFFFFFFF) ? "  <- holds something off" : "");
		}
	}

	// ---- keys ---------------------------------------------------------------------------------

	void ApplyOurs(bool a_on) noexcept
	{
		if (g_ours.on) {  // give back exactly what was taken
			Enable(g_ours, g_ours.applied.user, g_ours.applied.other, true);
			g_ours.on = false;
		}
		if (a_on) {
			g_ours.applied = kSets[g_set.load()];
			g_ours.on = Enable(g_ours, g_ours.applied.user, g_ours.applied.other, false);
		}
	}

	void OnKey(WPARAM a_vk) noexcept
	{
		if (a_vk == VK_F7) {
			if (!Allocate(g_ours)) {
				return;
			}
			const bool want = !g_ours.on;
			ApplyOurs(want);
			Say("MgSpike05 F7: Magelight layer %s (set '%s')", g_ours.on ? "ON, controls off" : "OFF, controls given back",
				kSets[g_set.load()].name);
		} else if (a_vk == VK_F8) {
			g_set.store((g_set.load() + 1) % kSetCount);
			if (g_ours.on) {
				ApplyOurs(true);
			}
			Say("MgSpike05 F8: set '%s' (%d of %d)%s", kSets[g_set.load()].name, g_set.load() + 1, kSetCount,
				g_ours.on ? ", applied now" : ", for the next F7");
		} else if (a_vk == VK_F11) {
			if (!Allocate(g_other)) {
				return;
			}
			g_other.on = !g_other.on;
			Enable(g_other, kOtherModEvents, 0, !g_other.on);
			Say("MgSpike05 F11: other-mod layer %s (Movement + Jumping)", g_other.on ? "ON, holds them off" : "OFF");
		}
	}

	WNDPROC g_origWndProc = nullptr;

	LRESULT CALLBACK H_WndProc(HWND a_hwnd, UINT a_msg, WPARAM a_wp, LPARAM a_lp)
	{
		if (a_msg == WM_KEYDOWN && !(a_lp & (1 << 30)) && (a_wp == VK_F7 || a_wp == VK_F8 || a_wp == VK_F11)) {
			OnKey(a_wp);
		}
		return CallWindowProcW(g_origWndProc, a_hwnd, a_msg, a_wp, a_lp);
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
			Log("window %p: window procedure %s. Keys: F7 Magelight layer, F8 its set, F11 other-mod layer", static_cast<void*>(hwnd),
				g_origWndProc ? "subclassed" : "SUBCLASS FAILED");
		}
		static State last{}, now{};
		Take(last);
		LogState(last, "start");
		for (;;) {
			Sleep(100);
			Take(now);
			if (!Same(now, last)) {
				LogState(now, "changed");
				last = now;
			}
		}
	}
}

namespace mg
{
	std::uint32_t ThreadId() noexcept { return GetCurrentThreadId(); }

	void StartControlsSpike(const ControlsSpikeConfig& a_config) noexcept
	{
		g_cfg = a_config;
		if (const HANDLE h = CreateThread(nullptr, 0, &Monitor, nullptr, 0, nullptr)) {
			CloseHandle(h);
		}
	}
}
