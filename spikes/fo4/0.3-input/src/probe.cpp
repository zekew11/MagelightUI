// Phase 0.3 spike: how input reaches Fallout 4 (AE 1.11.240), PortingPlan.md 0.3.
//
// The executable imports no DirectInput: keyboard and mouse come through Raw Input
// (RegisterRawInputDevices / GetRawInputData), the pad through XInput 1.3. This probe records:
//   - every RegisterRawInputDevices call (usage, flags such as RIDEV_NOLEGACY, target window);
//   - GetRawInputData calls by thread and device type;
//   - which window messages arrive (WM_KEYDOWN / WM_CHAR / WM_INPUT / mouse / IME / focus);
//   - each PC device's Poll (vtable slot 1): which thread, how often;
//   - each receiver's PerformInputProcessing (slot 0): the order they get the event queue in;
//   - the decoded button / character / connect events, with the UI menu stack at the time;
//   - GetAsyncKeyState, ClipCursor, SetCursorPos and ShowCursor callers (for invariants 6 and 17).
// Throwaway. Game memory is read under SEH; hooks only count and log.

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

#include "probe.h"

namespace
{
	mg::InputProbeConfig g_cfg{};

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

	const char* MainTag(DWORD a_tid) noexcept { return a_tid == g_cfg.mainThreadId ? " MAIN" : ""; }

