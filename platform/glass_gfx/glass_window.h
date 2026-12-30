#pragma once

#include "domain/geometry.h"
#include "domain/note_types.h"
#include "glass_gfx/d2d_device_hub.h"
#include "glass_gfx/glass_types.h"
#include "glass_gfx/overlay_draw_list.h"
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
    bool enableRichEdit = true;
    float topDragHeightDip = 34.0f;
    float contentPaddingDip = 14.0f;
    float resizeBorderDip = 6.0f;
    domain::SizeI minSizeDip{domain::limits::kMinNoteWidthDip, domain::limits::kMinNoteHeightDip};
    domain::SizeI maxSizeDip{domain::limits::kMaxNoteWidthDip, domain::limits::kMaxNoteHeightDip};
};

struct GlassWindowCallbacks {
    std::function<void(std::string_view utf8)> onTextChanged;
    std::function<void(domain::RectI physBounds, float dpiScale)> onBoundsChanged;
    std::function<void(domain::RectI physBounds, float dpiScale)> onDragMoveEnded;
    std::function<void(int32_t widthPx, int32_t heightPx, float dpiScale)> onViewportChanged;
    std::function<void(bool focused)> onFocusChanged;
    std::function<void(bool hovering)> onHoverChanged;
    std::function<void()> onTopBarDoubleClicked;

    // Interactive chrome overlay hooks (logical DIPs). Return true if consumed.
    std::function<bool(float dipX, float dipY)> onHitTestInteractive;
    std::function<bool(float dipX, float dipY)> onPointerMove;
    std::function<bool(float dipX, float dipY)> onPointerDown;
    std::function<bool(float dipX, float dipY)> onPointerUp;
    // Fired on WM_CAPTURECHANGED so controllers cancel active presses/drags without committing actions.
    std::function<void()> onPointerCancel;
    std::function<bool(float wheelSteps, float dipX, float dipY)> onMouseWheel;
    std::function<bool(float dipX, float dipY)> onContextMenuRequested;
    std::function<bool(uint32_t vkCode, bool ctrlDown, bool shiftDown, bool altDown)> onKeyDown;
    std::function<bool(uint32_t codepoint)> onChar;
    std::function<bool(std::string_view utf8)> onTextInput;
    // Driven only while active; returning false immediately kills animation timer (0 idle timers).
    std::function<bool(float dtSec)> onAnimationTick;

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
    struct Impl;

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
    void blurFocus() noexcept;

    void setStyle(const GlassSurfaceStyle& style);
    void setOpacity(float opacity);
    void setAlwaysOnTop(bool alwaysOnTop);
    void setShowInTaskbar(bool showInTaskbar);
    void setBoundsPhysical(domain::RectI physBounds);
    void setMinMaxSizeDip(domain::SizeI minSizeDip, domain::SizeI maxSizeDip);
    void setOverlayDrawList(OverlayDrawList list, bool repaint = true);
    void setEditorVisible(bool visible);
    void setDragAndResizeEnabled(bool dragEnabled, bool resizeEnabled);
    void setTopDragHintVisible(bool visible);
    void requestRepaint();
    void paintNow();

    // Schedules a single-shot timer (immediately kills itself when fired; 0 polling timers).
    void scheduleOneShot(uint32_t delayMs, std::function<void()> callback);
    void cancelOneShot() noexcept;

    // Starts/stops on-demand ~60Hz animation loop (auto-stops when onAnimationTick returns false).
    void startAnimationLoop();
    void stopAnimationLoop() noexcept;

    [[nodiscard]] ITextSurface* textSurface() noexcept;
    [[nodiscard]] domain::RectI boundsPhysical() const noexcept;
    [[nodiscard]] float dpiScale() const noexcept;
    [[nodiscard]] BackdropTier activeTier() const noexcept;
    [[nodiscard]] bool isUsingHostBackdrop() const noexcept;
    [[nodiscard]] bool hasActiveBlurEffect() const noexcept;
    [[nodiscard]] std::string backdropDiagnostic() const;
    [[nodiscard]] double lastFrameDurationMs() const noexcept;
    [[nodiscard]] uint64_t renderedFrameCount() const noexcept;
    [[nodiscard]] uint32_t activeTimerCount() const noexcept;

private:
    std::unique_ptr<Impl> impl_;
};

class GlassEventLoop final {
public:
    static int run(std::function<void()> onAfterDispatch = {});
    static void pumpPendingMessages(uint32_t maxMessages = 256u);
    static void postQuit(int exitCode = 0) noexcept;
};

} // namespace gn::gfx
