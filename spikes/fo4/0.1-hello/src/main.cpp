// Phase 0.1 spike (PortingPlan.md, docs/FO4_RESEARCH.md): a hello-world F4SE plugin on the
// patched alandtse/CommonLibF4 port. It answers, on the installed runtime:
//   - does the plugin load, and what do REL::Module / F4SE report (version, IsNG, IsAE)?
//   - does the exact-match lookup (patch 0001) refuse ids the bin lacks?
//   - which candidate ids for the RendererData, UI and UIMessageQueue singletons resolve on AE,
//     and do the objects they point at check out (device/swapchain pair, RTTI names)?
// Throwaway: nothing here is product code. It calls no CommonLibF4 inline function that
// carries an id (those hold NG or OG ids); every address goes through try_id2offset.
//
// Log: My Games\Fallout4\F4SE\MgSpike01.log

#include "F4SE/F4SE.h"
#include "REL/REL.h"

#include <array>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>

#include "validate.h"

using namespace std::literals;
namespace logger = F4SE::log;

namespace
{
	enum class Check
	{
		kNone,         // only report whether the id resolves
		kRenderer,     // a RendererData** : validate the device and window-0 swapchain
		kRtti,         // a T** to a polymorphic singleton : compare its RTTI name
	};

	struct Candidate
	{
		std::string_view what;
		std::uint64_t    id;
		std::string_view source;  // where the id came from (provenance, PortingPlan.md 2.2)
		Check            check;
		std::string_view rtti;    // expected decorated name for kRtti
	};

	// Candidate ids. None is trusted: each is checked against the object it should name.
	constexpr std::array kCandidates{
		Candidate{ "RendererData singleton", 2704429, "powerof3/CommonLibF4 (MIT, AE hint)", Check::kRenderer, ""sv },
		Candidate{ "RendererData singleton", 1235449, "alandtse/CommonLibF4 (MIT, OG-only id)", Check::kRenderer, ""sv },
		Candidate{ "UI singleton", 2689028, "alandtse/CommonLibF4 (MIT, NG id)", Check::kRtti, ".?AVUI@@"sv },
		Candidate{ "UI singleton", 4796314, "powerof3/CommonLibF4 (MIT, AE hint)", Check::kRtti, ".?AVUI@@"sv },
		Candidate{ "UIMessageQueue singleton", 2689091, "alandtse/CommonLibF4 (MIT, NG id)", Check::kRtti, ".?AVUIMessageQueue@@"sv },
		Candidate{ "UIMessageQueue singleton", 4796377, "powerof3/CommonLibF4 (MIT, AE hint)", Check::kRtti, ".?AVUIMessageQueue@@"sv },
		Candidate{ "absent id (patch 0001 check)", 0xFFFFFFFFull, "none: must not resolve", Check::kNone, ""sv },
		Candidate{ "absent id (patch 0001 check)", 1ull, "none: expected absent", Check::kNone, ""sv },
	};

	void Probe(std::string_view a_stage)
	{
		const auto base = REL::Module::get().base();
		logger::info("--- probe at {} (thread {})", a_stage, mg::ThreadId());

		for (const auto& c : kCandidates) {
			const auto offset = REL::IDDB::get().try_id2offset(c.id);
			if (!offset) {
				logger::info("  {:<30} id {:>10}  ABSENT from the address library  [{}]", c.what, c.id, c.source);
				continue;
			}
			const auto address = base + *offset;
			std::string line = std::format("  {:<30} id {:>10}  -> +0x{:08X}", c.what, c.id, *offset);

			if (c.check == Check::kNone) {
				logger::info("{}  [{}]", line, c.source);
				continue;
			}

			void* object = nullptr;
			if (!mg::ReadPointer(address, &object)) {
				logger::info("{}  unreadable  [{}]", line, c.source);
				continue;
			}
			line += std::format("  *={}", object);
			if (!object) {
				logger::info("{}  (null: not created yet?)  [{}]", line, c.source);
				continue;
			}

			if (c.check == Check::kRenderer) {
				char report[512]{};
				const bool ok = mg::ValidateRenderer(object, report, sizeof(report));
				logger::info("{}  {}  {}  [{}]", line, ok ? "VALID"sv : "INVALID"sv, report, c.source);
			} else {
				char name[256]{};
				const bool named = mg::RttiName(object, name, sizeof(name));
				const bool ok = named && c.rtti == name;
				logger::info("{}  rtti={}  {}  [{}]", line, named ? name : "<none>", ok ? "VALID"sv : "INVALID"sv, c.source);
			}
		}
	}

