// Phase 0.8 spike (PortingPlan.md 0.8, docs/FO4_RESEARCH.md): UI sounds, HUD messages, the text-entry flag.
// Throwaway; ids resolve through try_id2offset and each function's prologue is checked before the spike starts.
//
// Log: My Games\Fallout4\F4SE\MgSpike08.log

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
	// AE 1.11.240. RendererData, UI: 0.1. ConsoleLog, ControlMap: 0.4. PlayMenuSound, ShowHUDMessage: powerof3 (MIT)
	// as hints, disassembled in 0.8 (the menu sound looks its name up, then BSAudioManager::GetSoundHandleByName).
	constexpr std::uint64_t kRendererDataSingleton = 2704429;
	constexpr std::uint64_t kUISingleton = 4796314;
	constexpr std::uint64_t kConsoleLogSingleton = 4797437;
	constexpr std::uint64_t kControlMapSingleton = 4799307;
	constexpr std::uint64_t kPlayMenuSound = 2249707;
	constexpr std::uint64_t kShowHUDMessage = 2222440;
	constexpr std::uint64_t kConsoleAddString = 2248593;
	// ControlMap::SetTextEntryMode has no AE id; its body (found next to its NG neighbours) is a fact check only.
	constexpr std::uintptr_t kSetTextEntryModeRva = 0x166FCC0;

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

	bool Bytes(std::string_view a_what, std::uintptr_t a_addr, std::initializer_list<std::uint8_t> a_bytes)
	{
		if (!a_addr) {
			return false;
		}
		if (std::memcmp(reinterpret_cast<const void*>(a_addr), std::data(a_bytes), a_bytes.size()) != 0) {
			logger::error("{}: bytes mismatch at +0x{:X}", a_what, a_addr - REL::Module::get().base());
			return false;
		}
		return true;
	}
}

F4SE_EXPORT constinit auto F4SEPlugin_Version = []() noexcept {
	F4SE::PluginVersionData data{};
	data.PluginVersion({ 0, 8, 0, 0 });
	data.PluginName("MgSpike08");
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
	logger::info("MgSpike08 loaded: Phase 0.8 (F7 next sound, F8 next HUD message, F11 text entry). game {} F4SE {} IsAE={} main thread {}",
		module.version().string(), a_f4se->F4SEVersion().string(), REL::Module::IsAE(), mg::ThreadId());

	mg::UiSpikeConfig cfg{};
	cfg.base = module.base();
	cfg.mainThreadId = mg::ThreadId();
	cfg.log = &LogLine;
	cfg.rendererSingleton = Resolve("RendererData singleton", kRendererDataSingleton);
	cfg.uiSingleton = Resolve("UI singleton", kUISingleton);
	cfg.consoleLogSingleton = Resolve("ConsoleLog singleton", kConsoleLogSingleton);
	cfg.controlMapSingleton = Resolve("ControlMap singleton", kControlMapSingleton);
	cfg.playMenuSound = Resolve("UIUtils::PlayMenuSound", kPlayMenuSound);
	cfg.showHUDMessage = Resolve("SendHUDMessage::ShowHUDMessage", kShowHUDMessage);
	cfg.consoleAddString = Resolve("ConsoleLog::AddString", kConsoleAddString);

	bool ok = cfg.rendererSingleton && cfg.uiSingleton && cfg.controlMapSingleton;
	ok &= Bytes("PlayMenuSound", cfg.playMenuSound, { 0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83, 0xEC, 0x50, 0x48, 0x8B, 0xD9 });
	ok &= Bytes("ShowHUDMessage", cfg.showHUDMessage, { 0x48, 0x83, 0xEC, 0x58, 0xC6, 0x44, 0x24, 0x28, 0x00, 0x44, 0x88, 0x4C, 0x24, 0x20 });
	if (!Bytes("ConsoleLog::AddString", cfg.consoleAddString, { 0x48, 0x83, 0xEC, 0x68, 0x48, 0x89, 0x5C, 0x24, 0x70 })) {
		cfg.consoleAddString = 0;
	}
	// inc / dec byte [rcx + 0x140]: the field the spike writes is the one the game's own setter writes
	ok &= Bytes("SetTextEntryMode body", module.base() + kSetTextEntryModeRva,
		{ 0x0F, 0xB6, 0x81, 0x40, 0x01, 0x00, 0x00, 0x84, 0xD2, 0x74, 0x09, 0xFE, 0xC0, 0x88, 0x81, 0x40, 0x01, 0x00, 0x00, 0xC3 });
	if (!ok) {
		logger::error("an address failed its check; spike off");
		return true;
	}
	logger::info("all addresses resolved and checked");
	mg::StartUiSpike(cfg);
	return true;
}
