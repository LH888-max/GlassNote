#include "glass_gfx/rich_edit_host_internal.h"

#include <d2d1_3.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <string_view>

namespace gn::gfx::detail {

namespace {

struct ScopedSel final {
    ITextServices2* ts = nullptr;
    CHARRANGE cr{0, 0};

    explicit ScopedSel(ITextServices2* services) : ts(services) {
        if (ts != nullptr) {
            LRESULT unused = 0;
            ts->TxSendMessage(EM_HIDESELECTION, TRUE, 0, &unused);
            ts->TxSendMessage(EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&cr), &unused);
        }
    }
    ~ScopedSel() {
        if (ts != nullptr) {
            LRESULT unused = 0;
            ts->TxSendMessage(EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&cr), &unused);
            ts->TxSendMessage(EM_HIDESELECTION, FALSE, 0, &unused);
        }
    }
    ScopedSel(const ScopedSel&) = delete;
    ScopedSel& operator=(const ScopedSel&) = delete;
};

} // namespace

void RichEditTextHost::rebuildChecklistHitRects() {
    checklistHits.clear();
    if (!textServices) {
        return;
    }
    LRESULT lineCount = 0;
    LRESULT firstVis = 0;
    textServices->TxSendMessage(EM_GETLINECOUNT, 0, 0, &lineCount);
    textServices->TxSendMessage(EM_GETFIRSTVISIBLELINE, 0, 0, &firstVis);
    if (lineCount <= 0) {
        return;
    }

    const float fontHeightPx = (static_cast<float>(charFormat.yHeight) / 20.0f) * (96.0f / 72.0f) * dpiScale;
    const float radiusPx = std::clamp(6.8f * dpiScale, 5.5f, 18.0f);
    const float centerXPx = static_cast<float>(clientRectPx.left) + 10.5f * dpiScale;

    ScopedSel saved(textServices.Get());
    LRESULT unused = 0;
    for (LRESULT i = std::max<LRESULT>(0, firstVis); i < lineCount; ++i) {
        LRESULT charIdx = -1;
        textServices->TxSendMessage(EM_LINEINDEX, static_cast<WPARAM>(i), 0, &charIdx);
        if (charIdx < 0) continue;

        if (charIdx > 0) {
            TEXTRANGEW tr{};
            wchar_t prevCh[2]{};
            tr.chrg = {static_cast<LONG>(charIdx - 1), static_cast<LONG>(charIdx)};
            tr.lpstrText = prevCh;
            textServices->TxSendMessage(EM_GETTEXTRANGE, 0, reinterpret_cast<LPARAM>(&tr), &unused);
            if (prevCh[0] != L'\r' && prevCh[0] != L'\n') {
                continue;
            }
        }

        POINTL pt{};
        textServices->TxSendMessage(
            EM_POSFROMCHAR, reinterpret_cast<WPARAM>(&pt), static_cast<LPARAM>(charIdx), &unused);
        if (pt.y > clientRectPx.bottom + static_cast<LONG>(fontHeightPx)) {
            break;
        }
        if (pt.y + static_cast<LONG>(fontHeightPx) < clientRectPx.top) {
            continue;
        }

        CHARRANGE probe{static_cast<LONG>(charIdx), static_cast<LONG>(charIdx)};
        textServices->TxSendMessage(EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&probe), &unused);
        PARAFORMAT2 pf{};
        pf.cbSize = sizeof(pf);
        textServices->TxSendMessage(EM_GETPARAFORMAT, 0, reinterpret_cast<LPARAM>(&pf), &unused);
        if (pf.dxStartIndent < kChecklistIndentTwips / 2) {
            continue;
        }

        const float centerYPx = static_cast<float>(pt.y) + fontHeightPx * 0.56f;
        const LONG hitHalf = static_cast<LONG>(std::lround(11.0f * dpiScale));
        ChecklistHitRect hit{};
        hit.lineIndex = static_cast<int32_t>(i);
        hit.kind = (pf.dxOffset >= kChecklistCheckedOffsetTwips)
            ? ChecklistItemKind::Checked
            : ChecklistItemKind::Unchecked;
        hit.centerXPx = centerXPx;
        hit.centerYPx = centerYPx;
        hit.radiusPx = radiusPx;
        hit.boundsPx = {
            static_cast<LONG>(std::lround(centerXPx)) - hitHalf,
            static_cast<LONG>(std::lround(centerYPx)) - hitHalf,
            static_cast<LONG>(std::lround(centerXPx)) + hitHalf,
            static_cast<LONG>(std::lround(centerYPx)) + hitHalf,
        };
        checklistHits.push_back(hit);
    }
}

