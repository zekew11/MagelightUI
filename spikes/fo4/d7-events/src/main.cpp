// D7 spike (PortingPlan.md D7, docs/FO4_RESEARCH.md D7): host events to Papyrus on AE 1.11.240 through F4SE's
// external events, the route F4SE_HTTP, Big Iron and CommonLibF4's SendPapyrusEvent.h use.
//
// A script registers with F4SE's ScriptObject.RegisterForExternalEvent(eventName, callbackName); the plugin walks
// F4SEPapyrusInterface::GetExternalEventRegistrations and calls each callback with the VM's DispatchMethodCall (handle
// form, vtable slot 0x2E), packing (string strArg, int view): the signature D7 chose. Desk findings checked here:
//   - AE's slot 0x2E (+0x211CEB0) hands the argument functor to id 2315262, which calls [functor+0x38]->slot 2: the MSVC
//     std::function layout, as on NG, so CommonLibF4's NG form (std::function) is the one;
//   - GameVM::GetSingleton is absent on AE, so the VM is the pointer F4SE passes to the register callback;
//   - the arguments are a BSScrapArray<Variable> (scrap heap ids 2267850, 2267983, 2267984, present on AE).
// Also: DispatchStaticCall (slot 0x2C) to a global, a registration whose callback has the wrong parameters, and a
// dispatch from an F4SE task (another thread, later).
//
// In game (MgSpikeD7.esp enabled): cgf "MgSpikeD7Test.Setup", then cgf "MgSpikeD7Test.Run" (scripts/*.psc).
// Log: My Games\Fallout4\F4SE\MgSpikeD7.log. Throwaway.

#include "F4SE/F4SE.h"
#include "REL/REL.h"

#include "RE/Bethesda/ActiveEffect.h"  // BSScriptUtil.h names ActiveEffect without including it
#include "RE/Bethesda/BSScriptUtil.h"  // never RE/Fallout.h (load-time relocations, 0.7)

#include <Windows.h>

#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>

namespace logger = F4SE::log;

namespace
{
	constexpr std::uint64_t kConsoleLogSingleton = 4797437;  // 0.4
	constexpr std::uint64_t kConsoleAddString = 2248593;     // 0.4

	struct PathId
	{
		const char*   what;
		std::uint64_t id;
	};
	constexpr PathId kPathIds[] = {
		{ "MemoryManager::GetThreadScrapHeap", 2267850 },
		{ "ScrapHeap::Allocate", 2267983 },
		{ "ScrapHeap::Deallocate", 2267984 },
		{ "MemoryManager::GetSingleton (patch 0003)", 4471522 },
		{ "BSStringPool::GetEntry<char>", 2268729 },
		{ "BSStringPool::Entry::release", 2268720 },
	};

	// The AE VM's vtable and the dispatch slots' targets, read from Fallout4.exe 1.11.240 (D7 desk research).
	constexpr std::uintptr_t kVmVtableRva = 0x28FB520;
	constexpr std::uintptr_t kDispatchStaticRva = 0x211CB20;  // slot 0x2C
	constexpr std::uintptr_t kDispatchMethodRva = 0x211CEB0;  // slot 0x2E (handle form)

	std::uintptr_t g_console = 0, g_addString = 0;
	std::uint32_t  g_mainThread = 0;
	std::atomic<RE::BSScript::IVirtualMachine*> g_vm{ nullptr };
	bool           g_slotsOk = false;

	const char* MainTag() { return GetCurrentThreadId() == g_mainThread ? " MAIN" : ""; }

	void Say(const char* a_fmt, ...) noexcept
	{
		char line[768];
		va_list args;
		va_start(args, a_fmt);
		std::vsnprintf(line, sizeof(line) - 2, a_fmt, args);
		va_end(args);
		logger::info("{}", line);
		const auto console = g_console ? *reinterpret_cast<void**>(g_console) : nullptr;
		if (!g_addString || !console || GetCurrentThreadId() != g_mainThread) {
			return;
		}
		strcat_s(line, "\n");
		__try {
			reinterpret_cast<void (*)(void*, const char*)>(g_addString)(console, line);
		} __except (EXCEPTION_EXECUTE_HANDLER) {
		}
	}

	// ---- dispatch ------------------------------------------------------------------------------

	struct FireData
	{
		RE::BSScript::IVirtualMachine* vm;
		std::string                    str;
		std::int32_t                   view;
		int                            found = 0;
		int                            accepted = 0;
	};

	void F4SEAPI OnRegistrant(std::uint64_t a_handle, const char* a_script, const char* a_callback, void* a_data)
	{
		auto* d = static_cast<FireData*>(a_data);
		++d->found;
		const RE::BSFixedString script(a_script ? a_script : "");
		const RE::BSFixedString callback(a_callback ? a_callback : "");
		const std::string str = d->str;
		const std::int32_t view = d->view;
		const bool ok = d->vm->DispatchMethodCall(
			a_handle, script, callback,
			[str, view](RE::BSScrapArray<RE::BSScript::Variable>& a_out) {
				a_out = RE::BSScript::detail::PackVariables(RE::BSFixedString(str), view);
				return true;
			},
			nullptr);
		if (ok) {
			++d->accepted;
		}
		Say("  registrant handle 0x%016llX script '%s' callback '%s': DispatchMethodCall -> %d", a_handle,
			a_script ? a_script : "(null)", a_callback ? a_callback : "(null)", ok);
	}

