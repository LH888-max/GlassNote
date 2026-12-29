#pragma once

// Internal WinRT Composition effect & G2 Squircle clip builders (platform/glass_gfx/ only).
#include "glass_gfx/d2d_device_hub_internal.h"
#include "glass_gfx/glass_types.h"

#include <d2d1_3.h>
#include <windows.ui.composition.h>
#include <wrl/client.h>

#include <cstdint>

namespace gn::gfx::detail {

[[nodiscard]] bool ensureHubDispatcherQueue(D2DDeviceHub::Impl& hub) noexcept;

// Builds HostBackdropBrush -> SaturationEffect -> GaussianBlurEffect; falls back to raw hostBrush.
[[nodiscard]] Microsoft::WRL::ComPtr<ABI::Windows::UI::Composition::ICompositionBrush>
createHostBackdropEffectBrush(
    ABI::Windows::UI::Composition::ICompositor* compositor,
    ABI::Windows::UI::Composition::ICompositionBrush* hostBrush,
    float blurDip,
    float dpiScale,
    float saturation) noexcept;

// Builds a CompositionClip clipped to the exact G2 continuous Apple Squircle (k=4.4) in pixels.
[[nodiscard]] Microsoft::WRL::ComPtr<ABI::Windows::UI::Composition::ICompositionClip>
createSquircleGeometricClip(
    ABI::Windows::UI::Composition::ICompositor* compositor,
    ID2D1Factory3* d2dFactory,
    int32_t widthPx,
    int32_t heightPx,
    float dpiScale,
    float cornerRadiusDip) noexcept;

} // namespace gn::gfx::detail
