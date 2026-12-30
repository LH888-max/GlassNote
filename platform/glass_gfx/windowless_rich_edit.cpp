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

    // Cached D2D brushes (avoid per-frame COM allocation).
    ID2D1DeviceContext* cachedBrushCtx = nullptr;
    RgbaF cachedBrushColor{-1.0f, -1.0f, -1.0f, -1.0f};
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> cachedCaretBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> cachedScrollBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> cachedCheckBrush;
    Microsoft::WRL::ComPtr<ID2D1StrokeStyle> checkStrokeStyle;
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
    h.dcDpi = detail::queryHostDcDpi(hostHwnd);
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
    h.textServices->TxSendMessage(EM_SETTEXTMODE, TM_RICHTEXT | TM_MULTILEVELUNDO, 0, &unused);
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
        impl_->cachedScrollBrush.Reset();
        impl_->cachedCheckBrush.Reset();
        impl_->checkStrokeStyle.Reset();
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
    impl_->host.lineEndingStyle = detectLineEndingStyle(utf8);
    impl_->host.loadMarkdownUtf8(utf8);
}

std::string WindowlessRichEdit::getTextUtf8() const {
    return isInitialized() ? impl_->host.serializeMarkdownUtf8() : std::string{};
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
        CHARFORMAT2W cf{};
        cf.cbSize = sizeof(cf);
        cf.dwMask = CFM_FACE | CFM_SIZE | CFM_WEIGHT | CFM_CHARSET;
        cf.yHeight = h.charFormat.yHeight;
        cf.wWeight = h.charFormat.wWeight;
        cf.bCharSet = h.charFormat.bCharSet;
        ::wcsncpy_s(cf.szFaceName, LF_FACESIZE, h.charFormat.szFaceName, _TRUNCATE);
        LRESULT unused = 0;
        h.textServices->TxSendMessage(
            EM_SETCHARFORMAT, SCF_ALL, reinterpret_cast<LPARAM>(&cf), &unused);
        h.checklistGeometryDirty = true;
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
        h.refreshChecklistColors();
        h.triggerInvalidate();
    }
}