	std::string_view MessageName(std::uint32_t a_type)
	{
		using M = F4SE::MessagingInterface;
		switch (a_type) {
		case M::kPostLoad:
			return "kPostLoad"sv;
		case M::kPostPostLoad:
			return "kPostPostLoad"sv;
		case M::kPreLoadGame:
			return "kPreLoadGame"sv;
		case M::kPostLoadGame:
			return "kPostLoadGame"sv;
		case M::kPreSaveGame:
			return "kPreSaveGame"sv;
		case M::kPostSaveGame:
			return "kPostSaveGame"sv;
		case M::kDeleteGame:
			return "kDeleteGame"sv;
		case M::kInputLoaded:
			return "kInputLoaded"sv;
		case M::kNewGame:
			return "kNewGame"sv;
		case M::kGameLoaded:
			return "kGameLoaded"sv;
		case M::kGameDataReady:
			return "kGameDataReady"sv;
		default:
			return "unknown"sv;
		}
	}

	void F4SEAPI OnMessage(F4SE::MessagingInterface::Message* a_msg)
	{
		if (!a_msg) {
			return;
		}
		const auto name = MessageName(a_msg->type);
		logger::info("message {} ({}) data={} len={}", name, a_msg->type, a_msg->data, a_msg->dataLen);
		using M = F4SE::MessagingInterface;
		switch (a_msg->type) {
		case M::kPostLoad:
		case M::kPostPostLoad:
		case M::kInputLoaded:
		case M::kGameLoaded:
		case M::kGameDataReady:
		case M::kPostLoadGame:
		case M::kNewGame:
			Probe(name);
			break;
		default:
			break;
		}
	}
}

F4SE_EXPORT constinit auto F4SEPlugin_Version = []() noexcept {
	F4SE::PluginVersionData data{};
	data.PluginVersion({ 0, 1, 0, 0 });
	data.PluginName("MgSpike01");
	data.AuthorName("Magelight FO4 port");
	data.UsesAddressLibrary(true);
	data.UsesSigScanning(false);
	data.IsLayoutDependent(true);
	data.HasNoStructUse(false);
	data.CompatibleVersions({ F4SE::RUNTIME_1_11_240, F4SE::RUNTIME_1_11_221, F4SE::RUNTIME_1_11_191 });
	return data;
}();

// Old-style query, for an F4SE that still asks for one. AE's F4SE should read
// F4SEPlugin_Version instead; which one it uses is part of what this spike records.
F4SE_EXPORT bool F4SEAPI F4SEPlugin_Query(const F4SE::QueryInterface* a_f4se, F4SE::PluginInfo* a_info)
{
	a_info->infoVersion = F4SE::PluginInfo::kVersion;
	a_info->name = "MgSpike01";
	a_info->version = 1;
	return a_f4se && !a_f4se->IsEditor();
}

F4SE_PLUGIN_LOAD(const F4SE::LoadInterface* a_f4se)
{
	F4SE::Init(a_f4se);  // opens the log, maps the address library (fails loudly if missing)

	const auto& module = REL::Module::get();
	logger::info("MgSpike01 loaded: Phase 0.1 hello-world");
	logger::info("game {}  F4SE {}  IsNG={} IsAE={} IsF4={} IsVR={}  base=0x{:X}  thread {}",
		module.version().string(), a_f4se->F4SEVersion().string(),
		REL::Module::IsNG(), REL::Module::IsAE(), REL::Module::IsF4(), REL::Module::IsVR(),
		module.base(), mg::ThreadId());
	logger::info("address library: Data/F4SE/Plugins/version-{}.bin", module.version().string("-"sv));

	Probe("F4SEPlugin_Load"sv);

	if (const auto messaging = F4SE::GetMessagingInterface(); !messaging || !messaging->RegisterListener(OnMessage)) {
		logger::error("could not register the F4SE message listener");
	}
	return true;
}
