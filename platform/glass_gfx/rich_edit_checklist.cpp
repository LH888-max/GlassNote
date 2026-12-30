#include "glass_gfx/rich_edit_host_internal.h"

#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <string>
#include <string_view>
#include <vector>

namespace gn::gfx::detail {

namespace {

struct ParsedLine {
    ChecklistItemKind kind = ChecklistItemKind::None;
    std::string bodyUtf8;
};

[[nodiscard]] bool startsWithSv(std::string_view s, std::string_view prefix) noexcept {
    return s.size() >= prefix.size() && s.substr(0, prefix.size()) == prefix;
}

[[nodiscard]] std::vector<ParsedLine> parseMarkdownLines(std::string_view utf8) {
    std::vector<ParsedLine> lines;
    size_t pos = 0;
    for (;;) {
        const size_t nl = utf8.find('\n', pos);
        const bool hasNl = (nl != std::string_view::npos);
        size_t end = hasNl ? nl : utf8.size();
        if (end > pos && utf8[end - 1u] == '\r') {
            --end;
        }
        const std::string_view raw = utf8.substr(pos, end - pos);
        ParsedLine pl{};
        if (startsWithSv(raw, "- [ ] ")) {
            pl.kind = ChecklistItemKind::Unchecked;
            pl.bodyUtf8 = std::string(raw.substr(6));
        } else if (startsWithSv(raw, "- [x] ") || startsWithSv(raw, "- [X] ")) {
            pl.kind = ChecklistItemKind::Checked;
            pl.bodyUtf8 = std::string(raw.substr(6));
        } else if (startsWithSv(raw, "[ ] ")) {
            pl.kind = ChecklistItemKind::Unchecked;
            pl.bodyUtf8 = std::string(raw.substr(4));
        } else if (startsWithSv(raw, "[x] ") || startsWithSv(raw, "[X] ")) {
            pl.kind = ChecklistItemKind::Checked;
            pl.bodyUtf8 = std::string(raw.substr(4));
        } else {
            pl.kind = ChecklistItemKind::None;
            pl.bodyUtf8 = std::string(raw);
        }
        lines.push_back(std::move(pl));
        if (!hasNl) {
            break;
        }
        pos = nl + 1u;
    }
    return lines;
}

struct SavedSelection final {
    ITextServices2* ts = nullptr;
    CHARRANGE cr{0, 0};

    explicit SavedSelection(ITextServices2* services) : ts(services) {
        if (ts != nullptr) {
            LRESULT unused = 0;
            ts->TxSendMessage(EM_HIDESELECTION, TRUE, 0, &unused);
            ts->TxSendMessage(EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&cr), &unused);
        }
    }
    ~SavedSelection() {
        if (ts != nullptr) {
            LRESULT unused = 0;
            ts->TxSendMessage(EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&cr), &unused);
            ts->TxSendMessage(EM_HIDESELECTION, FALSE, 0, &unused);
        }
    }
    SavedSelection(const SavedSelection&) = delete;
    SavedSelection& operator=(const SavedSelection&) = delete;
};

struct ScopedUndoGroup final {
    Microsoft::WRL::ComPtr<ITextDocument> doc;

