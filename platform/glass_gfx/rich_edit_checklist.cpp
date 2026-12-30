#include "glass_gfx/rich_edit_host_internal.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>
#include <vector>

namespace gn::gfx::detail {

namespace {

using Microsoft::WRL::ComPtr;

struct ParsedParagraph {
    ChecklistItemKind kind = ChecklistItemKind::None;
    std::string bodyUtf8;
};

[[nodiscard]] bool startsWithSv(std::string_view s, std::string_view prefix) noexcept {
    return s.size() >= prefix.size() && s.substr(0, prefix.size()) == prefix;
}

// Splits on CRLF, LF, AND standalone CR so paragraph indices always match MSFTEDIT 1:1.
[[nodiscard]] std::vector<ParsedParagraph> parseMarkdownParagraphs(std::string_view utf8) {
    std::vector<ParsedParagraph> out;
    size_t pos = 0;
    for (;;) {
        size_t end = pos;
        while (end < utf8.size() && utf8[end] != '\n' && utf8[end] != '\r') {
            ++end;
        }
        const std::string_view raw = utf8.substr(pos, end - pos);
        ParsedParagraph pp{};
        if (startsWithSv(raw, "- [ ] ")) {
            pp.kind = ChecklistItemKind::Unchecked;
            pp.bodyUtf8 = std::string(raw.substr(6));
        } else if (startsWithSv(raw, "- [x] ") || startsWithSv(raw, "- [X] ")) {
            pp.kind = ChecklistItemKind::Checked;
            pp.bodyUtf8 = std::string(raw.substr(6));
        } else if (startsWithSv(raw, "[ ] ")) {
            pp.kind = ChecklistItemKind::Unchecked;
            pp.bodyUtf8 = std::string(raw.substr(4));
        } else if (startsWithSv(raw, "[x] ") || startsWithSv(raw, "[X] ")) {
            pp.kind = ChecklistItemKind::Checked;
            pp.bodyUtf8 = std::string(raw.substr(4));
        } else {
            pp.kind = ChecklistItemKind::None;
            pp.bodyUtf8 = std::string(raw);
        }
        out.push_back(std::move(pp));

        if (end >= utf8.size()) {
            break;
        }
        if (utf8[end] == '\r' && (end + 1u) < utf8.size() && utf8[end + 1u] == '\n') {
            pos = end + 2u;
        } else {
            pos = end + 1u;
        }
    }
    return out;
}

[[nodiscard]] ComPtr<ITextDocument> queryTextDocument(ITextServices2* ts) noexcept {
    ComPtr<ITextDocument> doc;
    if (ts != nullptr) {
        (void)ts->QueryInterface(__uuidof(ITextDocument), reinterpret_cast<void**>(doc.GetAddressOf()));
    }
    return doc;
}

[[nodiscard]] ChecklistItemKind classifyParaIndents(float leftPt, float firstLinePt) noexcept {
    if (leftPt >= kChecklistIndentPt * 0.5f) {
        return (std::fabs(firstLinePt) >= kChecklistCheckedDeltaPt * 0.4f)
            ? ChecklistItemKind::Checked
            : ChecklistItemKind::Unchecked;
    }
    return ChecklistItemKind::None;
}

struct ScopedUndoGroup final {
    ComPtr<ITextDocument> doc;

