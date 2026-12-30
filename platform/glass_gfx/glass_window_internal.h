#pragma once

#include "glass_gfx/d2d_device_hub_internal.h"
#include "glass_gfx/dcomp_backdrop_internal.h"
#include "glass_gfx/glass_window.h"
#include "glass_gfx/overlay_renderer_internal.h"
#include "glass_gfx/windowless_rich_edit_internal.h"

#include <windows.h>

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>

namespace gn::gfx {

inline constexpr wchar_t kGlassWindowClassName[] = L"GlassNoteLiquidGlassWindowV1";
inline constexpr UINT_PTR kOneShotTimerId = 0x7B01u;
inline constexpr UINT_PTR kAnimationTimerId = 0x7B02u;

[[nodiscard]] float queryHwndDpiScale(HWND hwnd) noexcept;
[[nodiscard]] bool isDeviceLostHr(HRESULT hr) noexcept;

struct GlassNoteWindow::Impl {
    D2DDeviceHub* hub = nullptr;
    uint64_t deviceLostListenerId = 0;
    std::shared_ptr<bool> aliveToken = std::make_shared<bool>(true);

    HWND hwnd = nullptr;
    GlassWindowConfig config{};
    GlassSurfaceStyle style{};
    GlassWindowCallbacks callbacks{};

    DCompBackdrop backdrop;
    WindowlessRichEdit richEdit;
    OverlayRenderer overlayRenderer;
    OverlayDrawList overlayList;

    int32_t widthPx = 0;
    int32_t heightPx = 0;
    float dpiScale = 1.0f;
    bool focused = false;
    bool hovering = false;
    bool trackingMouse = false;
    bool trackingNcMouse = false;
    float cursorDipX = 0.0f;
    float cursorDipY = 0.0f;
    bool editorVisible = true;
    bool dragEnabled = true;
    bool resizeEnabled = true;
    bool topDragHintVisible = true;
    bool firstFramePresented = false;

    bool oneShotActive = false;
    std::function<void()> oneShotCallback;

    bool animTimerActive = false;
    std::chrono::steady_clock::time_point lastAnimTick{};

    bool pointerCapturedByChrome = false;
    uint16_t pendingHighSurrogate = 0;
    domain::RectI sizeMoveStartBounds{};
    double lastFrameMs = 0.0;
    uint64_t renderedFrameCount = 0u;

    [[nodiscard]] int32_t dipPx(float dip) const noexcept;
    void updateRichEditLayout();
    void setFocused(bool nextFocused);
    void onBeforeDeviceReset() noexcept;
    void onAfterDeviceReset();
    void renderFrame();
    [[nodiscard]] LRESULT hitTest(POINT screenPt) const noexcept;
    void updateHover(int32_t clientX, int32_t clientY, bool isNc);
    void checkHoverLeave();
    void resizeSurfaceAndRepaint(bool refreshStyle);
    void stopAnimationTimer() noexcept;
    LRESULT handleMessage(UINT msg, WPARAM wparam, LPARAM lparam);

    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
    static bool ensureWindowClassRegistered() noexcept;
};

} // namespace gn::gfx