    explicit ScopedUndoGroup(ITextServices2* ts) {
        if (ts != nullptr && SUCCEEDED(ts->QueryInterface(__uuidof(ITextDocument),
                reinterpret_cast<void**>(doc.GetAddressOf()))) && doc) {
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
    const auto lines = parseMarkdownLines(utf8);
    bool anyChecklist = false;
    std::string plainJoined;
    plainJoined.reserve(utf8.size());
    for (size_t i = 0; i < lines.size(); ++i) {
        if (lines[i].kind != ChecklistItemKind::None) {
            anyChecklist = true;
        }
        plainJoined.append(lines[i].bodyUtf8);
        if (i + 1u < lines.size()) {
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

    // Reset full document formatting to clean baseline first.
    {
        CHARRANGE allCr{0, -1};
        textServices->TxSendMessage(EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&allCr), &unused);
        PARAFORMAT2 pf = paraFormat;
        pf.cbSize = sizeof(pf);
        pf.dwMask = PFM_STARTINDENT | PFM_OFFSET | PFM_ALIGNMENT | PFM_LINESPACING;
        pf.dxStartIndent = 0;
        pf.dxOffset = 0;
        textServices->TxSendMessage(EM_SETPARAFORMAT, 0, reinterpret_cast<LPARAM>(&pf), &unused);

        CHARFORMAT2W cf = charFormat;
        cf.cbSize = sizeof(cf);
        cf.dwMask = CFM_FACE | CFM_SIZE | CFM_COLOR | CFM_WEIGHT | CFM_CHARSET | CFM_STRIKEOUT;
        cf.dwEffects &= ~(CFE_AUTOCOLOR | CFE_STRIKEOUT);
        cf.crTextColor = textColorRef;
        textServices->TxSendMessage(EM_SETCHARFORMAT, SCF_ALL, reinterpret_cast<LPARAM>(&cf), &unused);
    }

    if (anyChecklist) {
        for (size_t i = 0; i < lines.size(); ++i) {
            if (lines[i].kind != ChecklistItemKind::None) {
                applyLineChecklistKind(static_cast<int32_t>(i), lines[i].kind);
            }
        }
    }

    CHARRANGE endCr{0, 0};
    textServices->TxSendMessage(EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&endCr), &unused);
    textServices->TxSendMessage(EM_EMPTYUNDOBUFFER, 0, 0, &unused);
    suppressChangeNotify = false;
    rebuildChecklistHitRects();
    triggerInvalidate();
}

ChecklistItemKind RichEditTextHost::queryLineChecklistKind(int32_t lineIndex) const {
    if (!textServices || lineIndex < 0) {
        return ChecklistItemKind::None;
    }
    LRESULT charIdx = -1;
    textServices->TxSendMessage(EM_LINEINDEX, static_cast<WPARAM>(lineIndex), 0, &charIdx);
    if (charIdx < 0) {
        return ChecklistItemKind::None;
    }
    SavedSelection saved(textServices.Get());
    CHARRANGE cr{static_cast<LONG>(charIdx), static_cast<LONG>(charIdx)};
    LRESULT unused = 0;
    textServices->TxSendMessage(EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&cr), &unused);
    PARAFORMAT2 pf{};
    pf.cbSize = sizeof(pf);
    textServices->TxSendMessage(EM_GETPARAFORMAT, 0, reinterpret_cast<LPARAM>(&pf), &unused);
    if (pf.dxStartIndent >= kChecklistIndentTwips / 2) {
        return (pf.dxOffset >= kChecklistCheckedOffsetTwips)
            ? ChecklistItemKind::Checked
            : ChecklistItemKind::Unchecked;
    }
    return ChecklistItemKind::None;
}

void RichEditTextHost::applyLineChecklistKind(int32_t lineIndex, ChecklistItemKind kind) {
    if (!textServices || lineIndex < 0) {
        return;
    }
    LRESULT charIdx = -1;
    LRESULT lineLen = 0;
    textServices->TxSendMessage(EM_LINEINDEX, static_cast<WPARAM>(lineIndex), 0, &charIdx);
    if (charIdx < 0) {
        return;
    }
    textServices->TxSendMessage(EM_LINELENGTH, static_cast<WPARAM>(charIdx), 0, &lineLen);

    SavedSelection saved(textServices.Get());
    ScopedUndoGroup undoGroup(textServices.Get());
    CHARRANGE lineCr{static_cast<LONG>(charIdx), static_cast<LONG>(charIdx + std::max<LRESULT>(0, lineLen))};
    LRESULT unused = 0;
    textServices->TxSendMessage(EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&lineCr), &unused);

    PARAFORMAT2 pf{};
    pf.cbSize = sizeof(pf);
    pf.dwMask = PFM_STARTINDENT | PFM_OFFSET;
    if (kind == ChecklistItemKind::None) {
        pf.dxStartIndent = 0;
        pf.dxOffset = 0;
    } else {
        pf.dxStartIndent = kChecklistIndentTwips;
        pf.dxOffset = (kind == ChecklistItemKind::Checked) ? kChecklistCheckedOffsetTwips : 0;
    }
    textServices->TxSendMessage(EM_SETPARAFORMAT, 0, reinterpret_cast<LPARAM>(&pf), &unused);

    CHARFORMAT2W cf{};
    cf.cbSize = sizeof(cf);
    cf.dwMask = CFM_COLOR | CFM_STRIKEOUT;
    cf.dwEffects = (kind == ChecklistItemKind::Checked) ? CFE_STRIKEOUT : 0u;
    cf.crTextColor = (kind == ChecklistItemKind::Checked) ? mutedTextColorRef : textColorRef;
    textServices->TxSendMessage(EM_SETCHARFORMAT, SCF_SELECTION, reinterpret_cast<LPARAM>(&cf), &unused);
}

