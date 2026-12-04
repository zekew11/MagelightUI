#pragma once

// Phase 0.1 spike: SEH-guarded checks, implemented with Windows headers in validate.cpp.

#include <cstddef>
#include <cstdint>

namespace mg
{
	// RendererData members as alandtse/CommonLibF4 15f504ea lays them out (BSGraphics.h):
	// device at 0x48, renderWindow[32] at 0x58, each { hwnd, x, y, w, h, swapChain at 0x18, ... }.
	// What this spike checks on AE.
	inline constexpr std::size_t kRendererDeviceOffset = 0x48;
	inline constexpr std::size_t kRendererWindow0Offset = 0x58;
	inline constexpr std::size_t kWindowSwapChainOffset = 0x18;

	[[nodiscard]] std::uint32_t ThreadId() noexcept;

	// The decorated RTTI name of a polymorphic object's most-derived type (e.g. ".?AVUI@@").
	[[nodiscard]] bool RttiName(const void* a_object, char* a_out, std::size_t a_size) noexcept;

	[[nodiscard]] bool ReadPointer(std::uintptr_t a_address, void** a_out) noexcept;

	// True when the device and window-0 swapchain read from a_rendererData are real, match
	// each other, and the window is this process's. a_report gets the details either way.
	[[nodiscard]] bool ValidateRenderer(const void* a_rendererData, char* a_report, std::size_t a_size) noexcept;
}