	// ---- guarded reads ----------------------------------------------------------------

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
	bool ReadF32(std::uintptr_t a, float* o) noexcept
	{
		__try { *o = *reinterpret_cast<const float*>(a); return true; }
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

	// A BSFixedString's text: the field holds a BSStringPool::Entry*; a shallow entry (flag
	// 0x4000 at +0x08) forwards through _left (+0x00); the characters follow the 0x18-byte entry.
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
		std::uintptr_t ui = 0, data = 0;
		std::uint32_t  size = 0;
		if (!ReadPtr(g_cfg.uiSingleton, &ui) || !ui || !ReadPtr(ui + 0x190, &data) || !ReadU32(ui + 0x1A0, &size) || size > 24) {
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
				put(">");
			}
			put(name);
		}
		put("]");
	}

	// ---- hook plumbing ------------------------------------------------------------------

	bool PatchPointer(void** a_slot, void* a_hook, void** a_orig) noexcept
	{
		DWORD old = 0;
		if (!VirtualProtect(a_slot, sizeof(void*), PAGE_EXECUTE_READWRITE, &old)) {
			return false;
		}
		*a_orig = *a_slot;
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

	// ---- per-thread counters ------------------------------------------------------------

	struct Counter
	{
		const char*                name;
		std::atomic<std::uint32_t> threads[16]{};  // every thread seen (0.3b: all of them, not two)
		std::atomic<std::uint64_t> calls{ 0 };
		std::uint64_t              reported{ 0 };
	};

	void DescribeMenus(char* a_out, std::size_t a_size) noexcept;

	void Count(Counter& c) noexcept
	{
		const DWORD tid = GetCurrentThreadId();
		for (int i = 0; i < 16; ++i) {
			std::uint32_t seen = c.threads[i].load(std::memory_order_relaxed);
			if (seen == tid) {
				break;
			}
			if (seen == 0 && c.threads[i].compare_exchange_strong(seen, tid)) {
				char menus[256];
				DescribeMenus(menus, sizeof(menus));
				Log("%s %s on thread %lu%s %s", c.name, i == 0 ? "FIRST" : "NEW THREAD", tid, MainTag(tid), menus);
				break;
			}
			if (seen == tid) {
				break;
			}
		}
		c.calls.fetch_add(1, std::memory_order_relaxed);
	}

	// 0.3b mute test: F7 cycles 0 off -> 1 skip BSPCKeyboardDevice::Poll -> 2 drop keyboard WM_INPUT
	// before the game's window procedure -> 0. A keyboard event reaching a receiver while muted is a LEAK.
	std::atomic<int> g_mute{ 0 };
	const char*      kMuteNames[3] = { "OFF", "SKIP-POLL", "DROP-WM_INPUT" };
	std::atomic<std::uint64_t> g_droppedRaw{ 0 };

	// ---- user32 import hooks ------------------------------------------------------------

	Counter g_rawKeyboard{ "GetRawInputData(keyboard)" };
	Counter g_rawMouse{ "GetRawInputData(mouse)" };
	Counter g_rawHid{ "GetRawInputData(hid)" };
	Counter g_asyncKey{ "GetAsyncKeyState" };
	Counter g_clipCursor{ "ClipCursor" };
	Counter g_setCursorPos{ "SetCursorPos" };
	Counter g_showCursor{ "ShowCursor" };

	using RegisterRawInputDevices_t = BOOL(WINAPI*)(PCRAWINPUTDEVICE, UINT, UINT);
	using GetRawInputData_t = UINT(WINAPI*)(HRAWINPUT, UINT, LPVOID, PUINT, UINT);
	using GetAsyncKeyState_t = SHORT(WINAPI*)(int);
	using ClipCursor_t = BOOL(WINAPI*)(const RECT*);
	using SetCursorPos_t = BOOL(WINAPI*)(int, int);
	using ShowCursor_t = int(WINAPI*)(BOOL);
	RegisterRawInputDevices_t o_RegisterRawInputDevices = nullptr;
	GetRawInputData_t         o_GetRawInputData = nullptr;
	GetAsyncKeyState_t        o_GetAsyncKeyState = nullptr;
	ClipCursor_t              o_ClipCursor = nullptr;
	SetCursorPos_t            o_SetCursorPos = nullptr;
	ShowCursor_t              o_ShowCursor = nullptr;

	BOOL WINAPI H_RegisterRawInputDevices(PCRAWINPUTDEVICE a_devs, UINT a_count, UINT a_size)
	{
		const BOOL ok = o_RegisterRawInputDevices(a_devs, a_count, a_size);
		for (UINT i = 0; a_devs && i < a_count; ++i) {
			const auto& d = a_devs[i];
			const DWORD f = d.dwFlags;
			Log("RegisterRawInputDevices[%u/%u] thread %lu%s: usagePage 0x%X usage 0x%X flags 0x%lX%s%s%s%s%s%s hwnd %p -> %d",
				i + 1, a_count, GetCurrentThreadId(), MainTag(GetCurrentThreadId()), d.usUsagePage, d.usUsage, f,
				(f & RIDEV_REMOVE) ? " REMOVE" : "", ((f & RIDEV_NOLEGACY) == RIDEV_NOLEGACY) ? " NOLEGACY" : "",
				(f & RIDEV_INPUTSINK) ? " INPUTSINK" : "", (f & RIDEV_NOHOTKEYS) ? " NOHOTKEYS" : "",
				(f & RIDEV_APPKEYS) ? " APPKEYS" : "", (f & RIDEV_CAPTUREMOUSE) ? " CAPTUREMOUSE" : "",
				static_cast<void*>(d.hwndTarget), ok);
		}
		return ok;
	}

	UINT WINAPI H_GetRawInputData(HRAWINPUT a_raw, UINT a_cmd, LPVOID a_data, PUINT a_size, UINT a_header)
	{
		const UINT r = o_GetRawInputData(a_raw, a_cmd, a_data, a_size, a_header);
		if (a_data && r != static_cast<UINT>(-1) && a_cmd == RID_INPUT) {
			const auto type = static_cast<const RAWINPUT*>(a_data)->header.dwType;
			Count(type == RIM_TYPEKEYBOARD ? g_rawKeyboard : type == RIM_TYPEMOUSE ? g_rawMouse : g_rawHid);
		}
		return r;
	}

	SHORT WINAPI H_GetAsyncKeyState(int a_vk)
	{
		Count(g_asyncKey);
		static std::atomic<std::uint32_t> seenKeys[8]{};  // 256-bit set of the keys asked for
		if (a_vk >= 0 && a_vk < 256) {
			const std::uint32_t bit = 1u << (a_vk & 31);
			if (!(seenKeys[a_vk >> 5].fetch_or(bit) & bit)) {
				Log("GetAsyncKeyState asks for vk 0x%02X (thread %lu%s)", a_vk, GetCurrentThreadId(), MainTag(GetCurrentThreadId()));
			}
		}
		return o_GetAsyncKeyState(a_vk);
	}
	BOOL WINAPI H_ClipCursor(const RECT* a_rect)
	{
		Count(g_clipCursor);
		static std::atomic<int> logged{ 0 };
		if (logged.fetch_add(1) < 12) {
			if (a_rect) {
				Log("ClipCursor(%ld,%ld,%ld,%ld) thread %lu%s", a_rect->left, a_rect->top, a_rect->right, a_rect->bottom, GetCurrentThreadId(), MainTag(GetCurrentThreadId()));
			} else {
				Log("ClipCursor(NULL) thread %lu%s", GetCurrentThreadId(), MainTag(GetCurrentThreadId()));
			}
		}
		return o_ClipCursor(a_rect);
	}
	BOOL WINAPI H_SetCursorPos(int a_x, int a_y)
	{
		Count(g_setCursorPos);
		return o_SetCursorPos(a_x, a_y);
	}
	int WINAPI H_ShowCursor(BOOL a_show)
	{
		Count(g_showCursor);
		const int r = o_ShowCursor(a_show);
		static std::atomic<int> logged{ 0 };
		if (logged.fetch_add(1) < 12) {
			Log("ShowCursor(%d) -> %d thread %lu%s", a_show, r, GetCurrentThreadId(), MainTag(GetCurrentThreadId()));
		}
		return r;
	}

	void HookImport(const char* a_name, void* a_hook, void** a_orig) noexcept
	{
		void** slot = FindImport("USER32.dll", a_name);
		if (!slot) {
			Log("import %s: not found", a_name);
			return;
		}
		Log("import %s: %s", a_name, PatchPointer(slot, a_hook, a_orig) ? "hooked" : "PATCH FAILED");
	}

	// ---- window procedure -----------------------------------------------------------------

	struct MsgCount
	{
		UINT                       msg;
		const char*                name;
		std::atomic<std::uint64_t> n{ 0 };
		std::uint64_t              reported{ 0 };
	};
	MsgCount g_msgs[] = {
		{ WM_KEYDOWN, "WM_KEYDOWN" }, { WM_KEYUP, "WM_KEYUP" }, { WM_SYSKEYDOWN, "WM_SYSKEYDOWN" },
		{ WM_CHAR, "WM_CHAR" }, { WM_SYSCHAR, "WM_SYSCHAR" }, { WM_INPUT, "WM_INPUT" },
		{ WM_MOUSEMOVE, "WM_MOUSEMOVE" }, { WM_LBUTTONDOWN, "WM_LBUTTONDOWN" }, { WM_RBUTTONDOWN, "WM_RBUTTONDOWN" },
		{ WM_MOUSEWHEEL, "WM_MOUSEWHEEL" }, { WM_SETCURSOR, "WM_SETCURSOR" },
		{ WM_IME_SETCONTEXT, "WM_IME_SETCONTEXT" }, { WM_IME_STARTCOMPOSITION, "WM_IME_STARTCOMPOSITION" },
		{ WM_IME_COMPOSITION, "WM_IME_COMPOSITION" }, { WM_IME_NOTIFY, "WM_IME_NOTIFY" },
		{ WM_INPUTLANGCHANGE, "WM_INPUTLANGCHANGE" }, { WM_ACTIVATEAPP, "WM_ACTIVATEAPP" },
		{ WM_SETFOCUS, "WM_SETFOCUS" }, { WM_KILLFOCUS, "WM_KILLFOCUS" },
	};
	WNDPROC g_origWndProc = nullptr;

	LRESULT CALLBACK H_WndProc(HWND a_hwnd, UINT a_msg, WPARAM a_wp, LPARAM a_lp)
	{
		if (a_msg == WM_KEYDOWN && a_wp == VK_F7 && !(a_lp & (1 << 30))) {
			const int next = (g_mute.load() + 1) % 3;
			g_mute.store(next);
			char menus[256];
			DescribeMenus(menus, sizeof(menus));
			Log("==== MUTE %s (dropped keyboard WM_INPUT so far %llu) %s", kMuteNames[next],
				static_cast<unsigned long long>(g_droppedRaw.load()), menus);
		}
		if (a_msg == WM_INPUT && g_mute.load() == 2) {
			RAWINPUTHEADER hdr{};
			UINT size = sizeof(hdr);
			if (GetRawInputData(reinterpret_cast<HRAWINPUT>(a_lp), RID_HEADER, &hdr, &size, sizeof(RAWINPUTHEADER)) != static_cast<UINT>(-1) &&
				hdr.dwType == RIM_TYPEKEYBOARD) {
				g_droppedRaw.fetch_add(1);
				return DefWindowProcW(a_hwnd, a_msg, a_wp, a_lp);  // frees the raw input; the game never reads it
			}
		}
		for (auto& m : g_msgs) {
			if (m.msg == a_msg) {
				if (m.n.fetch_add(1, std::memory_order_relaxed) == 0) {
					Log("FIRST %s on thread %lu%s (wParam 0x%llX lParam 0x%llX)", m.name, GetCurrentThreadId(),
						MainTag(GetCurrentThreadId()), static_cast<unsigned long long>(a_wp), static_cast<unsigned long long>(a_lp));
				}
				if (a_msg == WM_KEYDOWN || a_msg == WM_CHAR || a_msg == WM_ACTIVATEAPP || a_msg == WM_IME_SETCONTEXT) {
					static std::atomic<int> logged{ 0 };
					if (logged.fetch_add(1) < 40) {
						char menus[256];
						DescribeMenus(menus, sizeof(menus));
						Log("  %s wParam 0x%llX lParam 0x%llX %s", m.name, static_cast<unsigned long long>(a_wp),
							static_cast<unsigned long long>(a_lp), menus);
					}
				}
				break;
			}
		}
		return CallWindowProcW(g_origWndProc, a_hwnd, a_msg, a_wp, a_lp);
	}

	// ---- device Poll (slot 1) -----------------------------------------------------------------

	using Poll_t = void (*)(void*, float);
	Counter g_pollKeyboard{ "BSPCKeyboardDevice::Poll" };
	Counter g_pollMouse{ "BSPCMouseDevice::Poll" };
	Counter g_pollGamepad{ "BSPCGamepadDevice::Poll" };
	Counter g_pollVirtual{ "BSPCVirtualKeyboardDevice::Poll" };
	Poll_t  o_pollKeyboard = nullptr, o_pollMouse = nullptr, o_pollGamepad = nullptr, o_pollVirtual = nullptr;

	void H_PollKeyboard(void* a_this, float a_dt)
	{
		Count(g_pollKeyboard);
		if (g_mute.load(std::memory_order_relaxed) == 1) {
			return;
		}
		o_pollKeyboard(a_this, a_dt);
	}
	void H_PollMouse(void* a_this, float a_dt) { Count(g_pollMouse); o_pollMouse(a_this, a_dt); }
	void H_PollGamepad(void* a_this, float a_dt) { Count(g_pollGamepad); o_pollGamepad(a_this, a_dt); }
	void H_PollVirtual(void* a_this, float a_dt) { Count(g_pollVirtual); o_pollVirtual(a_this, a_dt); }

	// ---- receivers (slot 0) -------------------------------------------------------------------

	enum Receiver
	{
		kUI,
		kMenuControls,
		kPlayerControls,
		kPlayerCamera,
		kReceivers
	};
	const char* kReceiverNames[kReceivers] = { "UI", "MenuControls", "PlayerControls", "PlayerCamera" };
	using Perform_t = void (*)(void*, const void*);
	Perform_t o_perform[kReceivers] = {};
	Counter   g_perform[kReceivers] = { { "UI::PerformInputProcessing" }, { "MenuControls::PerformInputProcessing" },
		  { "PlayerControls::PerformInputProcessing" }, { "PlayerCamera::PerformInputProcessing" } };

	SRWLOCK g_roundLock = SRWLOCK_INIT;
	char    g_round[128] = "";      // receivers called in the current round
	bool    g_seen[kReceivers] = {};
	char    g_lastRound[128] = "";  // last logged order
	bool    g_roundHadEvents = false;

	// Logs the interesting events of a queue: button down / up, characters, connects.
	void DescribeQueue(std::uintptr_t a_head) noexcept
	{
		int moves = 0, sticks = 0, others = 0;
		std::uintptr_t ev = a_head;
		for (int i = 0; ev && i < 128; ++i) {
			std::uint32_t device = 0, type = 0;
			if (!ReadU32(ev + 0x08, &device) || !ReadU32(ev + 0x10, &type)) {
				break;
			}
			switch (type) {
			case 0:  // kButton
				{
					float value = 0, held = 0;
					std::uint32_t id = 0;
					ReadF32(ev + 0x38, &value);
					ReadF32(ev + 0x3C, &held);
					ReadU32(ev + 0x30, &id);
					const bool down = value != 0.0f && held == 0.0f;
					const bool up = value == 0.0f && held != 0.0f;
					if (down || up) {
						char user[64], menus[256];
						FixedString(ev + 0x28, user, sizeof(user));
						DescribeMenus(menus, sizeof(menus));
						std::uint32_t timeCode = 0;
						ReadU32(ev + 0x20, &timeCode);
						const bool leak = device == 0 && g_mute.load() != 0;
						Log("  %sevent BUTTON %s device %u idCode 0x%X userEvent '%s' held %.2f ev %p time %u thread %lu%s %s",
							leak ? "LEAK " : "", down ? "DOWN" : "UP  ", device, id, user, held, reinterpret_cast<void*>(ev), timeCode,
							GetCurrentThreadId(), MainTag(GetCurrentThreadId()), menus);
					}
					break;
				}
			case 1:  // kMouseMove
			case 2:  // kCursorMove
				++moves;
				break;
			case 3:  // kChar
				{
					std::uint32_t ch = 0;
					ReadU32(ev + 0x28, &ch);
					char menus[256];
					DescribeMenus(menus, sizeof(menus));
					Log("  %sevent CHAR device %u charCode 0x%X '%c' %s", device == 0 && g_mute.load() != 0 ? "LEAK " : "", device, ch,
						(ch >= 0x20 && ch < 0x7F) ? static_cast<char>(ch) : '?', menus);
					break;
				}
			case 4:  // kThumbstick
				++sticks;
				break;
			case 5:  // kDeviceConnect
				Log("  event DEVICE CONNECT device %u", device);
				break;
			default:
				++others;
				break;
			}
			if (!ReadPtr(ev + 0x18, &ev)) {
				break;
			}
		}
		(void)moves;
		(void)sticks;
		(void)others;
	}

	void OnPerform(Receiver a_r, const void* a_head) noexcept
	{
		Count(g_perform[a_r]);
		AcquireSRWLockExclusive(&g_roundLock);
		if (g_seen[a_r]) {  // a receiver seen twice: the previous round is over
			if (std::strcmp(g_round, g_lastRound) != 0) {
				Log("receiver order: %s (thread %lu%s)", g_round, GetCurrentThreadId(), MainTag(GetCurrentThreadId()));
				std::memcpy(g_lastRound, g_round, sizeof(g_round));
			}
			g_round[0] = '\0';
			std::memset(g_seen, 0, sizeof(g_seen));
			g_roundHadEvents = false;
		}
		const bool first = g_round[0] == '\0';
		g_seen[a_r] = true;
		if (!first) {
			strncat_s(g_round, " > ", _TRUNCATE);
		}
		strncat_s(g_round, kReceiverNames[a_r], _TRUNCATE);
		const bool describe = a_head && !g_roundHadEvents;
		if (a_head) {
			g_roundHadEvents = true;
		}
		ReleaseSRWLockExclusive(&g_roundLock);
		if (describe) {
			DescribeQueue(reinterpret_cast<std::uintptr_t>(a_head));
		}
	}

	void H_PerformUI(void* t, const void* h) { OnPerform(kUI, h); o_perform[kUI](t, h); }
	void H_PerformMenu(void* t, const void* h) { OnPerform(kMenuControls, h); o_perform[kMenuControls](t, h); }
	void H_PerformPlayer(void* t, const void* h) { OnPerform(kPlayerControls, h); o_perform[kPlayerControls](t, h); }
	void H_PerformCamera(void* t, const void* h) { OnPerform(kPlayerCamera, h); o_perform[kPlayerCamera](t, h); }

	void HookSlot(const char* a_what, std::uintptr_t a_vtable, int a_slot, void* a_hook, void** a_orig) noexcept
	{
		if (!a_vtable) {
			Log("%s: vtable not resolved", a_what);
			return;
		}
		auto slot = reinterpret_cast<void**>(a_vtable) + a_slot;
		Log("%s: vtable +0x%llX slot %d -> +0x%llX %s", a_what, static_cast<unsigned long long>(a_vtable - g_cfg.base), a_slot,
			static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(*slot) - g_cfg.base),
			PatchPointer(slot, a_hook, a_orig) ? "hooked" : "PATCH FAILED");
	}

	// ---- watcher: window subclass + periodic summary --------------------------------------------

	void Summary() noexcept
	{
		char line[1024];
		int  used = std::snprintf(line, sizeof(line), "summary (5 s):");
		auto add = [&](const char* name, std::uint64_t total, std::uint64_t& reported) {
			const auto d = total - reported;
			reported = total;
			if (d && used < static_cast<int>(sizeof(line)) - 64) {
				used += std::snprintf(line + used, sizeof(line) - used, " %s=%llu", name, static_cast<unsigned long long>(d));
			}
		};
		Counter* counters[] = { &g_pollKeyboard, &g_pollMouse, &g_pollGamepad, &g_pollVirtual, &g_perform[0], &g_perform[1],
			&g_perform[2], &g_perform[3], &g_rawKeyboard, &g_rawMouse, &g_rawHid, &g_asyncKey, &g_clipCursor, &g_setCursorPos, &g_showCursor };
		for (auto c : counters) {
			add(c->name, c->calls.load(std::memory_order_relaxed), c->reported);
		}
		for (auto& m : g_msgs) {
			add(m.name, m.n.load(std::memory_order_relaxed), m.reported);
		}
		Log("%s", line);
	}

	DWORD WINAPI Watcher(LPVOID) noexcept
	{
		HWND hwnd = nullptr;
		for (int i = 0; i < 300000 && !hwnd; ++i) {
			std::uintptr_t rd = 0, h = 0;
			if (ReadPtr(g_cfg.rendererSingleton, &rd) && rd && ReadPtr(rd + 0x58, &h) && h) {
				hwnd = reinterpret_cast<HWND>(h);
				break;
			}
			Sleep(2);
		}
		if (!hwnd) {
			Log("watcher: no game window; window procedure not subclassed");
		} else {
			DWORD pid = 0;
			const DWORD wt = GetWindowThreadProcessId(hwnd, &pid);
			g_origWndProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&H_WndProc)));
			Log("window %p (thread %lu%s, unicode %d): window procedure %s", static_cast<void*>(hwnd), wt, MainTag(wt),
				IsWindowUnicode(hwnd), g_origWndProc ? "subclassed" : "SUBCLASS FAILED");
		}
		for (;;) {
			Sleep(5000);
			Summary();
		}
	}
}