void WindowlessRichEdit::setMutedTextColor(RgbaF color) {
    if (!impl_) {
        return;
    }
    auto& h = impl_->host;
    const COLORREF nextRef = detail::rgbaToColorRef(color);
    if (nextRef == h.mutedTextColorRef) {
        return;
    }
    h.mutedTextColorRef = nextRef;
    if (isInitialized()) {
        h.refreshChecklistColors();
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
    h.dcDpi = detail::queryHostDcDpi(h.hostHwnd);
    h.clientRectPx.left = static_cast<LONG>(std::lround(xDip * safeDpi));
    h.clientRectPx.top = static_cast<LONG>(std::lround(yDip * safeDpi));
    h.clientRectPx.right = static_cast<LONG>(std::lround((xDip + std::max(1.0f, widthDip)) * safeDpi));
    h.clientRectPx.bottom = static_cast<LONG>(std::lround((yDip + std::max(1.0f, heightDip)) * safeDpi));

    if (isInitialized()) {
        // Keep font metrics matched to the window's per-monitor DPI even when monitor DPI != system DC DPI.
        const WPARAM zoomNum = static_cast<WPARAM>(std::max<long>(48, std::lround(96.0f * safeDpi)));
        const LPARAM zoomDen = static_cast<LPARAM>(std::max<long>(48, std::lround(h.dcDpi)));
        LRESULT unused = 0;
        h.textServices->TxSendMessage(EM_SETZOOM, zoomNum, zoomDen, &unused);
        h.textServices->OnTxPropertyBitsChange(
            TXTBIT_CLIENTRECTCHANGE | TXTBIT_EXTENTCHANGE,
            TXTBIT_CLIENTRECTCHANGE | TXTBIT_EXTENTCHANGE);
        h.checklistGeometryDirty = true;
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
        impl_->host.pastePlainTextOnly();
    }
}

void WindowlessRichEdit::selectAll() {
    if (isInitialized()) {
        LRESULT unused = 0;
        impl_->host.textServices->TxSendMessage(EM_SETSEL, 0, -1, &unused);
    }
}

void WindowlessRichEdit::toggleChecklistOnSelection() {
    if (isInitialized()) {
        impl_->host.toggleChecklistOnSelection();
    }
}

void WindowlessRichEdit::toggleMonospaceOnSelection() {
    if (isInitialized()) {
        impl_->host.toggleMonospaceOnSelection();
    }
}

bool WindowlessRichEdit::isSelectionInChecklist() const {
    return isInitialized() && impl_->host.isSelectionInChecklist();
}

bool WindowlessRichEdit::isSelectionInMonospace() const {
    return isInitialized() && impl_->host.isSelectionInMonospace();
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

    if (msg == WM_PASTE) {
        h.pastePlainTextOnly();
        outResult = 0;
        return true;
    }
    if (msg == WM_KEYDOWN && wparam == 'V'
        && (::GetKeyState(VK_CONTROL) & 0x8000) != 0
        && (::GetKeyState(VK_MENU) & 0x8000) == 0) {
        h.pastePlainTextOnly();
        outResult = 0;
        return true;
    }
    if (msg == WM_MOUSELEAVE) {
        h.clearChecklistHover();
        return false;
    }
    if (h.handleChecklistMouseMessage(msg, wparam, lparam, outResult)) {
        return true;
    }
    if (h.handleChecklistKeyBefore(msg, wparam, lparam, outResult)) {
        return true;
    }

    const HRESULT hr = h.textServices->TxSendMessage(msg, wparam, lparam, &outResult);
    h.handleChecklistKeyAfter(msg, wparam, lparam);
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

bool WindowlessRichEdit::drawD2D(
    ID2D1DeviceContext* d2dContext, RgbaF caretAccentColor, bool emphasizeScrollbar) {
    if (!isInitialized() || d2dContext == nullptr) {
        return false;
    }
    auto& h = impl_->host;

    D2D1_MATRIX_3X2_F prevTransform{};
    d2dContext->GetTransform(&prevTransform);
    FLOAT prevDpiX = 96.0f;
    FLOAT prevDpiY = 96.0f;
    d2dContext->GetDpi(&prevDpiX, &prevDpiY);

    // MSFTEDIT's TxDrawD2D scales lprcBounds by (dcDpi / 96); matching d2dContext DPI to dcDpi
    // aligns glyphs, wrapping width, hit-testing, and caret 1:1 across mixed-DPI monitors.
    const float renderDpi = std::clamp(h.dcDpi, 48.0f, 480.0f);
    const float pxToRenderDip = 96.0f / renderDpi;
    d2dContext->SetDpi(renderDpi, renderDpi);
    d2dContext->SetTransform(D2D1::Matrix3x2F::Identity());

    const RECTL bounds{
        h.clientRectPx.left,
        h.clientRectPx.top,
        h.clientRectPx.right,
        h.clientRectPx.bottom,
    };
    RECT update = h.clientRectPx;

    const D2D1_RECT_F clipRect = D2D1::RectF(
        static_cast<float>(bounds.left) * pxToRenderDip,
        static_cast<float>(bounds.top) * pxToRenderDip,
        static_cast<float>(bounds.right) * pxToRenderDip,
        static_cast<float>(bounds.bottom) * pxToRenderDip);
    d2dContext->PushAxisAlignedClip(clipRect, D2D1_ANTIALIAS_MODE_ALIASED);

    if (impl_->cachedBrushCtx != d2dContext) {
        impl_->cachedCaretBrush.Reset();
        impl_->cachedScrollBrush.Reset();
        impl_->cachedCheckBrush.Reset();
        impl_->checkStrokeStyle.Reset();
        impl_->cachedBrushCtx = d2dContext;
        impl_->cachedBrushColor = {-1.0f, -1.0f, -1.0f, -1.0f};
    }

    const HRESULT hr = h.textServices->TxDrawD2D(d2dContext, &bounds, &update, TXTVIEW_ACTIVE);
    h.drawChecklistBoxesD2D(
        d2dContext, caretAccentColor, pxToRenderDip,
        impl_->cachedCheckBrush, impl_->checkStrokeStyle);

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
            const float caretX = static_cast<float>(h.caretX) * pxToRenderDip;
            const float caretY = static_cast<float>(h.caretY) * pxToRenderDip;
            const float caretH = static_cast<float>(h.caretHeight) * pxToRenderDip;
            const float caretW = std::max(1.5f, 1.5f * h.dpiScale) * pxToRenderDip;
            const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(
                D2D1::RectF(caretX, caretY, caretX + caretW, caretY + caretH),
                caretW * 0.5f,
                caretW * 0.5f);
            d2dContext->FillRoundedRectangle(rr, impl_->cachedCaretBrush.Get());
        }
    }

    d2dContext->PopAxisAlignedClip();

    // Sleek auto-hiding Liquid Glass vertical scrollbar + top-scroll cue when content overflows.
    LONG sMin = 0, sMax = 0, sPos = 0, sPage = 0;
    BOOL sEnabled = FALSE;
    if (SUCCEEDED(h.textServices->TxGetVScroll(&sMin, &sMax, &sPos, &sPage, &sEnabled))) {
        h.vScrollMin = sMin;
        h.vScrollMax = sMax;
        h.vScrollPos = sPos;
        h.vScrollPage = sPage;
        h.vScrollVisible = (sEnabled != FALSE);
        const LONG totalSpan = sMax - sMin;
        if (sEnabled && totalSpan > sPage && sPage > 0 && (emphasizeScrollbar || sPos > sMin)) {
            const float trackTop = static_cast<float>(bounds.top) * pxToRenderDip + 2.0f * h.dpiScale * pxToRenderDip;
            const float trackBottom = static_cast<float>(bounds.bottom) * pxToRenderDip - 2.0f * h.dpiScale * pxToRenderDip;
            const float trackH = std::max(12.0f, trackBottom - trackTop);
            const float thumbFrac = std::clamp(
                static_cast<float>(sPage) / static_cast<float>(totalSpan), 0.14f, 1.0f);
            const float thumbH = std::max(18.0f * h.dpiScale * pxToRenderDip, trackH * thumbFrac);
            const float scrollMaxPos = static_cast<float>(std::max<LONG>(1, totalSpan - sPage));
            const float posFrac = std::clamp(static_cast<float>(sPos - sMin) / scrollMaxPos, 0.0f, 1.0f);
            const float thumbY = trackTop + (trackH - thumbH) * posFrac;
            const float thumbW = (emphasizeScrollbar ? 4.0f : 2.5f) * h.dpiScale * pxToRenderDip;
            const float thumbRight = static_cast<float>(bounds.right) * pxToRenderDip + 6.0f * h.dpiScale * pxToRenderDip;
            const float scrollAlpha = emphasizeScrollbar ? 0.36f : (sPos > sMin ? 0.22f : 0.12f);

            const float textLum = 0.299f * static_cast<float>(GetRValue(h.textColorRef)) / 255.0f
                + 0.587f * static_cast<float>(GetGValue(h.textColorRef)) / 255.0f
                + 0.114f * static_cast<float>(GetBValue(h.textColorRef)) / 255.0f;
            const float ink = textLum > 0.5f ? 1.0f : 0.08f;
            if (!impl_->cachedScrollBrush || impl_->cachedBrushCtx != d2dContext) {
                impl_->cachedScrollBrush.Reset();
                (void)d2dContext->CreateSolidColorBrush(
                    D2D1::ColorF(ink, ink, ink, scrollAlpha), impl_->cachedScrollBrush.GetAddressOf());
            }
            if (impl_->cachedScrollBrush) {
                impl_->cachedScrollBrush->SetColor(D2D1::ColorF(ink, ink, ink, scrollAlpha));
                const D2D1_ROUNDED_RECT thumbRr = D2D1::RoundedRect(
                    D2D1::RectF(thumbRight - thumbW, thumbY, thumbRight, thumbY + thumbH),
                    thumbW * 0.5f,
                    thumbW * 0.5f);
                d2dContext->FillRoundedRectangle(thumbRr, impl_->cachedScrollBrush.Get());
                if (sPos > sMin) {
                    impl_->cachedScrollBrush->SetColor(D2D1::ColorF(
                        caretAccentColor.r, caretAccentColor.g, caretAccentColor.b, 0.30f));
                    const float lineY = static_cast<float>(bounds.top) * pxToRenderDip;
                    d2dContext->FillRectangle(
                        D2D1::RectF(
                            static_cast<float>(bounds.left) * pxToRenderDip,
                            lineY,
                            static_cast<float>(bounds.right) * pxToRenderDip,
                            lineY + 1.5f * h.dpiScale * pxToRenderDip),
                        impl_->cachedScrollBrush.Get());
                }
            }
        }
    }

    d2dContext->SetDpi(prevDpiX, prevDpiY);
    d2dContext->SetTransform(prevTransform);
    return SUCCEEDED(hr);
}

