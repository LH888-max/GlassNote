#include "glass_gfx/glass_window_internal.h"

#include "glass_gfx/rich_edit_host_internal.h"
#include "win32/screen_bounds.h"

#include <imm.h>
#include <windowsx.h>

#include <algorithm>

namespace gn::gfx {

namespace {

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

LRESULT GlassNoteWindow::Impl::hitTest(POINT screenPt) const noexcept {
    RECT wr{};
    if (!::GetWindowRect(hwnd, &wr)) {
        return HTCLIENT;
    }
    const int32_t x = screenPt.x - wr.left;
    const int32_t y = screenPt.y - wr.top;
    const int32_t w = wr.right - wr.left;
    const int32_t h = wr.bottom - wr.top;

    if (resizeEnabled) {
        const int32_t border = std::max<int32_t>(4, dipPx(config.resizeBorderDip));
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
    }

    const float dipX = static_cast<float>(x) / dpiScale;
    const float dipY = static_cast<float>(y) / dpiScale;
    if (callbacks.onHitTestInteractive && callbacks.onHitTestInteractive(dipX, dipY)) {
        return HTCLIENT;
    }

    if (dragEnabled) {
        const int32_t dragH = std::max<int32_t>(18, dipPx(config.topDragHeightDip));
        if (y < dragH) {
            return HTCAPTION;
        }
    }
    return HTCLIENT;
}

void GlassNoteWindow::Impl::updateHover(int32_t clientX, int32_t clientY, bool isNc) {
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
    if (!wasHovering && callbacks.onHoverChanged) {
        callbacks.onHoverChanged(true);
    }
    if (!wasHovering || backdrop.activeTier() != BackdropTier::HighContrastSolid) {
        ::InvalidateRect(hwnd, nullptr, FALSE);
    }
}

void GlassNoteWindow::Impl::checkHoverLeave() {
    if (pointerCapturedByChrome) {
        return;
    }
    POINT pt{};
    RECT wr{};
    if (::GetCursorPos(&pt) && ::GetWindowRect(hwnd, &wr)
        && ::PtInRect(&wr, pt) && ::WindowFromPoint(pt) == hwnd) {
        return;
    }
    if (hovering) {
        hovering = false;
        if (callbacks.onHoverChanged) {
            callbacks.onHoverChanged(false);
        }
        ::InvalidateRect(hwnd, nullptr, FALSE);
    }
}

void GlassNoteWindow::Impl::resizeSurfaceAndRepaint(bool refreshStyle) {
    if (widthPx <= 0 || heightPx <= 0) {
        return;
    }
    std::string err;
    const HRESULT resizeHr = backdrop.resize(widthPx, heightPx, dpiScale, style.cornerRadiusDip, err);
    if (isDeviceLostHr(resizeHr) && hub != nullptr) {
        (void)hub->handleDeviceLost(err);
    }
    if (refreshStyle) {
        backdrop.updateStyle(style, dpiScale);
    }
    updateRichEditLayout();
    if (callbacks.onViewportChanged) {
        callbacks.onViewportChanged(widthPx, heightPx, dpiScale);
    }
    renderFrame();
}

LRESULT GlassNoteWindow::Impl::handleMessage(UINT msg, WPARAM wparam, LPARAM lparam) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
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
                if (callbacks.onTopBarDoubleClicked) {
                    callbacks.onTopBarDoubleClicked();
                }
                return 0;
            }
            break;
        case WM_GETMINMAXINFO:
            if (auto* mmi = reinterpret_cast<MINMAXINFO*>(lparam)) {
                mmi->ptMinTrackSize = {
                    std::max<int32_t>(1, dipPx(static_cast<float>(config.minSizeDip.width))),
                    std::max<int32_t>(1, dipPx(static_cast<float>(config.minSizeDip.height)))};
                mmi->ptMaxTrackSize = {
                    std::max<int32_t>(1, dipPx(static_cast<float>(config.maxSizeDip.width))),
                    std::max<int32_t>(1, dipPx(static_cast<float>(config.maxSizeDip.height)))};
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
                ::SetWindowPos(
                    hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                    SWP_NOZORDER | SWP_NOACTIVATE);
            }
            resizeSurfaceAndRepaint(true);
            return 0;
        }
        case WM_ENTERSIZEMOVE: {
            RECT wr{};
            if (::GetWindowRect(hwnd, &wr)) {
                sizeMoveStartBounds = {wr.left, wr.top, wr.right - wr.left, wr.bottom - wr.top};
            }
            return 0;
        }
        case WM_EXITSIZEMOVE: {
            RECT wr{};
            if (::GetWindowRect(hwnd, &wr)) {
                const domain::RectI nowBounds{wr.left, wr.top, wr.right - wr.left, wr.bottom - wr.top};
                const bool sizeUnchanged = (nowBounds.width == sizeMoveStartBounds.width
                    && nowBounds.height == sizeMoveStartBounds.height);
                if (callbacks.onBoundsChanged) {
                    callbacks.onBoundsChanged(nowBounds, dpiScale);
                }
                if (sizeUnchanged && callbacks.onDragMoveEnded) {
                    callbacks.onDragMoveEnded(nowBounds, dpiScale);
                }
            }
            return 0;
        }
        case WM_ACTIVATE: {
            const bool active = LOWORD(wparam) != WA_INACTIVE;
            setFocused(active);
            if (active && ::GetFocus() != hwnd) {
                ::SetFocus(hwnd);
            }
            return 0;
        }
        case WM_SETFOCUS:
            setFocused(true);
            return 0;
        case WM_KILLFOCUS:
            setFocused(false);
            return 0;
        case WM_MOUSEMOVE: {
            updateHover(GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam), false);
            if (callbacks.onPointerMove && callbacks.onPointerMove(cursorDipX, cursorDipY)) {
                if (editorVisible) {
                    LRESULT unused = 0;
                    richEdit.handleWindowMessage(WM_MOUSELEAVE, 0, 0, unused);
                }
                return 0;
            }
            if (editorVisible && !pointerCapturedByChrome) {
                LRESULT r = 0;
                richEdit.handleWindowMessage(msg, wparam, lparam, r);
            }
            return 0;
        }
        case WM_NCMOUSEMOVE: {
            POINT pt{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
            ::ScreenToClient(hwnd, &pt);
            updateHover(pt.x, pt.y, true);
            if (callbacks.onPointerMove) {
                (void)callbacks.onPointerMove(cursorDipX, cursorDipY);
            }
            break;
        }
        case WM_LBUTTONDOWN: {
            const auto guard = aliveToken;
            const float dipX = static_cast<float>(GET_X_LPARAM(lparam)) / dpiScale;
            const float dipY = static_cast<float>(GET_Y_LPARAM(lparam)) / dpiScale;
            if (::GetFocus() != hwnd) {
                ::SetFocus(hwnd);
            }
            if (callbacks.onPointerDown && callbacks.onPointerDown(dipX, dipY)) {
                if (*guard && hwnd != nullptr && ::IsWindowVisible(hwnd) && ::GetActiveWindow() == hwnd) {
                    pointerCapturedByChrome = true;
                    ::SetCapture(hwnd);
                }
                return 0;
            }
            break;
        }
        case WM_LBUTTONUP: {
            const auto guard = aliveToken;
            const float dipX = static_cast<float>(GET_X_LPARAM(lparam)) / dpiScale;
            const float dipY = static_cast<float>(GET_Y_LPARAM(lparam)) / dpiScale;
            if (pointerCapturedByChrome) {
                pointerCapturedByChrome = false;
                if (::GetCapture() == hwnd) {
                    ::ReleaseCapture();
                }
                if (auto cb = callbacks.onPointerUp) {
                    (void)cb(dipX, dipY);
                }
                if (*guard && hwnd != nullptr) {
                    checkHoverLeave();
                }
                return 0;
            }
            if (auto cb = callbacks.onPointerUp) {
                if (cb(dipX, dipY)) {
                    return 0;
                }
            }
            break;
        }
        case WM_CAPTURECHANGED: {
            const auto guard = aliveToken;
            if (pointerCapturedByChrome) {
                pointerCapturedByChrome = false;
                if (auto cb = callbacks.onPointerCancel) {
                    cb();
                }
                if (*guard && hwnd != nullptr) {
                    checkHoverLeave();
                }
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            trackingMouse = false;
            if (editorVisible) {
                LRESULT unused = 0;
                richEdit.handleWindowMessage(WM_MOUSELEAVE, 0, 0, unused);
            }
            checkHoverLeave();
            return 0;
        case WM_NCMOUSELEAVE:
            trackingNcMouse = false;
            checkHoverLeave();
            return 0;
        case WM_MOUSEWHEEL: {
            POINT pt{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
            ::ScreenToClient(hwnd, &pt);
            const float dipX = static_cast<float>(pt.x) / dpiScale;
            const float dipY = static_cast<float>(pt.y) / dpiScale;
            const float steps = static_cast<float>(GET_WHEEL_DELTA_WPARAM(wparam))
                / static_cast<float>(WHEEL_DELTA);
            if (callbacks.onMouseWheel && callbacks.onMouseWheel(steps, dipX, dipY)) {
                return 0;
            }
            break;
        }
        case WM_RBUTTONUP: {
            const float dipX = static_cast<float>(GET_X_LPARAM(lparam)) / dpiScale;
            const float dipY = static_cast<float>(GET_Y_LPARAM(lparam)) / dpiScale;
            if (callbacks.onContextMenuRequested && callbacks.onContextMenuRequested(dipX, dipY)) {
                return 0;
            }
            break;
        }
        case WM_SYSKEYDOWN:
        case WM_KEYDOWN: {
            const bool ctrl = (::GetKeyState(VK_CONTROL) & 0x8000) != 0;
            const bool shift = (::GetKeyState(VK_SHIFT) & 0x8000) != 0;
            const bool alt = (::GetKeyState(VK_MENU) & 0x8000) != 0;
            if (msg == WM_SYSKEYDOWN && alt && wparam == VK_F4) {
                break; // Preserve standard Alt+F4 window close.
            }
            if (!editorVisible && ctrl && !shift && !alt && wparam == 'V' && callbacks.onTextInput) {
                if (::OpenClipboard(hwnd)) {
                    if (HANDLE hData = ::GetClipboardData(CF_UNICODETEXT)) {
                        if (const auto* wText = static_cast<const wchar_t*>(::GlobalLock(hData))) {
                            const size_t cappedLen = ::wcsnlen(wText, 4096u);
                            const std::string utf8 = detail::wideToUtf8(std::wstring_view(wText, cappedLen));
                            ::GlobalUnlock(hData);
                            ::CloseClipboard();
                            if (!utf8.empty() && callbacks.onTextInput(utf8)) {
                                return 0;
                            }
                        } else {
                            ::CloseClipboard();
                        }
                    } else {
                        ::CloseClipboard();
                    }
                }
            }
            if (callbacks.onKeyDown && callbacks.onKeyDown(static_cast<uint32_t>(wparam), ctrl, shift, alt)) {
                return 0;
            }
            break;
        }
        case WM_IME_STARTCOMPOSITION: {
            if (!editorVisible && callbacks.onTextInput) {
                if (HIMC himc = ::ImmGetContext(hwnd)) {
                    COMPOSITIONFORM cf{};
                    cf.dwStyle = CFS_POINT;
                    cf.ptCurrentPos = {dipPx(24.0f), dipPx(62.0f)};
                    ::ImmSetCompositionWindow(himc, &cf);
                    ::ImmReleaseContext(hwnd, himc);
                }
            }
            break;
        }
        case WM_IME_COMPOSITION: {
            if (!editorVisible && callbacks.onTextInput && (lparam & GCS_RESULTSTR) != 0) {
                if (HIMC himc = ::ImmGetContext(hwnd)) {
                    const LONG bytes = ::ImmGetCompositionStringW(himc, GCS_RESULTSTR, nullptr, 0);
                    if (bytes > 0) {
                        std::wstring buf(static_cast<size_t>(bytes) / sizeof(wchar_t), L'\0');
                        if (::ImmGetCompositionStringW(himc, GCS_RESULTSTR, buf.data(), static_cast<DWORD>(bytes)) > 0) {
                            const std::string utf8 = detail::wideToUtf8(buf);
                            ::ImmReleaseContext(hwnd, himc);
                            if (!utf8.empty() && callbacks.onTextInput(utf8)) {
                                return 0;
                            }
                        } else {
                            ::ImmReleaseContext(hwnd, himc);
                        }
                    } else {
                        ::ImmReleaseContext(hwnd, himc);
                    }
                }
            }
            break;
        }
        case WM_CHAR: {
            if (!editorVisible && callbacks.onChar) {
                const uint16_t ch = static_cast<uint16_t>(wparam);
                if (ch >= 0xD800u && ch <= 0xDBFFu) {
                    pendingHighSurrogate = ch;
                    return 0;
                }
                uint32_t cp = ch;
                if (ch >= 0xDC00u && ch <= 0xDFFFu) {
                    if (pendingHighSurrogate != 0) {
                        cp = 0x10000u
                            + ((static_cast<uint32_t>(pendingHighSurrogate - 0xD800u) << 10)
                                | static_cast<uint32_t>(ch - 0xDC00u));
                        pendingHighSurrogate = 0;
                    } else {
                        return 0;
                    }
                } else {
                    pendingHighSurrogate = 0;
                }
                if (cp >= 0x20u && callbacks.onChar(cp)) {
                    return 0;
                }
                return 0;
            }
            break;
        }
        case WM_SETCURSOR:
            if (LOWORD(lparam) == HTCLIENT) {
                const bool overInteractive = callbacks.onHitTestInteractive
                    && callbacks.onHitTestInteractive(cursorDipX, cursorDipY);
                if (overInteractive) {
                    ::SetCursor(::LoadCursorW(nullptr, IDC_HAND));
                    return TRUE;
                }
                if (!editorVisible) {
                    ::SetCursor(::LoadCursorW(nullptr, IDC_ARROW));
                    return TRUE;
                }
                LRESULT richRes = 0;
                if (richEdit.handleWindowMessage(msg, wparam, lparam, richRes)) {
                    return richRes;
                }
            }
            return ::DefWindowProcW(hwnd, msg, wparam, lparam);
        case WM_TIMER:
            if (wparam == kOneShotTimerId) {
                const auto guard = aliveToken;
                ::KillTimer(hwnd, kOneShotTimerId);
                oneShotActive = false;
                auto cb = std::move(oneShotCallback);
                oneShotCallback = nullptr;
                if (cb) {
                    cb();
                }
                return 0;
            }
            if (wparam == kAnimationTimerId) {
                const auto guard = aliveToken;
                const auto now = std::chrono::steady_clock::now();
                const float dtSec = std::clamp(
                    std::chrono::duration<float>(now - lastAnimTick).count(), 0.001f, 0.05f);
                lastAnimTick = now;
                const bool keepGoing = callbacks.onAnimationTick && callbacks.onAnimationTick(dtSec);
                if (*guard && !keepGoing) {
                    stopAnimationTimer();
                }
                return 0;
            }
            break;
        case WM_SETTINGCHANGE:
        case WM_THEMECHANGED:
        case WM_SYSCOLORCHANGE:
            if (callbacks.onSystemPrefsChanged) {
                callbacks.onSystemPrefsChanged();
            }
            return 0;
        case WM_DISPLAYCHANGE:
            if (callbacks.onDisplayChanged) {
                callbacks.onDisplayChanged();
            }
            return 0;
        case WM_QUERYENDSESSION:
            if (callbacks.onSessionEnding) {
                callbacks.onSessionEnding();
            }
            return TRUE;
        case WM_ENDSESSION:
            if (wparam != FALSE) {
                if (callbacks.onSessionEnding) {
                    callbacks.onSessionEnding();
                }
                if (callbacks.onCloseRequested) {
                    callbacks.onCloseRequested();
                }
            }
            return 0;
        case WM_CLOSE: {
            const auto guard = aliveToken;
            const HWND closingHwnd = hwnd;
            if (callbacks.onCloseRequested) {
                callbacks.onCloseRequested();
            }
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
            stopAnimationTimer();
            overlayRenderer.resetDeviceResources();
            richEdit.shutdown();
            backdrop.shutdown();
            return 0;
        default:
            break;
    }

    if (editorVisible && config.enableRichEdit && isRichEditForwardMsg(msg)) {
        LRESULT richResult = 0;
        if (richEdit.handleWindowMessage(msg, wparam, lparam, richResult)) {
            return richResult;
        }
    }
    return ::DefWindowProcW(hwnd, msg, wparam, lparam);
}

LRESULT CALLBACK GlassNoteWindow::Impl::wndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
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

bool GlassNoteWindow::Impl::ensureWindowClassRegistered() noexcept {
    static const bool registered = []() noexcept -> bool {
        HINSTANCE hInst = ::GetModuleHandleW(nullptr);
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
        wc.lpfnWndProc = &Impl::wndProc;
        wc.hInstance = hInst;
        wc.hIcon = static_cast<HICON>(::LoadImageW(
            hInst, MAKEINTRESOURCEW(101), IMAGE_ICON,
            ::GetSystemMetrics(SM_CXICON), ::GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR));
        wc.hIconSm = static_cast<HICON>(::LoadImageW(
            hInst, MAKEINTRESOURCEW(101), IMAGE_ICON,
            ::GetSystemMetrics(SM_CXSMICON), ::GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
        wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kGlassWindowClassName;
        return ::RegisterClassExW(&wc) != 0 || ::GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
    }();
    return registered;
}

} // namespace gn::gfx
