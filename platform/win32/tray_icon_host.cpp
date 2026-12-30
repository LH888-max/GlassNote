#include "win32/tray_icon_host.h"

#include "win32/win_handle.h"

#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace gn::platform {

namespace {

inline constexpr wchar_t kTrayHostClassName[] = L"GlassNoteTrayHostWindowV1";
inline constexpr UINT kTrayCallbackMsg = WM_APP + 0x41u;
inline constexpr UINT kTrayIconUid = 0x474Eu;

[[nodiscard]] std::wstring utf8ToWide(std::string_view utf8) {
    if (utf8.empty()) return {};
    const int needed = ::MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring wide(static_cast<size_t>(needed), L'\0');
    ::MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), wide.data(), needed);
    return wide;
}

// Synthesizes a crisp 32x32 ARGB Liquid Glass rounded-square tray icon (0 external .ico files).
[[nodiscard]] win32::UniqueHicon createGlassTrayIcon() noexcept {
    constexpr int kSize = 32;
    BITMAPV5HEADER bi{};
    bi.bV5Size = sizeof(bi);
    bi.bV5Width = kSize;
    bi.bV5Height = -kSize; // top-down
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00FF0000u;
    bi.bV5GreenMask = 0x0000FF00u;
    bi.bV5BlueMask = 0x000000FFu;
    bi.bV5AlphaMask = 0xFF000000u;

    void* bits = nullptr;
    HDC screenDc = ::GetDC(nullptr);
    HBITMAP colorBmpRaw = ::CreateDIBSection(
        screenDc, reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS, &bits, nullptr, 0);
    ::ReleaseDC(nullptr, screenDc);
    win32::UniqueGdiObj colorBmp(colorBmpRaw);
    if (!colorBmp || bits == nullptr) {
        return {};
    }

    auto* px = static_cast<uint32_t*>(bits);
    const float half = (static_cast<float>(kSize) - 1.0f) * 0.5f;
    const float boxHalf = 12.2f;
    const float radius = 6.2f;

    for (int y = 0; y < kSize; ++y) {
        for (int x = 0; x < kSize; ++x) {
            const float dx = std::fabs(static_cast<float>(x) - half) - (boxHalf - radius);
            const float dy = std::fabs(static_cast<float>(y) - half) - (boxHalf - radius);
            const float outD = std::hypot(std::max(dx, 0.0f), std::max(dy, 0.0f));
            const float inD = std::min(std::max(dx, dy), 0.0f);
            const float sdf = outD + inD - radius;

            const float cov = std::clamp(0.5f - sdf, 0.0f, 1.0f);
            if (cov <= 0.001f) {
                px[y * kSize + x] = 0u;
                continue;
            }

            const float u = static_cast<float>(x) / static_cast<float>(kSize - 1);
            const float v = static_cast<float>(y) / static_cast<float>(kSize - 1);

            // Soft Liquid Glass frost-blue gradient with top-left Fresnel specular rim.
            float r = 0.72f + (1.0f - v) * 0.20f;
            float g = 0.86f + (1.0f - v) * 0.11f;
            float b = 0.99f;
            float a = 0.94f * cov;

            const float borderMask = std::clamp(1.0f - std::fabs(sdf + 0.75f) * 0.85f, 0.0f, 1.0f);
            const float spec = std::clamp(1.15f - (u + v) * 0.7f, 0.0f, 1.0f) * borderMask;
            r = std::clamp(r + spec * 0.28f, 0.0f, 1.0f);
            g = std::clamp(g + spec * 0.22f, 0.0f, 1.0f);
            b = std::clamp(b + spec * 0.10f, 0.0f, 1.0f);

            // Subtle inner note lines for immediate legibility at 16px tray scale.
            const bool line1 = (y >= 11 && y <= 12 && x >= 9 && x <= 22);
            const bool line2 = (y >= 16 && y <= 17 && x >= 9 && x <= 22);
            const bool line3 = (y >= 21 && y <= 22 && x >= 9 && x <= 18);
            if (line1 || line2 || line3) {
                r *= 0.26f;
                g *= 0.34f;
                b *= 0.50f;
            }

            const auto aa = static_cast<uint32_t>(std::lround(a * 255.0f));
            const auto rr = static_cast<uint32_t>(std::lround(r * a * 255.0f));
            const auto gg = static_cast<uint32_t>(std::lround(g * a * 255.0f));
            const auto bb = static_cast<uint32_t>(std::lround(b * a * 255.0f));
            px[y * kSize + x] = (aa << 24) | (rr << 16) | (gg << 8) | bb;
        }
    }

    const uint8_t maskBits[kSize * 4]{};
    win32::UniqueGdiObj maskBmp(::CreateBitmap(kSize, kSize, 1, 1, maskBits));
    if (!maskBmp) {
        return {};
    }

    ICONINFO ii{};
    ii.fIcon = TRUE;
    ii.hbmMask = static_cast<HBITMAP>(maskBmp.get());
    ii.hbmColor = static_cast<HBITMAP>(colorBmp.get());
    return win32::UniqueHicon(::CreateIconIndirect(&ii));
}

} // namespace

