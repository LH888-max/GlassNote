#pragma once

// Internal Win32/D3D11/D2D1/DWrite/DComp hub interface (strictly confined to platform/glass_gfx/*.cpp).
#include "glass_gfx/d2d_device_hub.h"
#include "win32/win_handle.h"

#include <windows.h>
#include <d2d1_3.h>
#include <d3d11.h>
#include <dcomp.h>
#include <dwrite_3.h>
#include <dxgi1_3.h>
#include <wrl/client.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace ABI::Windows::System {
struct IDispatcherQueueController;
}

namespace gn::gfx {

struct DeviceLostListenerEntry {
    uint64_t id = 0;
    std::function<void()> onBeforeReset;
    std::function<void()> onAfterReset;
};

struct D2DDeviceHub::Impl {
    DeviceHubOptions options{};
    BackdropCapabilities caps{};
    bool initialized = false;
    bool handlingDeviceLost = false;
    bool roInitialized = false;

    // Thread-scoped OLE STA & WinRT DispatcherQueue (preserved across GPU device-lost resets).
    std::unique_ptr<platform::win32::ScopedOleInit> oleInit;
    Microsoft::WRL::ComPtr<ABI::Windows::System::IDispatcherQueueController> dispatcherQueueController;

    Microsoft::WRL::ComPtr<ID3D11Device> d3dDevice;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> d3dContext;
    Microsoft::WRL::ComPtr<IDXGIDevice> dxgiDevice;
    Microsoft::WRL::ComPtr<IDXGIFactory2> dxgiFactory;

    Microsoft::WRL::ComPtr<ID2D1Factory3> d2dFactory;
    Microsoft::WRL::ComPtr<ID2D1Device2> d2dDevice;
    Microsoft::WRL::ComPtr<IDWriteFactory3> dwriteFactory;
    Microsoft::WRL::ComPtr<IDCompositionDesktopDevice> dcompDevice;

    // Shared compile-time HLSL Liquid Glass pipeline resources (reused by all windows).
    Microsoft::WRL::ComPtr<ID3D11VertexShader> glassVs;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> glassPs;
    Microsoft::WRL::ComPtr<ID3D11Buffer> glassConstantBuffer;
    Microsoft::WRL::ComPtr<ID3D11BlendState> replaceBlendState;
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> noCullRasterState;

    uint64_t nextListenerId = 1;
    std::vector<DeviceLostListenerEntry> deviceLostListeners;

    uint64_t registerDeviceLostListener(
        std::function<void()> onBeforeReset,
        std::function<void()> onAfterReset);
    void unregisterDeviceLostListener(uint64_t id) noexcept;

    void releaseGpuDevicesOnly() noexcept;
    [[nodiscard]] bool createGpuDevices(std::string& error);

    // Draws the L1+L2 HLSL Liquid Glass surface into targetRtv (must be premultiplied BGRA8).
    bool drawGlassSurface(
        ID3D11RenderTargetView* targetRtv,
        const GlassFrameInput& frame) const noexcept;
};

} // namespace gn::gfx
