#include "panels/archive_panel_controller.h"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace gn::ui::panels {

namespace {

constexpr uint32_t kVkBack = 0x08u;
constexpr uint32_t kVkTab = 0x09u;
constexpr uint32_t kVkReturn = 0x0Du;
constexpr uint32_t kVkEscape = 0x1Bu;
constexpr uint32_t kVkPrior = 0x21u;
constexpr uint32_t kVkNext = 0x22u;
constexpr uint32_t kVkLeft = 0x25u;
constexpr uint32_t kVkUp = 0x26u;
constexpr uint32_t kVkRight = 0x27u;
constexpr uint32_t kVkDown = 0x28u;

constexpr float kPadDip = 14.0f;
constexpr float kScrollbarSpaceDip = 10.0f;
constexpr float kWheelStepDip = 48.0f;

[[nodiscard]] std::string toLowerAscii(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

void appendUtf8(std::string& dst, uint32_t cp) {
    if (cp <= 0x7Fu) { dst.push_back(static_cast<char>(cp)); }
    else if (cp <= 0x7FFu) {
        dst.push_back(static_cast<char>(0xC0u | (cp >> 6)));
        dst.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0xFFFFu) {
        dst.push_back(static_cast<char>(0xE0u | (cp >> 12)));
        dst.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        dst.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0x10FFFFu) {
        dst.push_back(static_cast<char>(0xF0u | (cp >> 18)));
        dst.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
        dst.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        dst.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
}

void popLastUtf8Codepoint(std::string& s) noexcept {
    while (!s.empty()) {
        const uint8_t b = static_cast<uint8_t>(s.back());
        s.pop_back();
        if ((b & 0xC0u) != 0x80u) break;
    }
}

[[nodiscard]] size_t utf8Step(uint8_t b) noexcept {
    if ((b & 0xE0u) == 0xC0u) return 2;
    if ((b & 0xF0u) == 0xE0u) return 3;
    if ((b & 0xF8u) == 0xF0u) return 4;
    return 1;
}

[[nodiscard]] size_t utf8SafePrefixLen(std::string_view utf8, size_t maxBytes) noexcept {
    if (utf8.size() <= maxBytes) return utf8.size();
    size_t pos = 0;
    while (pos < utf8.size()) {
        const size_t step = utf8Step(static_cast<uint8_t>(utf8[pos]));
        if (pos + step > maxBytes || pos + step > utf8.size()) break;
        pos += step;
    }
    return pos;
}

[[nodiscard]] std::string collapseSingleLine(std::string_view raw) {
    std::string out;
    out.reserve(std::min<size_t>(raw.size(), 160u));
    bool prevSpace = false;
    for (size_t i = 0; i < raw.size();) {
        const uint8_t b = static_cast<uint8_t>(raw[i]);
        if (b == '\r' || b == '\n' || b == '\t') {
            if (!prevSpace && !out.empty()) {
                if (out.size() + 1u > 160u) break;
                out.push_back(' ');
                prevSpace = true;
            }
            ++i;
            continue;
        }
        const size_t step = utf8Step(b);
        if (i + step > raw.size() || out.size() + step > 160u) break;
        out.append(raw.data() + i, step);
        prevSpace = (step == 1 && b == ' ');
        i += step;
    }
    return out;
}

[[nodiscard]] std::string truncateUtf8ToWidth(
    std::string_view utf8, float maxWidthDip, float fontSizeDip) {
    if (utf8.empty() || maxWidthDip <= 0.0f) return {};
    if (kit::estimateTextWidthDip(utf8, fontSizeDip) <= maxWidthDip) return std::string(utf8);
    const std::string ellipsis = "...";
    const float targetW = std::max(0.0f, maxWidthDip - kit::estimateTextWidthDip(ellipsis, fontSizeDip));
    size_t pos = 0;
    size_t bestEnd = 0;
    while (pos < utf8.size()) {
        const size_t next = std::min(utf8.size(), pos + utf8Step(static_cast<uint8_t>(utf8[pos])));
        if (kit::estimateTextWidthDip(utf8.substr(0, next), fontSizeDip) > targetW) break;
        bestEnd = next;
        pos = next;
    }
    return std::string(utf8.substr(0, bestEnd)) + ellipsis;
}

[[nodiscard]] std::string displayTitleForNote(const domain::NoteModel& note) {
    if (!note.title.empty() && note.title != "GlassNote") return note.title;
    const std::string firstLine = collapseSingleLine(note.content);
    if (!firstLine.empty()) return firstLine;
    return note.title.empty() ? "未命名便签" : note.title;
}

} // namespace

void ArchivePanelController::setViewportDip(kit::SizeF sizeDip) {
    viewportDip_.width = std::max(kMinWidthDip, sizeDip.width);
    viewportDip_.height = std::max(kMinHeightDip, sizeDip.height);
    clampScroll();
}

void ArchivePanelController::setArchivedNotes(std::vector<domain::NoteModel> notes) {
    allNotes_ = std::move(notes);
    if (pendingRemoveId_.has_value()) {
        const bool stillExists = std::any_of(allNotes_.begin(), allNotes_.end(),
            [&](const auto& n) { return n.id == *pendingRemoveId_; });
        if (!stillExists) {
            pendingRemoveId_.reset();
            pendingRemoveTitle_.clear();
            confirmFocus_ = ArchiveConfirmFocus::Cancel;
        }
    }
    rebuildFilter();
}

void ArchivePanelController::setSearchQuery(std::string queryUtf8) {
    queryUtf8.resize(utf8SafePrefixLen(queryUtf8, 128u));
    searchQuery_ = std::move(queryUtf8);
    rebuildFilter();
}

void ArchivePanelController::resetTransientState() {
    searchQuery_.clear();
    scrollOffsetDip_ = 0.0f;
    hoveredId_.clear();
    pressedId_.clear();
    pendingRemoveId_.reset();
    pendingRemoveTitle_.clear();
    confirmFocus_ = ArchiveConfirmFocus::Cancel;
    rebuildFilter();
}

void ArchivePanelController::rebuildFilter() {
    filteredIndices_.clear();
    if (searchQuery_.empty()) {
        filteredIndices_.reserve(allNotes_.size());
        for (size_t i = 0; i < allNotes_.size(); ++i) filteredIndices_.push_back(i);
    } else {
        const std::string needle = toLowerAscii(searchQuery_);
        for (size_t i = 0; i < allNotes_.size(); ++i) {
            const auto& n = allNotes_[i];
            if (toLowerAscii(n.title).find(needle) != std::string::npos
                || toLowerAscii(n.content).find(needle) != std::string::npos) {
                filteredIndices_.push_back(i);
            }
        }
    }
    clampScroll();
}

ArchivePanelController::LayoutRects ArchivePanelController::computeLayout() const noexcept {
    LayoutRects lo{};
    const float w = viewportDip_.width;
    const float h = viewportDip_.height;

    lo.closeBtn = {w - kPadDip - 26.0f, 14.0f, 26.0f, 26.0f};
    lo.searchBox = {kPadDip, 50.0f, w - kPadDip * 2.0f, 34.0f};
    lo.searchClearBtn = {lo.searchBox.right() - 28.0f, lo.searchBox.y + 4.0f, 24.0f, 26.0f};
    lo.listViewport = {kPadDip, 94.0f, w - kPadDip * 2.0f, std::max(80.0f, h - 108.0f)};

    const float modalW = std::min(340.0f, w - 48.0f);
    const float modalH = 166.0f;
    lo.modalCard = {(w - modalW) * 0.5f, (h - modalH) * 0.5f, modalW, modalH};
    const float btnY = lo.modalCard.bottom() - 46.0f;
    lo.modalConfirmBtn = {lo.modalCard.right() - 16.0f - 104.0f, btnY, 104.0f, 32.0f};
    lo.modalCancelBtn = {lo.modalConfirmBtn.x - 10.0f - 92.0f, btnY, 92.0f, 32.0f};
    return lo;
}

ArchivePanelController::RowRects ArchivePanelController::computeRowRects(
    size_t filteredIdx, const LayoutRects& lo) const noexcept {
    RowRects rr{};
    const float y = lo.listViewport.y
        + static_cast<float>(filteredIdx) * kRowStrideDip
        - scrollOffsetDip_;
    const float cardW = std::max(120.0f, lo.listViewport.width - kScrollbarSpaceDip);
    rr.card = {lo.listViewport.x, y, cardW, kRowHeightDip};
    const float btnY = y + (kRowHeightDip - 28.0f) * 0.5f;
    rr.removeBtn = {rr.card.right() - 10.0f - 66.0f, btnY, 66.0f, 28.0f};
    rr.restoreBtn = {rr.removeBtn.x - 8.0f - 66.0f, btnY, 66.0f, 28.0f};
    return rr;
}

float ArchivePanelController::maxScrollDip() const noexcept {
    if (filteredIndices_.empty()) return 0.0f;
    const float contentH = static_cast<float>(filteredIndices_.size()) * kRowStrideDip - kRowGapDip;
    return std::max(0.0f, contentH - computeLayout().listViewport.height);
}

void ArchivePanelController::clampScroll() noexcept {
    scrollOffsetDip_ = std::clamp(scrollOffsetDip_, 0.0f, maxScrollDip());
}

std::pair<size_t, size_t> ArchivePanelController::visibleRowRange() const noexcept {
    if (filteredIndices_.empty()) return {0u, 0u};
    const float listH = computeLayout().listViewport.height;
    const size_t first = std::min(filteredIndices_.size(),
        static_cast<size_t>(std::floor(std::max(0.0f, scrollOffsetDip_) / kRowStrideDip)));
    const size_t end = std::min(filteredIndices_.size(),
        static_cast<size_t>(std::max(0.0f, std::ceil((scrollOffsetDip_ + listH) / kRowStrideDip))));
    return {first, end};
}

std::string ArchivePanelController::hitTestControlId(kit::PointF ptDip) const {
    const auto lo = computeLayout();
    if (pendingRemoveId_.has_value()) {
        if (lo.modalCancelBtn.contains(ptDip)) return "modal_cancel";
        if (lo.modalConfirmBtn.contains(ptDip)) return "modal_confirm";
        if (lo.modalCard.contains(ptDip)) return "modal_card";
        return "modal_scrim";
    }
    if (lo.closeBtn.contains(ptDip)) return "archive_close";
    if (!searchQuery_.empty() && lo.searchClearBtn.contains(ptDip)) return "archive_clear_search";
    if (lo.searchBox.contains(ptDip)) return "archive_search";

    if (lo.listViewport.contains(ptDip)) {
        const auto [first, end] = visibleRowRange();
        for (size_t i = first; i < end; ++i) {
            const auto rr = computeRowRects(i, lo);
            const auto& note = allNotes_[filteredIndices_[i]];
            if (rr.restoreBtn.contains(ptDip)) return "restore:" + note.id;
            if (rr.removeBtn.contains(ptDip)) return "remove:" + note.id;
        }
    }
    return {};
}

bool ArchivePanelController::hitTestInteractive(kit::PointF ptDip) const noexcept {
    const auto lo = computeLayout();
    if (pendingRemoveId_.has_value()) {
        return lo.modalCancelBtn.contains(ptDip) || lo.modalConfirmBtn.contains(ptDip);
    }
    if (lo.closeBtn.contains(ptDip) || lo.searchBox.contains(ptDip)) {
        return true;
    }
    if (lo.listViewport.contains(ptDip)) {
        const auto [first, end] = visibleRowRange();
        for (size_t i = first; i < end; ++i) {
            const auto rr = computeRowRects(i, lo);
            if (rr.restoreBtn.contains(ptDip) || rr.removeBtn.contains(ptDip)) {
                return true;
            }
        }
    }
    return false;
}

ArchivePanelEvent ArchivePanelController::onPointerMove(kit::PointF ptDip) {
    ArchivePanelEvent ev{};
    const std::string hit = hitTestControlId(ptDip);
    if (hit != hoveredId_) {
        hoveredId_ = hit;
        ev.visualDirty = true;
    }
    return ev;
}

ArchivePanelEvent ArchivePanelController::onPointerLeave() {
    ArchivePanelEvent ev{};
    if (!hoveredId_.empty() || !pressedId_.empty()) {
        hoveredId_.clear();
        pressedId_.clear();
        ev.visualDirty = true;
    }
    return ev;
}

ArchivePanelEvent ArchivePanelController::onPointerDown(kit::PointF ptDip) {
    ArchivePanelEvent ev{};
    const std::string hit = hitTestControlId(ptDip);
    if (hit != pressedId_ || hit != hoveredId_) {
        pressedId_ = hit;
        hoveredId_ = hit;
        ev.visualDirty = true;
    }
    return ev;
}

ArchivePanelEvent ArchivePanelController::onPointerUp(kit::PointF ptDip) {
    ArchivePanelEvent ev{};
    const std::string hit = hitTestControlId(ptDip);
    const std::string wasPressed = pressedId_;
    pressedId_.clear();
    if (!wasPressed.empty()) {
        ev.visualDirty = true;
    }
    if (hit.empty() || hit != wasPressed) {
        return ev;
    }

    if (pendingRemoveId_.has_value()) {
        if (hit == "modal_cancel" || hit == "modal_scrim") {
            pendingRemoveId_.reset();
            pendingRemoveTitle_.clear();
            confirmFocus_ = ArchiveConfirmFocus::Cancel;
            ev.visualDirty = true;
        } else if (hit == "modal_confirm") {
            ev.permanentlyRemoveNoteId = *pendingRemoveId_;
            pendingRemoveId_.reset();
            pendingRemoveTitle_.clear();
            confirmFocus_ = ArchiveConfirmFocus::Cancel;
            ev.visualDirty = true;
        }
        return ev;
    }

    if (hit == "archive_close") {
        ev.closeRequested = true;
    } else if (hit == "archive_clear_search") {
        searchQuery_.clear();
        rebuildFilter();
        ev.visualDirty = true;
    } else if (hit.rfind("restore:", 0) == 0) {
        ev.restoreNoteId = hit.substr(8);
    } else if (hit.rfind("remove:", 0) == 0) {
        const std::string targetId = hit.substr(7);
        auto it = std::find_if(allNotes_.begin(), allNotes_.end(),
            [&](const auto& n) { return n.id == targetId; });
        if (it != allNotes_.end()) {
            pendingRemoveId_ = targetId;
            pendingRemoveTitle_ = displayTitleForNote(*it);
            // Safety invariant: permanent removal confirmation ALWAYS defaults focus to Cancel.
            confirmFocus_ = ArchiveConfirmFocus::Cancel;
            ev.visualDirty = true;
        }
    }
    return ev;
}

ArchivePanelEvent ArchivePanelController::onPointerCancel() {
    ArchivePanelEvent ev{};
    if (!pressedId_.empty()) {
        pressedId_.clear();
        ev.visualDirty = true;
    }
    return ev;
}

ArchivePanelEvent ArchivePanelController::onMouseWheel(float wheelSteps) {
    ArchivePanelEvent ev{};
    if (pendingRemoveId_.has_value()) {
        return ev;
    }
    const float prev = scrollOffsetDip_;
    scrollOffsetDip_ = std::clamp(
        scrollOffsetDip_ - wheelSteps * kWheelStepDip, 0.0f, maxScrollDip());
    if (std::fabs(scrollOffsetDip_ - prev) > 0.01f) {
        ev.visualDirty = true;
    }
    return ev;
}

ArchivePanelEvent ArchivePanelController::onKeyDown(uint32_t vkCode, bool ctrlDown) {
    ArchivePanelEvent ev{};
    if (pendingRemoveId_.has_value()) {
        if (vkCode == kVkEscape) {
            pendingRemoveId_.reset();
            pendingRemoveTitle_.clear();
            confirmFocus_ = ArchiveConfirmFocus::Cancel;
            ev.visualDirty = true;
        } else if (vkCode == kVkTab || vkCode == kVkLeft || vkCode == kVkRight) {
            confirmFocus_ = (confirmFocus_ == ArchiveConfirmFocus::Cancel)
                ? ArchiveConfirmFocus::ConfirmPurge
                : ArchiveConfirmFocus::Cancel;
            ev.visualDirty = true;
        } else if (vkCode == kVkReturn) {
            if (confirmFocus_ == ArchiveConfirmFocus::ConfirmPurge) {
                ev.permanentlyRemoveNoteId = *pendingRemoveId_;
            }
            pendingRemoveId_.reset();
            pendingRemoveTitle_.clear();
            confirmFocus_ = ArchiveConfirmFocus::Cancel;
            ev.visualDirty = true;
        }
        return ev;
    }

    if (vkCode == kVkEscape) {
        if (!searchQuery_.empty()) {
            searchQuery_.clear();
            rebuildFilter();
            ev.visualDirty = true;
        } else {
            ev.closeRequested = true;
        }
        return ev;
    }
    if (vkCode == kVkBack) {
        if (!searchQuery_.empty()) {
            if (ctrlDown) {
                searchQuery_.clear();
            } else {
                popLastUtf8Codepoint(searchQuery_);
            }
            rebuildFilter();
            ev.visualDirty = true;
        }
        return ev;
    }
    if (vkCode == kVkDown || vkCode == kVkNext) {
        const float delta = (vkCode == kVkNext) ? (kRowStrideDip * 3.0f) : kRowStrideDip;
        const float prev = scrollOffsetDip_;
        scrollOffsetDip_ = std::clamp(scrollOffsetDip_ + delta, 0.0f, maxScrollDip());
        ev.visualDirty = std::fabs(scrollOffsetDip_ - prev) > 0.01f;
    } else if (vkCode == kVkUp || vkCode == kVkPrior) {
        const float delta = (vkCode == kVkPrior) ? (kRowStrideDip * 3.0f) : kRowStrideDip;
        const float prev = scrollOffsetDip_;
        scrollOffsetDip_ = std::clamp(scrollOffsetDip_ - delta, 0.0f, maxScrollDip());
        ev.visualDirty = std::fabs(scrollOffsetDip_ - prev) > 0.01f;
    }
    return ev;
}

ArchivePanelEvent ArchivePanelController::onChar(uint32_t codepoint) {
    ArchivePanelEvent ev{};
    if (pendingRemoveId_.has_value() || codepoint < 0x20u || searchQuery_.size() >= 120u) {
        return ev;
    }
    appendUtf8(searchQuery_, codepoint);
    rebuildFilter();
    ev.visualDirty = true;
    return ev;
}

kit::UiDrawList ArchivePanelController::buildDrawList(
    const kit::ThemeTokens& tokens,
    kit::LayoutAuditList* audit) const {
    kit::UiDrawList list;
    const auto lo = computeLayout();

    // Header title + tabular count + Close button
    const kit::RectF titleRect{kPadDip + 2.0f, 14.0f, 76.0f, 26.0f};
    list.addText(titleRect, "归档箱", tokens.primaryText, 15.0f, kit::TextAlign::Left, true);

    const std::string countText = "共 " + std::to_string(filteredIndices_.size()) + " 条";
    const kit::RectF countRect{titleRect.right() + 4.0f, 15.0f, 120.0f, 24.0f};
    list.addText(countRect, countText, tokens.secondaryText, 11.5f, kit::TextAlign::Left, false, true);

    kit::drawGlassButton(list, {
        "archive_close", lo.closeBtn, kit::IconId::Close, {}, std::nullopt,
        hoveredId_ == "archive_close", pressedId_ == "archive_close", false, false, 1.0f, 11.5f, 301u
    }, tokens, audit);

    // Search bar
    list.addRoundedRect(lo.searchBox, tokens.itemCornerRadiusDip, tokens.inputFill, tokens.popoverBorder, 1.0f);
    const kit::RectF searchIconRect{lo.searchBox.x + 10.0f, lo.searchBox.y + 10.0f, 14.0f, 14.0f};
    kit::drawVectorIcon(list, kit::IconId::Search, searchIconRect, tokens.secondaryText, tokens.iconStrokeWidthDip);

    const float queryW = std::max(40.0f, lo.searchBox.width - (searchQuery_.empty() ? 42.0f : 66.0f));
    const kit::RectF queryRect{searchIconRect.right() + 8.0f, lo.searchBox.y, queryW, lo.searchBox.height};
    if (searchQuery_.empty()) {
        list.addText(queryRect, "输入关键词搜索归档便签...", tokens.secondaryText, 12.0f, kit::TextAlign::Left);
    } else {
        const std::string shown = truncateUtf8ToWidth(searchQuery_, queryW - 4.0f, 12.0f);
        list.addText(queryRect, shown, tokens.primaryText, 12.0f, kit::TextAlign::Left);
        kit::drawGlassButton(list, {
            "archive_clear_search", lo.searchClearBtn, kit::IconId::Close, {}, std::nullopt,
            hoveredId_ == "archive_clear_search", pressedId_ == "archive_clear_search", false, false, 1.0f, 11.0f, 302u
        }, tokens, audit);
    }

    // Virtualized List Viewport — O(visible) draw strictly clipped to viewport
    list.pushClip(lo.listViewport);
    const auto [first, end] = visibleRowRange();
    lastRenderedRows_ = (end > first) ? (end - first) : 0u;

    if (filteredIndices_.empty()) {
        const std::string emptyMsg = allNotes_.empty() ? "归档箱为空" : "未找到匹配的归档便签";
        list.addText(lo.listViewport, emptyMsg, tokens.secondaryText, 13.0f, kit::TextAlign::Center);
    } else {
        for (size_t i = first; i < end; ++i) {
            const auto& note = allNotes_[filteredIndices_[i]];
            const auto rr = computeRowRects(i, lo);

            list.addRoundedRect(rr.card, 12.0f, tokens.cardSurfaceFill, tokens.popoverBorder, 1.0f);
            const auto pal = kit::tintPalette(note.tint, tokens.dark);
            list.addCircle({rr.card.x + 16.0f, rr.card.y + 24.0f}, 5.0f, pal.capsuleGlow, tokens.outerHairline, 0.75f);

            const float textX = rr.card.x + 30.0f;
            const float textW = std::max(60.0f, rr.restoreBtn.x - textX - 10.0f);
            list.addText({textX, rr.card.y + 12.0f, textW, 22.0f},
                truncateUtf8ToWidth(displayTitleForNote(note), textW, 13.0f), tokens.primaryText, 13.0f, kit::TextAlign::Left, true);

            const std::string body = collapseSingleLine(note.content);
            list.addText({textX, rr.card.y + 38.0f, textW, 20.0f},
                truncateUtf8ToWidth(body.empty() ? "（空白便签）" : body, textW, 11.5f), tokens.secondaryText, 11.5f, kit::TextAlign::Left);

            const std::string restoreId = "restore:" + note.id;
            const std::string removeId = "remove:" + note.id;
            const bool auditRow = (audit != nullptr && rr.card.top() >= lo.listViewport.top()
                && rr.card.bottom() <= lo.listViewport.bottom());
            const uint32_t rowGroup = 400u + static_cast<uint32_t>(i - first);

            kit::drawGlassButton(list, {
                restoreId, rr.restoreBtn, kit::IconId::Restore, "恢复", std::nullopt,
                hoveredId_ == restoreId, pressedId_ == restoreId, false, false, 1.0f, 11.5f, rowGroup
            }, tokens, auditRow ? audit : nullptr);

            kit::drawGlassButton(list, {
                removeId, rr.removeBtn, kit::IconId::Trash, "清除", std::nullopt,
                hoveredId_ == removeId, pressedId_ == removeId, false, true, 1.0f, 11.5f, rowGroup
            }, tokens, auditRow ? audit : nullptr);
        }

        const float maxScroll = maxScrollDip();
        if (maxScroll > 1.0f) {
            const float totalH = static_cast<float>(filteredIndices_.size()) * kRowStrideDip - kRowGapDip;
            const float thumbH = std::max(28.0f, lo.listViewport.height * (lo.listViewport.height / totalH));
            const float ratio = scrollOffsetDip_ / maxScroll;
            const float thumbY = lo.listViewport.y + (lo.listViewport.height - thumbH) * ratio;
            const kit::RectF thumbRect{lo.listViewport.right() - 4.0f, thumbY, 4.0f, thumbH};
            list.addRoundedRect(thumbRect, 2.0f, tokens.dragHandlePill);
        }
    }
    list.popClip();

    // Two-step permanent removal confirmation modal (default focus strictly on Cancel)
    if (pendingRemoveId_.has_value()) {
        list.addRoundedRect({0.0f, 0.0f, viewportDip_.width, viewportDip_.height}, tokens.windowCornerRadiusDip, tokens.modalScrim);
        list.addRoundedRect(lo.modalCard, 16.0f, tokens.popoverSurfaceFill, tokens.popoverBorder, 1.0f);

        const float mTextW = lo.modalCard.width - 32.0f;
        list.addText({lo.modalCard.x + 16.0f, lo.modalCard.y + 18.0f, mTextW, 24.0f}, "确认彻底清除？", tokens.primaryText, 14.5f, kit::TextAlign::Left, true);
        list.addText({lo.modalCard.x + 16.0f, lo.modalCard.y + 46.0f, mTextW, 22.0f}, "清除后无法找回该归档便签内容。", tokens.secondaryText, 12.0f, kit::TextAlign::Left);
        list.addText({lo.modalCard.x + 16.0f, lo.modalCard.y + 74.0f, mTextW, 22.0f}, truncateUtf8ToWidth(pendingRemoveTitle_, mTextW, 11.5f), tokens.primaryText, 11.5f, kit::TextAlign::Left);

        kit::drawGlassButton(list, {
            "modal_cancel", lo.modalCancelBtn, std::nullopt, "取消", std::nullopt,
            hoveredId_ == "modal_cancel", pressedId_ == "modal_cancel",
            confirmFocus_ == ArchiveConfirmFocus::Cancel, false, 1.0f, 12.0f, 399u
        }, tokens, audit);

        kit::drawGlassButton(list, {
            "modal_confirm", lo.modalConfirmBtn, std::nullopt, "彻底清除", std::nullopt,
            hoveredId_ == "modal_confirm", pressedId_ == "modal_confirm",
            confirmFocus_ == ArchiveConfirmFocus::ConfirmPurge, true, 1.0f, 12.0f, 399u
        }, tokens, audit);
    }

    return list;
}

} // namespace gn::ui::panels
