#include "note/note_chrome_controller.h"

#include "note/note_text_helpers.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace gn::ui::note {

namespace {

constexpr std::array<domain::NoteTint, 6> kAllTints = {
    domain::NoteTint::Frost,
    domain::NoteTint::Sunbeam,
    domain::NoteTint::Mist,
    domain::NoteTint::Sage,
    domain::NoteTint::Blush,
    domain::NoteTint::Lavender,
};

[[nodiscard]] std::string formatPercent(float opacity) {
    char buf[16]{};
    const int pct = static_cast<int>(std::lround(std::clamp(opacity, 0.0f, 1.0f) * 100.0f));
    std::snprintf(buf, sizeof(buf), "%d%%", pct);
    return std::string(buf);
}

[[nodiscard]] std::string formatPt(float sizePt) {
    char buf[16]{};
    const int pt = static_cast<int>(std::lround(sizePt));
    std::snprintf(buf, sizeof(buf), "%d pt", pt);
    return std::string(buf);
}

[[nodiscard]] const char* tintDisplayName(domain::NoteTint tint) noexcept {
    switch (tint) {
        case domain::NoteTint::Frost: return "磨砂白";
        case domain::NoteTint::Sunbeam: return "暖阳黄";
        case domain::NoteTint::Mist: return "雾霭蓝";
        case domain::NoteTint::Sage: return "青苔绿";
        case domain::NoteTint::Blush: return "柔樱粉";
        case domain::NoteTint::Lavender: return "暮光紫";
    }
    return "磨砂白";
}

[[nodiscard]] const char* toolbarButtonAuditName(int idx) noexcept {
    switch (idx) {
        case 0: return "btn_plus";
        case 1: return "btn_pin";
        case 2: return "btn_palette";
        case 3: return "btn_font";
        case 4: return "btn_checklist";
        case 5: return "btn_code";
        case 6: return "btn_dock";
        case 7: return "btn_archive";
        default: return "btn_tool";
    }
}

} // namespace