    explicit ScopedUndoGroup(ITextDocument* textDoc) : doc(textDoc) {
        if (doc) {
            (void)doc->BeginEditCollection();
        }
    }
    ~ScopedUndoGroup() {
        if (doc) {
            (void)doc->EndEditCollection();
        }
    }
    ScopedUndoGroup(const ScopedUndoGroup&) = delete;
    ScopedUndoGroup& operator=(const ScopedUndoGroup&) = delete;
};

} // namespace

void RichEditTextHost::loadMarkdownUtf8(std::string_view utf8) {
    if (!textServices) {
        return;
    }
    const auto paras = parseMarkdownParagraphs(utf8);
    bool anyChecklist = false;
    std::string plainJoined;
    plainJoined.reserve(utf8.size());
    std::vector<std::pair<LONG, LONG>> paraRanges;
    paraRanges.reserve(paras.size());

    LONG runningUtf16 = 0;
    for (size_t i = 0; i < paras.size(); ++i) {
        if (paras[i].kind != ChecklistItemKind::None) {
            anyChecklist = true;
        }
        const std::wstring bodyW = utf8ToWide(paras[i].bodyUtf8);
        const LONG startCp = runningUtf16;
        const LONG endCp = startCp + static_cast<LONG>(bodyW.size());
        paraRanges.push_back({startCp, endCp});
        runningUtf16 = endCp + 1; // +1 for RichEdit's single '\r' paragraph delimiter

        plainJoined.append(paras[i].bodyUtf8);
        if (i + 1u < paras.size()) {
            plainJoined.append("\r\n");
        }
    }

    const std::wstring wide = utf8ToWide(plainJoined);
    suppressChangeNotify = true;
    SETTEXTEX st{};
    st.flags = ST_DEFAULT | ST_NEWCHARS;
    st.codepage = 1200;
    LRESULT unused = 0;
    textServices->TxSendMessage(
        EM_SETTEXTEX, reinterpret_cast<WPARAM>(&st), reinterpret_cast<LPARAM>(wide.c_str()), &unused);

    // Reset full document formatting via TOM (zero selection churn; keep host default 1.1x line spacing).
    if (auto doc = queryTextDocument(textServices.Get())) {
        ComPtr<ITextRange> allRange;
        if (SUCCEEDED(doc->Range(0, static_cast<LONG>(wide.size()) + 1, allRange.GetAddressOf())) && allRange) {
            ComPtr<ITextPara> para;
            if (SUCCEEDED(allRange->GetPara(para.GetAddressOf())) && para) {
                (void)para->SetIndents(0.0f, 0.0f, 0.0f);
            }
            ComPtr<ITextFont> font;
            if (SUCCEEDED(allRange->GetFont(font.GetAddressOf())) && font) {
                (void)font->SetStrikeThrough(tomFalse);
                (void)font->SetForeColor(static_cast<LONG>(textColorRef));
            }
        }
    }

    if (anyChecklist) {
        for (size_t i = 0; i < paras.size(); ++i) {
            if (paras[i].kind != ChecklistItemKind::None) {
                applyParagraphChecklistKind(paraRanges[i].first, paraRanges[i].second, paras[i].kind);
            }
        }
    }

    CHARRANGE homeCr{0, 0};
    textServices->TxSendMessage(EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&homeCr), &unused);
    textServices->TxSendMessage(EM_EMPTYUNDOBUFFER, 0, 0, &unused);
    suppressChangeNotify = false;
    checklistGeometryDirty = true;
    triggerInvalidate();
}

ChecklistItemKind RichEditTextHost::queryParagraphChecklistKind(LONG cp) const {
    auto doc = queryTextDocument(textServices.Get());
    if (!doc) {
        return ChecklistItemKind::None;
    }
    ComPtr<ITextRange> range;
    if (FAILED(doc->Range(cp, cp, range.GetAddressOf())) || !range) {
        return ChecklistItemKind::None;
    }
    ComPtr<ITextPara> para;
    if (FAILED(range->GetPara(para.GetAddressOf())) || !para) {
        return ChecklistItemKind::None;
    }
    float leftPt = 0.0f;
    float firstPt = 0.0f;
    (void)para->GetLeftIndent(&leftPt);
    (void)para->GetFirstLineIndent(&firstPt);
    return classifyParaIndents(leftPt, firstPt);
}