int32_t RichEditTextHost::hitTestChecklistPx(int32_t xPx, int32_t yPx) const noexcept {
    for (const auto& hit : checklistHits) {
        if (xPx >= hit.boundsPx.left && xPx <= hit.boundsPx.right
            && yPx >= hit.boundsPx.top && yPx <= hit.boundsPx.bottom) {
            return hit.lineIndex;
        }
    }
    return -1;
}

bool RichEditTextHost::handleChecklistMouseMessage(
    UINT msg, WPARAM, LPARAM lparam, LRESULT& outResult) {
    if (msg == WM_MOUSEMOVE) {
        const int32_t hitLine = hitTestChecklistPx(GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam));
        if (hitLine != hoveredChecklistLine) {
            hoveredChecklistLine = hitLine;
            triggerInvalidate();
        }
        return false;
    }
    if (msg == WM_SETCURSOR && hoveredChecklistLine >= 0) {
        ::SetCursor(::LoadCursorW(nullptr, IDC_HAND));
        outResult = TRUE;
        return true;
    }
    if (msg == WM_LBUTTONDOWN) {
        rebuildChecklistHitRects();
        const int32_t hitLine = hitTestChecklistPx(GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam));
        if (hitLine >= 0) {
            const auto current = queryLineChecklistKind(hitLine);
            const auto next = (current == ChecklistItemKind::Checked)
                ? ChecklistItemKind::Unchecked
                : ChecklistItemKind::Checked;
            const bool prevSuppress = suppressChangeNotify;
            suppressChangeNotify = true;
            {
                Microsoft::WRL::ComPtr<ITextDocument> doc;
                if (SUCCEEDED(textServices->QueryInterface(__uuidof(ITextDocument),
                        reinterpret_cast<void**>(doc.GetAddressOf()))) && doc) {
                    (void)doc->BeginEditCollection();
                    applyLineChecklistKind(hitLine, next);
                    (void)doc->EndEditCollection();
                } else {
                    applyLineChecklistKind(hitLine, next);
                }
            }
            suppressChangeNotify = prevSuppress;

            rebuildChecklistHitRects();
            triggerInvalidate();
            if (!suppressChangeNotify && onTextChanged) {
                onTextChanged(serializeMarkdownUtf8());
            }
            outResult = 0;
            return true;
        }
    }
    return false;
}