void NoteChromeController::recomputeLayout(kit::SizeF viewportDip) {
    layout_ = {};
    layout_.viewport = viewportDip;
    if (viewportDip.width < 120.0f || viewportDip.height < 80.0f) {
        return;
    }

    constexpr std::array<ToolbarItemId, 8> kItems = {
        ToolbarItemId::Plus,
        ToolbarItemId::Pin,
        ToolbarItemId::Palette,
        ToolbarItemId::Font,
        ToolbarItemId::Checklist,
        ToolbarItemId::CodeBlock,
        ToolbarItemId::Dock,
        ToolbarItemId::Archive,
    };
    const float btnW = 24.0f;
    const float btnH = 22.0f;
    const float gap = 3.0f;
    const float padX = 6.0f;
    const float pillW = std::min(
        viewportDip.width - 12.0f,
        static_cast<float>(kItems.size()) * btnW
            + static_cast<float>(kItems.size() - 1u) * gap + padX * 2.0f);
    const float pillH = 30.0f;
    const float pillX = std::max(6.0f, (viewportDip.width - pillW) * 0.5f);
    const float pillY = 5.0f;
    layout_.pillBar = {pillX, pillY, pillW, pillH};

    const float actualBtnW = std::max(
        16.0f,
        (pillW - padX * 2.0f - static_cast<float>(kItems.size() - 1u) * gap)
            / static_cast<float>(kItems.size()));
    float cx = pillX + padX;
    for (ToolbarItemId id : kItems) {
        layout_.toolbarButtons.push_back({id, {cx, pillY + (pillH - btnH) * 0.5f, actualBtnW, btnH}});
        cx += actualBtnW + gap;
    }

    if (popover_ == NotePopoverKind::Appearance) {
        const float popW = std::clamp(viewportDip.width - 16.0f, 160.0f, 224.0f);
        const float popH = 120.0f;
        const float popX = std::max(8.0f, (viewportDip.width - popW) * 0.5f);
        const float popY = std::min(39.0f, std::max(4.0f, viewportDip.height - popH - 6.0f));
        layout_.popoverRect = {popX, popY, popW, popH};

        const float innerX = popX + 10.0f;
        const float innerW = popW - 20.0f;
        const float swatchSize = 22.0f;
        const float swatchGap = std::max(2.0f, (innerW - swatchSize * 6.0f) / 5.0f);
        for (size_t i = 0; i < kAllTints.size(); ++i) {
            layout_.tintSwatches.push_back({
                kAllTints[i],
                {innerX + static_cast<float>(i) * (swatchSize + swatchGap), popY + 8.0f, swatchSize, swatchSize},
            });
        }
        const float sliderX = innerX + 54.0f;
        const float sliderW = std::max(60.0f, innerW - 54.0f - 34.0f);
        layout_.activeSliderRect = {sliderX, popY + 38.0f, sliderW, 20.0f};
        layout_.inactiveSliderRect = {sliderX, popY + 64.0f, sliderW, 20.0f};
        layout_.fadeToggleRect = {innerX + innerW - 36.0f, popY + 92.0f, 36.0f, 20.0f};
    } else if (popover_ == NotePopoverKind::Font) {
        const float popW = std::clamp(viewportDip.width - 16.0f, 160.0f, 224.0f);
        const float popH = 104.0f;
        const float popX = std::max(8.0f, (viewportDip.width - popW) * 0.5f);
        const float popY = std::min(39.0f, std::max(4.0f, viewportDip.height - popH - 6.0f));
        layout_.popoverRect = {popX, popY, popW, popH};

        const float innerX = popX + 10.0f;
        const float innerW = popW - 20.0f;
        layout_.fontSegmentRect = {innerX, popY + 10.0f, innerW, 26.0f};
        layout_.fontSizeMinusRect = {innerX + innerW - 52.0f, popY + 44.0f, 24.0f, 22.0f};
        layout_.fontSizePlusRect = {innerX + innerW - 24.0f, popY + 44.0f, 24.0f, 22.0f};
        layout_.fontSizeSliderRect = {innerX, popY + 72.0f, innerW, 22.0f};
    }

    if (contextMenuOpen_) {
        struct Def { NoteChromeEventKind act; const char* lbl; const char* sc; bool en; bool dest; bool div; };
        const std::array<Def, 8> defs = {{
            {NoteChromeEventKind::ContextUndo, "撤销", "Ctrl+Z", ctxCanUndo_, false, false},
            {NoteChromeEventKind::ContextRedo, "重做", "Ctrl+Y", ctxCanRedo_, false, false},
            {NoteChromeEventKind::ContextCut, "剪切", "Ctrl+X", true, false, true},
            {NoteChromeEventKind::ContextCopy, "复制", "Ctrl+C", true, false, false},
            {NoteChromeEventKind::ContextPaste, "粘贴", "Ctrl+V", true, false, false},
            {NoteChromeEventKind::ContextSelectAll, "全选", "Ctrl+A", true, false, false},
            {NoteChromeEventKind::ToggleChecklist, "切换待办项", "Ctrl+Shift+L", true, false, true},
            {NoteChromeEventKind::ArchiveNote, "移入归档箱", "", true, true, true},
        }};
        const float menuW = std::min(182.0f, std::max(126.0f, viewportDip.width - 16.0f));
        const float itemH = 24.0f;
        const float divGap = 7.0f;
        const float padV = 6.0f;
        float totalH = padV * 2.0f + static_cast<float>(defs.size()) * itemH;
        for (const auto& d : defs) {
            if (d.div) totalH += divGap;
        }
        const float mx = std::clamp(contextMenuAnchorDip_.x, 6.0f, std::max(6.0f, viewportDip.width - menuW - 6.0f));
        const float my = std::clamp(contextMenuAnchorDip_.y, 6.0f, std::max(6.0f, viewportDip.height - totalH - 6.0f));
        layout_.contextMenuRect = {mx, my, menuW, totalH};
        float iy = my + padV;
        for (const auto& d : defs) {
            if (d.div) iy += divGap;
            layout_.contextMenuItems.push_back({
                d.act, d.lbl, d.sc, d.en, d.dest, d.div,
                {mx + 6.0f, iy, menuW - 12.0f, itemH},
            });
            iy += itemH;
        }
    }
}

