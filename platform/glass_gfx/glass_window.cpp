#include "glass_gfx/glass_window.h"

#include "glass_gfx/d2d_device_hub_internal.h"
#include "glass_gfx/dcomp_backdrop_internal.h"
#include "glass_gfx/rich_edit_host_internal.h"
#include "glass_gfx/windowless_rich_edit_internal.h"
#include "win32/screen_bounds.h"

#include <windows.h>
#include <windowsx.h>

#include <algorithm>
#include <chrono>
#include <utility>

namespace gn::gfx {

namespace {

constexpr wchar_t kGlassWindowClassName[] = L"GlassNoteLiquidGlassWindowV1";
constexpr UINT_PTR kOneShotTimerId = 0x7B01u;

[[nodiscard]] float queryHwndDpiScale(HWND hwnd) noexcept {
    if (hwnd != nullptr) {
        const UINT dpi = ::GetDpiForWindow(hwnd);
        if (dpi >= 48 && dpi <= 960) {
            return platform::ScreenBounds::sanitizeDpiScale(static_cast<float>(dpi) / 96.0f);
        }
    }
    return 1.0f;
}

[[nodiscard]] bool isDeviceLostHr(HRESULT hr) noexcept {
    return hr == D2DERR_RECREATE_TARGET
        || hr == DXGI_ERROR_DEVICE_REMOVED
        || hr == DXGI_ERROR_DEVICE_RESET;
}

[[nodiscard]] bool isRichEditForwardMsg(UINT msg) noexcept {
    return (msg >= WM_KEYFIRST && msg <= WM_KEYLAST)
        || (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST)
        || msg == WM_IME_STARTCOMPOSITION || msg == WM_IME_COMPOSITION
        || msg == WM_IME_ENDCOMPOSITION || msg == WM_IME_CHAR
        || msg == WM_IME_SETCONTEXT || msg == WM_IME_NOTIFY || msg == WM_IME_REQUEST
        || msg == WM_TIMER
        || msg == WM_CUT || msg == WM_COPY || msg == WM_PASTE || msg == WM_UNDO;
}

} // namespace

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

    int32_t widthPx = 0;
    int32_t heightPx = 0;
    float dpiScale = 1.0f;
    bool focused = false;
    bool hovering = false;
    bool trackingMouse = false;
    bool trackingNcMouse = false;
    float cursorDipX = 0.0f;
    float cursorDipY = 0.0f;
    bool firstFramePresented = false;
    bool oneShotActive = false;
    std::function<void()> oneShotCallback;
    double lastFrameMs = 0.0;

    [[nodiscard]] int32_t dipPx(float dip) const noexcept {
        return platform::ScreenBounds::dipToPx(dip, dpiScale);
    }

    void updateRichEditLayout() {
        const float wDip = static_cast<float>(widthPx) / dpiScale;
        const float hDip = static_cast<float>(heightPx) / dpiScale;
        const float pad = config.contentPaddingDip;
        const float top = config.topDragHeightDip + 4.0f;
        richEdit.setLayoutRectDip(
            pad, top, std::max(16.0f, wDip - pad * 2.0f), std::max(16.0f, hDip - top - pad), dpiScale);
    }

    void setFocused(bool nextFocused) {
        if (focused == nextFocused) return;
        focused = nextFocused;
        richEdit.onFocusChanged(focused);
        if (callbacks.onFocusChanged) callbacks.onFocusChanged(focused);
        if (hwnd != nullptr) ::InvalidateRect(hwnd, nullptr, FALSE);
    }

    void onBeforeDeviceReset() noexcept {
        richEdit.invalidateDeviceResources();
        backdrop.shutdown();
    }

    void onAfterDeviceReset() {
        if (hub != nullptr && hub->isInitialized() && hwnd != nullptr && widthPx > 0 && heightPx > 0) {
            std::string err;
            (void)backdrop.initialize(*hub, hwnd, widthPx, heightPx, dpiScale, style, err);
            ::InvalidateRect(hwnd, nullptr, FALSE);
        }
    }