void RichEditTextHost::refreshChecklistColors() {
    if (!textServices) {
        return;
    }
    const bool prevSuppress = suppressChangeNotify;
    suppressChangeNotify = true;
    LRESULT lineCount = 0;
    textServices->TxSendMessage(EM_GETLINECOUNT, 0, 0, &lineCount);
    SavedSelection saved(textServices.Get());
    LRESULT unused = 0;
    for (LRESULT i = 0; i < lineCount; ++i) {
        LRESULT charIdx = -1;
        LRESULT lineLen = 0;
        textServices->TxSendMessage(EM_LINEINDEX, static_cast<WPARAM>(i), 0, &charIdx);
        if (charIdx < 0) continue;
        textServices->TxSendMessage(EM_LINELENGTH, static_cast<WPARAM>(charIdx), 0, &lineLen);

        CHARRANGE lineCr{static_cast<LONG>(charIdx), static_cast<LONG>(charIdx + std::max<LRESULT>(0, lineLen))};
        textServices->TxSendMessage(EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&lineCr), &unused);
        PARAFORMAT2 pf{};
        pf.cbSize = sizeof(pf);
        textServices->TxSendMessage(EM_GETPARAFORMAT, 0, reinterpret_cast<LPARAM>(&pf), &unused);
        const bool isChecked = (pf.dxStartIndent >= kChecklistIndentTwips / 2)
            && (pf.dxOffset >= kChecklistCheckedOffsetTwips);

        CHARFORMAT2W cf{};
        cf.cbSize = sizeof(cf);
        cf.dwMask = CFM_COLOR | CFM_STRIKEOUT;
        cf.dwEffects = isChecked ? CFE_STRIKEOUT : 0u;
        cf.crTextColor = isChecked ? mutedTextColorRef : textColorRef;
        textServices->TxSendMessage(EM_SETCHARFORMAT, SCF_SELECTION, reinterpret_cast<LPARAM>(&cf), &unused);
    }
    suppressChangeNotify = prevSuppress;
}

std::string RichEditTextHost::serializeMarkdownUtf8() const {
    if (!textServices) {
        return {};
    }
    const std::string raw = readCurrentTextUtf8();
    LRESULT lineCount = 0;
    textServices->TxSendMessage(EM_GETLINECOUNT, 0, 0, &lineCount);
    if (lineCount <= 0) {
        return raw;
    }

    // Read paragraph kinds once per hard paragraph (note: EM_GETLINECOUNT counts visual wrapped lines,
    // so only emit prefix at hard paragraph starts: line 0 or lines preceded by '\r'/'\n'!).
    SavedSelection saved(textServices.Get());
    LRESULT unused = 0;

    std::vector<ChecklistItemKind> paraKinds;
    const std::wstring wideRaw = utf8ToWide(raw);
    // Split wideRaw on '\n' (since readCurrentTextUtf8 already normalized to CRLF or LF).
    // Also map each hard paragraph to its character index in RichEdit (RichEdit internally uses '\r' per para).
    LONG richOffset = 0;
    std::string out;
    out.reserve(raw.size() + 32u);
    const std::string_view eol = (lineEndingStyle == LineEndingStyle::Lf) ? "\n" : "\r\n";

    size_t pos = 0;
    for (;;) {
        const size_t nl = raw.find('\n', pos);
        const bool hasNl = (nl != std::string::npos);
        size_t end = hasNl ? nl : raw.size();
        if (end > pos && raw[end - 1u] == '\r') {
            --end;
        }
        const std::string_view lineUtf8 = std::string_view(raw).substr(pos, end - pos);
        const std::wstring lineWide = utf8ToWide(lineUtf8);

        CHARRANGE probe{richOffset, richOffset};
        textServices->TxSendMessage(EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&probe), &unused);
        PARAFORMAT2 pf{};
        pf.cbSize = sizeof(pf);
        textServices->TxSendMessage(EM_GETPARAFORMAT, 0, reinterpret_cast<LPARAM>(&pf), &unused);
        if (pf.dxStartIndent >= kChecklistIndentTwips / 2) {
            out.append((pf.dxOffset >= kChecklistCheckedOffsetTwips) ? "- [x] " : "- [ ] ");
        }
        out.append(lineUtf8);
        if (!hasNl) {
            break;
        }
        out.append(eol);
        richOffset += static_cast<LONG>(lineWide.size()) + 1; // +1 for RichEdit's single '\r' paragraph break
        pos = nl + 1u;
    }
    return out;
}

