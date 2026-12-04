// Phase 0.3 spike (PortingPlan.md 0.3, docs/FO4_RESEARCH.md): the input pipeline probe.
// Throwaway; ids resolve through try_id2offset, never a CommonLibF4 inline function.
//
// Log: My Games\Fallout4\F4SE\MgSpike03.log

#include "F4SE/F4SE.h"
#include "REL/REL.h"

#include <cstdint>
#include <cstdio>
#include <string_view>

#include "probe.h"

using namespace std::literals;
namespace logger = F4SE::log;

namespace
{
	// AE 1.11.240. Singletons verified in spike 0.1. Vtable ids found by scanning this
	// executable's RTTI (spikes' rtti_scan: TypeDescriptor -> COL -> vtable) and mapping the
	// vtable RVAs through version-1-11-240-0.bin (docs/FO4_RESEARCH.md 0.3).
	constexpr std::uint64_t kRendererDataSingleton = 2704429;
	constexpr std::uint64_t kUISingleton = 4796314;
	constexpr std::uint64_t kVtBSPCKeyboardDevice = 553595;
	constexpr std::uint64_t kVtBSPCMouseDevice = 506722;
	constexpr std::uint64_t kVtBSPCGamepadDevice = 1194768;
	constexpr std::uint64_t kVtBSPCVirtualKeyboardDevice = 1474760;
	constexpr std::uint64_t kVtUI = 329855;                    // UI, BSInputEventReceiver at +0x00
	constexpr std::uint64_t kVtMenuControls = 897854;          // BSInputEventReceiver at +0x00
	constexpr std::uint64_t kVtPlayerControls = 1410640;       // BSInputEventReceiver at +0x00
	constexpr std::uint64_t kVtPlayerCameraReceiver = 1571826; // PlayerCamera's BSInputEventReceiver at +0x38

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

	std::string_view MessageName(std::uint32_t a_type)
	{
		using M = F4SE::MessagingInterface;
		switch (a_type) {
		case M::kPostLoad: return "kPostLoad"sv;
		case M::kInputLoaded: return "kInputLoaded"sv;
		case M::kGameDataReady: return "kGameDataReady"sv;
		case M::kPreLoadGame: return "kPreLoadGame"sv;
		case M::kPostLoadGame: return "kPostLoadGame"sv;
		case M::kNewGame: return "kNewGame"sv;
		default: return "other"sv;
		}
	}

	void F4SEAPI OnMessage(F4SE::MessagingInterface::Message* a_msg)
	{
		if (a_msg) {
			logger::info("MESSAGE {} ({}) thread {}", MessageName(a_msg->type), a_msg->type, mg::ThreadId());
		}
	}
}

F4SE_EXPORT constinit auto F4SEPlugin_Version = []() noexcept {
	F4SE::PluginVersionData data{};
	data.PluginVersion({ 0, 3, 1, 0 });
	data.PluginName("MgSpike03");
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
	logger::info("MgSpike03 loaded: Phase 0.3b input probe (F7 cycles the keyboard mute). game {} F4SE {} IsAE={} main thread {}",
		module.version().string(), a_f4se->F4SEVersion().string(), REL::Module::IsAE(), mg::ThreadId());

	mg::InputProbeConfig cfg{};
	cfg.base = module.base();
	cfg.rendererSingleton = Resolve("RendererData singleton", kRendererDataSingleton);
	cfg.uiSingleton = Resolve("UI singleton", kUISingleton);
	cfg.mainThreadId = mg::ThreadId();
	cfg.log = &LogLine;
	cfg.vtKeyboard = Resolve("BSPCKeyboardDevice vtable", kVtBSPCKeyboardDevice);
	cfg.vtMouse = Resolve("BSPCMouseDevice vtable", kVtBSPCMouseDevice);
	cfg.vtGamepad = Resolve("BSPCGamepadDevice vtable", kVtBSPCGamepadDevice);
	cfg.vtVirtualKeyboard = Resolve("BSPCVirtualKeyboardDevice vtable", kVtBSPCVirtualKeyboardDevice);
	cfg.vtUI = Resolve("UI vtable", kVtUI);
	cfg.vtMenuControls = Resolve("MenuControls vtable", kVtMenuControls);
	cfg.vtPlayerControls = Resolve("PlayerControls vtable", kVtPlayerControls);
	cfg.vtPlayerCamera = Resolve("PlayerCamera receiver vtable", kVtPlayerCameraReceiver);
	if (!cfg.rendererSingleton || !cfg.uiSingleton) {
		logger::error("singletons missing; probe off");
		return true;
	}
	mg::StartInputProbe(cfg);

	if (const auto messaging = F4SE::GetMessagingInterface(); !messaging || !messaging->RegisterListener(OnMessage)) {
		logger::error("could not register the F4SE message listener");
	}
	return true;
}