void NoteChromeController::buildDrawList(
    kit::SizeF viewportDip,
    const kit::ThemeTokens& tokens,
    const domain::NoteModel& note,
    const domain::AppSettings& settings,
    kit::UiDrawList& outList,
    kit::LayoutAuditList* outAudit,
    std::optional<bool> selectionInChecklistOverride) {
    outList.clear();
    recomputeLayout(viewportDip);

    kit::RectF tooltipAnchor{};
    std::string tooltipText;

    const float barAlpha = toolbarSpring_.value();
    if (barAlpha > 0.01f && layout_.pillBar.isValid()) {
        kit::drawGlassPillBar(outList, layout_.pillBar, tokens, barAlpha, outAudit, "note_toolbar_pill");
        const bool checkActive = selectionInChecklistOverride.value_or(hasChecklistPrefix(note.content));
        const bool codeActive = isMonospaceBlock(note.content);

        for (size_t i = 0; i < layout_.toolbarButtons.size(); ++i) {
            const auto& slot = layout_.toolbarButtons[i];
            kit::GlassButtonSpec btn{};
            btn.id = toolbarButtonAuditName(static_cast<int>(i));
            btn.boundsDip = slot.rect;
            btn.hovered = hoveredToolbar_.has_value() && (*hoveredToolbar_ == slot.id);
            btn.pressed = pressedToolbar_.has_value() && (*pressedToolbar_ == slot.id);
            btn.opacity = barAlpha;
            btn.siblingGroup = 1u;

            switch (slot.id) {
                case ToolbarItemId::Plus:
                    btn.icon = kit::IconId::Plus;
                    btn.tooltip = "新建便签 (Ctrl+N)";
                    break;
                case ToolbarItemId::Pin:
                    btn.icon = note.alwaysOnTop ? kit::IconId::PinFilled : kit::IconId::Pin;
                    btn.active = note.alwaysOnTop;
                    btn.tooltip = note.alwaysOnTop ? "取消置顶 (双击顶栏)" : "置顶便签 (双击顶栏)";
                    break;
                case ToolbarItemId::Palette:
                    btn.icon = kit::IconId::Palette;
                    btn.active = (popover_ == NotePopoverKind::Appearance);
                    btn.tooltip = "外观配色与透明度";
                    break;
                case ToolbarItemId::Font:
                    btn.icon = kit::IconId::Font;
                    btn.active = (popover_ == NotePopoverKind::Font);
                    btn.tooltip = note.customFont.has_value() ? "独立字体与字号（已自定义）" : "独立字体与字号";
                    break;
                case ToolbarItemId::Checklist:
                    btn.icon = kit::IconId::Checklist;
                    btn.active = checkActive;
                    btn.tooltip = "切换待办清单 (Ctrl+Shift+L)";
                    break;
                case ToolbarItemId::CodeBlock:
                    btn.icon = kit::IconId::CodeBlock;
                    btn.active = codeActive;
                    btn.tooltip = "切换等宽代码字体";
                    break;
                case ToolbarItemId::Dock:
                    btn.icon = (note.dockEdge != domain::DockEdge::None)
                        ? kit::IconId::Undock
                        : kit::IconId::DockEdge;
                    btn.active = (note.dockEdge != domain::DockEdge::None);
                    btn.tooltip = (note.dockEdge != domain::DockEdge::None) ? "取消贴边" : "贴边收起为胶囊";
                    break;
                case ToolbarItemId::Archive:
                    btn.icon = kit::IconId::Archive;
                    btn.destructive = true;
                    btn.tooltip = "移入归档箱";
                    break;
            }
            kit::drawGlassButton(outList, btn, tokens, outAudit);
            if (slot.id == ToolbarItemId::Font && note.customFont.has_value() && popover_ != NotePopoverKind::Font) {
                outList.addCircle(
                    {slot.rect.center().x, slot.rect.bottom() - 2.0f},
                    1.6f,
                    kit::scaleAlpha(tokens.accent, barAlpha));
            }
            if (btn.hovered && popover_ == NotePopoverKind::None && !contextMenuOpen_) {
                tooltipAnchor = slot.rect;
                tooltipText = btn.tooltip;
            }
        }
    }

    if (popover_ == NotePopoverKind::Appearance && layout_.popoverRect.isValid()) {
        outList.addRoundedRect(
            {layout_.popoverRect.x - 3.0f, layout_.popoverRect.y + 3.0f,
             layout_.popoverRect.width + 6.0f, layout_.popoverRect.height + 6.0f},
            tokens.popoverCornerRadiusDip + 2.0f, tokens.shadowInner);
        kit::RgbaColor popFill = tokens.popoverSurfaceFill;
        popFill.a = 0.96f;
        outList.addRoundedRect(
            layout_.popoverRect, tokens.popoverCornerRadiusDip, popFill, tokens.popoverBorder, 1.0f);
        if (outAudit != nullptr) {
            outAudit->push_back({"popover_appearance", kit::LayoutAuditKind::Container, 0u, layout_.popoverRect, {}, 0.0f, 0.0f});
        }
        for (size_t i = 0; i < layout_.tintSwatches.size(); ++i) {
            const auto& [tint, rect] = layout_.tintSwatches[i];
            const auto pal = kit::tintPalette(tint, tokens.dark);
            kit::GlassButtonSpec sw{};
            sw.id = "swatch_" + std::to_string(i);
            sw.boundsDip = rect;
            sw.swatchFill = pal.capsuleGlow;
            sw.active = (note.tint == tint);
            sw.hovered = rect.contains(lastPointerDip_);
            sw.siblingGroup = 2u;
            sw.tooltip = tintDisplayName(tint);
            kit::drawGlassButton(outList, sw, tokens, outAudit);
            if (sw.hovered) {
                tooltipAnchor = rect;
                tooltipText = sw.tooltip;
            }
        }

        const float innerX = layout_.popoverRect.x + 10.0f;
        const float innerR = layout_.popoverRect.right() - 10.0f;
        const float activeOp = domain::effectiveActiveOpacity(note, settings);
        const float inactiveOp = domain::effectiveInactiveOpacity(note, settings);

        const kit::RectF lblAct{innerX, layout_.activeSliderRect.y, 50.0f, 20.0f};
        const kit::RectF valAct{innerR - 32.0f, layout_.activeSliderRect.y, 32.0f, 20.0f};
        const std::string actPct = formatPercent(activeOp);
        outList.addText(lblAct, "活跃", tokens.secondaryText, 11.0f, kit::TextAlign::Left);
        outList.addText(valAct, actPct, tokens.primaryText, 11.0f, kit::TextAlign::Right, false, true);
        if (outAudit != nullptr) {
            outAudit->push_back({"lbl_active", kit::LayoutAuditKind::Label, 3u, lblAct, "活跃", 11.0f, 1.0f});
            outAudit->push_back({"val_active", kit::LayoutAuditKind::Label, 3u, valAct, actPct, 11.0f, 1.0f});
        }
        kit::drawGlassSlider(
            outList,
            {"slider_active", layout_.activeSliderRect, domain::limits::kMinOpacity, domain::limits::kMaxOpacity,
             activeOp, layout_.activeSliderRect.contains(lastPointerDip_),
             dragTarget_ == ActiveDragTarget::ActiveOpacitySlider, 1.0f, 3u},
            tokens,
            outAudit);

        const kit::RectF lblInact{innerX, layout_.inactiveSliderRect.y, 50.0f, 20.0f};
        const kit::RectF valInact{innerR - 32.0f, layout_.inactiveSliderRect.y, 32.0f, 20.0f};
        const std::string inactPct = formatPercent(inactiveOp);
        outList.addText(lblInact, "失焦", tokens.secondaryText, 11.0f, kit::TextAlign::Left);
        outList.addText(valInact, inactPct, tokens.primaryText, 11.0f, kit::TextAlign::Right, false, true);
        if (outAudit != nullptr) {
            outAudit->push_back({"lbl_idle", kit::LayoutAuditKind::Label, 4u, lblInact, "失焦", 11.0f, 1.0f});
            outAudit->push_back({"val_idle", kit::LayoutAuditKind::Label, 4u, valInact, inactPct, 11.0f, 1.0f});
        }
        kit::drawGlassSlider(
            outList,
            {"slider_idle", layout_.inactiveSliderRect, domain::limits::kMinOpacity, domain::limits::kMaxOpacity,
             inactiveOp, layout_.inactiveSliderRect.contains(lastPointerDip_),
             dragTarget_ == ActiveDragTarget::InactiveOpacitySlider, 1.0f, 4u},
            tokens,
            outAudit);

        const kit::RectF lblFade{innerX, layout_.fadeToggleRect.y, innerR - innerX - 42.0f, 20.0f};
        outList.addText(lblFade, "失焦淡化", tokens.secondaryText, 11.0f, kit::TextAlign::Left);
        if (outAudit != nullptr) {
            outAudit->push_back({"lbl_fade", kit::LayoutAuditKind::Label, 5u, lblFade, "失焦淡化", 11.0f, 1.0f});
        }
        kit::drawToggleSwitch(
            outList,
            {"toggle_fade", layout_.fadeToggleRect, settings.fadeWhenInactive,
             settings.fadeWhenInactive ? 1.0f : 0.0f, layout_.fadeToggleRect.contains(lastPointerDip_), 1.0f, 5u},
            tokens,
            outAudit);
    } else if (popover_ == NotePopoverKind::Font && layout_.popoverRect.isValid()) {
        outList.addRoundedRect(
            {layout_.popoverRect.x - 3.0f, layout_.popoverRect.y + 3.0f,
             layout_.popoverRect.width + 6.0f, layout_.popoverRect.height + 6.0f},
            tokens.popoverCornerRadiusDip + 2.0f, tokens.shadowInner);
        kit::RgbaColor popFill = tokens.popoverSurfaceFill;
        popFill.a = 0.96f;
        outList.addRoundedRect(
            layout_.popoverRect, tokens.popoverCornerRadiusDip, popFill, tokens.popoverBorder, 1.0f);
        if (outAudit != nullptr) {
            outAudit->push_back({"popover_font", kit::LayoutAuditKind::Container, 0u, layout_.popoverRect, {}, 0.0f, 0.0f});
        }

        const auto effFont = domain::effectiveFont(note, settings);
        kit::SegmentedPillSpec seg{};
        seg.id = "font_presets";
        seg.boundsDip = layout_.fontSegmentRect;
        seg.options = {
            std::string(kit::kFontPresets[0].label),
            std::string(kit::kFontPresets[1].label),
            std::string(kit::kFontPresets[2].label),
        };
        seg.selectedIndex = kit::matchFontPresetIndex(effFont.family);
        seg.hoveredIndex = kit::segmentedPillHitTest(
            layout_.fontSegmentRect, seg.options.size(), lastPointerDip_);
        seg.siblingGroup = 6u;
        kit::drawSegmentedPill(outList, seg, tokens, outAudit);

        const float innerX = layout_.popoverRect.x + 10.0f;
        const std::string sizeText = "字号 " + formatPt(effFont.sizePt);
        const kit::RectF lblSize{innerX, layout_.fontSizeMinusRect.y, layout_.fontSizeMinusRect.x - innerX - 6.0f, 22.0f};
        outList.addText(lblSize, sizeText, tokens.primaryText, 11.5f, kit::TextAlign::Left, false, true);
        if (outAudit != nullptr) {
            outAudit->push_back({"lbl_font_size", kit::LayoutAuditKind::Label, 7u, lblSize, sizeText, 11.5f, 1.0f});
        }

        const bool hoverMinus = layout_.fontSizeMinusRect.contains(lastPointerDip_);
        const bool hoverPlus = layout_.fontSizePlusRect.contains(lastPointerDip_);
        kit::drawGlassButton(
            outList,
            {"btn_font_minus", layout_.fontSizeMinusRect, kit::IconId::Minus, {}, std::nullopt,
             hoverMinus, false, false, false, 1.0f, 11.0f, 7u, "减小字号"},
            tokens,
            outAudit);
        kit::drawGlassButton(
            outList,
            {"btn_font_plus", layout_.fontSizePlusRect, kit::IconId::Plus, {}, std::nullopt,
             hoverPlus, false, false, false, 1.0f, 11.0f, 7u, "增大字号"},
            tokens,
            outAudit);
        if (hoverMinus) { tooltipAnchor = layout_.fontSizeMinusRect; tooltipText = "减小字号"; }
        else if (hoverPlus) { tooltipAnchor = layout_.fontSizePlusRect; tooltipText = "增大字号"; }
        kit::drawGlassSlider(
            outList,
            {"slider_font_size", layout_.fontSizeSliderRect, domain::limits::kMinFontSizePt, domain::limits::kMaxFontSizePt,
             effFont.sizePt, layout_.fontSizeSliderRect.contains(lastPointerDip_),
             dragTarget_ == ActiveDragTarget::FontSizeSlider, 1.0f, 8u},
            tokens,
            outAudit);
    }

    if (contextMenuOpen_ && layout_.contextMenuRect.isValid()) {
        // Multi-ring soft drop shadow + opaque frosted backing so underlying text never ghosts through.
        outList.addRoundedRect(
            {layout_.contextMenuRect.x - 5.0f, layout_.contextMenuRect.y + 4.0f,
             layout_.contextMenuRect.width + 10.0f, layout_.contextMenuRect.height + 10.0f},
            16.0f, tokens.shadowOuter);
        outList.addRoundedRect(
            {layout_.contextMenuRect.x - 2.0f, layout_.contextMenuRect.y + 2.0f,
             layout_.contextMenuRect.width + 4.0f, layout_.contextMenuRect.height + 4.0f},
            14.0f, tokens.shadowInner);
        kit::RgbaColor menuFill = tokens.popoverSurfaceFill;
        menuFill.a = 0.98f;
        outList.addRoundedRect(
            layout_.contextMenuRect, 12.0f, menuFill, tokens.popoverBorder, 1.0f);
        for (size_t i = 0; i < layout_.contextMenuItems.size(); ++i) {
            const auto& item = layout_.contextMenuItems[i];
            if (item.dividerBefore) {
                const float divY = item.rect.y - 3.5f;
                outList.addLine(
                    {layout_.contextMenuRect.x + 10.0f, divY},
                    {layout_.contextMenuRect.right() - 10.0f, divY},
                    tokens.dividerLine, 1.0f);
            }
            const bool hovered = hoveredContextIdx_.has_value() && (*hoveredContextIdx_ == i) && item.enabled;
            if (hovered) {
                outList.addRoundedRect(item.rect, 7.0f, tokens.buttonHoverFill);
            }
            const kit::RgbaColor fg = !item.enabled
                ? kit::scaleAlpha(tokens.secondaryText, 0.45f)
                : (item.destructive ? tokens.dangerAccent : tokens.primaryText);
            outList.addText(
                {item.rect.x + 10.0f, item.rect.y, item.rect.width - 78.0f, item.rect.height},
                item.label, fg, 11.5f, kit::TextAlign::Left);
            if (!item.shortcut.empty()) {
                outList.addText(
                    {item.rect.right() - 74.0f, item.rect.y, 66.0f, item.rect.height},
                    item.shortcut, kit::scaleAlpha(tokens.secondaryText, item.enabled ? 0.9f : 0.4f),
                    10.0f, kit::TextAlign::Right, false, true);
            }
        }
    }

    if (!tooltipText.empty() && tooltipAnchor.isValid() && !contextMenuOpen_) {
        kit::drawGlassTooltip(outList, viewportDip, tooltipAnchor, tooltipText, tokens, std::max(barAlpha, 0.95f));
    }

    if (toast_.isVisible() && popover_ == NotePopoverKind::None && !contextMenuOpen_) {
        kit::drawToastPill(outList, viewportDip, toast_.message(), tokens, 1.0f, outAudit);
    }
}

} // namespace gn::ui::note