void RichEditTextHost::applyParagraphChecklistKind(LONG paraStartCp, LONG paraEndCp, ChecklistItemKind kind) {
    auto doc = queryTextDocument(textServices.Get());
    if (!doc) {
        return;
    }
    ComPtr<ITextRange> range;
    // Include paragraph content; expand to full hard paragraph if paraEndCp <= paraStartCp.
    if (FAILED(doc->Range(paraStartCp, std::max(paraStartCp, paraEndCp), range.GetAddressOf())) || !range) {
        return;
    }
    (void)range->Expand(tomParagraph, nullptr);

    ScopedUndoGroup undoGroup(doc.Get());
    ComPtr<ITextPara> para;
    if (SUCCEEDED(range->GetPara(para.GetAddressOf())) && para) {
        if (kind == ChecklistItemKind::None) {
            (void)para->SetIndents(0.0f, 0.0f, 0.0f);
        } else if (kind == ChecklistItemKind::Unchecked) {
            (void)para->SetIndents(0.0f, kChecklistIndentPt, 0.0f);
        } else {
            (void)para->SetIndents(
                -kChecklistCheckedDeltaPt,
                kChecklistIndentPt + kChecklistCheckedDeltaPt,
                0.0f);
        }
    }
    ComPtr<ITextFont> font;
    if (SUCCEEDED(range->GetFont(font.GetAddressOf())) && font) {
        // Strikethrough is drawn continuously via Direct2D in drawChecklistBoxesD2D() to avoid
        // MSFTEDIT TxDrawD2D's mixed CJK/Latin font-fallback strikeout gap and vertical jog.
        (void)font->SetStrikeThrough(tomFalse);
        (void)font->SetForeColor(static_cast<LONG>(
            kind == ChecklistItemKind::Checked ? mutedTextColorRef : textColorRef));
    }
    checklistGeometryDirty = true;
}

void RichEditTextHost::refreshChecklistColors() {
    auto doc = queryTextDocument(textServices.Get());
    if (!doc) {
        return;
    }
    const bool prevSuppress = suppressChangeNotify;
    suppressChangeNotify = true;

    ComPtr<ITextRange> range;
    if (SUCCEEDED(doc->Range(0, 0, range.GetAddressOf())) && range) {
        LONG prevStart = -1;
        for (;;) {
            (void)range->Expand(tomParagraph, nullptr);
            LONG curStart = 0;
            LONG curEnd = 0;
            (void)range->GetStart(&curStart);
            (void)range->GetEnd(&curEnd);
            if (curStart == prevStart) {
                break;
            }
            prevStart = curStart;

            ComPtr<ITextPara> para;
            float leftPt = 0.0f;
            float firstPt = 0.0f;
            if (SUCCEEDED(range->GetPara(para.GetAddressOf())) && para) {
                (void)para->GetLeftIndent(&leftPt);
                (void)para->GetFirstLineIndent(&firstPt);
            }
            const bool isChecked = (classifyParaIndents(leftPt, firstPt) == ChecklistItemKind::Checked);
            ComPtr<ITextFont> font;
            if (SUCCEEDED(range->GetFont(font.GetAddressOf())) && font) {
                (void)font->SetStrikeThrough(tomFalse);
                (void)font->SetForeColor(static_cast<LONG>(isChecked ? mutedTextColorRef : textColorRef));
            }
            LONG moved = 0;
            if (FAILED(range->Collapse(tomEnd)) || FAILED(range->Move(tomCharacter, 0, &moved))) {
                break;
            }
            // Check if there is a next paragraph.
            LONG nextStart = 0;
            (void)range->GetStart(&nextStart);
            if (nextStart <= curStart) {
                break;
            }
        }
    }
    suppressChangeNotify = prevSuppress;
}

std::string RichEditTextHost::serializeMarkdownUtf8() const {
    if (!textServices) {
        return {};
    }
    const std::string raw = readCurrentTextUtf8();
    auto doc = queryTextDocument(textServices.Get());
    if (!doc) {
        return raw;
    }

    // Walk hard paragraphs 100% read-only via TOM (ZERO EM_EXSETSEL / ZERO IME disruption).
    std::string out;
    out.reserve(raw.size() + 32u);
    const std::string_view eol = (lineEndingStyle == LineEndingStyle::Lf) ? "\n" : "\r\n";

    LONG richOffset = 0;
    size_t pos = 0;
    for (;;) {
        size_t end = pos;
        while (end < raw.size() && raw[end] != '\n' && raw[end] != '\r') {
            ++end;
        }
        const std::string_view lineUtf8 = std::string_view(raw).substr(pos, end - pos);
        const std::wstring lineWide = utf8ToWide(lineUtf8);

        const ChecklistItemKind kind = queryParagraphChecklistKind(richOffset);
        if (kind == ChecklistItemKind::Checked) {
            out.append("- [x] ");
        } else if (kind == ChecklistItemKind::Unchecked) {
            out.append("- [ ] ");
        }
        out.append(lineUtf8);

        if (end >= raw.size()) {
            break;
        }
        out.append(eol);
        richOffset += static_cast<LONG>(lineWide.size()) + 1;
        if (raw[end] == '\r' && (end + 1u) < raw.size() && raw[end + 1u] == '\n') {
            pos = end + 2u;
        } else {
            pos = end + 1u;
        }
    }
    return out;
}

