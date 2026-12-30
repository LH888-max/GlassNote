#include "glass_gfx/rich_edit_host_internal.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace gn::gfx::detail {

namespace {

[[nodiscard]] LONG pxToHimetricAtDpi(int32_t px, float dpi) noexcept {
    const double safeDpi = static_cast<double>(std::clamp(dpi, 48.0f, 480.0f));
    return static_cast<LONG>(std::llround((static_cast<double>(px) * 2540.0) / safeDpi));
}

[[nodiscard]] std::string convertCrLfToLf(std::string_view input) {
    std::string out;
    out.reserve(input.size());
    for (size_t i = 0; i < input.size(); ++i) {
        if (input[i] == '\r' && (i + 1u) < input.size() && input[i + 1u] == '\n') {
            continue;
        }
        out.push_back(input[i]);
    }
    return out;
}

} // namespace

const MsftEditExports& getMsftEditExports() {
    static const MsftEditExports exports = []() {
        MsftEditExports e{};
        HMODULE mod = ::LoadLibraryW(L"Msftedit.dll");
        if (mod == nullptr) {
            return e;
        }
        // Pin Msftedit.dll for process lifetime to avoid TSF/Loader Lock crash on atexit unload.
        HMODULE pinned = nullptr;
        ::GetModuleHandleExW(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
            reinterpret_cast<LPCWSTR>(mod),
            &pinned);
        e.module = mod;
        e.createTextServices = reinterpret_cast<PCreateTextServices>(
            ::GetProcAddress(mod, "CreateTextServices"));
        e.shutdownTextServices = reinterpret_cast<PShutdownTextServices>(
            ::GetProcAddress(mod, "ShutdownTextServices"));
        e.iidTextServices = reinterpret_cast<const IID*>(
            ::GetProcAddress(mod, "IID_ITextServices"));
        e.iidTextServices2 = reinterpret_cast<const IID*>(
            ::GetProcAddress(mod, "IID_ITextServices2"));
        e.iidTextHost = reinterpret_cast<const IID*>(
            ::GetProcAddress(mod, "IID_ITextHost"));
        e.iidTextHost2 = reinterpret_cast<const IID*>(
            ::GetProcAddress(mod, "IID_ITextHost2"));
        e.loaded = (e.createTextServices != nullptr && e.iidTextServices2 != nullptr);
        return e;
    }();
    return exports;
}

std::wstring utf8ToWide(std::string_view utf8) {
    if (utf8.empty()) {
        return {};
    }
    const int needed = ::MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) {
        return {};
    }
    std::wstring out(static_cast<size_t>(needed), L'\0');
    ::MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), needed);
    return out;
}

std::string wideToUtf8(std::wstring_view wide) {
    if (wide.empty()) {
        return {};
    }
    const int needed = ::WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) {
        return {};
    }
    std::string out(static_cast<size_t>(needed), '\0');
    ::WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), needed, nullptr, nullptr);
    return out;
}

COLORREF rgbaToColorRef(RgbaF c) noexcept {
    const auto ch = [](float v) -> BYTE {
        return static_cast<BYTE>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f));
    };
    return RGB(ch(c.r), ch(c.g), ch(c.b));
}

float queryHostDcDpi(HWND hostHwnd) noexcept {
    HDC hdc = ::GetDC(hostHwnd);
    int logPixels = 96;
    if (hdc != nullptr) {
        logPixels = ::GetDeviceCaps(hdc, LOGPIXELSX);
        ::ReleaseDC(hostHwnd, hdc);
    }
    if (logPixels < 48 || logPixels > 480) {
        return 96.0f;
    }
    return static_cast<float>(logPixels);
}

RichEditTextHost::RichEditTextHost() {
    charFormat.cbSize = sizeof(charFormat);
    charFormat.dwMask = CFM_FACE | CFM_SIZE | CFM_COLOR | CFM_WEIGHT | CFM_CHARSET;
    charFormat.yHeight = static_cast<LONG>(domain::limits::kDefaultFontSizePt * 20.0f);
    charFormat.crTextColor = textColorRef;
    charFormat.wWeight = FW_NORMAL;
    charFormat.bCharSet = DEFAULT_CHARSET;
    ::wcsncpy_s(charFormat.szFaceName, LF_FACESIZE, L"Segoe UI Variable Text", _TRUNCATE);

    paraFormat.cbSize = sizeof(paraFormat);
    paraFormat.dwMask = PFM_ALIGNMENT | PFM_LINESPACING;
    paraFormat.wAlignment = PFA_LEFT;
    paraFormat.bLineSpacingRule = 5;
    paraFormat.dyLineSpacing = 22;
}

