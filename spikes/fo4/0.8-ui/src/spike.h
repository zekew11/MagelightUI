#pragma once

#include <cstdint>

namespace mg
{
	// Every address the 0.8 spike uses, resolved and checked by main.cpp (AE 1.11.240).
	struct UiSpikeConfig
	{
		std::uintptr_t base = 0;
		std::uint32_t  mainThreadId = 0;
		void (*log)(const char*) noexcept = nullptr;

		std::uintptr_t rendererSingleton = 0;
		std::uintptr_t uiSingleton = 0;
		std::uintptr_t consoleLogSingleton = 0;
		std::uintptr_t controlMapSingleton = 0;  // ControlMap*: byTextEntryCount at +0x140

		std::uintptr_t playMenuSound = 0;     // UIUtils::PlayMenuSound(const char* editorID)
		std::uintptr_t showHUDMessage = 0;    // SendHUDMessage::ShowHUDMessage(message, sound, throttle, warning)
		std::uintptr_t consoleAddString = 0;  // ConsoleLog::AddString; 0 = log only
	};

	std::uint32_t ThreadId() noexcept;
	void          StartUiSpike(const UiSpikeConfig& a_config) noexcept;
}
