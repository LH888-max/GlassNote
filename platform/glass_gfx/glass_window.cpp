#include "glass_gfx/glass_window_internal.h"

#include "glass_gfx/rich_edit_host_internal.h"
#include "win32/screen_bounds.h"

#include <algorithm>
#include <utility>

namespace gn::gfx {

float queryHwndDpiScale(HWND hwnd) noexcept {
    if (hwnd != nullptr) {
        const UINT dpi = ::GetDpiForWindow(hwnd);
        if (dpi >= 48 && dpi <= 960) {
            return platform::ScreenBounds::sanitizeDpiScale(static_cast<float>(dpi) / 96.0f);
        }
    }
    return 1.0f;
}

bool isDeviceLostHr(HRESULT hr) noexcept {
    return hr == D2DERR_RECREATE_TARGET
        || hr == DXGI_ERROR_DEVICE_REMOVED
        || hr == DXGI_ERROR_DEVICE_RESET;
}

int32_t GlassNoteWindow::Impl::dipPx(float dip) const noexcept {
    return platform::ScreenBounds::dipToPx(dip, dpiScale);
}

void GlassNoteWindow::Impl::updateRichEditLayout() {
    if (!config.enableRichEdit) {
        return;
    }
    const float wDip = static_cast<float>(widthPx) / dpiScale;
    const float hDip = static_cast<float>(heightPx) / dpiScale;
    const float pad = config.contentPaddingDip;
    const float top = config.topDragHeightDip + 8.0f;
    richEdit.setLayoutRectDip(
        pad, top, std::max(16.0f, wDip - pad * 2.0f - 4.0f), std::max(16.0f, hDip - top - pad), dpiScale);
}

void GlassNoteWindow::Impl::setFocused(bool nextFocused) {
    if (focused == nextFocused) {
        return;
    }
    const auto guard = aliveToken;
    focused = nextFocused;
    if (config.enableRichEdit) {
        richEdit.onFocusChanged(focused && editorVisible);
    }
    if (callbacks.onFocusChanged) {
        auto cb = callbacks.onFocusChanged;
        cb(focused);
    }
    if (*guard && hwnd != nullptr) {
        ::InvalidateRect(hwnd, nullptr, FALSE);
    }
}

void GlassNoteWindow::Impl::onBeforeDeviceReset() noexcept {
    overlayRenderer.resetDeviceResources();
    richEdit.invalidateDeviceResources();
    backdrop.shutdown();
}

void GlassNoteWindow::Impl::onAfterDeviceReset() {
    if (hub != nullptr && hub->isInitialized() && hwnd != nullptr && widthPx > 0 && heightPx > 0) {
        std::string err;
        (void)backdrop.initialize(*hub, hwnd, widthPx, heightPx, dpiScale, style, err);
        ::InvalidateRect(hwnd, nullptr, FALSE);
    }
}

void GlassNoteWindow::Impl::renderFrame() {
    if (!hub || !hub->isInitialized() || hwnd == nullptr || widthPx <= 0 || heightPx <= 0) {
        return;
    }
    ID3D11RenderTargetView* rtv = backdrop.backBufferRtv();
    ID2D1DeviceContext* d2d = backdrop.d2dContext();
    if (rtv == nullptr || d2d == nullptr) {
        return;
    }

    const auto t0 = std::chrono::steady_clock::now();
    GlassFrameInput frame{};
    frame.widthPx = widthPx;
    frame.heightPx = heightPx;
    frame.dpiScale = dpiScale;
    frame.cursorHovering = hovering;
    frame.cursorDipX = cursorDipX;
    frame.cursorDipY = cursorDipY;
    frame.focused = focused;
    frame.showTopDragHint = hovering && topDragHintVisible && editorVisible;
    frame.applyOpacityInShader = !backdrop.handlesOpacityInCompositor();
    frame.style = style;
    frame.style.tier = backdrop.activeTier();

    hub->internalImpl()->drawGlassSurface(rtv, frame);
    d2d->BeginDraw();
    if (editorVisible && config.enableRichEdit) {
        richEdit.drawD2D(d2d, style.accent, hovering || focused);
    }
    if (!overlayList.empty()) {
        overlayRenderer.draw(
            d2d,
            hub->internalImpl()->d2dFactory.Get(),
            hub->internalImpl()->dwriteFactory.Get(),
            overlayList,
            dpiScale);
    }
    const HRESULT d2dHr = d2d->EndDraw();

    const HRESULT presHr = backdrop.presentAndCommit();
    lastFrameMs = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - t0).count();

