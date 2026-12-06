// Phase 0.5 spike (PortingPlan.md 0.5, docs/FO4_RESEARCH.md): controls through input-enable layers.
// Throwaway; ids resolve through try_id2offset, never a CommonLibF4 inline function, and each function's
// prologue is checked before the spike starts.
//
// Log: My Games\Fallout4\F4SE\MgSpike05.log

#include "F4SE/F4SE.h"
#include "REL/REL.h"

#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <string_view>

#include "spike.h"

namespace logger = F4SE::log;

namespace
{
	// AE 1.11.240. RendererData, UI: 0.1. ConsoleLog: 0.4. BSInputEnableManager singleton and its three
	// functions: powerof3/CommonLibF4 (MIT) as hints; AllocateNewLayer's body uses alandtse's layout (layerLock
	// +0x128, layerWrappers +0x148 / size +0x158), EnableUserEvent takes (mgr, id, flags, bool, sender) (0.5 notes).
	constexpr std::uint64_t kRendererDataSingleton = 2704429;
	constexpr std::uint64_t kUISingleton = 4796314;
	constexpr std::uint64_t kInputEnableSingleton = 4796297;
	constexpr std::uint64_t kConsoleLogSingleton = 4797437;
	constexpr std::uint64_t kAllocateNewLayer = 2268244;
	constexpr std::uint64_t kEnableUserEvent = 2268263;
	constexpr std::uint64_t kEnableOtherEvent = 2268265;
	constexpr std::uint64_t kConsoleAddString = 2248593;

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
}

F4SE_EXPORT constinit auto F4SEPlugin_Version = []() noexcept {
	F4SE::PluginVersionData data{};
	data.PluginVersion({ 0, 5, 0, 0 });
	data.PluginName("MgSpike05");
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
	logger::info("MgSpike05 loaded: Phase 0.5 controls (F7 Magelight layer, F8 its set, F11 other-mod layer). game {} F4SE {} IsAE={} main thread {}",
		module.version().string(), a_f4se->F4SEVersion().string(), REL::Module::IsAE(), mg::ThreadId());

	mg::ControlsSpikeConfig cfg{};
	cfg.base = module.base();
	cfg.mainThreadId = mg::ThreadId();
	cfg.log = &LogLine;
	cfg.rendererSingleton = Resolve("RendererData singleton", kRendererDataSingleton);
	cfg.uiSingleton = Resolve("UI singleton", kUISingleton);
	cfg.inputEnableSingleton = Resolve("BSInputEnableManager singleton", kInputEnableSingleton);
	cfg.consoleLogSingleton = Resolve("ConsoleLog singleton", kConsoleLogSingleton);
	cfg.allocateNewLayer = Resolve("BSInputEnableManager::AllocateNewLayer", kAllocateNewLayer);
	cfg.enableUserEvent = Resolve("BSInputEnableManager::EnableUserEvent", kEnableUserEvent);
	cfg.enableOtherEvent = Resolve("BSInputEnableManager::EnableOtherEvent", kEnableOtherEvent);
	cfg.consoleAddString = Resolve("ConsoleLog::AddString", kConsoleAddString);

	bool ok = cfg.rendererSingleton && cfg.uiSingleton && cfg.inputEnableSingleton;
	ok &= Prologue("AllocateNewLayer", cfg.allocateNewLayer, { 0x4C, 0x8B, 0xDC, 0x49, 0x89, 0x5B, 0x08, 0x4D, 0x89, 0x43, 0x18, 0x57 });
	ok &= Prologue("EnableUserEvent", cfg.enableUserEvent, { 0x4C, 0x8B, 0xDC, 0x49, 0x89, 0x5B, 0x08, 0x45, 0x88, 0x4B, 0x20, 0x45, 0x89, 0x43, 0x18 });
	ok &= Prologue("EnableOtherEvent", cfg.enableOtherEvent, { 0x4C, 0x8B, 0xDC, 0x49, 0x89, 0x5B, 0x08, 0x45, 0x88, 0x4B, 0x20, 0x45, 0x89, 0x43, 0x18 });
	if (!Prologue("ConsoleLog::AddString", cfg.consoleAddString, { 0x48, 0x83, 0xEC, 0x68, 0x48, 0x89, 0x5C, 0x24, 0x70 })) {
		cfg.consoleAddString = 0;
	}
	if (!ok) {
		logger::error("an address failed its check; spike off");
		return true;
	}
	logger::info("all addresses resolved and checked");
	mg::StartControlsSpike(cfg);
	return true;
}
