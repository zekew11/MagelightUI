#pragma once

#include <cstdint>

namespace mg
{
	// Every address the 0.4 spike uses, resolved by main.cpp from AE 1.11.240 ids (try_id2offset);
	// 0 when the id is missing. spike.cpp never includes CommonLibF4: it reaches the game only
	// through these and its own SEH-guarded reads.
	struct MenuSpikeConfig
	{
		std::uintptr_t base = 0;
		std::uint32_t  mainThreadId = 0;
		void (*log)(const char*) noexcept = nullptr;

		// singletons (the global holds the object's pointer)
		std::uintptr_t rendererSingleton = 0;
		std::uintptr_t uiSingleton = 0;
		std::uintptr_t uiMessageQueueSingleton = 0;
		std::uintptr_t scaleformManagerSingleton = 0;
		std::uintptr_t menuCursorSingleton = 0;
		std::uintptr_t consoleLogSingleton = 0;

		// functions
		std::uintptr_t registerMenu = 0;          // UI::RegisterMenu(UI*, const char*, create, staticUpdate)
		std::uintptr_t addMessage = 0;            // UIMessageQueue::AddMessage(queue, const BSFixedString&, type)
		std::uintptr_t loadMovie = 0;             // BSScaleformManager::LoadMovie(mgr, menu, Ptr<Movie>&, name, objPath, scale, alpha, bool)
		std::uintptr_t imenuCtor = 0;             // IMenu::IMenu(this)
		std::uintptr_t imenuDtor = 0;             // IMenu::~IMenu(this), non-deleting
		std::uintptr_t imenuProcessMessage = 0;   // IMenu slot 3
		std::uintptr_t imenuAdvanceMovie = 0;     // IMenu slot 4
		std::uintptr_t fixedStringCtor = 0;       // BSFixedString::BSFixedString(this, const char*)
		std::uintptr_t fixedStringDtor = 0;       // BSFixedString::~BSFixedString(this)
		std::uintptr_t consoleAddString = 0;      // ConsoleLog::AddString(log, const char*), takes its own lock

		// vtables
		std::uintptr_t vtIMenu = 0;               // IMenu primary
		std::uintptr_t vtIMenuInput = 0;          // IMenu's BSInputEventUser subobject (+0x10)
		std::uintptr_t vtCursorMenu = 0;          // CursorMenu primary
	};

	std::uint32_t ThreadId() noexcept;
	void          StartMenuSpike(const MenuSpikeConfig& a_config) noexcept;
}