    if (isDeviceLostHr(d2dHr) || isDeviceLostHr(presHr)) {
        std::string err;
        (void)hub->handleDeviceLost(err);
        return;
    }
    if (SUCCEEDED(presHr)) {
        ++renderedFrameCount;
        if (!firstFramePresented) {
            firstFramePresented = true;
            if (callbacks.onFirstFramePresented) {
                callbacks.onFirstFramePresented();
            }
        }
    }
}

void GlassNoteWindow::Impl::stopAnimationTimer() noexcept {
    if (animTimerActive && hwnd != nullptr) {
        ::KillTimer(hwnd, kAnimationTimerId);
    }
    animTimerActive = false;
}

GlassNoteWindow::GlassNoteWindow() : impl_(std::make_unique<Impl>()) {}
GlassNoteWindow::~GlassNoteWindow() {
    if (impl_ && impl_->aliveToken) {
        *impl_->aliveToken = false;
    }
    destroy();
}

bool GlassNoteWindow::create(
    D2DDeviceHub& hub,
    const GlassWindowConfig& config,
    const GlassSurfaceStyle& style,
    GlassWindowCallbacks callbacks,
    std::string& error) {
    destroy();
    if (!hub.isInitialized()) {
        error = "D2DDeviceHub must be initialized before creating GlassNoteWindow";
        return false;
    }
    if (!Impl::ensureWindowClassRegistered()) {
        error = "RegisterClassExW failed for GlassNoteWindow";
        return false;
    }

    impl_->hub = &hub;
    impl_->config = config;
    impl_->style = style;
    impl_->callbacks = std::move(callbacks);
    impl_->editorVisible = config.enableRichEdit;
    platform::ScreenBounds screenProbe;
    impl_->dpiScale = screenProbe.dpiScaleForRect(config.initialPhysicalBounds);

    const DWORD exStyle = WS_EX_NOREDIRECTIONBITMAP
        | (config.alwaysOnTop ? WS_EX_TOPMOST : 0u)
        | (config.showInTaskbar ? WS_EX_APPWINDOW : WS_EX_TOOLWINDOW);
    const std::wstring titleW = detail::utf8ToWide(config.windowTitle);
    const int32_t w = std::max<int32_t>(
        impl_->dipPx(static_cast<float>(config.minSizeDip.width)), config.initialPhysicalBounds.width);
    const int32_t h = std::max<int32_t>(
        impl_->dipPx(static_cast<float>(config.minSizeDip.height)), config.initialPhysicalBounds.height);

    HWND hwnd = ::CreateWindowExW(
        exStyle, kGlassWindowClassName, titleW.c_str(),
        WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
        config.initialPhysicalBounds.x, config.initialPhysicalBounds.y, w, h,
        nullptr, nullptr, ::GetModuleHandleW(nullptr), impl_.get());
    if (hwnd == nullptr) {
        error = "CreateWindowExW failed for GlassNoteWindow";
        destroy();
        return false;
    }

    RECT cr{};
    ::GetClientRect(hwnd, &cr);
    impl_->hwnd = hwnd;
    impl_->widthPx = (cr.right > cr.left) ? (cr.right - cr.left) : w;
    impl_->heightPx = (cr.bottom > cr.top) ? (cr.bottom - cr.top) : h;
    impl_->dpiScale = queryHwndDpiScale(hwnd);

    if (!impl_->backdrop.initialize(hub, hwnd, impl_->widthPx, impl_->heightPx, impl_->dpiScale, style, error)) {
        destroy();
        return false;
    }
    if (config.enableRichEdit && !impl_->richEdit.initialize(hwnd, error)) {
        destroy();
        return false;
    }

    impl_->deviceLostListenerId = hub.internalImpl()->registerDeviceLostListener(
        [implPtr = impl_.get()]() { implPtr->onBeforeDeviceReset(); },
        [implPtr = impl_.get()]() { implPtr->onAfterDeviceReset(); });

    if (config.enableRichEdit) {
        impl_->richEdit.setTextColor(style.primaryText);
        impl_->richEdit.setMutedTextColor(style.secondaryText);
        impl_->updateRichEditLayout();
        impl_->richEdit.setTextChangedCallback([this](std::string_view utf8) {
            if (impl_->callbacks.onTextChanged) {
                impl_->callbacks.onTextChanged(utf8);
            }
        });
        impl_->richEdit.setInvalidateCallback([this]() {
            if (impl_->hwnd != nullptr) {
                ::InvalidateRect(impl_->hwnd, nullptr, FALSE);
            }
        });
    }
    return true;
}