void RichEditTextHost::triggerInvalidate() const {
    if (onInvalidate) {
        onInvalidate();
    }
}

void RichEditTextHost::killAllTimers() noexcept {
    if (hostHwnd != nullptr) {
        for (UINT id : activeTimers) {
            ::KillTimer(hostHwnd, id);
        }
        if (caretTimerActive) {
            ::KillTimer(hostHwnd, kCaretBlinkTimerId);
        }
    }
    caretTimerActive = false;
    activeTimers.clear();
}

void RichEditTextHost::updateImeCompositionWindow() noexcept {
    if (hostHwnd == nullptr || !caretCreated) {
        return;
    }
    HIMC himc = ::ImmGetContext(hostHwnd);
    if (himc == nullptr) {
        return;
    }
    COMPOSITIONFORM cf{};
    cf.dwStyle = CFS_POINT;
    cf.ptCurrentPos.x = caretX;
    cf.ptCurrentPos.y = caretY;
    ::ImmSetCompositionWindow(himc, &cf);

    CANDIDATEFORM cand{};
    cand.dwIndex = 0;
    cand.dwStyle = CFS_EXCLUDE;
    cand.ptCurrentPos.x = caretX;
    cand.ptCurrentPos.y = caretY;
    cand.rcArea = {caretX, caretY, caretX + 2, caretY + caretHeight};
    ::ImmSetCandidateWindow(himc, &cand);
    ::ImmReleaseContext(hostHwnd, himc);
}

std::string RichEditTextHost::readCurrentTextUtf8() const {
    if (!textServices) {
        return {};
    }
    GETTEXTLENGTHEX lenEx{};
    lenEx.flags = GTL_USECRLF | GTL_NUMCHARS;
    lenEx.codepage = 1200;
    LRESULT charCount = 0;
    if (FAILED(textServices->TxSendMessage(
            EM_GETTEXTLENGTHEX, reinterpret_cast<WPARAM>(&lenEx), 0, &charCount))
        || charCount <= 0) {
        return {};
    }

    std::wstring buf(static_cast<size_t>(charCount) + 2u, L'\0');
    GETTEXTEX getEx{};
    getEx.cb = static_cast<DWORD>(buf.size() * sizeof(wchar_t));
    getEx.flags = GT_USECRLF;
    getEx.codepage = 1200;
    LRESULT copied = 0;
    if (FAILED(textServices->TxSendMessage(
            EM_GETTEXTEX,
            reinterpret_cast<WPARAM>(&getEx),
            reinterpret_cast<LPARAM>(buf.data()),
            &copied))
        || copied <= 0) {
        return {};
    }
    buf.resize(static_cast<size_t>(copied));
    std::string utf8 = wideToUtf8(buf);
    if (lineEndingStyle == LineEndingStyle::Lf) {
        return convertCrLfToLf(utf8);
    }
    return utf8;
}

HRESULT STDMETHODCALLTYPE RichEditTextHost::QueryInterface(REFIID riid, void** ppv) {
    if (ppv == nullptr) {
        return E_POINTER;
    }
    *ppv = nullptr;
    const auto& exp = getMsftEditExports();
    if (IsEqualIID(riid, IID_IUnknown)
        || (exp.iidTextHost != nullptr && IsEqualIID(riid, *exp.iidTextHost))
        || (exp.iidTextHost2 != nullptr && IsEqualIID(riid, *exp.iidTextHost2))) {
        *ppv = static_cast<ITextHost2*>(this);
        AddRef();
        return S_OK;
    }
    return E_NOINTERFACE;
}

ULONG STDMETHODCALLTYPE RichEditTextHost::AddRef() {
    return refCount.fetch_add(1, std::memory_order_relaxed) + 1;
}

ULONG STDMETHODCALLTYPE RichEditTextHost::Release() {
    ULONG current = refCount.load(std::memory_order_relaxed);
    while (current > 0) {
        if (refCount.compare_exchange_weak(
                current, current - 1, std::memory_order_acq_rel, std::memory_order_relaxed)) {
            return current - 1;
        }
    }
    return 0;
}

