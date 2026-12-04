#pragma once

// Phase 0.3 spike: the input pipeline probe, implemented with Windows headers in probe.cpp
// (kept out of the translation unit that includes CommonLibF4).

#include <cstdint>

namespace mg
{
	using LogFn = void (*)(const char* a_line) noexcept;

	struct InputProbeConfig
	{
		std::uintptr_t base;               // Fallout4.exe image base
		std::uintptr_t rendererSingleton;  // RendererData* global (AE id 2704429)
		std::uintptr_t uiSingleton;        // UI* global (AE id 4796314)
		std::uint32_t  mainThreadId;
		LogFn          log;

		// vtables (absolute addresses; 0 = not resolved). Device Poll is slot 1, a receiver's
		// PerformInputProcessing slot 0 (docs/FO4_RESEARCH.md 0.3).
		std::uintptr_t vtKeyboard;
		std::uintptr_t vtMouse;
		std::uintptr_t vtGamepad;
		std::uintptr_t vtVirtualKeyboard;
		std::uintptr_t vtUI;
		std::uintptr_t vtMenuControls;
		std::uintptr_t vtPlayerControls;
		std::uintptr_t vtPlayerCamera;
	};

	// Installs everything: user32 import hooks now (RegisterRawInputDevices, GetRawInputData,
	// GetAsyncKeyState, ClipCursor, SetCursorPos, ShowCursor), device Poll and receiver hooks
	// now, and the window-procedure subclass once the game window exists.
	void StartInputProbe(const InputProbeConfig& a_config) noexcept;

	[[nodiscard]] std::uint32_t ThreadId() noexcept;
}
