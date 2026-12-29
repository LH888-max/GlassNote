#pragma once

#include "domain/geometry.h"
#include "domain/note_types.h"
#include "glass_gfx/d2d_device_hub.h"
#include "glass_gfx/glass_types.h"
#include "glass_gfx/text_surface.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace gn::gfx {

struct GlassWindowConfig {
    std::string windowTitle = "GlassNote";
    domain::RectI initialPhysicalBounds{
        domain::limits::kDefaultNoteOriginDip,
        domain::limits::kDefaultNoteOriginDip,
        domain::limits::kDefaultNoteWidthDip,
        domain::limits::kDefaultNoteHeightDip,
    };
    bool alwaysOnTop = false;
    bool showInTaskbar = false;
    float topDragHeightDip = 28.0f;
    float contentPaddingDip = 14.0f;
    float resizeBorderDip = 6.0f;
    domain::SizeI minSizeDip{domain::limits::kMinNoteWidthDip, domain::limits::kMinNoteHeightDip};
    domain::SizeI maxSizeDip{domain::limits::kMaxNoteWidthDip, domain::limits::kMaxNoteHeightDip};
};

struct GlassWindowCallbacks {
    std::function<void(std::string_view utf8)> onTextChanged;
    std::function<void(domain::RectI physBounds, float dpiScale)> onBoundsChanged;
    std::function<void(bool focused)> onFocusChanged;
    std::function<void(bool hovering)> onHoverChanged;
    std::function<void()> onTopBarDoubleClicked;
    // Fired on WM_QUERYENDSESSION: flush data only (do NOT quit; shutdown may be cancelled).
    std::function<void()> onSessionEnding;
    // Fired on WM_CLOSE or confirmed WM_ENDSESSION: flush and exit/destroy.
    std::function<void()> onCloseRequested;
    std::function<void()> onSystemPrefsChanged;
    std::function<void()> onDisplayChanged;
    std::function<void()> onFirstFramePresented;
};

// Pure C++20 native Liquid Glass floating window facade (hides HWND/DComp/MSFTEDIT via PImpl).
class GlassNoteWindow final {
public:
    GlassNoteWindow();
    ~GlassNoteWindow();

    GlassNoteWindow(const GlassNoteWindow&) = delete;
    GlassNoteWindow& operator=(const GlassNoteWindow&) = delete;

    [[nodiscard]] bool create(
        D2DDeviceHub& hub,
        const GlassWindowConfig& config,
        const GlassSurfaceStyle& style,
        GlassWindowCallbacks callbacks,
        std::string& error);

    void destroy() noexcept;
    [[nodiscard]] bool isCreated() const noexcept;

    void show(bool activate = true);
    void hide();
    void setStyle(const GlassSurfaceStyle& style);
    void setOpacity(float opacity);
    void setAlwaysOnTop(bool alwaysOnTop);
    void setBoundsPhysical(domain::RectI physBounds);
    void requestRepaint();

    // Schedules a single-shot timer (immediately kills itself when fired; 0 polling timers).
    void scheduleOneShot(uint32_t delayMs, std::function<void()> callback);
    void cancelOneShot() noexcept;

    [[nodiscard]] ITextSurface* textSurface() noexcept;
    [[nodiscard]] domain::RectI boundsPhysical() const noexcept;
    [[nodiscard]] float dpiScale() const noexcept;
    [[nodiscard]] BackdropTier activeTier() const noexcept;
    [[nodiscard]] bool isUsingHostBackdrop() const noexcept;
    [[nodiscard]] double lastFrameDurationMs() const noexcept;
    [[nodiscard]] uint32_t activeTimerCount() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

class GlassEventLoop final {
public:
    static int run();
    static void postQuit(int exitCode = 0) noexcept;
};

} // namespace gn::gfx
