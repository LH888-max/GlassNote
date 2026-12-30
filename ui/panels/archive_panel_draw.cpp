#include "panels/archive_panel_controller.h"

#include <algorithm>

namespace gn::ui::panels {

namespace {

constexpr float kPadDip = 14.0f;

[[nodiscard]] size_t utf8CharStep(uint8_t b) noexcept {
    if ((b & 0xE0u) == 0xC0u) return 2;
    if ((b & 0xF0u) == 0xE0u) return 3;
    if ((b & 0xF8u) == 0xF0u) return 4;
    return 1;
}

[[nodiscard]] std::string collapseLine(std::string_view raw) {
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
        const size_t step = utf8CharStep(b);
        if (i + step > raw.size() || out.size() + step > 160u) break;
        out.append(raw.data() + i, step);
        prevSpace = (step == 1 && b == ' ');
        i += step;
    }
    return out;
}

[[nodiscard]] std::string truncateToWidth(
    std::string_view utf8, float maxWidthDip, float fontSizeDip) {
    if (utf8.empty() || maxWidthDip <= 0.0f) return {};
    if (kit::estimateTextWidthDip(utf8, fontSizeDip) <= maxWidthDip) return std::string(utf8);
    const std::string ellipsis = "...";
    const float targetW = std::max(0.0f, maxWidthDip - kit::estimateTextWidthDip(ellipsis, fontSizeDip));
    size_t pos = 0;
    size_t bestEnd = 0;
    while (pos < utf8.size()) {
        const size_t next = std::min(utf8.size(), pos + utf8CharStep(static_cast<uint8_t>(utf8[pos])));
        if (kit::estimateTextWidthDip(utf8.substr(0, next), fontSizeDip) > targetW) break;
        bestEnd = next;
        pos = next;
    }
    return std::string(utf8.substr(0, bestEnd)) + ellipsis;
}

[[nodiscard]] std::string noteDisplayTitle(const domain::NoteModel& note) {
    if (!note.title.empty() && note.title != "GlassNote") return note.title;
    const std::string firstLine = collapseLine(note.content);
    if (!firstLine.empty()) return firstLine;
    return note.title.empty() ? "未命名便签" : note.title;
}

} // namespace

kit::UiDrawList ArchivePanelController::buildDrawList(
    const kit::ThemeTokens& tokens,
    kit::LayoutAuditList* audit) const {
    kit::UiDrawList list;
    const auto lo = computeLayout();

    const kit::RectF titleRect{kPadDip + 2.0f, 14.0f, 76.0f, 26.0f};
    list.addText(titleRect, "归档箱", tokens.primaryText, 15.0f, kit::TextAlign::Left, true);

    const std::string countText = "共 " + std::to_string(filteredIndices_.size()) + " 条";
    const kit::RectF countRect{titleRect.right() + 4.0f, 15.0f, 120.0f, 24.0f};
    list.addText(countRect, countText, tokens.secondaryText, 11.5f, kit::TextAlign::Left, false, true);

    kit::drawGlassButton(list, {
        "archive_close", lo.closeBtn, kit::IconId::Close, {}, std::nullopt,
        hoveredId_ == "archive_close", pressedId_ == "archive_close", false, false, 1.0f, 11.5f, 301u,
        "关闭归档箱 (Esc)"
    }, tokens, audit);

    list.addRoundedRect(lo.searchBox, tokens.itemCornerRadiusDip, tokens.inputFill, tokens.popoverBorder, 1.0f);
    const kit::RectF searchIconRect{lo.searchBox.x + 10.0f, lo.searchBox.y + 10.0f, 14.0f, 14.0f};
    kit::drawVectorIcon(list, kit::IconId::Search, searchIconRect, tokens.secondaryText, tokens.iconStrokeWidthDip);

    const float queryW = std::max(40.0f, lo.searchBox.width - (searchQuery_.empty() ? 42.0f : 66.0f));
    const kit::RectF queryRect{searchIconRect.right() + 8.0f, lo.searchBox.y, queryW, lo.searchBox.height};
    if (searchQuery_.empty()) {
        list.addText(queryRect, "输入或粘贴关键词搜索归档便签...", tokens.secondaryText, 12.0f, kit::TextAlign::Left);
    } else {
        const std::string shown = truncateToWidth(searchQuery_, queryW - 4.0f, 12.0f);
        list.addText(queryRect, shown, tokens.primaryText, 12.0f, kit::TextAlign::Left);
        kit::drawGlassButton(list, {
            "archive_clear_search", lo.searchClearBtn, kit::IconId::Close, {}, std::nullopt,
            hoveredId_ == "archive_clear_search", pressedId_ == "archive_clear_search", false, false, 1.0f, 11.0f, 302u,
            "清空搜索"
        }, tokens, audit);
    }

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
                truncateToWidth(noteDisplayTitle(note), textW, 13.0f), tokens.primaryText, 13.0f, kit::TextAlign::Left, true);

            const std::string body = collapseLine(note.content);
            list.addText({textX, rr.card.y + 38.0f, textW, 20.0f},
                truncateToWidth(body.empty() ? "（空白便签）" : body, textW, 11.5f), tokens.secondaryText, 11.5f, kit::TextAlign::Left);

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

    if (pendingRemoveId_.has_value()) {
        list.addRoundedRect({0.0f, 0.0f, viewportDip_.width, viewportDip_.height}, tokens.windowCornerRadiusDip, tokens.modalScrim);
        list.addRoundedRect(lo.modalCard, 16.0f, tokens.popoverSurfaceFill, tokens.popoverBorder, 1.0f);

        const float mTextW = lo.modalCard.width - 32.0f;
        list.addText({lo.modalCard.x + 16.0f, lo.modalCard.y + 18.0f, mTextW, 24.0f}, "确认彻底清除？", tokens.primaryText, 14.5f, kit::TextAlign::Left, true);
        list.addText({lo.modalCard.x + 16.0f, lo.modalCard.y + 46.0f, mTextW, 22.0f}, "清除后无法找回该归档便签内容。", tokens.secondaryText, 12.0f, kit::TextAlign::Left);
        list.addText({lo.modalCard.x + 16.0f, lo.modalCard.y + 74.0f, mTextW, 22.0f}, truncateToWidth(pendingRemoveTitle_, mTextW, 11.5f), tokens.primaryText, 11.5f, kit::TextAlign::Left);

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

    if (!pendingRemoveId_.has_value()) {
        if (hoveredId_ == "archive_close") {
            kit::drawGlassTooltip(list, viewportDip_, lo.closeBtn, "关闭归档箱 (Esc)", tokens);
        } else if (hoveredId_ == "archive_clear_search" && !searchQuery_.empty()) {
            kit::drawGlassTooltip(list, viewportDip_, lo.searchClearBtn, "清空搜索", tokens);
        }
    }
    return list;
}

} // namespace gn::ui::panels
