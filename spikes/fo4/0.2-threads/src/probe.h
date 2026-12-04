#pragma once

// Phase 0.2 spike: the Present probe, implemented with Windows / DXGI headers in probe.cpp
// (kept out of the translation unit that includes CommonLibF4).

#include <cstdint>

namespace mg
{
	using LogFn = void (*)(const char* a_line) noexcept;

	struct ProbeConfig
	{
		std::uintptr_t rendererSingleton;  // address of the RendererData* global (AE id 2704429)
		std::uintptr_t uiSingleton;        // address of the UI* global (AE id 4796314)
		std::uint32_t  mainThreadId;       // the thread F4SEPlugin_Load ran on (0.1: the main thread)
		LogFn          log;
	};

	// Logs the process's stack facts (PE reserve/commit, the calling thread's limits and guarantee).
	void LogStackFacts(LogFn a_log, const char* a_who) noexcept;

	// Starts a watcher thread that waits for the renderer's swapchain, hooks Present / Present1
	// in its vtable, and from then on logs every change of (presenting thread, menu stack), a
	// summary of frames per thread every 5 s, and each presenting thread's stack facts once.
	void StartPresentProbe(const ProbeConfig& a_config) noexcept;

	// Reads the UI menu stack now and logs it (for F4SE message lines).
	void LogMenuStack(const char* a_tag) noexcept;

	[[nodiscard]] std::uint32_t ThreadId() noexcept;
}