HDC RichEditTextHost::TxGetDC() { return hostHwnd != nullptr ? ::GetDC(hostHwnd) : nullptr; }
INT RichEditTextHost::TxReleaseDC(HDC hdc) {
    return (hostHwnd != nullptr && hdc != nullptr) ? ::ReleaseDC(hostHwnd, hdc) : 1;
}
BOOL RichEditTextHost::TxShowScrollBar(INT fnBar, BOOL fShow) {
    if (fnBar == SB_VERT) {
        vScrollVisible = (fShow != FALSE);
        triggerInvalidate();
    }
    return TRUE;
}
BOOL RichEditTextHost::TxEnableScrollBar(INT, INT) { return TRUE; }
BOOL RichEditTextHost::TxSetScrollRange(INT fnBar, LONG nMinPos, INT nMaxPos, BOOL fRedraw) {
    if (fnBar == SB_VERT) {
        vScrollMin = nMinPos;
        vScrollMax = nMaxPos;
        if (fRedraw) triggerInvalidate();
    }
    return TRUE;
}
BOOL RichEditTextHost::TxSetScrollPos(INT fnBar, INT nPos, BOOL fRedraw) {
    if (fnBar == SB_VERT) {
        if (vScrollPos != nPos) {
            checklistGeometryDirty = true;
        }
        vScrollPos = nPos;
        if (fRedraw) triggerInvalidate();
    }
    return TRUE;
}
void RichEditTextHost::TxInvalidateRect(LPCRECT, BOOL) { triggerInvalidate(); }
void RichEditTextHost::TxViewChange(BOOL) {
    checklistGeometryDirty = true;
    triggerInvalidate();
}

BOOL RichEditTextHost::TxCreateCaret(HBITMAP, INT, INT yHeight) {
    caretCreated = true;
    caretHeight = std::max<int32_t>(12, yHeight);
    caretBlinkOn = true;
    return TRUE;
}

BOOL RichEditTextHost::TxShowCaret(BOOL fShow) {
    caretShown = (fShow != FALSE);
    caretBlinkOn = caretShown;
    if (hostHwnd != nullptr) {
        if (caretShown && focused) {
            const UINT blinkMs = ::GetCaretBlinkTime();
            if (blinkMs > 0 && blinkMs != INFINITE) {
                caretTimerActive = (::SetTimer(hostHwnd, kCaretBlinkTimerId, blinkMs, nullptr) != 0);
            } else {
                caretTimerActive = false;
            }
        } else if (caretTimerActive) {
            ::KillTimer(hostHwnd, kCaretBlinkTimerId);
            caretTimerActive = false;
        }
    } else {
        caretTimerActive = false;
    }
    triggerInvalidate();
    return TRUE;
}

BOOL RichEditTextHost::TxSetCaretPos(INT x, INT y) {
    caretX = x;
    caretY = y;
    caretBlinkOn = true;
    updateImeCompositionWindow();
    triggerInvalidate();
    return TRUE;
}

BOOL RichEditTextHost::TxSetTimer(UINT idTimer, UINT uTimeout) {
    if (hostHwnd == nullptr || !focused) {
        return FALSE;
    }
    if (::SetTimer(hostHwnd, idTimer, uTimeout, nullptr) == 0) {
        return FALSE;
    }
    if (std::find(activeTimers.begin(), activeTimers.end(), idTimer) == activeTimers.end()) {
        activeTimers.push_back(idTimer);
    }
    return TRUE;
}

void RichEditTextHost::TxKillTimer(UINT idTimer) {
    if (hostHwnd != nullptr) {
        ::KillTimer(hostHwnd, idTimer);
    }
    std::erase(activeTimers, idTimer);
}

void RichEditTextHost::TxScrollWindowEx(INT, INT, LPCRECT, LPCRECT, HRGN, LPRECT, UINT) {
    checklistGeometryDirty = true;
    triggerInvalidate();
}

void RichEditTextHost::TxSetCapture(BOOL fCapture) {
    if (hostHwnd == nullptr) {
        return;
    }
    if (fCapture) {
        ::SetCapture(hostHwnd);
    } else if (::GetCapture() == hostHwnd) {
        ::ReleaseCapture();
    }
}

void RichEditTextHost::TxSetFocus() {
    if (hostHwnd != nullptr) {
        ::SetFocus(hostHwnd);
    }
}

