#pragma once

// Internal MSFTEDIT ITextHost2 implementation for WindowlessRichEdit (platform/glass_gfx/ only).
#include "domain/note_types.h"
#include "glass_gfx/glass_types.h"
#include "win32/win_handle.h"

#include <windows.h>
#include <RichEdit.h>
#include <d2d1_3.h>
#include <imm.h>
#include <textserv.h>
#include <tom.h>
#include <wrl/client.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace gn::gfx::detail {

inline constexpr UINT_PTR kCaretBlinkTimerId = 0x7A01u;
inline constexpr float kChecklistIndentPt = 18.0f;       // 18 pt = 24 dip left gutter for circular checkbox
inline constexpr float kChecklistCheckedDeltaPt = 0.10f; // 0.10 pt (~0.13 px) first-line offset marks checked state in TOM

enum class ChecklistItemKind : uint8_t {
    None = 0,
    Unchecked = 1,
    Checked = 2,
};

struct ChecklistHitRect {
    int32_t paraStartCp = 0;
    int32_t paraEndCp = 0;
    ChecklistItemKind kind = ChecklistItemKind::Unchecked;
    RECT boundsPx{};
    float centerXPx = 0.0f;
    float centerYPx = 0.0f;
    float radiusPx = 7.0f;
};

struct ChecklistStrikeSegment {
    float x0Px = 0.0f;
    float x1Px = 0.0f;
    float yPx = 0.0f;
};

enum class LineEndingStyle : uint8_t {
    CrLf = 0,
    Lf = 1,
};

struct MsftEditExports {
    // Module handle intentionally pinned for process lifetime (avoids Loader Lock / TSF crash at atexit).
    HMODULE module = nullptr;
    PCreateTextServices createTextServices = nullptr;
    PShutdownTextServices shutdownTextServices = nullptr;
    const IID* iidTextServices = nullptr;
    const IID* iidTextServices2 = nullptr;
    const IID* iidTextHost = nullptr;
    const IID* iidTextHost2 = nullptr;
    bool loaded = false;
};

[[nodiscard]] const MsftEditExports& getMsftEditExports();
[[nodiscard]] std::wstring utf8ToWide(std::string_view utf8);
[[nodiscard]] std::string wideToUtf8(std::wstring_view wide);
[[nodiscard]] COLORREF rgbaToColorRef(RgbaF c) noexcept;
[[nodiscard]] float queryHostDcDpi(HWND hostHwnd) noexcept;

struct RichEditTextHost final : public ITextHost2 {
    std::atomic<ULONG> refCount{1};
    HWND hostHwnd = nullptr;
    Microsoft::WRL::ComPtr<IUnknown> textServicesUnknown;
    Microsoft::WRL::ComPtr<ITextServices2> textServices;

    RECT clientRectPx{14, 42, 306, 346};
    float dpiScale = 1.0f;
    float dcDpi = 96.0f;
    CHARFORMAT2W charFormat{};
    PARAFORMAT2 paraFormat{};
    COLORREF textColorRef = RGB(29, 29, 31);
    COLORREF mutedTextColorRef = RGB(120, 124, 134);
    LineEndingStyle lineEndingStyle = LineEndingStyle::CrLf;

    std::vector<ChecklistHitRect> checklistHits;
    std::vector<ChecklistStrikeSegment> checklistStrikes;
    int32_t hoveredChecklistParaCp = -1;
    bool checklistGeometryDirty = true;
    LRESULT lastChecklistFirstVis = -1;
    LRESULT lastChecklistLineCount = -1;

    bool initialized = false;
    bool focused = false;
    bool imeComposing = false;
    bool suppressChangeNotify = false;

    bool caretCreated = false;
    bool caretShown = false;
    bool caretBlinkOn = true;
    bool caretTimerActive = false;
    int32_t caretX = 0;
    int32_t caretY = 0;
    int32_t caretHeight = 18;

    bool vScrollVisible = false;
    LONG vScrollMin = 0;
    LONG vScrollMax = 0;
    LONG vScrollPos = 0;
    LONG vScrollPage = 0;

    std::vector<UINT> activeTimers;
    std::function<void(std::string_view)> onTextChanged;
    std::function<void()> onInvalidate;

    RichEditTextHost();

    void triggerInvalidate() const;
    void killAllTimers() noexcept;
    void updateImeCompositionWindow() noexcept;
    [[nodiscard]] std::string readCurrentTextUtf8() const;

