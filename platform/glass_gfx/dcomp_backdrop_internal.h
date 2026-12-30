#pragma once

// Internal Win32/DComp/Windows.UI.Composition backdrop manager (confined to platform/glass_gfx/).
#include "glass_gfx/d2d_device_hub_internal.h"
#include "glass_gfx/glass_types.h"

#include <windows.h>

#include <cstdint>
#include <memory>
#include <string>

namespace gn::gfx {

class DCompBackdrop final {
public:
    DCompBackdrop();
    ~DCompBackdrop();

    DCompBackdrop(const DCompBackdrop&) = delete;
    DCompBackdrop& operator=(const DCompBackdrop&) = delete;

    [[nodiscard]] bool initialize(
        D2DDeviceHub& hub,
        HWND hwnd,
        int32_t widthPx,
        int32_t heightPx,
        float dpiScale,
        const GlassSurfaceStyle& style,
        std::string& error);

    void shutdown() noexcept;

    // Returns S_OK on success/no-op, or DXGI HRESULT on failure (e.g., DXGI_ERROR_DEVICE_REMOVED).
    [[nodiscard]] HRESULT resize(
        int32_t widthPx,
        int32_t heightPx,
        float dpiScale,
        float cornerRadiusDip,
        std::string& error);

    void updateStyle(const GlassSurfaceStyle& style, float dpiScale) noexcept;
    void setOpacity(float opacity) noexcept;

    [[nodiscard]] BackdropTier activeTier() const noexcept;
    [[nodiscard]] bool isUsingHostBackdrop() const noexcept;
    [[nodiscard]] bool hasActiveBlurEffect() const noexcept;
    [[nodiscard]] std::string backdropDiagnostic() const;
    // True when WinRT Composition root visual owns surface opacity (shader must not double-apply).
    [[nodiscard]] bool handlesOpacityInCompositor() const noexcept;
    [[nodiscard]] IDXGISwapChain1* swapChain() const noexcept;
    [[nodiscard]] ID3D11RenderTargetView* backBufferRtv() const noexcept;
    [[nodiscard]] ID2D1DeviceContext* d2dContext() const noexcept;

    [[nodiscard]] HRESULT presentAndCommit() noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace gn::gfx