void RichEditTextHost::toggleChecklistOnSelection() {
    auto doc = queryTextDocument(textServices.Get());
    if (!textServices || !doc) {
        return;
    }
    LRESULT unused = 0;
    CHARRANGE cr{0, 0};
    textServices->TxSendMessage(EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&cr), &unused);

    // Collect all hard paragraphs overlapping [cr.cpMin, cr.cpMax].
    std::vector<std::pair<LONG, LONG>> paras;
    ComPtr<ITextRange> probe;
    if (SUCCEEDED(doc->Range(cr.cpMin, cr.cpMin, probe.GetAddressOf())) && probe) {
        LONG prevStart = -1;
        for (;;) {
            (void)probe->Expand(tomParagraph, nullptr);
            LONG s = 0, e = 0;
            (void)probe->GetStart(&s);
            (void)probe->GetEnd(&e);
            if (s == prevStart) break;
            prevStart = s;
            paras.push_back({s, e});
            if (e > cr.cpMax) break;
            if (FAILED(probe->Collapse(tomEnd))) break;
            LONG ns = 0;
            (void)probe->GetStart(&ns);
            if (ns <= s || ns > cr.cpMax) break;
        }
    }
    if (paras.empty()) {
        return;
    }

    bool allChecklist = true;
    for (const auto& [s, _] : paras) {
        if (queryParagraphChecklistKind(s) == ChecklistItemKind::None) {
            allChecklist = false;
            break;
        }
    }
    const ChecklistItemKind target = allChecklist ? ChecklistItemKind::None : ChecklistItemKind::Unchecked;

    const bool prevSuppress = suppressChangeNotify;
    suppressChangeNotify = true;
    {
        ScopedUndoGroup undoGroup(doc.Get());
        for (const auto& [s, e] : paras) {
            applyParagraphChecklistKind(s, e, target);
        }
    }
    suppressChangeNotify = prevSuppress;

    triggerInvalidate();
    if (!suppressChangeNotify && onTextChanged) {
        onTextChanged(serializeMarkdownUtf8());
    }
}

bool RichEditTextHost::isSelectionInChecklist() const {
    if (!textServices) return false;
    LRESULT unused = 0;
    CHARRANGE cr{0, 0};
    textServices->TxSendMessage(EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&cr), &unused);
    return queryParagraphChecklistKind(cr.cpMin) != ChecklistItemKind::None;
}

bool RichEditTextHost::isSelectionInMonospace() const {
    const std::string text = serializeMarkdownUtf8();
    if (text.size() < 6) return false;
    const bool starts = startsWithSv(text, "```\n") || startsWithSv(text, "```\r\n");
    const bool ends = (text.size() >= 4 && text.substr(text.size() - 4) == "\n```")
        || (text.size() >= 5 && text.substr(text.size() - 5) == "\r\n```");
    return starts && ends;
}

