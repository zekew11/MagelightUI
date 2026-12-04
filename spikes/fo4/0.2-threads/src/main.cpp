// Phase 0.2 spike (PortingPlan.md 0.2, docs/FO4_RESEARCH.md): the thread model probe.
// Answers, on AE 1.11.240:
//   - is Present on the main thread in game? at the main menu? in the Pip-Boy, a terminal?
//   - does another thread present the first frames of the main menu, or loading screens?
//   - which thread runs each F4SE message, and the game window's thread?
//   - the main thread's stack size and guarantee (the fiber / game-stack rules, invariant 1)
// Throwaway; ids resolve through try_id2offset, never a CommonLibF4 inline function.
//
// Log: My Games\Fallout4\F4SE\MgSpike02.log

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
	// AE 1.11.240 ids verified in spike 0.1 (docs/FO4_RESEARCH.md).
	constexpr std::uint64_t kRendererDataSingletonAE = 2704429;
	constexpr std::uint64_t kUISingletonAE = 4796314;

	std::uint32_t g_mainThread = 0;

	void LogLine(const char* a_line) noexcept
	{
		logger::info("{}", a_line);
	}

	std::string_view MessageName(std::uint32_t a_type)
	{
		using M = F4SE::MessagingInterface;
		switch (a_type) {
		case M::kPostLoad: return "kPostLoad"sv;
		case M::kPostPostLoad: return "kPostPostLoad"sv;
		case M::kPreLoadGame: return "kPreLoadGame"sv;
		case M::kPostLoadGame: return "kPostLoadGame"sv;
		case M::kPreSaveGame: return "kPreSaveGame"sv;
		case M::kPostSaveGame: return "kPostSaveGame"sv;
		case M::kDeleteGame: return "kDeleteGame"sv;
		case M::kInputLoaded: return "kInputLoaded"sv;
		case M::kNewGame: return "kNewGame"sv;
		case M::kGameLoaded: return "kGameLoaded"sv;
		case M::kGameDataReady: return "kGameDataReady"sv;
		default: return "unknown"sv;
		}
	}

	void F4SEAPI OnMessage(F4SE::MessagingInterface::Message* a_msg)
	{
		if (!a_msg) {
			return;
		}
		char tag[96];
		std::snprintf(tag, sizeof(tag), "MESSAGE %s (%u)", MessageName(a_msg->type).data(), a_msg->type);
		mg::LogMenuStack(tag);
	}
}

F4SE_EXPORT constinit auto F4SEPlugin_Version = []() noexcept {
	F4SE::PluginVersionData data{};
	data.PluginVersion({ 0, 2, 0, 0 });
	data.PluginName("MgSpike02");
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
	g_mainThread = mg::ThreadId();

	const auto& module = REL::Module::get();
	logger::info("MgSpike02 loaded: Phase 0.2 thread probe. game {} F4SE {} IsAE={} load thread {}",
		module.version().string(), a_f4se->F4SEVersion().string(), REL::Module::IsAE(), g_mainThread);
	mg::LogStackFacts(&LogLine, "plugin load (main)");

	const auto rd = REL::IDDB::get().try_id2offset(kRendererDataSingletonAE);
	const auto ui = REL::IDDB::get().try_id2offset(kUISingletonAE);
	if (!rd || !ui) {
		logger::error("ids missing from the address library (RendererData {}, UI {}); probe off", rd.has_value(), ui.has_value());
		return true;
	}

	mg::ProbeConfig cfg{};
	cfg.rendererSingleton = module.base() + *rd;
	cfg.uiSingleton = module.base() + *ui;
	cfg.mainThreadId = g_mainThread;
	cfg.log = &LogLine;
	mg::StartPresentProbe(cfg);

	if (const auto messaging = F4SE::GetMessagingInterface(); !messaging || !messaging->RegisterListener(OnMessage)) {
		logger::error("could not register the F4SE message listener");
	}
	return true;
}
