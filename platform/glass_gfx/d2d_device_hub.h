#pragma once

#include "glass_gfx/glass_types.h"
#include "glass_gfx/overlay_draw_list.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace gn::gfx {

struct DeviceHubOptions {
    // Default false: uses lightweight WARP foreground (~7 MiB private memory, ~35 ms cold start)
    // paired with hardware GPU Windows.UI.Composition HostBackdropBrush in DWM.
    // Set true to load the full hardware GPU user-mode D3D11 driver (~50-70 MiB driver heap).
    bool preferHardwareD3D = false;
    // Set true in headless T2 offscreen tests to skip desktop composition probing.
    bool offscreenOnly = false;
};

struct OffscreenRenderResult {
    bool ok = false;
    int32_t widthPx = 0;
    int32_t heightPx = 0;
    double renderDurationMs = 0.0;
    // Premultiplied BGRA8 pixels (4 bytes per pixel, stride = widthPx * 4).
    std::vector<uint8_t> bgraPixels;
    std::string error;
};

// Shared process-wide GPU device hub (1 D3D11 + D2D1 + DWrite + DComp device pool for all windows).
// Public header is 100% pure C++20 (zero Win32/D2D/DComp types; PImpl hides backend handles).
class D2DDeviceHub final {
public:
    struct Impl;

    D2DDeviceHub();
    ~D2DDeviceHub();

    D2DDeviceHub(const D2DDeviceHub&) = delete;
    D2DDeviceHub& operator=(const D2DDeviceHub&) = delete;

    [[nodiscard]] bool initialize(const DeviceHubOptions& options, std::string& error);
    void shutdown() noexcept;

    [[nodiscard]] bool isInitialized() const noexcept;
    [[nodiscard]] BackdropCapabilities capabilities() const noexcept;
    [[nodiscard]] bool isWarp() const noexcept;

    // Rebuilds GPU resources after DXGI_ERROR_DEVICE_REMOVED / DXGI_ERROR_DEVICE_RESET.
    // Safely notifies all attached windows before teardown and after rebuild (re-entrancy guarded).
    [[nodiscard]] bool handleDeviceLost(std::string& error);

    // Offscreen WARP/GPU rendering helpers for T2 contract verification (pixel-exact HLSL + D2D overlay).
    [[nodiscard]] OffscreenRenderResult renderOffscreenGlass(
        const GlassFrameInput& frame) const;
    [[nodiscard]] OffscreenRenderResult renderOffscreenGlassWithOverlay(
        const GlassFrameInput& frame,
        const OverlayDrawList& overlay) const;

    // Internal accessor for platform/glass_gfx peers only (opaque in public header).
    [[nodiscard]] Impl* internalImpl() noexcept { return impl_.get(); }
    [[nodiscard]] const Impl* internalImpl() const noexcept { return impl_.get(); }

private:
    std::unique_ptr<Impl> impl_;
};

} // namespace gn::gfx
