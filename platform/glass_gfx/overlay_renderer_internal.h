#pragma once

#include "glass_gfx/overlay_draw_list.h"

#include <windows.h>
#include <d2d1_3.h>
#include <dwrite_3.h>
#include <wrl/client.h>

namespace gn::gfx {

// Renders pure-data OverlayDrawList commands onto an active Direct2D DeviceContext.
class OverlayRenderer final {
public:
    void resetDeviceResources() noexcept;

    void draw(
        ID2D1DeviceContext* d2d,
        ID2D1Factory3* d2dFactory,
        IDWriteFactory3* dwriteFactory,
        const OverlayDrawList& list,
        float dpiScale) noexcept;

private:
    Microsoft::WRL::ComPtr<ID2D1StrokeStyle> roundStrokeStyle_;
};

} // namespace gn::gfx