	int FireNow(const std::string& a_event, const std::string& a_str, std::int32_t a_view)
	{
		const auto vm = g_vm.load();
		const auto papyrus = F4SE::GetPapyrusInterface();
		if (!vm || !papyrus || !g_slotsOk) {
			Say("Fire('%s'): no VM, no Papyrus interface or the slot check failed", a_event.c_str());
			return -1;
		}
		FireData d{ vm, a_str, a_view };
		const auto t0 = std::chrono::steady_clock::now();
		papyrus->GetExternalEventRegistrations(a_event, &d, OnRegistrant);
		const auto us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count();
		Say("Fire('%s', '%s', %d) on thread %lu%s: %d registrant(s), %d accepted, %lld us", a_event.c_str(), a_str.c_str(),
			a_view, GetCurrentThreadId(), MainTag(), d.found, d.accepted, static_cast<long long>(us));
		return d.accepted;
	}

	// ---- the natives (script MgSpikeD7) ---------------------------------------------------------

	std::int32_t Fire(std::monostate, RE::BSFixedString a_event, RE::BSFixedString a_str, std::int32_t a_view)
	{
		return FireNow(a_event.c_str(), a_str.c_str(), a_view);
	}

	// The same, from an F4SE task queued from another thread after a_delayMs: the host's path (GameTask::Post), and a
	// time to close the console or open a menu before it runs.
	void FireLater(std::monostate, RE::BSFixedString a_event, RE::BSFixedString a_str, std::int32_t a_view, std::int32_t a_delayMs)
	{
		std::thread([ev = std::string(a_event.c_str()), str = std::string(a_str.c_str()), a_view, a_delayMs]() {
			std::this_thread::sleep_for(std::chrono::milliseconds(a_delayMs > 0 ? a_delayMs : 0));
			const auto tasks = F4SE::GetTaskInterface();
			if (!tasks) {
				logger::error("FireLater: no F4SE task interface");
				return;
			}
			tasks->AddTask([ev, str, a_view]() { FireNow(ev, str, a_view); });
			logger::info("FireLater('{}'): task queued from thread {}", ev, GetCurrentThreadId());
		}).detach();
		Say("FireLater('%s'): fires in %d ms through an F4SE task", a_event.c_str(), a_delayMs);
	}

	bool FireStatic(std::monostate, RE::BSFixedString a_str, std::int32_t a_view)
	{
		const auto vm = g_vm.load();
		if (!vm || !g_slotsOk) {
			return false;
		}
		const std::string str = a_str.c_str();
		const bool ok = vm->DispatchStaticCall(
			"MgSpikeD7Test", "OnStatic",
			[str, a_view](RE::BSScrapArray<RE::BSScript::Variable>& a_out) {
				a_out = RE::BSScript::detail::PackVariables(RE::BSFixedString(str), a_view);
				return true;
			},
			nullptr);
		Say("FireStatic('%s', %d) on thread %lu%s: DispatchStaticCall -> %d", str.c_str(), a_view, GetCurrentThreadId(), MainTag(), ok);
		return ok;
	}

	void Note(std::monostate, RE::BSFixedString a_text)
	{
		Say("[script] %s (thread %lu%s)", a_text.c_str(), GetCurrentThreadId(), MainTag());
	}

	void ReadSlots(const void* a_vm, std::uintptr_t& a_vt, std::uintptr_t& a_s2c, std::uintptr_t& a_s2e) noexcept
	{
		__try {
			a_vt = *reinterpret_cast<const std::uintptr_t*>(a_vm);
			a_s2c = reinterpret_cast<const std::uintptr_t*>(a_vt)[0x2C];
			a_s2e = reinterpret_cast<const std::uintptr_t*>(a_vt)[0x2E];
		} __except (EXCEPTION_EXECUTE_HANDLER) {
		}
	}

	bool F4SEAPI RegisterNatives(RE::BSScript::IVirtualMachine* a_vm)
	{
		const auto base = REL::Module::get().base();
		std::uintptr_t vt = 0, s2c = 0, s2e = 0;
		ReadSlots(a_vm, vt, s2c, s2e);
		g_slotsOk = vt == base + kVmVtableRva && s2c == base + kDispatchStaticRva && s2e == base + kDispatchMethodRva;
		logger::info("register callback: thread {}{}, vm {}, vtable +0x{:X}, slot 0x2C +0x{:X}, slot 0x2E +0x{:X}: {}",
			GetCurrentThreadId(), MainTag(), static_cast<void*>(a_vm), vt - base, s2c - base, s2e - base,
			g_slotsOk ? "as expected" : "NOT as expected - dispatch disabled");
		g_vm = a_vm;

		constexpr const char* kScript = "MgSpikeD7";
		a_vm->BindNativeMethod(kScript, "Fire", Fire, true);
		a_vm->BindNativeMethod(kScript, "FireLater", FireLater, true);
		a_vm->BindNativeMethod(kScript, "FireStatic", FireStatic, true);
		a_vm->BindNativeMethod(kScript, "Note", Note, true);
		logger::info("bound 4 natives on {}", kScript);
		return true;
	}
}

F4SE_EXPORT constinit auto F4SEPlugin_Version = []() noexcept {
	F4SE::PluginVersionData data{};
	data.PluginVersion({ 0, 1, 0, 0 });
	data.PluginName("MgSpikeD7");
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
	logger::info("MgSpikeD7 loaded: D7 external events. game {} F4SE {} IsAE={} main thread {}", module.version().string(),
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
		logger::error("an id on the dispatch path is missing; natives not bound");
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