void RichEditTextHost::TxSetCursor(HCURSOR hcur, BOOL fText) {
    ::SetCursor(fText ? ::LoadCursorW(nullptr, IDC_IBEAM) : hcur);
}

BOOL RichEditTextHost::TxScreenToClient(LPPOINT lppt) {
    return hostHwnd != nullptr && ::ScreenToClient(hostHwnd, lppt);
}
BOOL RichEditTextHost::TxClientToScreen(LPPOINT lppt) {
    return hostHwnd != nullptr && ::ClientToScreen(hostHwnd, lppt);
}
HRESULT RichEditTextHost::TxActivate(LONG* plOldState) {
    if (plOldState != nullptr) {
        *plOldState = 0;
    }
    return S_OK;
}
HRESULT RichEditTextHost::TxDeactivate(LONG) { return S_OK; }

HRESULT RichEditTextHost::TxGetClientRect(LPRECT prc) {
    if (prc == nullptr) {
        return E_POINTER;
    }
    *prc = clientRectPx;
    return S_OK;
}

HRESULT RichEditTextHost::TxGetViewInset(LPRECT prc) {
    if (prc == nullptr) {
        return E_POINTER;
    }
    *prc = {0, 0, 0, 0};
    return S_OK;
}

HRESULT RichEditTextHost::TxGetCharFormat(const CHARFORMATW** ppCF) {
    if (ppCF == nullptr) {
        return E_POINTER;
    }
    *ppCF = reinterpret_cast<const CHARFORMATW*>(&charFormat);
    return S_OK;
}

HRESULT RichEditTextHost::TxGetParaFormat(const PARAFORMAT** ppPF) {
    if (ppPF == nullptr) {
        return E_POINTER;
    }
    *ppPF = reinterpret_cast<const PARAFORMAT*>(&paraFormat);
    return S_OK;
}

COLORREF RichEditTextHost::TxGetSysColor(int nIndex) {
    return (nIndex == COLOR_WINDOWTEXT) ? textColorRef : ::GetSysColor(nIndex);
}

HRESULT RichEditTextHost::TxGetBackStyle(TXTBACKSTYLE* pstyle) {
    if (pstyle == nullptr) {
        return E_POINTER;
    }
    *pstyle = TXTBACK_TRANSPARENT;
    return S_OK;
}

HRESULT RichEditTextHost::TxGetMaxLength(DWORD* plength) {
    if (plength == nullptr) {
        return E_POINTER;
    }
    *plength = 1024u * 1024u;
    return S_OK;
}

HRESULT RichEditTextHost::TxGetScrollBars(DWORD* pdwScrollBar) {
    if (pdwScrollBar == nullptr) {
        return E_POINTER;
    }
    *pdwScrollBar = ES_AUTOVSCROLL | WS_VSCROLL;
    return S_OK;
}

HRESULT RichEditTextHost::TxGetPasswordChar(TCHAR* pch) {
    if (pch != nullptr) {
        *pch = 0;
    }
    return S_FALSE;
}

HRESULT RichEditTextHost::TxGetAcceleratorPos(LONG* pcp) {
    if (pcp != nullptr) {
        *pcp = -1;
    }
    return S_OK;
}

HRESULT RichEditTextHost::TxGetExtent(LPSIZEL lpExtent) {
    if (lpExtent == nullptr) {
        return E_POINTER;
    }
    // MSFTEDIT converts HIMETRIC extents via TxGetDC()'s LOGPIXELSX (dcDpi).
    lpExtent->cx = pxToHimetricAtDpi(std::max<LONG>(1, clientRectPx.right - clientRectPx.left), dcDpi);
    lpExtent->cy = pxToHimetricAtDpi(std::max<LONG>(1, clientRectPx.bottom - clientRectPx.top), dcDpi);
    return S_OK;
}

HRESULT RichEditTextHost::OnTxCharFormatChange(const CHARFORMATW* pCF) {
    if (pCF != nullptr) {
        std::memcpy(&charFormat, pCF, std::min<size_t>(pCF->cbSize, sizeof(charFormat)));
        charFormat.cbSize = sizeof(charFormat);
    }
    return S_OK;
}

HRESULT RichEditTextHost::OnTxParaFormatChange(const PARAFORMAT* pPF) {
    if (pPF != nullptr) {
        std::memcpy(&paraFormat, pPF, std::min<size_t>(pPF->cbSize, sizeof(paraFormat)));
        paraFormat.cbSize = sizeof(paraFormat);
    }
    return S_OK;
}