bool RichEditTextHost::handleChecklistKeyBefore(
    UINT msg, WPARAM wparam, LPARAM, LRESULT& outResult) {
    if (msg != WM_KEYDOWN || !textServices || imeComposing) {
        return false;
    }
    if (wparam != VK_RETURN && wparam != VK_BACK) {
        return false;
    }
    LRESULT unused = 0;
    CHARRANGE cr{0, 0};
    textServices->TxSendMessage(EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&cr), &unused);
    if (cr.cpMin != cr.cpMax) {
        return false;
    }
    LRESULT line = 0;
    LRESULT lineStart = 0;
    LRESULT lineLen = 0;
    textServices->TxSendMessage(EM_EXLINEFROMCHAR, 0, static_cast<LPARAM>(cr.cpMin), &line);
    textServices->TxSendMessage(EM_LINEINDEX, static_cast<WPARAM>(line), 0, &lineStart);
    textServices->TxSendMessage(EM_LINELENGTH, static_cast<WPARAM>(lineStart), 0, &lineLen);

    if (queryLineChecklistKind(static_cast<int32_t>(line)) == ChecklistItemKind::None) {
        return false;
    }
    if ((wparam == VK_RETURN && lineLen == 0) || (wparam == VK_BACK && cr.cpMin == lineStart)) {
        const bool prevSuppress = suppressChangeNotify;
        suppressChangeNotify = true;
        applyLineChecklistKind(static_cast<int32_t>(line), ChecklistItemKind::None);
        suppressChangeNotify = prevSuppress;
        rebuildChecklistHitRects();
        triggerInvalidate();
        if (!suppressChangeNotify && onTextChanged) {
            onTextChanged(serializeMarkdownUtf8());
        }
        outResult = 0;
        return true;
    }
    return false;
}

void RichEditTextHost::handleChecklistKeyAfter(UINT msg, WPARAM wparam, LPARAM) {
    if (!textServices || imeComposing) {
        return;
    }
    LRESULT unused = 0;
    if (msg == WM_KEYDOWN && wparam == VK_RETURN) {
        CHARRANGE cr{0, 0};
        textServices->TxSendMessage(EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&cr), &unused);
        LRESULT line = 0;
        textServices->TxSendMessage(EM_EXLINEFROMCHAR, 0, static_cast<LPARAM>(cr.cpMin), &line);
        if (queryLineChecklistKind(static_cast<int32_t>(line)) == ChecklistItemKind::Checked) {
            const bool prevSuppress = suppressChangeNotify;
            suppressChangeNotify = true;
            applyLineChecklistKind(static_cast<int32_t>(line), ChecklistItemKind::Unchecked);
            suppressChangeNotify = prevSuppress;
            rebuildChecklistHitRects();
            triggerInvalidate();
            if (!suppressChangeNotify && onTextChanged) {
                onTextChanged(serializeMarkdownUtf8());
            }
        }
    } else if (msg == WM_CHAR && wparam == static_cast<WPARAM>(L' ')) {
        CHARRANGE cr{0, 0};
        textServices->TxSendMessage(EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&cr), &unused);
        LRESULT line = 0;
        LRESULT lineStart = 0;
        textServices->TxSendMessage(EM_EXLINEFROMCHAR, 0, static_cast<LPARAM>(cr.cpMin), &line);
        textServices->TxSendMessage(EM_LINEINDEX, static_cast<WPARAM>(line), 0, &lineStart);
        const LONG prefixLen = cr.cpMin - static_cast<LONG>(lineStart);
        if (prefixLen >= 3 && prefixLen <= 6
            && queryLineChecklistKind(static_cast<int32_t>(line)) == ChecklistItemKind::None) {
            wchar_t buf[8]{};
            TEXTRANGEW tr{};
            tr.chrg = {static_cast<LONG>(lineStart), cr.cpMin};
            tr.lpstrText = buf;
            textServices->TxSendMessage(EM_GETTEXTRANGE, 0, reinterpret_cast<LPARAM>(&tr), &unused);
            const std::wstring_view typed(buf, static_cast<size_t>(prefixLen));
            if (typed == L"[] " || typed == L"[ ] " || typed == L"- [ ] ") {
                const bool prevSuppress = suppressChangeNotify;
                suppressChangeNotify = true;
                CHARRANGE delCr{static_cast<LONG>(lineStart), cr.cpMin};
                textServices->TxSendMessage(EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&delCr), &unused);
                textServices->TxSendMessage(EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(L""), &unused);
                applyLineChecklistKind(static_cast<int32_t>(line), ChecklistItemKind::Unchecked);
                suppressChangeNotify = prevSuppress;
                rebuildChecklistHitRects();
                triggerInvalidate();
                if (!suppressChangeNotify && onTextChanged) {
                    onTextChanged(serializeMarkdownUtf8());
                }
            }
        }
    }
}

