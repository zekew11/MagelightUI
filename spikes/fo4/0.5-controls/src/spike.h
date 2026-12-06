#pragma once

#include <cstdint>

namespace mg
{
	// Every address the 0.5 spike uses, resolved and checked by main.cpp (AE 1.11.240); spike.cpp
	// reaches the game only through these and its own SEH-guarded reads.
	struct ControlsSpikeConfig
	{
		std::uintptr_t base = 0;
		std::uint32_t  mainThreadId = 0;
		void (*log)(const char*) noexcept = nullptr;

		std::uintptr_t rendererSingleton = 0;     // window for the keys
		std::uintptr_t uiSingleton = 0;           // the menu stack, for context
		std::uintptr_t inputEnableSingleton = 0;  // BSInputEnableManager*
		std::uintptr_t consoleLogSingleton = 0;

		std::uintptr_t allocateNewLayer = 0;  // bool (mgr, BSTSmartPointer<BSInputEnableLayer>&, const char* debugName)
		std::uintptr_t enableUserEvent = 0;   // bool (mgr, layerID, USER_EVENT_FLAG, bool enable, SENDER_ID)
		std::uintptr_t enableOtherEvent = 0;  // bool (mgr, layerID, OTHER_EVENT_FLAG, bool enable, SENDER_ID)
		std::uintptr_t consoleAddString = 0;  // ConsoleLog::AddString(log, const char*); 0 = log only
	};

	std::uint32_t ThreadId() noexcept;
	void          StartControlsSpike(const ControlsSpikeConfig& a_config) noexcept;
}