namespace mg
{
	std::uint32_t ThreadId() noexcept { return GetCurrentThreadId(); }

	void StartInputProbe(const InputProbeConfig& a_config) noexcept
	{
		g_cfg = a_config;

		HookImport("RegisterRawInputDevices", reinterpret_cast<void*>(&H_RegisterRawInputDevices), reinterpret_cast<void**>(&o_RegisterRawInputDevices));
		HookImport("GetRawInputData", reinterpret_cast<void*>(&H_GetRawInputData), reinterpret_cast<void**>(&o_GetRawInputData));
		HookImport("GetAsyncKeyState", reinterpret_cast<void*>(&H_GetAsyncKeyState), reinterpret_cast<void**>(&o_GetAsyncKeyState));
		HookImport("ClipCursor", reinterpret_cast<void*>(&H_ClipCursor), reinterpret_cast<void**>(&o_ClipCursor));
		HookImport("SetCursorPos", reinterpret_cast<void*>(&H_SetCursorPos), reinterpret_cast<void**>(&o_SetCursorPos));
		HookImport("ShowCursor", reinterpret_cast<void*>(&H_ShowCursor), reinterpret_cast<void**>(&o_ShowCursor));

		HookSlot("BSPCKeyboardDevice::Poll", g_cfg.vtKeyboard, 1, reinterpret_cast<void*>(&H_PollKeyboard), reinterpret_cast<void**>(&o_pollKeyboard));
		HookSlot("BSPCMouseDevice::Poll", g_cfg.vtMouse, 1, reinterpret_cast<void*>(&H_PollMouse), reinterpret_cast<void**>(&o_pollMouse));
		HookSlot("BSPCGamepadDevice::Poll", g_cfg.vtGamepad, 1, reinterpret_cast<void*>(&H_PollGamepad), reinterpret_cast<void**>(&o_pollGamepad));
		HookSlot("BSPCVirtualKeyboardDevice::Poll", g_cfg.vtVirtualKeyboard, 1, reinterpret_cast<void*>(&H_PollVirtual), reinterpret_cast<void**>(&o_pollVirtual));

		HookSlot("UI::PerformInputProcessing", g_cfg.vtUI, 0, reinterpret_cast<void*>(&H_PerformUI), reinterpret_cast<void**>(&o_perform[kUI]));
		HookSlot("MenuControls::PerformInputProcessing", g_cfg.vtMenuControls, 0, reinterpret_cast<void*>(&H_PerformMenu), reinterpret_cast<void**>(&o_perform[kMenuControls]));
		HookSlot("PlayerControls::PerformInputProcessing", g_cfg.vtPlayerControls, 0, reinterpret_cast<void*>(&H_PerformPlayer), reinterpret_cast<void**>(&o_perform[kPlayerControls]));
		HookSlot("PlayerCamera::PerformInputProcessing", g_cfg.vtPlayerCamera, 0, reinterpret_cast<void*>(&H_PerformCamera), reinterpret_cast<void**>(&o_perform[kPlayerCamera]));

		if (const HANDLE h = CreateThread(nullptr, 0, &Watcher, nullptr, 0, nullptr)) {
			CloseHandle(h);
		}
	}
}