void RichEditTextHost::pastePlainTextOnly() {
    if (!textServices) {
        return;
    }
    LRESULT unused = 0;
    textServices->TxSendMessage(EM_PASTESPECIAL, CF_UNICODETEXT, 0, &unused);
}

void RichEditTextHost::drawChecklistBoxesD2D(
    ID2D1DeviceContext* d2dContext,
    RgbaF accentColor,
    float pxToRenderDip,
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush>& brush,
    Microsoft::WRL::ComPtr<ID2D1StrokeStyle>& strokeStyle,
    ID2D1DeviceContext* cachedBrushCtx) {
    rebuildChecklistHitRects();
    if (checklistHits.empty() || d2dContext == nullptr) {
        return;
    }
    if (!brush || cachedBrushCtx != d2dContext) {
        brush.Reset();
        (void)d2dContext->CreateSolidColorBrush(
            D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f), brush.GetAddressOf());
    }
    if (!strokeStyle) {
        Microsoft::WRL::ComPtr<ID2D1Factory> factory;
        d2dContext->GetFactory(factory.GetAddressOf());
        if (factory) {
            const D2D1_STROKE_STYLE_PROPERTIES props = D2D1::StrokeStyleProperties(
                D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND);
            (void)factory->CreateStrokeStyle(props, nullptr, 0, strokeStyle.GetAddressOf());
        }
    }
    if (!brush) {
        return;
    }

    const float mutedR = static_cast<float>(GetRValue(mutedTextColorRef)) / 255.0f;
    const float mutedG = static_cast<float>(GetGValue(mutedTextColorRef)) / 255.0f;
    const float mutedB = static_cast<float>(GetBValue(mutedTextColorRef)) / 255.0f;
    for (const auto& hit : checklistHits) {
        const float cx = hit.centerXPx * pxToRenderDip;
        const float cy = hit.centerYPx * pxToRenderDip;
        const float r = hit.radiusPx * pxToRenderDip;
        const bool hovered = (hit.lineIndex == hoveredChecklistLine);
        const D2D1_ELLIPSE el = D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r);
        if (hit.kind == ChecklistItemKind::Checked) {
            brush->SetColor(D2D1::ColorF(
                accentColor.r, accentColor.g, accentColor.b, hovered ? 1.0f : 0.94f));
            d2dContext->FillEllipse(el, brush.Get());
            brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.98f));
            const float sw = std::max(1.3f, 1.65f * dpiScale * pxToRenderDip);
            d2dContext->DrawLine(
                D2D1::Point2F(cx - r * 0.42f, cy + r * 0.04f),
                D2D1::Point2F(cx - r * 0.08f, cy + r * 0.38f),
                brush.Get(), sw, strokeStyle.Get());
            d2dContext->DrawLine(
                D2D1::Point2F(cx - r * 0.08f, cy + r * 0.38f),
                D2D1::Point2F(cx + r * 0.46f, cy - r * 0.32f),
                brush.Get(), sw, strokeStyle.Get());
        } else {
            if (hovered) {
                brush->SetColor(D2D1::ColorF(
                    accentColor.r, accentColor.g, accentColor.b, 0.16f));
                d2dContext->FillEllipse(el, brush.Get());
                brush->SetColor(D2D1::ColorF(
                    accentColor.r, accentColor.g, accentColor.b, 0.92f));
            } else {
                brush->SetColor(D2D1::ColorF(mutedR, mutedG, mutedB, 0.78f));
            }
            const float sw = std::max(1.1f, 1.4f * dpiScale * pxToRenderDip);
            d2dContext->DrawEllipse(el, brush.Get(), sw);
        }
    }
}

} // namespace gn::gfx::detail
