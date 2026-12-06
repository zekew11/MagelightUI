// Phase 0.7 spike (PortingPlan.md 0.7, docs/FO4_RESEARCH.md): Papyrus global natives on AE 1.11.240.
//
// Binds the natives of scripts/MgSpike07.psc with CommonLibF4's own IVirtualMachine::BindNativeMethod,
// from F4SE's Papyrus interface. This is the one spike that uses CommonLibF4 inline code on purpose: the
// binding path is what is tested. Its game ids (NG ids, which AE shares where an address did not move)
// are checked at load; MemoryManager::GetSingleton's NG id is absent on AE, which overlay patch 0003
// fixes (ports/commonlibf4). Every native also prints its arguments, result and thread to the console.
//
// In game:  cgf "MgSpike07Test.Run"   (compiled Papyrus calling each native)
//           cgf "MgSpike07.Echo" "hi" (a native straight from the console)
// Log: My Games\Fallout4\F4SE\MgSpike07.log. Throwaway.

#include "F4SE/F4SE.h"
#include "REL/REL.h"

// Never RE/Fallout.h: it includes ImageSpaceEffect.h, PowerArmor.h, Utilities.h and Workshop.h, whose namespace-scope
// REL::Relocations resolve when the DLL loads, and six of those ids are Old-Gen only (1065542, 775377,
// 1378547, 1279207 ...): the plugin failed to load on AE (0.7 runs 1, 2; tools/loadtime_relocs.py lists them).
#include "FalloutAE.h"  // RE/Fallout.h less those three headers

#include <Windows.h>

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace logger = F4SE::log;

namespace
{
	constexpr std::uint64_t kConsoleLogSingleton = 4797437;  // 0.4
	constexpr std::uint64_t kConsoleAddString = 2248593;     // 0.4

	// The ids CommonLibF4 reaches on this path (NG ids; the MemoryManager one is patch 0003's AE id).
	struct PathId
	{
		const char*   what;
		std::uint64_t id;
	};
	constexpr PathId kPathIds[] = {
		{ "MemoryManager::GetSingleton (patch 0003)", 4471522 },
		{ "MemoryManager::Allocate", 2267872 },
		{ "MemoryManager::Deallocate", 2267874 },
		{ "BSStringPool::GetEntry<char>", 2268729 },
		{ "BSStringPool::GetEntry<wchar_t>", 2268730 },
		{ "BSStringPool::Entry::release", 2268720 },
		{ "NativeFunctionBase::Call", 2314780 },
	};

	std::uintptr_t g_console = 0, g_addString = 0;

	void Say(const char* a_fmt, ...) noexcept
	{
		char line[512];
		va_list args;
		va_start(args, a_fmt);
		std::vsnprintf(line, sizeof(line) - 2, a_fmt, args);
		va_end(args);
		logger::info("{}", line);
		const auto console = g_console ? *reinterpret_cast<void**>(g_console) : nullptr;
		if (!g_addString || !console) {
			return;
		}
		strcat_s(line, "\n");
		__try {
			reinterpret_cast<void (*)(void*, const char*)>(g_addString)(console, line);
		} __except (EXCEPTION_EXECUTE_HANDLER) {
		}
	}

	std::uint32_t g_mainThread = 0;
	const char* MainTag() { return GetCurrentThreadId() == g_mainThread ? " MAIN" : ""; }

	// ---- the natives --------------------------------------------------------------------------

	std::int32_t GetVersion(std::monostate)
	{
		Say("MgSpike07.GetVersion() -> 700 (thread %lu%s)", GetCurrentThreadId(), MainTag());
		return 700;
	}

	RE::BSFixedString Echo(std::monostate, RE::BSFixedString a_text)
	{
		const std::string out = std::string("echo: ") + a_text.c_str();
		Say("MgSpike07.Echo('%s') -> '%s' (thread %lu%s)", a_text.c_str(), out.c_str(), GetCurrentThreadId(), MainTag());
		return RE::BSFixedString(out);
	}

	std::int32_t Add(std::monostate, std::int32_t a_a, std::int32_t a_b)
	{
		Say("MgSpike07.Add(%d, %d) -> %d (thread %lu%s)", a_a, a_b, a_a + a_b, GetCurrentThreadId(), MainTag());
		return a_a + a_b;
	}

	float Half(std::monostate, float a_value)
	{
		Say("MgSpike07.Half(%g) -> %g (thread %lu%s)", a_value, a_value / 2.0f, GetCurrentThreadId(), MainTag());
		return a_value / 2.0f;
	}