    void renderFrame() {
        if (!hub || !hub->isInitialized() || hwnd == nullptr || widthPx <= 0 || heightPx <= 0) return;
        ID3D11RenderTargetView* rtv = backdrop.backBufferRtv();
        ID2D1DeviceContext* d2d = backdrop.d2dContext();
        if (rtv == nullptr || d2d == nullptr) return;

        const auto t0 = std::chrono::steady_clock::now();
        GlassFrameInput frame{};
        frame.widthPx = widthPx;
        frame.heightPx = heightPx;
        frame.dpiScale = dpiScale;
        frame.cursorHovering = hovering;
        frame.cursorDipX = cursorDipX;
        frame.cursorDipY = cursorDipY;
        frame.focused = focused;
        frame.showTopDragHint = hovering;
        frame.applyOpacityInShader = !backdrop.handlesOpacityInCompositor();
        frame.style = style;
        frame.style.tier = backdrop.activeTier();

        hub->internalImpl()->drawGlassSurface(rtv, frame);
        d2d->BeginDraw();
        richEdit.drawD2D(d2d, style.accent);
        const HRESULT d2dHr = d2d->EndDraw();

        const HRESULT presHr = backdrop.presentAndCommit();
        lastFrameMs = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - t0).count();

        if (isDeviceLostHr(d2dHr) || isDeviceLostHr(presHr)) {
            std::string err;
            (void)hub->handleDeviceLost(err);
            return;
        }
        if (SUCCEEDED(presHr) && !firstFramePresented) {
            firstFramePresented = true;
            if (callbacks.onFirstFramePresented) callbacks.onFirstFramePresented();
        }
    }

    LRESULT hitTest(POINT screenPt) const noexcept {
        RECT wr{};
        if (!::GetWindowRect(hwnd, &wr)) return HTCLIENT;
        const int32_t x = screenPt.x - wr.left;
        const int32_t y = screenPt.y - wr.top;
        const int32_t w = wr.right - wr.left;
        const int32_t h = wr.bottom - wr.top;
        const int32_t border = std::max<int32_t>(4, dipPx(config.resizeBorderDip));
        const int32_t dragH = std::max<int32_t>(18, dipPx(config.topDragHeightDip));

        const bool l = x < border;
        const bool r = x >= w - border;
        const bool t = y < border;
        const bool b = y >= h - border;
        if (t && l) return HTTOPLEFT;
        if (t && r) return HTTOPRIGHT;
        if (b && l) return HTBOTTOMLEFT;
        if (b && r) return HTBOTTOMRIGHT;
        if (l) return HTLEFT;
        if (r) return HTRIGHT;
        if (t) return HTTOP;
        if (b) return HTBOTTOM;
        return (y < dragH) ? HTCAPTION : HTCLIENT;
    }

    void updateHover(int32_t clientX, int32_t clientY, bool isNc) {
        const bool wasHovering = hovering;
        hovering = true;
        cursorDipX = static_cast<float>(clientX) / dpiScale;
        cursorDipY = static_cast<float>(clientY) / dpiScale;
        if (isNc && !trackingNcMouse) {
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE | TME_NONCLIENT, hwnd, 0};
            trackingNcMouse = (::TrackMouseEvent(&tme) != FALSE);
        } else if (!isNc && !trackingMouse) {
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
            trackingMouse = (::TrackMouseEvent(&tme) != FALSE);
        }
        if (!wasHovering && callbacks.onHoverChanged) callbacks.onHoverChanged(true);
        if (!wasHovering || backdrop.activeTier() != BackdropTier::HighContrastSolid) {
            ::InvalidateRect(hwnd, nullptr, FALSE);
        }
    }

    void checkHoverLeave() {
        POINT pt{};
        RECT wr{};
        if (::GetCursorPos(&pt) && ::GetWindowRect(hwnd, &wr)
            && ::PtInRect(&wr, pt) && ::WindowFromPoint(pt) == hwnd) {
            return;
        }
        if (hovering) {
            hovering = false;
            if (callbacks.onHoverChanged) callbacks.onHoverChanged(false);
            ::InvalidateRect(hwnd, nullptr, FALSE);
        }
    }

    void resizeSurfaceAndRepaint(bool refreshStyle) {
        if (widthPx <= 0 || heightPx <= 0) return;
        std::string err;
        const HRESULT resizeHr = backdrop.resize(widthPx, heightPx, dpiScale, style.cornerRadiusDip, err);
        if (isDeviceLostHr(resizeHr) && hub != nullptr) {
            (void)hub->handleDeviceLost(err);
        }
        if (refreshStyle) backdrop.updateStyle(style, dpiScale);
        updateRichEditLayout();
        renderFrame();
    }

    LRESULT handleMessage(UINT msg, WPARAM wparam, LPARAM lparam) {
        switch (msg) {
            case WM_ERASEBKGND: return 1;
            case WM_PAINT: {
                const HWND paintHwnd = hwnd;
                PAINTSTRUCT ps{};
                ::BeginPaint(paintHwnd, &ps);
                renderFrame();
                ::EndPaint(paintHwnd, &ps);
                return 0;
            }
            case WM_NCHITTEST:
                return hitTest({GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)});
            case WM_NCLBUTTONDBLCLK:
                if (wparam == HTCAPTION) {
                    if (callbacks.onTopBarDoubleClicked) callbacks.onTopBarDoubleClicked();
                    return 0; // Never maximize borderless WS_POPUP note
                }
                break;
            case WM_GETMINMAXINFO:
                if (auto* mmi = reinterpret_cast<MINMAXINFO*>(lparam)) {
                    mmi->ptMinTrackSize = {
                        dipPx(static_cast<float>(config.minSizeDip.width)),
                        dipPx(static_cast<float>(config.minSizeDip.height))};
                    mmi->ptMaxTrackSize = {
                        dipPx(static_cast<float>(config.maxSizeDip.width)),
                        dipPx(static_cast<float>(config.maxSizeDip.height))};
                }
                return 0;
            case WM_SIZE: {
                const int32_t nextW = static_cast<int32_t>(LOWORD(lparam));
                const int32_t nextH = static_cast<int32_t>(HIWORD(lparam));
                if (nextW > 0 && nextH > 0) {
                    widthPx = nextW;
                    heightPx = nextH;
                    resizeSurfaceAndRepaint(false);
                }
                return 0;
            }
            case WM_DPICHANGED: {
                dpiScale = platform::ScreenBounds::sanitizeDpiScale(static_cast<float>(HIWORD(wparam)) / 96.0f);
                if (const auto* r = reinterpret_cast<const RECT*>(lparam)) {
                    ::SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                        SWP_NOZORDER | SWP_NOACTIVATE);
                }
                resizeSurfaceAndRepaint(true);
                return 0;
            }
            case WM_EXITSIZEMOVE:
                if (callbacks.onBoundsChanged) {
                    RECT wr{};
                    if (::GetWindowRect(hwnd, &wr)) {
                        callbacks.onBoundsChanged({wr.left, wr.top, wr.right - wr.left, wr.bottom - wr.top}, dpiScale);
                    }
                }
                return 0;
            case WM_ACTIVATE: setFocused(LOWORD(wparam) != WA_INACTIVE); return 0;
            case WM_SETFOCUS: setFocused(true); return 0;
            case WM_KILLFOCUS: setFocused(false); return 0;
            case WM_MOUSEMOVE: {
                updateHover(GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam), false);
                LRESULT r = 0;
                richEdit.handleWindowMessage(msg, wparam, lparam, r);
                return 0;
            }
            case WM_NCMOUSEMOVE: {
                POINT pt{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
                ::ScreenToClient(hwnd, &pt);
                updateHover(pt.x, pt.y, true);
                break;
            }
            case WM_MOUSELEAVE: trackingMouse = false; checkHoverLeave(); return 0;
            case WM_NCMOUSELEAVE: trackingNcMouse = false; checkHoverLeave(); return 0;
            case WM_SETCURSOR:
                if (LOWORD(lparam) == HTCLIENT) {
                    LRESULT richRes = 0;
                    if (richEdit.handleWindowMessage(msg, wparam, lparam, richRes)) return richRes;
                }
                return ::DefWindowProcW(hwnd, msg, wparam, lparam);
            case WM_TIMER:
                if (wparam == kOneShotTimerId) {
                    ::KillTimer(hwnd, kOneShotTimerId);
                    oneShotActive = false;
                    auto cb = std::move(oneShotCallback);
                    oneShotCallback = nullptr;
                    if (cb) cb();
                    return 0;
                }
                break;
            case WM_SETTINGCHANGE:
            case WM_THEMECHANGED:
            case WM_SYSCOLORCHANGE:
                if (callbacks.onSystemPrefsChanged) callbacks.onSystemPrefsChanged();
                return 0;
            case WM_DISPLAYCHANGE:
                if (callbacks.onDisplayChanged) callbacks.onDisplayChanged();
                return 0;
            case WM_QUERYENDSESSION:
                if (callbacks.onSessionEnding) callbacks.onSessionEnding();
                return TRUE;
            case WM_ENDSESSION:
                if (wparam != FALSE) {
                    if (callbacks.onSessionEnding) callbacks.onSessionEnding();
                    if (callbacks.onCloseRequested) callbacks.onCloseRequested();
                }
                return 0;
            case WM_CLOSE: {
                const auto guard = aliveToken;
                const HWND closingHwnd = hwnd;
                if (callbacks.onCloseRequested) callbacks.onCloseRequested();
                if (*guard && hwnd == closingHwnd && ::IsWindow(closingHwnd)) {
                    ::DestroyWindow(closingHwnd);
                }
                return 0;
            }
            case WM_DESTROY:
                if (oneShotActive) {
                    ::KillTimer(hwnd, kOneShotTimerId);
                    oneShotActive = false;
                }
                richEdit.shutdown();
                backdrop.shutdown();
                return 0;
            default:
                break;
        }

        if (isRichEditForwardMsg(msg)) {
            if (msg == WM_LBUTTONDOWN) ::SetFocus(hwnd);
            LRESULT richResult = 0;
            if (richEdit.handleWindowMessage(msg, wparam, lparam, richResult)) return richResult;
        }
        return ::DefWindowProcW(hwnd, msg, wparam, lparam);
    }

    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
        Impl* self = nullptr;
        if (msg == WM_NCCREATE) {
            const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lparam);
            self = static_cast<Impl*>(cs->lpCreateParams);
            ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            if (self != nullptr) {
                self->hwnd = hwnd;
                self->dpiScale = queryHwndDpiScale(hwnd);
            }
        } else {
            self = reinterpret_cast<Impl*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        }

        if (self != nullptr) {
            const LRESULT res = self->handleMessage(msg, wparam, lparam);
            if (msg == WM_NCDESTROY) {
                ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
                self->hwnd = nullptr;
            }
            return res;
        }
        return ::DefWindowProcW(hwnd, msg, wparam, lparam);
    }

    static bool ensureWindowClassRegistered() noexcept {
        static const bool registered = []() noexcept -> bool {
            WNDCLASSEXW wc{};
            wc.cbSize = sizeof(wc);
            wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
            wc.lpfnWndProc = &Impl::wndProc;
            wc.hInstance = ::GetModuleHandleW(nullptr);
            wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
            wc.lpszClassName = kGlassWindowClassName;
            return ::RegisterClassExW(&wc) != 0 || ::GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
        }();
        return registered;
    }
};

