// Phase 0.6 spike (PortingPlan.md 0.6, docs/FO4_RESEARCH.md): the composite hook. Addresses as in 0.4.
// Throwaway; ids resolve through try_id2offset, never a CommonLibF4 inline function, and every
// address is checked (vtable slots against function ids, function prologues) before any hook.
//
// Log: My Games\Fallout4\F4SE\MgSpike06.log

#include "F4SE/F4SE.h"
#include "REL/REL.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <string_view>

#include "spike.h"

using namespace std::literals;
namespace logger = F4SE::log;

namespace
{
	// AE 1.11.240. Provenance (docs/FO4_RESEARCH.md 0.4):
	//   singletons: RendererData, UI verified in 0.1; UIMessageQueue, BSScaleformManager, MenuCursor from
	//     powerof3/CommonLibF4 (MIT) as hints, each seen loaded by CursorMenu's create function below;
	//   functions: found in this executable by following the "CursorMenu" string to UI::RegisterMenu and
	//     CursorMenu's create function (IMenu ctor, LoadMovie), and IMenu's vtable (RTTI scan);
	//     AddMessage keeps its NG id (alandtse, MIT), checked here by its prologue.
	constexpr std::uint64_t kRendererDataSingleton = 2704429;
	constexpr std::uint64_t kUISingleton = 4796314;
	constexpr std::uint64_t kUIMessageQueueSingleton = 4796377;
	constexpr std::uint64_t kScaleformManagerSingleton = 4796889;
	constexpr std::uint64_t kMenuCursorSingleton = 4803837;
	constexpr std::uint64_t kRegisterMenu = 2284766;
	constexpr std::uint64_t kAddMessage = 2284929;
	constexpr std::uint64_t kLoadMovie = 2287422;
	constexpr std::uint64_t kIMenuCtor = 2287369;
	constexpr std::uint64_t kIMenuDtor = 2287370;
	constexpr std::uint64_t kIMenuDeletingDtor = 2287397;
	constexpr std::uint64_t kIMenuInputDtorThunk = 2287396;
	constexpr std::uint64_t kIMenuProcessMessage = 2287371;
	constexpr std::uint64_t kIMenuAdvanceMovie = 2287372;
	constexpr std::uint64_t kCursorMenuProcessMessage = 2248669;
	constexpr std::uint64_t kFixedStringCtor = 2268666;
	constexpr std::uint64_t kFixedStringDtor = 2268670;
	constexpr std::uint64_t kConsoleLogSingleton = 4797437;  // powerof3 (MIT) hint
	constexpr std::uint64_t kConsoleAddString = 2248593;     // NG id kept on AE (alandtse, MIT); spinlock + append
	constexpr std::uint64_t kVtIMenu = 1345832;
	constexpr std::uint64_t kVtIMenuInput = 986550;
	constexpr std::uint64_t kVtCursorMenu = 245579;
	constexpr std::uint64_t kIMenuPreDisplay = 2717562;   // IMenu slot 5, a shared `ret 0` stub
	constexpr std::uint64_t kIMenuPostDisplay = 2717553;  // IMenu slot 6, a shared `ret 0` stub

	void LogLine(const char* a_line) noexcept { logger::info("{}", a_line); }

	std::uintptr_t Resolve(std::string_view a_what, std::uint64_t a_id)
	{
		const auto off = REL::IDDB::get().try_id2offset(a_id);
		if (!off) {
			logger::error("{} (id {}) is not in the address library", a_what, a_id);
			return 0;
		}
		return REL::Module::get().base() + *off;
	}

	bool Prologue(std::string_view a_what, std::uintptr_t a_addr, std::initializer_list<std::uint8_t> a_bytes)
	{
		if (!a_addr) {
			return false;
		}
		if (std::memcmp(reinterpret_cast<const void*>(a_addr), std::data(a_bytes), a_bytes.size()) != 0) {
			logger::error("{}: prologue mismatch at +0x{:X}", a_what, a_addr - REL::Module::get().base());
			return false;
		}
		return true;
	}

	bool Slot(std::string_view a_what, std::uintptr_t a_vtable, int a_slot, std::uintptr_t a_expected)
	{
		if (!a_vtable || !a_expected) {
			return false;
		}
		const auto got = reinterpret_cast<const std::uintptr_t*>(a_vtable)[a_slot];
		if (got != a_expected) {
			logger::error("{}: slot {} is +0x{:X}, expected +0x{:X}", a_what, a_slot, got - REL::Module::get().base(),
				a_expected - REL::Module::get().base());
			return false;
		}
		return true;
	}
}

F4SE_EXPORT constinit auto F4SEPlugin_Version = []() noexcept {
	F4SE::PluginVersionData data{};
	data.PluginVersion({ 0, 6, 0, 0 });
	data.PluginName("MgSpike06");
	data.AuthorName("Magelight FO4 port");
	data.UsesAddressLibrary(true);
	data.UsesSigScanning(false);
	data.IsLayoutDependent(true);
	data.HasNoStructUse(false);
	data.CompatibleVersions({ F4SE::RUNTIME_1_11_240 });
	return data;
}();