void GlassNoteWindow::destroy() noexcept {
    if (!impl_) {
        return;
    }
    if (impl_->hub != nullptr && impl_->deviceLostListenerId != 0) {
        impl_->hub->internalImpl()->unregisterDeviceLostListener(impl_->deviceLostListenerId);
        impl_->deviceLostListenerId = 0;
    }
    cancelOneShot();
    stopAnimationLoop();
    if (impl_->hwnd != nullptr) {
        ::DestroyWindow(impl_->hwnd);
        impl_->hwnd = nullptr;
    }
    impl_->overlayRenderer.resetDeviceResources();
    impl_->richEdit.shutdown();
    impl_->backdrop.shutdown();
    impl_->hub = nullptr;
    impl_->focused = false;
    impl_->hovering = false;
    impl_->renderedFrameCount = 0u;
    impl_->firstFramePresented = false;
}

bool GlassNoteWindow::isCreated() const noexcept { return impl_ && impl_->hwnd != nullptr; }

void GlassNoteWindow::show(bool activate) {
    if (!isCreated()) {
        return;
    }
    const int cmd = activate
        ? (::IsIconic(impl_->hwnd) ? SW_RESTORE : SW_SHOW)
        : SW_SHOWNOACTIVATE;
    ::ShowWindow(impl_->hwnd, cmd);
    ::UpdateWindow(impl_->hwnd);
    if (activate) {
        (void)::SetForegroundWindow(impl_->hwnd);
        ::SetFocus(impl_->hwnd);
    }
}

void GlassNoteWindow::hide() {
    if (isCreated()) {
        ::ShowWindow(impl_->hwnd, SW_HIDE);
    }
}

void GlassNoteWindow::blurFocus() noexcept {
    if (!isCreated()) {
        return;
    }
    if (::GetFocus() == impl_->hwnd) {
        ::SetFocus(nullptr);
    }
    impl_->setFocused(false);
}

void GlassNoteWindow::setStyle(const GlassSurfaceStyle& style) {
    if (!isCreated()) {
        return;
    }
    impl_->style = style;
    impl_->backdrop.updateStyle(style, impl_->dpiScale);
    if (impl_->config.enableRichEdit) {
        impl_->richEdit.setTextColor(style.primaryText);
        impl_->richEdit.setMutedTextColor(style.secondaryText);
    }
    requestRepaint();
}

void GlassNoteWindow::setOpacity(float opacity) {
    if (!isCreated()) {
        return;
    }
    impl_->style.surfaceOpacity = std::clamp(
        opacity, domain::limits::kMinOpacity, domain::limits::kMaxOpacity);
    impl_->backdrop.setOpacity(impl_->style.surfaceOpacity);
    if (!impl_->backdrop.handlesOpacityInCompositor()) {
        requestRepaint();
    }
}

