// Phase 0.1 spike: the checks that need Windows and Direct3D headers, kept out of the
// translation unit that includes CommonLibF4 (its REX::W32 declarations and <Windows.h>
// do not mix). Every read of game memory is SEH-guarded: a wrong id or offset must log,
// never crash. Functions with __try hold no objects with destructors.

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <d3d11.h>
#include <dxgi.h>

#include <cstdio>
#include <cstring>

#include "validate.h"

namespace
{
	// x64 MSVC RTTI: vtable[-1] is the CompleteObjectLocator; its TypeDescriptor RVA is at
	// +0x0C, and the TypeDescriptor's decorated name starts at +0x10.
	bool RttiNameImpl(const void* a_object, char* a_out, std::size_t a_size)
	{
		__try {
			const auto vtable = *reinterpret_cast<const std::uintptr_t* const*>(a_object);
			const auto col = reinterpret_cast<const std::uint8_t*>(vtable[-1]);
			if (*reinterpret_cast<const std::uint32_t*>(col) != 1) {  // signature: 1 on x64
				return false;
			}
			const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
			const auto tdRva = *reinterpret_cast<const std::uint32_t*>(col + 0x0C);
			const auto name = reinterpret_cast<const char*>(base + tdRva + 0x10);
			std::size_t i = 0;
			for (; i + 1 < a_size && name[i]; ++i) {
				a_out[i] = name[i];
			}
			a_out[i] = '\0';
			return true;
		} __except (EXCEPTION_EXECUTE_HANDLER) {
			return false;
		}
	}

	bool ReadPointerImpl(std::uintptr_t a_address, void** a_out)
	{
		__try {
			*a_out = *reinterpret_cast<void* const*>(a_address);
			return true;
		} __except (EXCEPTION_EXECUTE_HANDLER) {
			return false;
		}
	}

	struct RendererFields
	{
		void* device;
		HWND  hwnd;
		void* swapChain;
	};

	bool ReadRendererImpl(const void* a_rendererData, RendererFields* a_out)
	{
		__try {
			const auto p = reinterpret_cast<const std::uint8_t*>(a_rendererData);
			a_out->device = *reinterpret_cast<void* const*>(p + mg::kRendererDeviceOffset);
			a_out->hwnd = *reinterpret_cast<const HWND*>(p + mg::kRendererWindow0Offset);
			a_out->swapChain = *reinterpret_cast<void* const*>(p + mg::kRendererWindow0Offset + mg::kWindowSwapChainOffset);
			return true;
		} __except (EXCEPTION_EXECUTE_HANDLER) {
			return false;
		}
	}

	// COM calls on pointers we have not yet proved are COM objects: guarded too.
	HRESULT QueryImpl(void* a_unknown, REFIID a_iid, void** a_out)
	{
		__try {
			return static_cast<IUnknown*>(a_unknown)->QueryInterface(a_iid, a_out);
		} __except (EXCEPTION_EXECUTE_HANDLER) {
			return E_POINTER;
		}
	}
}

namespace mg
{
	std::uint32_t ThreadId() noexcept { return GetCurrentThreadId(); }

	bool RttiName(const void* a_object, char* a_out, std::size_t a_size) noexcept
	{
		if (!a_object || a_size == 0) {
			return false;
		}
		return RttiNameImpl(a_object, a_out, a_size);
	}

	bool ReadPointer(std::uintptr_t a_address, void** a_out) noexcept
	{
		return ReadPointerImpl(a_address, a_out);
	}

	bool ValidateRenderer(const void* a_rendererData, char* a_report, std::size_t a_size) noexcept
	{
		RendererFields f{};
		if (!a_rendererData || !ReadRendererImpl(a_rendererData, &f)) {
			std::snprintf(a_report, a_size, "unreadable RendererData");
			return false;
		}

		ID3D11Device*   device = nullptr;
		IDXGISwapChain* swapChain = nullptr;
		const HRESULT   hrDevice = f.device ? QueryImpl(f.device, __uuidof(ID3D11Device), reinterpret_cast<void**>(&device)) : E_POINTER;
		const HRESULT   hrSwap = f.swapChain ? QueryImpl(f.swapChain, __uuidof(IDXGISwapChain), reinterpret_cast<void**>(&swapChain)) : E_POINTER;

		bool          sameDevice = false;
		bool          sameWindow = false;
		DWORD         windowPid = 0;
		DXGI_SWAP_CHAIN_DESC desc{};
		if (SUCCEEDED(hrSwap) && swapChain) {
			ID3D11Device* scDevice = nullptr;
			if (SUCCEEDED(swapChain->GetDevice(__uuidof(ID3D11Device), reinterpret_cast<void**>(&scDevice))) && scDevice) {
				sameDevice = device && scDevice == device;
				scDevice->Release();
			}
			if (SUCCEEDED(swapChain->GetDesc(&desc))) {
				sameWindow = desc.OutputWindow == f.hwnd;
			}
		}
		if (f.hwnd && IsWindow(f.hwnd)) {
			GetWindowThreadProcessId(f.hwnd, &windowPid);
		}
		const bool ourWindow = windowPid == GetCurrentProcessId();

		std::snprintf(a_report, a_size,
			"device=%p QI(ID3D11Device)=0x%08lX | hwnd=%p ours=%d | swapChain=%p QI(IDXGISwapChain)=0x%08lX "
			"GetDevice==device:%d desc.OutputWindow==hwnd:%d %ux%u",
			f.device, static_cast<unsigned long>(hrDevice), static_cast<void*>(f.hwnd), ourWindow ? 1 : 0,
			f.swapChain, static_cast<unsigned long>(hrSwap), sameDevice ? 1 : 0, sameWindow ? 1 : 0,
			desc.BufferDesc.Width, desc.BufferDesc.Height);

		if (device) {
			device->Release();
		}
		if (swapChain) {
			swapChain->Release();
		}
		return SUCCEEDED(hrDevice) && SUCCEEDED(hrSwap) && sameDevice && sameWindow && ourWindow;
	}
}