    // Interactive checklist helpers (implemented in rich_edit_checklist.cpp & rich_edit_checklist_ui.cpp)
    // All read-only queries use TOM ITextDocument::Range without touching selection/caret/WM_PAINT.
    void loadMarkdownUtf8(std::string_view utf8);
    [[nodiscard]] std::string serializeMarkdownUtf8() const;
    [[nodiscard]] ChecklistItemKind queryParagraphChecklistKind(LONG cp) const;
    void applyParagraphChecklistKind(LONG paraStartCp, LONG paraEndCp, ChecklistItemKind kind);
    void refreshChecklistColors();
    void toggleChecklistOnSelection();
    void toggleMonospaceOnSelection();
    [[nodiscard]] bool isSelectionInChecklist() const;
    [[nodiscard]] bool isSelectionInMonospace() const;
    void rebuildChecklistHitRects();
    [[nodiscard]] int32_t hitTestChecklistParaCpPx(int32_t xPx, int32_t yPx) const noexcept;
    void clearChecklistHover() noexcept;
    bool handleChecklistMouseMessage(UINT msg, WPARAM wparam, LPARAM lparam, LRESULT& outResult);
    bool handleChecklistKeyBefore(UINT msg, WPARAM wparam, LPARAM lparam, LRESULT& outResult);
    void handleChecklistKeyAfter(UINT msg, WPARAM wparam, LPARAM lparam);
    void pastePlainTextOnly();
    void drawChecklistBoxesD2D(
        ID2D1DeviceContext* d2dContext,
        RgbaF accentColor,
        float pxToRenderDip,
        Microsoft::WRL::ComPtr<ID2D1SolidColorBrush>& brush,
        Microsoft::WRL::ComPtr<ID2D1StrokeStyle>& strokeStyle);

    // IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;

    // ITextHost
    HDC TxGetDC() override;
    INT TxReleaseDC(HDC hdc) override;
    BOOL TxShowScrollBar(INT fnBar, BOOL fShow) override;
    BOOL TxEnableScrollBar(INT fuSBFlags, INT fuArrowflags) override;
    BOOL TxSetScrollRange(INT fnBar, LONG nMinPos, INT nMaxPos, BOOL fRedraw) override;
    BOOL TxSetScrollPos(INT fnBar, INT nPos, BOOL fRedraw) override;
    void TxInvalidateRect(LPCRECT prc, BOOL fMode) override;
    void TxViewChange(BOOL fUpdate) override;
    BOOL TxCreateCaret(HBITMAP hbmp, INT xWidth, INT yHeight) override;
    BOOL TxShowCaret(BOOL fShow) override;
    BOOL TxSetCaretPos(INT x, INT y) override;
    BOOL TxSetTimer(UINT idTimer, UINT uTimeout) override;
    void TxKillTimer(UINT idTimer) override;
    void TxScrollWindowEx(
        INT dx, INT dy, LPCRECT lprcScroll, LPCRECT lprcClip,
        HRGN hrgnUpdate, LPRECT lprcUpdate, UINT fuScroll) override;
    void TxSetCapture(BOOL fCapture) override;
    void TxSetFocus() override;
    void TxSetCursor(HCURSOR hcur, BOOL fText) override;
    BOOL TxScreenToClient(LPPOINT lppt) override;
    BOOL TxClientToScreen(LPPOINT lppt) override;
    HRESULT TxActivate(LONG* plOldState) override;
    HRESULT TxDeactivate(LONG lNewState) override;
    HRESULT TxGetClientRect(LPRECT prc) override;
    HRESULT TxGetViewInset(LPRECT prc) override;
    HRESULT TxGetCharFormat(const CHARFORMATW** ppCF) override;
    HRESULT TxGetParaFormat(const PARAFORMAT** ppPF) override;
    COLORREF TxGetSysColor(int nIndex) override;
    HRESULT TxGetBackStyle(TXTBACKSTYLE* pstyle) override;
    HRESULT TxGetMaxLength(DWORD* plength) override;
    HRESULT TxGetScrollBars(DWORD* pdwScrollBar) override;
    HRESULT TxGetPasswordChar(TCHAR* pch) override;
    HRESULT TxGetAcceleratorPos(LONG* pcp) override;
    HRESULT TxGetExtent(LPSIZEL lpExtent) override;
    HRESULT OnTxCharFormatChange(const CHARFORMATW* pCF) override;
    HRESULT OnTxParaFormatChange(const PARAFORMAT* pPF) override;
    HRESULT TxGetPropertyBits(DWORD dwMask, DWORD* pdwBits) override;
    HRESULT TxNotify(DWORD iNotify, void* pv) override;
    HIMC TxImmGetContext() override;
    void TxImmReleaseContext(HIMC himc) override;
    HRESULT TxGetSelectionBarWidth(LONG* lSelBarWidth) override;

    // ITextHost2
    BOOL TxIsDoubleClickPending() override;
    HRESULT TxGetWindow(HWND* phwnd) override;
    HRESULT TxSetForegroundWindow() override;
    HPALETTE TxGetPalette() override;
    HRESULT TxGetEastAsianFlags(LONG* pFlags) override;
    HCURSOR TxSetCursor2(HCURSOR hcur, BOOL bText) override;
    void TxFreeTextServicesNotification() override;
    HRESULT TxGetEditStyle(DWORD dwItem, DWORD* pdwData) override;
    HRESULT TxGetWindowStyles(DWORD* pdwStyle, DWORD* pdwExStyle) override;
    HRESULT TxShowDropCaret(BOOL fShow, HDC hdc, LPCRECT prc) override;
    HRESULT TxDestroyCaret() override;
    HRESULT TxGetHorzExtent(LONG* plHorzExtent) override;
};

} // namespace gn::gfx::detail