void RichEditTextHost::toggleChecklistOnSelection() {
    if (!textServices) {
        return;
    }
    LRESULT unused = 0;
    CHARRANGE cr{0, 0};
    textServices->TxSendMessage(EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&cr), &unused);
    LRESULT startLine = 0;
    LRESULT endLine = 0;
    textServices->TxSendMessage(EM_EXLINEFROMCHAR, 0, static_cast<LPARAM>(cr.cpMin), &startLine);
    textServices->TxSendMessage(EM_EXLINEFROMCHAR, 0, static_cast<LPARAM>(cr.cpMax), &endLine);
    if (endLine < startLine) endLine = startLine;

    bool allChecklist = true;
    for (LRESULT i = startLine; i <= endLine; ++i) {
        if (queryLineChecklistKind(static_cast<int32_t>(i)) == ChecklistItemKind::None) {
            allChecklist = false;
            break;
        }
    }
    const ChecklistItemKind targetKind = allChecklist
        ? ChecklistItemKind::None
        : ChecklistItemKind::Unchecked;

    const bool prevSuppress = suppressChangeNotify;
    suppressChangeNotify = true;
    {
        ScopedUndoGroup undoGroup(textServices.Get());
        for (LRESULT i = startLine; i <= endLine; ++i) {
            applyLineChecklistKind(static_cast<int32_t>(i), targetKind);
        }
    }
    suppressChangeNotify = prevSuppress;

    rebuildChecklistHitRects();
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
    LRESULT line = 0;
    textServices->TxSendMessage(EM_EXLINEFROMCHAR, 0, static_cast<LPARAM>(cr.cpMin), &line);
    return queryLineChecklistKind(static_cast<int32_t>(line)) != ChecklistItemKind::None;
}

bool RichEditTextHost::isSelectionInMonospace() const {
    if (!textServices) return false;
    CHARFORMAT2W cf{};
    cf.cbSize = sizeof(cf);
    LRESULT unused = 0;
    textServices->TxSendMessage(EM_GETCHARFORMAT, SCF_SELECTION, reinterpret_cast<LPARAM>(&cf), &unused);
    return std::wcsstr(cf.szFaceName, L"Mono") != nullptr
        || std::wcsstr(cf.szFaceName, L"Consolas") != nullptr;
}

void RichEditTextHost::toggleMonospaceOnSelection() {
    if (!textServices) return;
    LRESULT unused = 0;
    const bool currentlyMono = isSelectionInMonospace();
    CHARRANGE cr{0, 0};
    textServices->TxSendMessage(EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&cr), &unused);
    SavedSelection saved(textServices.Get());
    if (cr.cpMin == cr.cpMax) {
        LRESULT line = 0;
        textServices->TxSendMessage(EM_EXLINEFROMCHAR, 0, static_cast<LPARAM>(cr.cpMin), &line);
        LRESULT lineStart = 0;
        LRESULT lineLen = 0;
        textServices->TxSendMessage(EM_LINEINDEX, static_cast<WPARAM>(line), 0, &lineStart);
        textServices->TxSendMessage(EM_LINELENGTH, static_cast<WPARAM>(lineStart), 0, &lineLen);
        CHARRANGE lineCr{static_cast<LONG>(lineStart), static_cast<LONG>(lineStart + lineLen)};
        textServices->TxSendMessage(EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&lineCr), &unused);
    }

    CHARFORMAT2W cf{};
    cf.cbSize = sizeof(cf);
    cf.dwMask = CFM_FACE;
    if (currentlyMono) {
        ::wcsncpy_s(cf.szFaceName, LF_FACESIZE, charFormat.szFaceName, _TRUNCATE);
    } else {
        ::wcsncpy_s(cf.szFaceName, LF_FACESIZE, L"Cascadia Mono", _TRUNCATE);
    }
    textServices->TxSendMessage(EM_SETCHARFORMAT, SCF_SELECTION, reinterpret_cast<LPARAM>(&cf), &unused);
    triggerInvalidate();
}

} // namespace gn::gfx::detail