HRESULT RichEditTextHost::TxGetPropertyBits(DWORD dwMask, DWORD* pdwBits) {
    if (pdwBits == nullptr) {
        return E_POINTER;
    }
    // Enable TXTBIT_RICHTEXT for per-paragraph checklist indents & completed strikethrough;
    // WM_PASTE/Ctrl+V are intercepted to guarantee strict plain-text clipboard paste.
    const DWORD supported = TXTBIT_RICHTEXT | TXTBIT_MULTILINE | TXTBIT_WORDWRAP
        | TXTBIT_ALLOWBEEP | TXTBIT_D2DDWRITE | TXTBIT_D2DSUBPIXELLINES | TXTBIT_SAVESELECTION;
    *pdwBits = supported & dwMask;
    return S_OK;
}

HRESULT RichEditTextHost::TxNotify(DWORD iNotify, void*) {
    if (iNotify == EN_CHANGE) {
        checklistGeometryDirty = true;
        if (!suppressChangeNotify && onTextChanged && textServices) {
            const std::string text = serializeMarkdownUtf8();
            onTextChanged(text);
        }
    }
    return S_OK;
}

HIMC RichEditTextHost::TxImmGetContext() {
    return hostHwnd != nullptr ? ::ImmGetContext(hostHwnd) : nullptr;
}
void RichEditTextHost::TxImmReleaseContext(HIMC himc) {
    if (hostHwnd != nullptr && himc != nullptr) {
        ::ImmReleaseContext(hostHwnd, himc);
    }
}
HRESULT RichEditTextHost::TxGetSelectionBarWidth(LONG* lSelBarWidth) {
    if (lSelBarWidth != nullptr) {
        *lSelBarWidth = 0;
    }
    return S_OK;
}

BOOL RichEditTextHost::TxIsDoubleClickPending() { return FALSE; }
HRESULT RichEditTextHost::TxGetWindow(HWND* phwnd) {
    if (phwnd == nullptr) {
        return E_POINTER;
    }
    *phwnd = hostHwnd;
    return hostHwnd != nullptr ? S_OK : E_FAIL;
}
HRESULT RichEditTextHost::TxSetForegroundWindow() {
    if (hostHwnd != nullptr) {
        ::SetForegroundWindow(hostHwnd);
    }
    return S_OK;
}
HPALETTE RichEditTextHost::TxGetPalette() { return nullptr; }
HRESULT RichEditTextHost::TxGetEastAsianFlags(LONG* pFlags) {
    if (pFlags != nullptr) {
        *pFlags = 0;
    }
    return S_OK;
}
HCURSOR RichEditTextHost::TxSetCursor2(HCURSOR hcur, BOOL bText) {
    return ::SetCursor(bText ? ::LoadCursorW(nullptr, IDC_IBEAM) : hcur);
}
void RichEditTextHost::TxFreeTextServicesNotification() {}
HRESULT RichEditTextHost::TxGetEditStyle(DWORD, DWORD* pdwData) {
    if (pdwData != nullptr) {
        *pdwData = 0;
    }
    return S_OK;
}
HRESULT RichEditTextHost::TxGetWindowStyles(DWORD* pdwStyle, DWORD* pdwExStyle) {
    if (pdwStyle != nullptr) {
        *pdwStyle = WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN;
    }
    if (pdwExStyle != nullptr) {
        *pdwExStyle = 0;
    }
    return S_OK;
}
HRESULT RichEditTextHost::TxShowDropCaret(BOOL, HDC, LPCRECT) { return S_OK; }
HRESULT RichEditTextHost::TxDestroyCaret() {
    caretCreated = false;
    caretShown = false;
    if (hostHwnd != nullptr && caretTimerActive) {
        ::KillTimer(hostHwnd, kCaretBlinkTimerId);
    }
    caretTimerActive = false;
    triggerInvalidate();
    return S_OK;
}
HRESULT RichEditTextHost::TxGetHorzExtent(LONG* plHorzExtent) {
    if (plHorzExtent != nullptr) {
        *plHorzExtent = std::max<LONG>(0, clientRectPx.right - clientRectPx.left);
    }
    return S_OK;
}

} // namespace gn::gfx::detail