struct TrayIconHost::Impl {
    win32::UniqueHwnd hwnd;
    win32::UniqueHicon icon;
    std::shared_ptr<bool> aliveToken = std::make_shared<bool>(true);
    TrayIconCallbacks callbacks{};
    std::wstring tooltipW = L"GlassNote";
    UINT taskbarCreatedMsg = 0;
    bool notifyAdded = false;
    bool suppressNextLeftUp = false;

    static bool ensureClassRegistered() noexcept {
        static const bool ok = []() noexcept -> bool {
            WNDCLASSEXW wc{};
            wc.cbSize = sizeof(wc);
            wc.lpfnWndProc = &Impl::wndProc;
            wc.hInstance = ::GetModuleHandleW(nullptr);
            wc.lpszClassName = kTrayHostClassName;
            return ::RegisterClassExW(&wc) != 0 || ::GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
        }();
        return ok;
    }

    [[nodiscard]] NOTIFYICONDATAW makeNotifyData() const noexcept {
        NOTIFYICONDATAW nid{};
        nid.cbSize = sizeof(nid);
        nid.hWnd = hwnd.get();
        nid.uID = kTrayIconUid;
        nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
        nid.uCallbackMessage = kTrayCallbackMsg;
        nid.hIcon = icon.get();
        const size_t copyLen = std::min<size_t>(tooltipW.size(), std::size(nid.szTip) - 1u);
        if (copyLen > 0) {
            std::wmemcpy(nid.szTip, tooltipW.data(), copyLen);
        }
        nid.szTip[copyLen] = L'\0';
        return nid;
    }

    bool registerTrayIcon() noexcept {
        if (!hwnd || !icon) {
            return false;
        }
        NOTIFYICONDATAW nid = makeNotifyData();
        notifyAdded = (::Shell_NotifyIconW(NIM_ADD, &nid) != FALSE);
        return notifyAdded;
    }

    void removeTrayIcon() noexcept {
        if (notifyAdded && hwnd) {
            NOTIFYICONDATAW nid{};
            nid.cbSize = sizeof(nid);
            nid.hWnd = hwnd.get();
            nid.uID = kTrayIconUid;
            (void)::Shell_NotifyIconW(NIM_DELETE, &nid);
        }
        notifyAdded = false;
    }

    LRESULT handleMessage(UINT msg, WPARAM wparam, LPARAM lparam) {
        if (taskbarCreatedMsg != 0 && msg == taskbarCreatedMsg) {
            (void)registerTrayIcon();
            return 0;
        }
        switch (msg) {
            case kTrayCallbackMsg: {
                const auto guard = aliveToken;
                const UINT ev = static_cast<UINT>(LOWORD(lparam));
                if (ev == WM_LBUTTONDBLCLK) {
                    suppressNextLeftUp = true;
                    if (auto cb = callbacks.onDoubleClick) {
                        cb();
                    }
                } else if (ev == WM_LBUTTONUP) {
                    if (suppressNextLeftUp) {
                        suppressNextLeftUp = false;
                    } else if (auto cb = callbacks.onLeftClick) {
                        cb();
                    }
                } else if (ev == WM_RBUTTONUP || ev == WM_CONTEXTMENU) {
                    POINT pt{};
                    ::GetCursorPos(&pt);
                    if (auto cb = callbacks.onRightClick) {
                        cb({pt.x, pt.y});
                    }
                }
                return *guard ? 0 : 0;
            }
            case WM_QUERYENDSESSION: {
                const auto guard = aliveToken;
                if (auto cb = callbacks.onSessionEnding) {
                    cb();
                }
                return *guard ? TRUE : TRUE;
            }
            case WM_ENDSESSION: {
                const auto guard = aliveToken;
                if (wparam != FALSE) {
                    if (auto cb = callbacks.onSessionEnding) {
                        cb();
                    }
                    if (*guard) {
                        if (auto cb = callbacks.onSessionEnded) {
                            cb();
                        }
                    }
                }
                return 0;
            }
            case WM_SETTINGCHANGE:
            case WM_THEMECHANGED:
            case WM_SYSCOLORCHANGE: {
                const auto guard = aliveToken;
                if (auto cb = callbacks.onSystemPrefsChanged) {
                    cb();
                }
                return *guard ? 0 : 0;
            }
            case WM_DISPLAYCHANGE: {
                const auto guard = aliveToken;
                if (auto cb = callbacks.onDisplayChanged) {
                    cb();
                }
                return *guard ? 0 : 0;
            }
            case WM_CLOSE: {
                // Graceful shutdown from installer/uninstaller or external WM_CLOSE: flush notes and exit cleanly.
                const auto guard = aliveToken;
                if (auto cb = callbacks.onSessionEnding) {
                    cb();
                }
                if (*guard) {
                    if (auto cb = callbacks.onSessionEnded) {
                        cb();
                    }
                }
                return 0;
            }
            case WM_DESTROY:
                removeTrayIcon();
                return 0;
            default:
                break;
        }
        return ::DefWindowProcW(hwnd.get(), msg, wparam, lparam);
    }

