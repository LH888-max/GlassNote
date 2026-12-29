#include "glass_gfx/windowless_rich_edit_internal.h"

#include "glass_gfx/rich_edit_host_internal.h"

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <utility>

namespace gn::gfx {

namespace {

[[nodiscard]] detail::LineEndingStyle detectLineEndingStyle(std::string_view utf8) noexcept {
    bool sawLf = false;
    for (size_t i = 0; i < utf8.size(); ++i) {
        if (utf8[i] == '\n') {
            if (i > 0 && utf8[i - 1u] == '\r') {
                return detail::LineEndingStyle::CrLf;
            }
            sawLf = true;
        }
    }
    return sawLf ? detail::LineEndingStyle::Lf : detail::LineEndingStyle::CrLf;
}

} // namespace

struct WindowlessRichEdit::Impl {
    std::unique_ptr<platform::win32::ScopedOleInit> oleInit;
    detail::RichEditTextHost host;

    // Cached D2D caret brush (avoids per-frame COM allocation).
    ID2D1DeviceContext* cachedBrushCtx = nullptr;
    RgbaF cachedBrushColor{-1.0f, -1.0f, -1.0f, -1.0f};
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> cachedCaretBrush;
};

WindowlessRichEdit::WindowlessRichEdit() : impl_(std::make_unique<Impl>()) {}
WindowlessRichEdit::~WindowlessRichEdit() { shutdown(); }

bool WindowlessRichEdit::initialize(HWND hostHwnd, std::string& error) {
    shutdown();
    // Ensure OLE STA is initialized for MSFTEDIT clipboard & TSF IME (nested OleInitialize is refcounted).
    impl_->oleInit = std::make_unique<platform::win32::ScopedOleInit>();

    const auto& exp = detail::getMsftEditExports();
    if (!exp.loaded) {
        error = "Failed to load Msftedit.dll or resolve CreateTextServices/IID_ITextServices2";
        shutdown();
        return false;
    }

    auto& h = impl_->host;
    h.hostHwnd = hostHwnd;
    HRESULT hr = exp.createTextServices(nullptr, &h, h.textServicesUnknown.GetAddressOf());
    if (FAILED(hr) || !h.textServicesUnknown) {
        error = "CreateTextServices failed";
        shutdown();
        return false;
    }

    hr = h.textServicesUnknown->QueryInterface(
        *exp.iidTextServices2, reinterpret_cast<void**>(h.textServices.GetAddressOf()));
    if (FAILED(hr) || !h.textServices) {
        error = "QueryInterface(IID_ITextServices2) failed";
        shutdown();
        return false;
    }

    LRESULT unused = 0;
    h.textServices->TxSendMessage(EM_SETEVENTMASK, 0, ENM_CHANGE, &unused);
    h.textServices->TxSendMessage(EM_SETEDITSTYLE, SES_USECTF, SES_USECTF, &unused);
    h.textServices->TxSendMessage(EM_SETTEXTMODE, TM_PLAINTEXT | TM_MULTILEVELUNDO, 0, &unused);
    h.textServices->TxSendMessage(EM_SETUNDOLIMIT, 100, 0, &unused);

    h.textServices->OnTxInPlaceActivate(&h.clientRectPx);
    h.initialized = true;
    return true;
}

void WindowlessRichEdit::shutdown() noexcept {
    if (!impl_) {
        return;
    }
    invalidateDeviceResources();
    auto& h = impl_->host;
    h.onTextChanged = nullptr;
    h.onInvalidate = nullptr;
    h.killAllTimers();
    h.caretCreated = false;
    h.caretShown = false;
    h.caretBlinkOn = false;
    if (h.textServices) {
        h.textServices->OnTxInPlaceDeactivate();
    }
    h.textServices.Reset();
    if (h.textServicesUnknown) {
        const auto& exp = detail::getMsftEditExports();
        if (exp.shutdownTextServices != nullptr) {
            // ShutdownTextServices consumes and releases the IUnknown from CreateTextServices.
            exp.shutdownTextServices(h.textServicesUnknown.Detach());
        } else {
            h.textServicesUnknown.Reset();
        }
    }
    h.initialized = false;
    h.focused = false;
    h.imeComposing = false;
    h.hostHwnd = nullptr;
    impl_->oleInit.reset();
}

void WindowlessRichEdit::invalidateDeviceResources() noexcept {
    if (impl_) {
        impl_->cachedCaretBrush.Reset();
        impl_->cachedBrushCtx = nullptr;
        impl_->cachedBrushColor = {-1.0f, -1.0f, -1.0f, -1.0f};
    }
}

bool WindowlessRichEdit::isInitialized() const noexcept {
    return impl_ && impl_->host.initialized;
}

void WindowlessRichEdit::setTextUtf8(std::string_view utf8) {
    if (!isInitialized()) {
        return;
    }
    auto& h = impl_->host;
    h.lineEndingStyle = detectLineEndingStyle(utf8);
    const std::wstring wide = detail::utf8ToWide(utf8);
    h.suppressChangeNotify = true;
    SETTEXTEX st{};
    st.flags = ST_DEFAULT | ST_NEWCHARS;
    st.codepage = 1200;
    LRESULT unused = 0;
    h.textServices->TxSendMessage(
        EM_SETTEXTEX, reinterpret_cast<WPARAM>(&st), reinterpret_cast<LPARAM>(wide.c_str()), &unused);
    h.suppressChangeNotify = false;
    h.triggerInvalidate();
}

std::string WindowlessRichEdit::getTextUtf8() const {
    return isInitialized() ? impl_->host.readCurrentTextUtf8() : std::string{};
}

void WindowlessRichEdit::setFont(const domain::FontSpec& font) {
    if (!impl_) {
        return;
    }
    auto& h = impl_->host;
    domain::FontSpec clean = font;
    domain::sanitize(clean);

    const std::wstring face = detail::utf8ToWide(clean.family);
    const LONG nextHeight = static_cast<LONG>(std::lround(clean.sizePt * 20.0f));
    if (h.charFormat.yHeight == nextHeight && std::wcscmp(h.charFormat.szFaceName, face.c_str()) == 0) {
        return;
    }

    h.charFormat.cbSize = sizeof(h.charFormat);
    h.charFormat.dwMask = CFM_FACE | CFM_SIZE | CFM_COLOR | CFM_WEIGHT | CFM_CHARSET;
    h.charFormat.yHeight = nextHeight;
    h.charFormat.wWeight = FW_NORMAL;
    ::wcsncpy_s(h.charFormat.szFaceName, LF_FACESIZE, face.c_str(), _TRUNCATE);

    if (isInitialized()) {
        h.textServices->OnTxPropertyBitsChange(TXTBIT_CHARFORMATCHANGE, TXTBIT_CHARFORMATCHANGE);
        LRESULT unused = 0;
        h.textServices->TxSendMessage(
            EM_SETCHARFORMAT, SCF_ALL, reinterpret_cast<LPARAM>(&h.charFormat), &unused);
        h.triggerInvalidate();
    }
}

void WindowlessRichEdit::setTextColor(RgbaF color) {
    if (!impl_) {
        return;
    }
    auto& h = impl_->host;
    const COLORREF nextRef = detail::rgbaToColorRef(color);
    if (nextRef == h.textColorRef) {
        return;
    }
    h.textColorRef = nextRef;
    h.charFormat.cbSize = sizeof(h.charFormat);
    h.charFormat.dwMask |= CFM_COLOR;
    h.charFormat.dwEffects &= ~CFE_AUTOCOLOR;
    h.charFormat.crTextColor = h.textColorRef;
    if (isInitialized()) {
        h.textServices->OnTxPropertyBitsChange(TXTBIT_CHARFORMATCHANGE, TXTBIT_CHARFORMATCHANGE);
        LRESULT unused = 0;
        h.textServices->TxSendMessage(
            EM_SETCHARFORMAT, SCF_ALL, reinterpret_cast<LPARAM>(&h.charFormat), &unused);
        h.triggerInvalidate();
    }
}

void WindowlessRichEdit::setLayoutRectDip(
    float xDip, float yDip, float widthDip, float heightDip, float dpiScale) {
    if (!impl_) {
        return;
    }
    auto& h = impl_->host;
    const float safeDpi = std::clamp(dpiScale, 0.5f, 5.0f);
    h.dpiScale = safeDpi;
    h.clientRectPx.left = static_cast<LONG>(std::lround(xDip * safeDpi));
    h.clientRectPx.top = static_cast<LONG>(std::lround(yDip * safeDpi));
    h.clientRectPx.right = static_cast<LONG>(std::lround((xDip + std::max(1.0f, widthDip)) * safeDpi));
    h.clientRectPx.bottom = static_cast<LONG>(std::lround((yDip + std::max(1.0f, heightDip)) * safeDpi));

    if (isInitialized()) {
        h.textServices->OnTxPropertyBitsChange(
            TXTBIT_CLIENTRECTCHANGE | TXTBIT_EXTENTCHANGE,
            TXTBIT_CLIENTRECTCHANGE | TXTBIT_EXTENTCHANGE);
    }
}

void WindowlessRichEdit::undo() {
    if (isInitialized()) {
        LRESULT unused = 0;
        impl_->host.textServices->TxSendMessage(EM_UNDO, 0, 0, &unused);
    }
}

void WindowlessRichEdit::redo() {
    if (isInitialized()) {
        LRESULT unused = 0;
        impl_->host.textServices->TxSendMessage(EM_REDO, 0, 0, &unused);
    }
}

bool WindowlessRichEdit::canUndo() const {
    if (!isInitialized()) {
        return false;
    }
    LRESULT res = 0;
    impl_->host.textServices->TxSendMessage(EM_CANUNDO, 0, 0, &res);
    return res != 0;
}

bool WindowlessRichEdit::canRedo() const {
    if (!isInitialized()) {
        return false;
    }
    LRESULT res = 0;
    impl_->host.textServices->TxSendMessage(EM_CANREDO, 0, 0, &res);
    return res != 0;
}

void WindowlessRichEdit::cut() {
    if (isInitialized()) {
        LRESULT unused = 0;
        impl_->host.textServices->TxSendMessage(WM_CUT, 0, 0, &unused);
    }
}

void WindowlessRichEdit::copy() {
    if (isInitialized()) {
        LRESULT unused = 0;
        impl_->host.textServices->TxSendMessage(WM_COPY, 0, 0, &unused);
    }
}

void WindowlessRichEdit::paste() {
    if (isInitialized()) {
        LRESULT unused = 0;
        impl_->host.textServices->TxSendMessage(WM_PASTE, 0, 0, &unused);
    }
}

void WindowlessRichEdit::selectAll() {
    if (isInitialized()) {
        LRESULT unused = 0;
        impl_->host.textServices->TxSendMessage(EM_SETSEL, 0, -1, &unused);
    }
}

bool WindowlessRichEdit::isImeComposing() const noexcept {
    return impl_ && impl_->host.imeComposing;
}

void WindowlessRichEdit::setTextChangedCallback(std::function<void(std::string_view utf8)> callback) {
    if (impl_) {
        impl_->host.onTextChanged = std::move(callback);
    }
}

void WindowlessRichEdit::setInvalidateCallback(std::function<void()> callback) {
    if (impl_) {
        impl_->host.onInvalidate = std::move(callback);
    }
}

bool WindowlessRichEdit::handleWindowMessage(
    UINT msg, WPARAM wparam, LPARAM lparam, LRESULT& outResult) {
    if (!isInitialized()) {
        return false;
    }
    auto& h = impl_->host;
    if (msg == WM_TIMER && wparam == detail::kCaretBlinkTimerId) {
        if (h.focused && h.caretShown) {
            h.caretBlinkOn = !h.caretBlinkOn;
            h.triggerInvalidate();
        }
        outResult = 0;
        return true;
    }
    if (msg == WM_IME_STARTCOMPOSITION) {
        h.imeComposing = true;
        h.updateImeCompositionWindow();
    } else if (msg == WM_IME_ENDCOMPOSITION) {
        h.imeComposing = false;
    }

    const HRESULT hr = h.textServices->TxSendMessage(msg, wparam, lparam, &outResult);
    return hr == S_OK;
}

void WindowlessRichEdit::onFocusChanged(bool focused) {
    if (!isInitialized()) {
        return;
    }
    auto& h = impl_->host;
    if (h.focused == focused) {
        return;
    }
    h.focused = focused;
    LRESULT unused = 0;
    if (focused) {
        h.textServices->TxSendMessage(WM_SETFOCUS, 0, 0, &unused);
    } else {
        h.imeComposing = false;
        h.textServices->TxSendMessage(WM_KILLFOCUS, 0, 0, &unused);
        h.killAllTimers();
        h.caretShown = false;
    }
    h.triggerInvalidate();
}

bool WindowlessRichEdit::drawD2D(ID2D1DeviceContext* d2dContext, RgbaF caretAccentColor) {
    if (!isInitialized() || d2dContext == nullptr) {
        return false;
    }
    auto& h = impl_->host;

    D2D1_MATRIX_3X2_F prevTransform{};
    d2dContext->GetTransform(&prevTransform);
    FLOAT prevDpiX = 96.0f;
    FLOAT prevDpiY = 96.0f;
    d2dContext->GetDpi(&prevDpiX, &prevDpiY);

    d2dContext->SetDpi(96.0f, 96.0f);
    d2dContext->SetTransform(D2D1::Matrix3x2F::Identity());

    const RECTL bounds{
        h.clientRectPx.left,
        h.clientRectPx.top,
        h.clientRectPx.right,
        h.clientRectPx.bottom,
    };
    RECT update = h.clientRectPx;

    const D2D1_RECT_F clipRect = D2D1::RectF(
        static_cast<float>(bounds.left),
        static_cast<float>(bounds.top),
        static_cast<float>(bounds.right),
        static_cast<float>(bounds.bottom));
    d2dContext->PushAxisAlignedClip(clipRect, D2D1_ANTIALIAS_MODE_ALIASED);

    const HRESULT hr = h.textServices->TxDrawD2D(d2dContext, &bounds, &update, TXTVIEW_ACTIVE);

    if (h.focused && h.caretShown && h.caretBlinkOn) {
        const bool colorChanged = std::fabs(impl_->cachedBrushColor.r - caretAccentColor.r) > 1e-3f
            || std::fabs(impl_->cachedBrushColor.g - caretAccentColor.g) > 1e-3f
            || std::fabs(impl_->cachedBrushColor.b - caretAccentColor.b) > 1e-3f;
        if (!impl_->cachedCaretBrush || impl_->cachedBrushCtx != d2dContext || colorChanged) {
            impl_->cachedCaretBrush.Reset();
            if (SUCCEEDED(d2dContext->CreateSolidColorBrush(
                    D2D1::ColorF(caretAccentColor.r, caretAccentColor.g, caretAccentColor.b, 0.92f),
                    impl_->cachedCaretBrush.GetAddressOf()))) {
                impl_->cachedBrushCtx = d2dContext;
                impl_->cachedBrushColor = caretAccentColor;
            }
        }
        if (impl_->cachedCaretBrush) {
            const float caretW = std::max(1.5f, 1.5f * h.dpiScale);
            const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(
                D2D1::RectF(
                    static_cast<float>(h.caretX),
                    static_cast<float>(h.caretY),
                    static_cast<float>(h.caretX) + caretW,
                    static_cast<float>(h.caretY + h.caretHeight)),
                caretW * 0.5f,
                caretW * 0.5f);
            d2dContext->FillRoundedRectangle(rr, impl_->cachedCaretBrush.Get());
        }
    }

    d2dContext->PopAxisAlignedClip();
    d2dContext->SetDpi(prevDpiX, prevDpiY);
    d2dContext->SetTransform(prevTransform);
    return SUCCEEDED(hr);
}

uint32_t WindowlessRichEdit::activeTimerCount() const noexcept {
    if (!impl_) {
        return 0;
    }
    const auto& h = impl_->host;
    return static_cast<uint32_t>(h.activeTimers.size()) + (h.caretTimerActive ? 1u : 0u);
}

} // namespace gn::gfx
