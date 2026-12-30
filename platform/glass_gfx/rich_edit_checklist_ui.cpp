#include "glass_gfx/rich_edit_host_internal.h"

#include <d2d1_3.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <string_view>

namespace gn::gfx::detail {

namespace {

using Microsoft::WRL::ComPtr;

[[nodiscard]] ComPtr<ITextDocument> queryDoc(ITextServices2* ts) noexcept {
    ComPtr<ITextDocument> doc;
    if (ts != nullptr) {
        (void)ts->QueryInterface(__uuidof(ITextDocument), reinterpret_cast<void**>(doc.GetAddressOf()));
    }
    return doc;
}

[[nodiscard]] bool queryHardParagraphBounds(ITextDocument* doc, LONG cp, LONG& outStart, LONG& outEnd) noexcept {
    if (doc == nullptr) return false;
    ComPtr<ITextRange> range;
    if (FAILED(doc->Range(cp, cp, range.GetAddressOf())) || !range) return false;
    (void)range->Expand(tomParagraph, nullptr);
    (void)range->GetStart(&outStart);
    (void)range->GetEnd(&outEnd);
    return true;
}

} // namespace

void RichEditTextHost::clearChecklistHover() noexcept {
    if (hoveredChecklistParaCp != -1) {
        hoveredChecklistParaCp = -1;
        triggerInvalidate();
    }
}

void RichEditTextHost::rebuildChecklistHitRects() {
    checklistHits.clear();
    checklistStrikes.clear();
    checklistGeometryDirty = false;
    auto doc = queryDoc(textServices.Get());
    if (!textServices || !doc) {
        return;
    }

    // 100% read-only traversal via TOM + EM_POSFROMCHAR: NEVER calls EM_EXSETSEL/EM_HIDESELECTION,
    // preventing re-entrant WM_PAINT spin loops and preserving 0.0% idle CPU & IME integrity.
    LRESULT lineCount = 0;
    LRESULT firstVis = 0;
    textServices->TxSendMessage(EM_GETLINECOUNT, 0, 0, &lineCount);
    textServices->TxSendMessage(EM_GETFIRSTVISIBLELINE, 0, 0, &firstVis);
    lastChecklistLineCount = lineCount;
    lastChecklistFirstVis = firstVis;
    if (lineCount <= 0) {
        return;
    }

    const float fontHeightPx = (static_cast<float>(charFormat.yHeight) / 20.0f) * (96.0f / 72.0f) * dpiScale;
    const float radiusPx = std::clamp(6.8f * dpiScale, 5.5f, 18.0f);
    const float centerXPx = static_cast<float>(clientRectPx.left) + 10.5f * dpiScale;

    LRESULT unused = 0;
    LONG lastSeenParaStart = -1;
    ChecklistItemKind lastSeenParaKind = ChecklistItemKind::None;
    LONG lastSeenParaEnd = -1;

    for (LRESULT i = std::max<LRESULT>(0, firstVis); i < lineCount; ++i) {
        LRESULT charIdx = -1;
        textServices->TxSendMessage(EM_LINEINDEX, static_cast<WPARAM>(i), 0, &charIdx);
        if (charIdx < 0) continue;

        LONG paraStart = 0;
        LONG paraEnd = 0;
        if (!queryHardParagraphBounds(doc.Get(), static_cast<LONG>(charIdx), paraStart, paraEnd)) {
            continue;
        }
        const bool isParaHead = (paraStart == static_cast<LONG>(charIdx) && paraStart != lastSeenParaStart);
        if (isParaHead) {
            lastSeenParaStart = paraStart;
            lastSeenParaEnd = paraEnd;
            lastSeenParaKind = queryParagraphChecklistKind(paraStart);
        } else if (paraStart != lastSeenParaStart) {
            lastSeenParaStart = paraStart;
            lastSeenParaEnd = paraEnd;
            lastSeenParaKind = queryParagraphChecklistKind(paraStart);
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

        const ChecklistItemKind kind = lastSeenParaKind;
        if (kind == ChecklistItemKind::None) {
            continue;
        }

        // Optical vertical midpoint calibrated for mixed CJK + Latin glyphs under host 1.1x spacing.
        const float centerYPx = static_cast<float>(pt.y) + fontHeightPx * 0.86f;

        if (isParaHead && (centerYPx + radiusPx <= static_cast<float>(clientRectPx.bottom))) {
            const LONG hitHalf = static_cast<LONG>(std::lround(11.0f * dpiScale));
            ChecklistHitRect hit{};
            hit.paraStartCp = static_cast<int32_t>(paraStart);
            hit.paraEndCp = static_cast<int32_t>(paraEnd);
            hit.kind = kind;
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

        if (kind == ChecklistItemKind::Checked && centerYPx <= static_cast<float>(clientRectPx.bottom)) {
            const LONG lineStartCp = static_cast<LONG>(charIdx);
            LONG nextLineCp = lastSeenParaEnd;
            if (i + 1 < lineCount) {
                LRESULT nextIdx = -1;
                textServices->TxSendMessage(EM_LINEINDEX, static_cast<WPARAM>(i + 1), 0, &nextIdx);
                if (nextIdx > lineStartCp) {
                    nextLineCp = std::min(lastSeenParaEnd, static_cast<LONG>(nextIdx));
                }
            }
            // Strip trailing paragraph delimiter ('\r'/'\n') so lineEndCp bounds visible glyphs strictly.
            LONG lineEndCp = nextLineCp;
            while (lineEndCp > lineStartCp) {
                wchar_t tail[2]{};
                TEXTRANGEW tr{{lineEndCp - 1, lineEndCp}, tail};
                textServices->TxSendMessage(EM_GETTEXTRANGE, 0, reinterpret_cast<LPARAM>(&tr), &unused);
                if (tail[0] == L'\r' || tail[0] == L'\n' || tail[0] == L'\0') {
                    --lineEndCp;
                } else {
                    break;
                }
            }
            if (lineEndCp > lineStartCp) {
                const float x0 = static_cast<float>(pt.x);
                POINTL lastChPt{};
                textServices->TxSendMessage(
                    EM_POSFROMCHAR, reinterpret_cast<WPARAM>(&lastChPt),
                    static_cast<LPARAM>(lineEndCp - 1), &unused);
                POINTL endPt{};
                textServices->TxSendMessage(
                    EM_POSFROMCHAR, reinterpret_cast<WPARAM>(&endPt),
                    static_cast<LPARAM>(lineEndCp), &unused);
                float x1 = 0.0f;
                if (endPt.x > lastChPt.x + static_cast<LONG>(fontHeightPx * 0.35f)
                    && std::abs(endPt.y - pt.y) <= static_cast<LONG>(fontHeightPx)) {
                    x1 = static_cast<float>(endPt.x);
                } else {
                    x1 = std::min(
                        static_cast<float>(clientRectPx.right) - 2.0f * dpiScale,
                        static_cast<float>(lastChPt.x) + fontHeightPx * 0.90f);
                }
                if (x1 > x0 + 2.0f) {
                    checklistStrikes.push_back({x0, x1, centerYPx});
                }
            }
        }
    }
}

int32_t RichEditTextHost::hitTestChecklistParaCpPx(int32_t xPx, int32_t yPx) const noexcept {
    for (const auto& hit : checklistHits) {
        if (xPx >= hit.boundsPx.left && xPx <= hit.boundsPx.right
            && yPx >= hit.boundsPx.top && yPx <= hit.boundsPx.bottom) {
            return hit.paraStartCp;
        }
    }
    return -1;
}

bool RichEditTextHost::handleChecklistMouseMessage(
    UINT msg, WPARAM, LPARAM lparam, LRESULT& outResult) {
    if (msg == WM_MOUSEMOVE) {
        const int32_t hitCp = hitTestChecklistParaCpPx(GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam));
        if (hitCp != hoveredChecklistParaCp) {
            hoveredChecklistParaCp = hitCp;
            triggerInvalidate();
        }
        return false;
    }
    if (msg == WM_SETCURSOR && hoveredChecklistParaCp >= 0) {
        ::SetCursor(::LoadCursorW(nullptr, IDC_HAND));
        outResult = TRUE;
        return true;
    }
    if (msg == WM_LBUTTONDOWN) {
        rebuildChecklistHitRects();
        const int32_t hitCp = hitTestChecklistParaCpPx(GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam));
        if (hitCp >= 0) {
            const auto current = queryParagraphChecklistKind(hitCp);
            const auto next = (current == ChecklistItemKind::Checked)
                ? ChecklistItemKind::Unchecked
                : ChecklistItemKind::Checked;
            const bool prevSuppress = suppressChangeNotify;
            suppressChangeNotify = true;
            applyParagraphChecklistKind(hitCp, hitCp, next);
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
    const bool ctrl = (::GetKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool alt = (::GetKeyState(VK_MENU) & 0x8000) != 0;
    const bool shift = (::GetKeyState(VK_SHIFT) & 0x8000) != 0;

    // Intercept Shift+Insert (rich-text paste bypass) and block RichEdit rich-formatting hotkeys
    // (Ctrl+B/I/U/E/R/J/M) so uncontrolled RTF styles never leak into plain Markdown notes.
    if (!ctrl && !alt && shift && wparam == VK_INSERT) {
        pastePlainTextOnly();
        outResult = 0;
        return true;
    }
    if (ctrl && !alt && !shift) {
        if (wparam == 'B' || wparam == 'I' || wparam == 'U'
            || wparam == 'E' || wparam == 'R' || wparam == 'J' || wparam == 'M') {
            outResult = 0;
            return true;
        }
    }

    if (wparam != VK_RETURN && wparam != VK_BACK) {
        return false;
    }
    auto doc = queryDoc(textServices.Get());
    if (!doc) {
        return false;
    }
    LRESULT unused = 0;
    CHARRANGE cr{0, 0};
    textServices->TxSendMessage(EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&cr), &unused);
    if (cr.cpMin != cr.cpMax) {
        return false;
    }

    LONG paraStart = 0;
    LONG paraEnd = 0;
    if (!queryHardParagraphBounds(doc.Get(), cr.cpMin, paraStart, paraEnd)) {
        return false;
    }
    if (queryParagraphChecklistKind(paraStart) == ChecklistItemKind::None) {
        return false;
    }

    // Only exit checklist on Backspace at TRUE hard-paragraph column 0 (never on wrapped line 2!),
    // or Enter on an empty hard paragraph (paraEnd - paraStart <= 1 when trailing '\r' exists).
    const LONG bodyChars = (paraEnd > paraStart) ? (paraEnd - paraStart) : 0;
    bool isEmptyPara = (bodyChars == 0);
    if (bodyChars == 1) {
        wchar_t ch[2]{};
        TEXTRANGEW tr{{paraStart, paraEnd}, ch};
        textServices->TxSendMessage(EM_GETTEXTRANGE, 0, reinterpret_cast<LPARAM>(&tr), &unused);
        isEmptyPara = (ch[0] == L'\r' || ch[0] == L'\n' || ch[0] == L'\0');
    }

    if ((wparam == VK_RETURN && isEmptyPara) || (wparam == VK_BACK && cr.cpMin == paraStart)) {
        const bool prevSuppress = suppressChangeNotify;
        suppressChangeNotify = true;
        applyParagraphChecklistKind(paraStart, paraEnd, ChecklistItemKind::None);
        suppressChangeNotify = prevSuppress;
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
    auto doc = queryDoc(textServices.Get());
    if (!textServices || !doc || imeComposing) {
        return;
    }
    LRESULT unused = 0;
    if (msg == WM_KEYDOWN && wparam == VK_RETURN) {
        CHARRANGE cr{0, 0};
        textServices->TxSendMessage(EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&cr), &unused);
        LONG paraStart = 0, paraEnd = 0;
        if (queryHardParagraphBounds(doc.Get(), cr.cpMin, paraStart, paraEnd)
            && queryParagraphChecklistKind(paraStart) == ChecklistItemKind::Checked) {
            const bool prevSuppress = suppressChangeNotify;
            suppressChangeNotify = true;
            applyParagraphChecklistKind(paraStart, paraEnd, ChecklistItemKind::Unchecked);
            suppressChangeNotify = prevSuppress;
            triggerInvalidate();
            if (!suppressChangeNotify && onTextChanged) {
                onTextChanged(serializeMarkdownUtf8());
            }
        }
    } else if (msg == WM_CHAR && wparam == static_cast<WPARAM>(L' ')) {
        CHARRANGE cr{0, 0};
        textServices->TxSendMessage(EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&cr), &unused);
        LONG paraStart = 0, paraEnd = 0;
        if (!queryHardParagraphBounds(doc.Get(), cr.cpMin, paraStart, paraEnd)) {
            return;
        }
        const LONG prefixLen = cr.cpMin - paraStart;
        if (prefixLen >= 3 && prefixLen <= 6
            && queryParagraphChecklistKind(paraStart) == ChecklistItemKind::None) {
            wchar_t buf[8]{};
            TEXTRANGEW tr{{paraStart, cr.cpMin}, buf};
            textServices->TxSendMessage(EM_GETTEXTRANGE, 0, reinterpret_cast<LPARAM>(&tr), &unused);
            const std::wstring_view typed(buf, static_cast<size_t>(prefixLen));
            if (typed == L"[] " || typed == L"[ ] " || typed == L"- [ ] ") {
                const bool prevSuppress = suppressChangeNotify;
                suppressChangeNotify = true;
                (void)doc->BeginEditCollection();
                CHARRANGE delCr{paraStart, cr.cpMin};
                textServices->TxSendMessage(EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&delCr), &unused);
                textServices->TxSendMessage(EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(L""), &unused);
                applyParagraphChecklistKind(paraStart, paraStart, ChecklistItemKind::Unchecked);
                (void)doc->EndEditCollection();
                suppressChangeNotify = prevSuppress;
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
    ComPtr<ID2D1SolidColorBrush>& brush,
    ComPtr<ID2D1StrokeStyle>& strokeStyle) {
    if (!textServices || d2dContext == nullptr) {
        return;
    }
    LRESULT curLineCount = 0;
    LRESULT curFirstVis = 0;
    textServices->TxSendMessage(EM_GETLINECOUNT, 0, 0, &curLineCount);
    textServices->TxSendMessage(EM_GETFIRSTVISIBLELINE, 0, 0, &curFirstVis);
    if (checklistGeometryDirty || curLineCount != lastChecklistLineCount || curFirstVis != lastChecklistFirstVis) {
        rebuildChecklistHitRects();
    }
    if (checklistHits.empty() && checklistStrikes.empty()) {
        return;
    }
    if (!brush) {
        (void)d2dContext->CreateSolidColorBrush(
            D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f), brush.GetAddressOf());
    }
    if (!strokeStyle) {
        ComPtr<ID2D1Factory> factory;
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

    // Continuous anti-aliased D2D strikethrough across all checked lines (uniform height for CJK + Latin).
    if (!checklistStrikes.empty()) {
        brush->SetColor(D2D1::ColorF(mutedR, mutedG, mutedB, 0.84f));
        const float strikeSw = std::max(1.0f, 1.15f * dpiScale * pxToRenderDip);
        for (const auto& seg : checklistStrikes) {
            const float sy = seg.yPx * pxToRenderDip;
            d2dContext->DrawLine(
                D2D1::Point2F(seg.x0Px * pxToRenderDip, sy),
                D2D1::Point2F(seg.x1Px * pxToRenderDip, sy),
                brush.Get(), strikeSw, strokeStyle.Get());
        }
    }

    for (const auto& hit : checklistHits) {
        const float cx = hit.centerXPx * pxToRenderDip;
        const float cy = hit.centerYPx * pxToRenderDip;
        const float r = hit.radiusPx * pxToRenderDip;
        const bool hovered = (hit.paraStartCp == hoveredChecklistParaCp);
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