F4SE_PLUGIN_LOAD(const F4SE::LoadInterface* a_f4se)
{
	F4SE::Init(a_f4se);
	const auto& module = REL::Module::get();
	logger::info("MgSpike06 loaded: Phase 0.6 composite hook (F7 carrier open/close, F8 flags, F11 what is drawn). game {} F4SE {} IsAE={} main thread {}",
		module.version().string(), a_f4se->F4SEVersion().string(), REL::Module::IsAE(), mg::ThreadId());

	mg::MenuSpikeConfig cfg{};
	cfg.base = module.base();
	cfg.mainThreadId = mg::ThreadId();
	cfg.log = &LogLine;
	cfg.rendererSingleton = Resolve("RendererData singleton", kRendererDataSingleton);
	cfg.uiSingleton = Resolve("UI singleton", kUISingleton);
	cfg.uiMessageQueueSingleton = Resolve("UIMessageQueue singleton", kUIMessageQueueSingleton);
	cfg.scaleformManagerSingleton = Resolve("BSScaleformManager singleton", kScaleformManagerSingleton);
	cfg.menuCursorSingleton = Resolve("MenuCursor singleton", kMenuCursorSingleton);
	cfg.registerMenu = Resolve("UI::RegisterMenu", kRegisterMenu);
	cfg.addMessage = Resolve("UIMessageQueue::AddMessage", kAddMessage);
	cfg.loadMovie = Resolve("BSScaleformManager::LoadMovie", kLoadMovie);
	cfg.imenuCtor = Resolve("IMenu::IMenu", kIMenuCtor);
	cfg.imenuDtor = Resolve("IMenu::~IMenu", kIMenuDtor);
	cfg.imenuProcessMessage = Resolve("IMenu::ProcessMessage", kIMenuProcessMessage);
	cfg.imenuAdvanceMovie = Resolve("IMenu::AdvanceMovie", kIMenuAdvanceMovie);
	cfg.fixedStringCtor = Resolve("BSFixedString(const char*)", kFixedStringCtor);
	cfg.fixedStringDtor = Resolve("~BSFixedString", kFixedStringDtor);
	cfg.consoleLogSingleton = Resolve("ConsoleLog singleton", kConsoleLogSingleton);
	cfg.consoleAddString = Resolve("ConsoleLog::AddString", kConsoleAddString);
	if (!Prologue("ConsoleLog::AddString", cfg.consoleAddString, { 0x48, 0x83, 0xEC, 0x68, 0x48, 0x89, 0x5C, 0x24, 0x70 })) {
		cfg.consoleAddString = 0;  // optional: the key feedback goes to the log only
	}
	cfg.vtIMenu = Resolve("IMenu vtable", kVtIMenu);
	cfg.vtIMenuInput = Resolve("IMenu input vtable", kVtIMenuInput);
	cfg.vtCursorMenu = Resolve("CursorMenu vtable", kVtCursorMenu);
	const auto deletingDtor = Resolve("IMenu deleting dtor", kIMenuDeletingDtor);
	const auto inputThunk = Resolve("IMenu input dtor thunk", kIMenuInputDtorThunk);
	const auto cursorProcess = Resolve("CursorMenu::ProcessMessage", kCursorMenuProcessMessage);

	bool ok = cfg.rendererSingleton && cfg.uiSingleton && cfg.uiMessageQueueSingleton && cfg.scaleformManagerSingleton &&
	          cfg.menuCursorSingleton;
	ok &= Prologue("UI::RegisterMenu", cfg.registerMenu, { 0x48, 0x89, 0x5C, 0x24, 0x10, 0x56, 0x57, 0x41, 0x56, 0x48, 0x83, 0xEC, 0x40 });
	ok &= Prologue("UIMessageQueue::AddMessage", cfg.addMessage, { 0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57 });
	ok &= Prologue("BSScaleformManager::LoadMovie", cfg.loadMovie, { 0x48, 0x8B, 0xC4, 0x4C, 0x89, 0x40, 0x18, 0x48, 0x89, 0x50, 0x10, 0x48, 0x89, 0x48, 0x08, 0x55 });
	ok &= Prologue("IMenu::IMenu", cfg.imenuCtor, { 0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x33, 0xFF });
	ok &= Prologue("IMenu::~IMenu", cfg.imenuDtor, { 0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x20 });
	ok &= Prologue("BSFixedString(const char*)", cfg.fixedStringCtor, { 0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0xC7, 0x01, 0x00, 0x00, 0x00, 0x00 });
	ok &= Prologue("~BSFixedString", cfg.fixedStringDtor, { 0xE9 });
	ok &= Slot("IMenu vtable", cfg.vtIMenu, 0, deletingDtor);
	ok &= Slot("IMenu vtable", cfg.vtIMenu, 3, cfg.imenuProcessMessage);
	ok &= Slot("IMenu vtable", cfg.vtIMenu, 4, cfg.imenuAdvanceMovie);
	ok &= Slot("IMenu input vtable", cfg.vtIMenuInput, 0, inputThunk);
	ok &= Slot("IMenu vtable", cfg.vtIMenu, 5, Resolve("IMenu::PreDisplay", kIMenuPreDisplay));
	ok &= Slot("IMenu vtable", cfg.vtIMenu, 6, Resolve("IMenu::PostDisplay", kIMenuPostDisplay));
	ok &= Slot("CursorMenu vtable", cfg.vtCursorMenu, 3, cursorProcess);
	ok &= Slot("CursorMenu vtable", cfg.vtCursorMenu, 4, cfg.imenuAdvanceMovie);
	if (!ok) {
		logger::error("an address failed its check; spike off");
		return true;
	}
	logger::info("all addresses resolved and checked");
	mg::StartMenuSpike(cfg);
	return true;
}