void GlassNoteWindow::setAlwaysOnTop(bool alwaysOnTop) {
    if (!isCreated()) {
        return;
    }
    impl_->config.alwaysOnTop = alwaysOnTop;
    ::SetWindowPos(
        impl_->hwnd, alwaysOnTop ? HWND_TOPMOST : HWND_NOTOPMOST,
        0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

void GlassNoteWindow::setShowInTaskbar(bool showInTaskbar) {
    if (!isCreated() || impl_->config.showInTaskbar == showInTaskbar) {
        return;
    }
    impl_->config.showInTaskbar = showInTaskbar;
    LONG_PTR ex = ::GetWindowLongPtrW(impl_->hwnd, GWL_EXSTYLE);
    if (showInTaskbar) {
        ex = (ex & ~static_cast<LONG_PTR>(WS_EX_TOOLWINDOW)) | static_cast<LONG_PTR>(WS_EX_APPWINDOW);
    } else {
        ex = (ex & ~static_cast<LONG_PTR>(WS_EX_APPWINDOW)) | static_cast<LONG_PTR>(WS_EX_TOOLWINDOW);
    }
    ::SetWindowLongPtrW(impl_->hwnd, GWL_EXSTYLE, ex);
    ::SetWindowPos(
        impl_->hwnd, nullptr, 0, 0, 0, 0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

void GlassNoteWindow::setBoundsPhysical(domain::RectI physBounds) {
    if (!isCreated()) {
        return;
    }
    const int32_t minW = std::max<int32_t>(1, impl_->dipPx(static_cast<float>(impl_->config.minSizeDip.width)));
    const int32_t minH = std::max<int32_t>(1, impl_->dipPx(static_cast<float>(impl_->config.minSizeDip.height)));
    ::SetWindowPos(
        impl_->hwnd, nullptr, physBounds.x, physBounds.y,
        std::max<int32_t>(minW, physBounds.width), std::max<int32_t>(minH, physBounds.height),
        SWP_NOZORDER | SWP_NOACTIVATE);
}

void GlassNoteWindow::setMinMaxSizeDip(domain::SizeI minSizeDip, domain::SizeI maxSizeDip) {
    if (!impl_) {
        return;
    }
    impl_->config.minSizeDip = minSizeDip;
    impl_->config.maxSizeDip = maxSizeDip;
}

void GlassNoteWindow::setOverlayDrawList(OverlayDrawList list, bool repaint) {
    if (!impl_) {
        return;
    }
    impl_->overlayList = std::move(list);
    if (repaint) {
        requestRepaint();
    }
}

void GlassNoteWindow::setEditorVisible(bool visible) {
    const bool effective = visible && impl_ && impl_->config.enableRichEdit;
    if (!impl_ || impl_->editorVisible == effective) {
        return;
    }
    impl_->editorVisible = effective;
    if (impl_->config.enableRichEdit) {
        impl_->richEdit.onFocusChanged(impl_->focused && impl_->editorVisible);
    }
    requestRepaint();
}

void GlassNoteWindow::setDragAndResizeEnabled(bool dragEnabled, bool resizeEnabled) {
    if (!impl_) {
        return;
    }
    impl_->dragEnabled = dragEnabled;
    impl_->resizeEnabled = resizeEnabled;
}

void GlassNoteWindow::setTopDragHintVisible(bool visible) {
    if (!impl_ || impl_->topDragHintVisible == visible) {
        return;
    }
    impl_->topDragHintVisible = visible;
    requestRepaint();
}

void GlassNoteWindow::requestRepaint() {
    if (isCreated()) {
        ::InvalidateRect(impl_->hwnd, nullptr, FALSE);
    }
}

void GlassNoteWindow::paintNow() {
    if (isCreated()) {
        ::InvalidateRect(impl_->hwnd, nullptr, FALSE);
        ::UpdateWindow(impl_->hwnd);
    }
}

void GlassNoteWindow::scheduleOneShot(uint32_t delayMs, std::function<void()> callback) {
    if (!isCreated()) {
        return;
    }
    impl_->oneShotCallback = std::move(callback);
    if (::SetTimer(impl_->hwnd, kOneShotTimerId, std::max<UINT>(10u, delayMs), nullptr) != 0) {
        impl_->oneShotActive = true;
    }
}

void GlassNoteWindow::cancelOneShot() noexcept {
    if (impl_ && impl_->oneShotActive && impl_->hwnd != nullptr) {
        ::KillTimer(impl_->hwnd, kOneShotTimerId);
    }
    if (impl_) {
        impl_->oneShotActive = false;
        impl_->oneShotCallback = nullptr;
    }
}

void GlassNoteWindow::startAnimationLoop() {
    if (!isCreated() || impl_->animTimerActive) {
        return;
    }
    impl_->lastAnimTick = std::chrono::steady_clock::now();
    if (::SetTimer(impl_->hwnd, kAnimationTimerId, 16u, nullptr) != 0) {
        impl_->animTimerActive = true;
    }
}

void GlassNoteWindow::stopAnimationLoop() noexcept {
    if (impl_) {
        impl_->stopAnimationTimer();
    }
}

ITextSurface* GlassNoteWindow::textSurface() noexcept {
    return (isCreated() && impl_->config.enableRichEdit) ? &impl_->richEdit : nullptr;
}

domain::RectI GlassNoteWindow::boundsPhysical() const noexcept {
    if (!isCreated()) {
        return {};
    }
    RECT wr{};
    return ::GetWindowRect(impl_->hwnd, &wr)
        ? domain::RectI{wr.left, wr.top, wr.right - wr.left, wr.bottom - wr.top}
        : domain::RectI{};
}

float GlassNoteWindow::dpiScale() const noexcept { return impl_ ? impl_->dpiScale : 1.0f; }
BackdropTier GlassNoteWindow::activeTier() const noexcept {
    return impl_ ? impl_->backdrop.activeTier() : BackdropTier::HighContrastSolid;
}
bool GlassNoteWindow::isUsingHostBackdrop() const noexcept { return impl_ && impl_->backdrop.isUsingHostBackdrop(); }
bool GlassNoteWindow::hasActiveBlurEffect() const noexcept { return impl_ && impl_->backdrop.hasActiveBlurEffect(); }
std::string GlassNoteWindow::backdropDiagnostic() const {
    return impl_ ? impl_->backdrop.backdropDiagnostic() : std::string("uninitialized");
}
double GlassNoteWindow::lastFrameDurationMs() const noexcept { return impl_ ? impl_->lastFrameMs : 0.0; }
uint64_t GlassNoteWindow::renderedFrameCount() const noexcept { return impl_ ? impl_->renderedFrameCount : 0u; }
uint32_t GlassNoteWindow::activeTimerCount() const noexcept {
    return impl_
        ? (impl_->richEdit.activeTimerCount()
            + (impl_->oneShotActive ? 1u : 0u)
            + (impl_->animTimerActive ? 1u : 0u))
        : 0u;
}

} // namespace gn::gfx