bool WindowlessRichEdit::hasVerticalOverflow() const noexcept {
    if (!isInitialized()) {
        return false;
    }
    LONG sMin = 0, sMax = 0, sPos = 0, sPage = 0;
    BOOL sEnabled = FALSE;
    if (SUCCEEDED(impl_->host.textServices->TxGetVScroll(&sMin, &sMax, &sPos, &sPage, &sEnabled))) {
        return sEnabled && sPage > 0 && (sMax - sMin) > sPage;
    }
    return false;
}

int32_t WindowlessRichEdit::verticalScrollPos() const noexcept {
    if (!isInitialized()) {
        return 0;
    }
    LONG sMin = 0, sMax = 0, sPos = 0, sPage = 0;
    BOOL sEnabled = FALSE;
    if (SUCCEEDED(impl_->host.textServices->TxGetVScroll(&sMin, &sMax, &sPos, &sPage, &sEnabled))) {
        return static_cast<int32_t>(sPos);
    }
    return 0;
}

size_t WindowlessRichEdit::checklistHitCount() const noexcept {
    return impl_ ? impl_->host.checklistHits.size() : 0u;
}

bool WindowlessRichEdit::checklistHitCenterPx(size_t index, int32_t& outX, int32_t& outY) const noexcept {
    if (!impl_ || index >= impl_->host.checklistHits.size()) {
        return false;
    }
    const auto& hit = impl_->host.checklistHits[index];
    outX = static_cast<int32_t>(std::lround(hit.centerXPx));
    outY = static_cast<int32_t>(std::lround(hit.centerYPx));
    return true;
}

uint32_t WindowlessRichEdit::activeTimerCount() const noexcept {
    if (!impl_) {
        return 0;
    }
    const auto& h = impl_->host;
    return static_cast<uint32_t>(h.activeTimers.size()) + (h.caretTimerActive ? 1u : 0u);
}

} // namespace gn::gfx