GlassNoteWindow::GlassNoteWindow() : impl_(std::make_unique<Impl>()) {}
GlassNoteWindow::~GlassNoteWindow() {
    if (impl_ && impl_->aliveToken) *impl_->aliveToken = false;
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

    if (!impl_->backdrop.initialize(hub, hwnd, impl_->widthPx, impl_->heightPx, impl_->dpiScale, style, error)
        || !impl_->richEdit.initialize(hwnd, error)) {
        destroy();
        return false;
    }

    impl_->deviceLostListenerId = hub.internalImpl()->registerDeviceLostListener(
        [implPtr = impl_.get()]() { implPtr->onBeforeDeviceReset(); },
        [implPtr = impl_.get()]() { implPtr->onAfterDeviceReset(); });

    impl_->richEdit.setTextColor(style.primaryText);
    impl_->updateRichEditLayout();
    impl_->richEdit.setTextChangedCallback([this](std::string_view utf8) {
        if (impl_->callbacks.onTextChanged) impl_->callbacks.onTextChanged(utf8);
    });
    impl_->richEdit.setInvalidateCallback([this]() {
        if (impl_->hwnd != nullptr) ::InvalidateRect(impl_->hwnd, nullptr, FALSE);
    });
    return true;
}

void GlassNoteWindow::destroy() noexcept {
    if (!impl_) return;
    if (impl_->hub != nullptr && impl_->deviceLostListenerId != 0) {
        impl_->hub->internalImpl()->unregisterDeviceLostListener(impl_->deviceLostListenerId);
        impl_->deviceLostListenerId = 0;
    }
    cancelOneShot();
    if (impl_->hwnd != nullptr) {
        ::DestroyWindow(impl_->hwnd);
        impl_->hwnd = nullptr;
    }
    impl_->richEdit.shutdown();
    impl_->backdrop.shutdown();
    impl_->hub = nullptr;
    impl_->focused = false;
    impl_->hovering = false;
}