void RichEditTextHost::toggleMonospaceOnSelection() {
    auto doc = queryTextDocument(textServices.Get());
    if (!textServices || !doc) return;

    const std::string current = serializeMarkdownUtf8();
    const std::string_view eol = (lineEndingStyle == LineEndingStyle::Lf) ? "\n" : "\r\n";
    const bool unwrapping = isSelectionInMonospace();
    std::string updated;
    if (unwrapping) {
        const size_t head = startsWithSv(current, "```\r\n") ? 5u : 4u;
        const size_t tail = (current.size() >= 5 && current.substr(current.size() - 5) == "\r\n```") ? 5u : 4u;
        if (head + tail <= current.size()) {
            updated = current.substr(head, current.size() - head - tail);
        }
    } else {
        updated.reserve(current.size() + 12u);
        updated.append("```").append(eol).append(current).append(eol).append("```");
    }

    const bool prevSuppress = suppressChangeNotify;
    suppressChangeNotify = true;
    {
        ScopedUndoGroup undoGroup(doc.Get());
        LRESULT unused = 0;
        if (unwrapping) {
            // Re-parse unwrapped content so checklist items restore their interactive checkboxes cleanly.
            const auto paras = parseMarkdownParagraphs(updated);
            std::string plainJoined;
            plainJoined.reserve(updated.size());
            std::vector<std::pair<LONG, LONG>> paraRanges;
            paraRanges.reserve(paras.size());
            LONG runningUtf16 = 0;
            for (size_t i = 0; i < paras.size(); ++i) {
                const std::wstring bodyW = utf8ToWide(paras[i].bodyUtf8);
                const LONG startCp = runningUtf16;
                const LONG endCp = startCp + static_cast<LONG>(bodyW.size());
                paraRanges.push_back({startCp, endCp});
                runningUtf16 = endCp + 1;
                plainJoined.append(paras[i].bodyUtf8);
                if (i + 1u < paras.size()) {
                    plainJoined.append("\r\n");
                }
            }
            const std::wstring widePlain = utf8ToWide(plainJoined);
            CHARRANGE allCr{0, -1};
            textServices->TxSendMessage(EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&allCr), &unused);
            textServices->TxSendMessage(EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(widePlain.c_str()), &unused);
            ComPtr<ITextRange> allRange;
            if (SUCCEEDED(doc->Range(0, static_cast<LONG>(widePlain.size()) + 1, allRange.GetAddressOf())) && allRange) {
                ComPtr<ITextPara> para;
                if (SUCCEEDED(allRange->GetPara(para.GetAddressOf())) && para) {
                    (void)para->SetIndents(0.0f, 0.0f, 0.0f);
                }
                ComPtr<ITextFont> font;
                if (SUCCEEDED(allRange->GetFont(font.GetAddressOf())) && font) {
                    (void)font->SetStrikeThrough(tomFalse);
                    (void)font->SetForeColor(static_cast<LONG>(textColorRef));
                }
            }
            for (size_t i = 0; i < paras.size(); ++i) {
                if (paras[i].kind != ChecklistItemKind::None) {
                    applyParagraphChecklistKind(paraRanges[i].first, paraRanges[i].second, paras[i].kind);
                }
            }
        } else {
            // Reset all paragraph indents to 0 so checklist indent on line 0 is never inherited by code fence lines.
            const std::wstring wide = utf8ToWide(updated);
            CHARRANGE allCr{0, -1};
            textServices->TxSendMessage(EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&allCr), &unused);
            textServices->TxSendMessage(EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(wide.c_str()), &unused);
            ComPtr<ITextRange> allRange;
            if (SUCCEEDED(doc->Range(0, static_cast<LONG>(wide.size()) + 1, allRange.GetAddressOf())) && allRange) {
                ComPtr<ITextPara> para;
                if (SUCCEEDED(allRange->GetPara(para.GetAddressOf())) && para) {
                    (void)para->SetIndents(0.0f, 0.0f, 0.0f);
                }
                ComPtr<ITextFont> font;
                if (SUCCEEDED(allRange->GetFont(font.GetAddressOf())) && font) {
                    (void)font->SetStrikeThrough(tomFalse);
                    (void)font->SetForeColor(static_cast<LONG>(textColorRef));
                }
            }
        }
        CHARRANGE homeCr{0, 0};
        textServices->TxSendMessage(EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&homeCr), &unused);
    }
    suppressChangeNotify = prevSuppress;

    triggerInvalidate();
    if (!suppressChangeNotify && onTextChanged) {
        onTextChanged(serializeMarkdownUtf8());
    }
}

} // namespace gn::gfx::detail
