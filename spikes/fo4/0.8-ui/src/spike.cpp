// Phase 0.8 spike: UI sounds, HUD messages and the text-entry flag on Fallout 4 AE 1.11.240 (PortingPlan.md 0.8,
// docs/FO4_RESEARCH.md).
//   F7  play the next name of a list through UIUtils::PlayMenuSound (AE 2249707, powerof3 MIT as the hint): the
//       Skyrim built-ins' Fallout 4 counterparts, a lowercased name, a Skyrim-only name and an unknown one;
//   F8  the next HUD message variant through SendHUDMessage::ShowHUDMessage(message, sound, throttle, warning)
//       (AE 2222440): plain, with a sound, warning, throttled twice in a row;
//   F11 raise / lower our share of ControlMap's text-entry count (byte +0x140). The game's SetTextEntryMode is a
//       10-instruction inc/dec of that byte (dec floored at 0) with no AE id (NG 2268339 absent), so the spike, like
//       the host would, does the same write itself, on the window procedure's thread (the main thread).
// The count is logged on every change with the menu stack (does the console raise it?), and each key prints to the
// console. Throwaway.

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
	mg::UiSpikeConfig g_cfg{};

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


	// ---- sounds --------------------------------------------------------------------------------

	using PlayMenuSound_t = void (*)(const char*);
	using ShowHUDMessage_t = void (*)(const char*, const char*, bool, bool);

	constexpr const char* kSounds[] = {
		"UIMenuOK", "UIMenuCancel", "UIMenuPrevNext", "UIMenuFocus", "UIMenuInactive", "UIMenuPopUpGeneric",
		"UISelectOn", "UISelectOff", "UIPipBoyOKPress", "UIQuestNew",
		"uimenuok",           // lowercase: is the lookup case-insensitive?
		"UIMenuOKSD",         // Skyrim's EditorID: absent in Fallout4.esm
		"MgNoSuchSound",      // unknown
	};
	constexpr int kSoundCount = static_cast<int>(sizeof(kSounds) / sizeof(kSounds[0]));
	std::atomic<int> g_sound{ 0 };

	void PlaySoundNamed(const char* a_name) noexcept
	{
		__try {
			reinterpret_cast<PlayMenuSound_t>(g_cfg.playMenuSound)(a_name);
		} __except (EXCEPTION_EXECUTE_HANDLER) {
			Log("PlayMenuSound('%s') FAULTED (code 0x%08lX)", a_name, GetExceptionCode());
		}
	}

	// ---- HUD messages --------------------------------------------------------------------------

	struct Hud
	{
		const char* name;
		const char* text;
		const char* sound;
		bool        throttle, warning;
		int         times;
	};
	constexpr Hud kHuds[] = {
		{ "plain", "Magelight: a plain HUD message", "", false, false, 1 },
		{ "with sound UIMenuOK", "Magelight: a HUD message with a sound", "UIMenuOK", false, false, 1 },
		{ "warning", "Magelight: a warning HUD message", "", false, true, 1 },
		{ "throttled, sent twice", "Magelight: a throttled HUD message", "", true, false, 2 },
		{ "unthrottled, sent twice", "Magelight: an unthrottled HUD message", "", false, false, 2 },
	};
	constexpr int kHudCount = static_cast<int>(sizeof(kHuds) / sizeof(kHuds[0]));
	std::atomic<int> g_hud{ 0 };

	void ShowHud(const Hud& a_hud) noexcept
	{
		__try {
			for (int i = 0; i < a_hud.times; ++i) {
				reinterpret_cast<ShowHUDMessage_t>(g_cfg.showHUDMessage)(a_hud.text, a_hud.sound, a_hud.throttle, a_hud.warning);
			}
		} __except (EXCEPTION_EXECUTE_HANDLER) {
			Log("ShowHUDMessage FAULTED (code 0x%08lX)", GetExceptionCode());
		}
	}

	// ---- text entry ----------------------------------------------------------------------------

	constexpr std::uintptr_t kTextEntryCount = 0x140;  // ControlMap::byTextEntryCount (alandtse, powerof3)
	bool g_textEntry = false;                          // our share; window procedure thread only

	int ReadTextEntry() noexcept
	{
		const std::uintptr_t cm = Deref(g_cfg.controlMapSingleton);
		std::uint8_t v = 0;
		return cm && ReadU8(cm + kTextEntryCount, &v) ? static_cast<std::int8_t>(v) : -999;
	}

	// SetTextEntryMode as the game compiles it: inc on enable, dec (floored at 0) on disable.
	void SetTextEntry(bool a_enable) noexcept
	{
		const std::uintptr_t cm = Deref(g_cfg.controlMapSingleton);
		if (!cm) {
			return;
		}
		__try {
			auto& count = *reinterpret_cast<volatile std::int8_t*>(cm + kTextEntryCount);
			if (a_enable) {
				count = static_cast<std::int8_t>(count + 1);
			} else if (count) {
				count = static_cast<std::int8_t>(count - 1);
			}
		} __except (EXCEPTION_EXECUTE_HANDLER) {
		}
	}

	// ---- keys ---------------------------------------------------------------------------------

	void OnKey(WPARAM a_vk) noexcept
	{
		if (a_vk == VK_F7) {
			const int i = g_sound.load();
			g_sound.store((i + 1) % kSoundCount);
			PlaySoundNamed(kSounds[i]);
			Say("MgSpike08 F7: PlayMenuSound('%s') (%d of %d) thread %lu%s", kSounds[i], i + 1, kSoundCount, GetCurrentThreadId(), MainTag());
		} else if (a_vk == VK_F8) {
			const int i = g_hud.load();
			g_hud.store((i + 1) % kHudCount);
			ShowHud(kHuds[i]);
			Say("MgSpike08 F8: ShowHUDMessage '%s' (%d of %d)", kHuds[i].name, i + 1, kHudCount);
		} else if (a_vk == VK_F11) {
			const int before = ReadTextEntry();
			g_textEntry = !g_textEntry;
			SetTextEntry(g_textEntry);
			Say("MgSpike08 F11: our text entry %s, count %d -> %d", g_textEntry ? "ON" : "OFF", before, ReadTextEntry());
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
		if (hwnd) {
			g_origWndProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&H_WndProc)));
			Log("window %p: window procedure %s. Keys: F7 next sound, F8 next HUD message, F11 text entry", static_cast<void*>(hwnd),
				g_origWndProc ? "subclassed" : "SUBCLASS FAILED");
		}
		int last = -1000;
		char menus[512], lastMenus[512] = "";
		for (;;) {
			Sleep(50);
			const int now = ReadTextEntry();
			DescribeMenus(menus, sizeof(menus));
			if (now != last || std::strcmp(menus, lastMenus) != 0) {
				Log("STATE text-entry count %d (ours %s), menus %s", now, g_textEntry ? "on" : "off", menus);
				last = now;
				strcpy_s(lastMenus, menus);
			}
		}
	}
}

namespace mg
{
	std::uint32_t ThreadId() noexcept { return GetCurrentThreadId(); }

	void StartUiSpike(const UiSpikeConfig& a_config) noexcept
	{
		g_cfg = a_config;
		if (const HANDLE h = CreateThread(nullptr, 0, &Monitor, nullptr, 0, nullptr)) {
			CloseHandle(h);
		}
	}
}