bool GlassNoteWindow::isCreated() const noexcept { return impl_ && impl_->hwnd != nullptr; }

void GlassNoteWindow::show(bool activate) {
    if (!isCreated()) return;
    ::ShowWindow(impl_->hwnd, activate ? SW_SHOW : SW_SHOWNOACTIVATE);
    ::UpdateWindow(impl_->hwnd);
    if (activate) ::SetFocus(impl_->hwnd);
}

void GlassNoteWindow::hide() {
    if (isCreated()) ::ShowWindow(impl_->hwnd, SW_HIDE);
}

void GlassNoteWindow::setStyle(const GlassSurfaceStyle& style) {
    if (!isCreated()) return;
    impl_->style = style;
    impl_->backdrop.updateStyle(style, impl_->dpiScale);
    impl_->richEdit.setTextColor(style.primaryText);
    requestRepaint();
}

void GlassNoteWindow::setOpacity(float opacity) {
    if (!isCreated()) return;
    impl_->style.surfaceOpacity = std::clamp(
        opacity, domain::limits::kMinOpacity, domain::limits::kMaxOpacity);
    impl_->backdrop.setOpacity(impl_->style.surfaceOpacity);
    if (!impl_->backdrop.handlesOpacityInCompositor()) requestRepaint();
}

void GlassNoteWindow::setAlwaysOnTop(bool alwaysOnTop) {
    if (!isCreated()) return;
    impl_->config.alwaysOnTop = alwaysOnTop;
    ::SetWindowPos(impl_->hwnd, alwaysOnTop ? HWND_TOPMOST : HWND_NOTOPMOST,
        0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

void GlassNoteWindow::setBoundsPhysical(domain::RectI physBounds) {
    if (!isCreated()) return;
    const int32_t minW = impl_->dipPx(static_cast<float>(impl_->config.minSizeDip.width));
    const int32_t minH = impl_->dipPx(static_cast<float>(impl_->config.minSizeDip.height));
    ::SetWindowPos(impl_->hwnd, nullptr, physBounds.x, physBounds.y,
        std::max<int32_t>(minW, physBounds.width), std::max<int32_t>(minH, physBounds.height),
        SWP_NOZORDER | SWP_NOACTIVATE);
}

void GlassNoteWindow::requestRepaint() {
    if (isCreated()) ::InvalidateRect(impl_->hwnd, nullptr, FALSE);
}

void GlassNoteWindow::scheduleOneShot(uint32_t delayMs, std::function<void()> callback) {
    if (!isCreated()) return;
    impl_->oneShotCallback = std::move(callback);
    if (::SetTimer(impl_->hwnd, kOneShotTimerId, std::max<UINT>(10u, delayMs), nullptr) != 0) {
        impl_->oneShotActive = true;
    }
}

void GlassNoteWindow::cancelOneShot() noexcept {
    if (impl_ && impl_->oneShotActive && impl_->hwnd != nullptr) ::KillTimer(impl_->hwnd, kOneShotTimerId);
    if (impl_) {
        impl_->oneShotActive = false;
        impl_->oneShotCallback = nullptr;
    }
}

ITextSurface* GlassNoteWindow::textSurface() noexcept { return isCreated() ? &impl_->richEdit : nullptr; }

domain::RectI GlassNoteWindow::boundsPhysical() const noexcept {
    if (!isCreated()) return {};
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
double GlassNoteWindow::lastFrameDurationMs() const noexcept { return impl_ ? impl_->lastFrameMs : 0.0; }
uint32_t GlassNoteWindow::activeTimerCount() const noexcept {
    return impl_ ? (impl_->richEdit.activeTimerCount() + (impl_->oneShotActive ? 1u : 0u)) : 0u;
}

} // namespace gn::gfx