    static LRESULT CALLBACK wndProc(HWND h, UINT msg, WPARAM wparam, LPARAM lparam) {
        Impl* self = nullptr;
        if (msg == WM_NCCREATE) {
            const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lparam);
            self = static_cast<Impl*>(cs->lpCreateParams);
            ::SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            if (self != nullptr) {
                self->hwnd.reset(h);
            }
        } else {
            self = reinterpret_cast<Impl*>(::GetWindowLongPtrW(h, GWLP_USERDATA));
        }
        if (self != nullptr) {
            const LRESULT r = self->handleMessage(msg, wparam, lparam);
            if (msg == WM_NCDESTROY) {
                ::SetWindowLongPtrW(h, GWLP_USERDATA, 0);
                (void)self->hwnd.release();
            }
            return r;
        }
        return ::DefWindowProcW(h, msg, wparam, lparam);
    }
};

TrayIconHost::TrayIconHost() : impl_(std::make_unique<Impl>()) {}

TrayIconHost::~TrayIconHost() {
    destroy();
}

bool TrayIconHost::create(
    std::string_view tooltipUtf8,
    TrayIconCallbacks callbacks,
    std::string& error) {
    error.clear();
    destroy();
    impl_->aliveToken = std::make_shared<bool>(true);
    impl_->callbacks = std::move(callbacks);
    impl_->tooltipW = tooltipUtf8.empty() ? L"GlassNote" : utf8ToWide(tooltipUtf8);
    impl_->taskbarCreatedMsg = ::RegisterWindowMessageW(L"TaskbarCreated");

    if (!Impl::ensureClassRegistered()) {
        error = "RegisterClassExW failed for TrayIconHost";
        return false;
    }

    HINSTANCE hInst = ::GetModuleHandleW(nullptr);
    HICON embedded = static_cast<HICON>(::LoadImageW(
        hInst, MAKEINTRESOURCEW(101), IMAGE_ICON,
        ::GetSystemMetrics(SM_CXSMICON), ::GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
    impl_->icon = embedded != nullptr ? win32::UniqueHicon(embedded) : createGlassTrayIcon();
    if (!impl_->icon) {
        error = "Failed to load or synthesize Liquid Glass tray icon";
        return false;
    }

    // Top-level hidden tool window (0x0) so it receives TaskbarCreated and WM_QUERYENDSESSION.
    HWND raw = ::CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        kTrayHostClassName,
        L"GlassNoteTrayHost",
        WS_POPUP,
        0, 0, 0, 0,
        nullptr,
        nullptr,
        ::GetModuleHandleW(nullptr),
        impl_.get());
    if (raw == nullptr) {
        error = "CreateWindowExW failed for TrayIconHost";
        impl_->icon.reset();
        return false;
    }
    if (impl_->hwnd.get() != raw) {
        impl_->hwnd.reset(raw);
    }

    if (!impl_->registerTrayIcon()) {
        error = "Shell_NotifyIconW(NIM_ADD) failed";
        destroy();
        return false;
    }
    return true;
}

void TrayIconHost::destroy() noexcept {
    if (!impl_) {
        return;
    }
    if (impl_->aliveToken) {
        *impl_->aliveToken = false;
    }
    impl_->removeTrayIcon();
    impl_->hwnd.reset();
    impl_->icon.reset();
    impl_->callbacks = {};
}

bool TrayIconHost::isCreated() const noexcept {
    return impl_ && impl_->notifyAdded && static_cast<bool>(impl_->hwnd);
}

void TrayIconHost::setTooltip(std::string_view tooltipUtf8) {
    if (!impl_) return;
    impl_->tooltipW = tooltipUtf8.empty() ? L"GlassNote" : utf8ToWide(tooltipUtf8);
    if (impl_->notifyAdded && impl_->hwnd) {
        NOTIFYICONDATAW nid = impl_->makeNotifyData();
        nid.uFlags = NIF_TIP;
        (void)::Shell_NotifyIconW(NIM_MODIFY, &nid);
    }
}

} // namespace gn::platform