	bool Invert(std::monostate, bool a_value)
	{
		Say("MgSpike07.Invert(%d) -> %d (thread %lu%s)", a_value, !a_value, GetCurrentThreadId(), MainTag());
		return !a_value;
	}

	void Note(std::monostate, RE::BSFixedString a_text)
	{
		Say("MgSpike07.Note: %s (thread %lu%s)", a_text.c_str(), GetCurrentThreadId(), MainTag());
	}

	std::int32_t ThreadId(std::monostate)
	{
		const auto id = static_cast<std::int32_t>(GetCurrentThreadId());
		Say("MgSpike07.ThreadId() -> %d%s", id, MainTag());
		return id;
	}

	void RttiName(const void* a_object, char* a_out, std::size_t a_size) noexcept
	{
		a_out[0] = '\0';
		__try {
			const auto vtable = *reinterpret_cast<const std::uintptr_t* const*>(a_object);
			const auto col = reinterpret_cast<const std::uint8_t*>(vtable[-1]);
			const char* name = reinterpret_cast<const char*>(REL::Module::get().base() + *reinterpret_cast<const std::uint32_t*>(col + 0x0C) + 0x10);
			strncpy_s(a_out, a_size, name, _TRUNCATE);
		} __except (EXCEPTION_EXECUTE_HANDLER) {
		}
	}

	bool F4SEAPI RegisterNatives(RE::BSScript::IVirtualMachine* a_vm)
	{
		char name[256];
		RttiName(a_vm, name, sizeof(name));
		const auto vt = *reinterpret_cast<const std::uintptr_t*>(a_vm);
		logger::info("Papyrus register callback: thread {}{}, vm {} ({}), vtable +0x{:X}, slot 0x1B (BindNativeMethod) +0x{:X}",
			GetCurrentThreadId(), MainTag(), static_cast<void*>(a_vm), name, vt - REL::Module::get().base(),
			reinterpret_cast<const std::uintptr_t*>(vt)[0x1B] - REL::Module::get().base());

		constexpr const char* kScript = "MgSpike07";
		a_vm->BindNativeMethod(kScript, "GetVersion", GetVersion, true);
		a_vm->BindNativeMethod(kScript, "Echo", Echo, true);
		a_vm->BindNativeMethod(kScript, "Add", Add, true);
		a_vm->BindNativeMethod(kScript, "Half", Half, true);
		a_vm->BindNativeMethod(kScript, "Invert", Invert, true);
		a_vm->BindNativeMethod(kScript, "Note", Note, true);
		a_vm->BindNativeMethod(kScript, "ThreadId", ThreadId, false);  // not tasklet-callable: compare its thread
		logger::info("bound 7 natives on {} (failures, if any, are logged above as warnings)", kScript);
		return true;
	}
}

F4SE_EXPORT constinit auto F4SEPlugin_Version = []() noexcept {
	F4SE::PluginVersionData data{};
	data.PluginVersion({ 0, 7, 0, 0 });
	data.PluginName("MgSpike07");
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
	g_mainThread = GetCurrentThreadId();
	const auto& module = REL::Module::get();
	logger::info("MgSpike07 loaded: Phase 0.7 Papyrus natives. game {} F4SE {} IsAE={} main thread {}", module.version().string(),
		a_f4se->F4SEVersion().string(), REL::Module::IsAE(), g_mainThread);

	bool ok = true;
	for (const auto& p : kPathIds) {
		const auto off = REL::IDDB::get().try_id2offset(p.id);
		logger::info("  {} id {}: {}", p.what, p.id, off ? std::format("+0x{:X}", *off) : std::string("ABSENT"));
		ok &= off.has_value();
	}
	if (const auto off = REL::IDDB::get().try_id2offset(kConsoleLogSingleton)) {
		g_console = module.base() + *off;
	}
	if (const auto off = REL::IDDB::get().try_id2offset(kConsoleAddString)) {
		const auto addr = module.base() + *off;
		constexpr std::uint8_t kPrologue[] = { 0x48, 0x83, 0xEC, 0x68, 0x48, 0x89, 0x5C, 0x24, 0x70 };
		if (std::memcmp(reinterpret_cast<const void*>(addr), kPrologue, sizeof(kPrologue)) == 0) {
			g_addString = addr;
		}
	}
	if (!ok) {
		logger::error("an id on the binding path is missing; natives not bound");
		return true;
	}
	const auto papyrus = F4SE::GetPapyrusInterface();
	if (!papyrus) {
		logger::error("no F4SE Papyrus interface");
		return true;
	}
	logger::info("F4SE Papyrus interface version {}; Register -> {}", papyrus->Version(), papyrus->Register(RegisterNatives));
	return true;
}
