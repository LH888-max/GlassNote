#include "panels/settings_panel_controller.h"

#include "domain/version_info.h"

#include <cmath>

namespace gn::ui::panels {

namespace {

constexpr float kPadDip = 16.0f;

constexpr domain::NoteTint kAllTints[6] = {
    domain::NoteTint::Frost,
    domain::NoteTint::Sunbeam,
    domain::NoteTint::Mist,
    domain::NoteTint::Sage,
    domain::NoteTint::Blush,
    domain::NoteTint::Lavender,
};

constexpr const char* kTintNames[6] = {
    "磨砂白", "暖阳黄", "雾霭蓝", "青苔绿", "柔樱粉", "暮光紫",
};

[[nodiscard]] size_t themeModeToIndex(domain::ThemeMode mode) noexcept {
    switch (mode) {
        case domain::ThemeMode::System: return 0u;
        case domain::ThemeMode::Light: return 1u;
        case domain::ThemeMode::Dark: return 2u;
    }
    return 0u;
}

void drawRowCard(
    kit::UiDrawList& list,
    kit::RectF card,
    std::string_view label,
    const kit::ThemeTokens& tokens) {
    list.addRoundedRect(card, 12.0f, tokens.cardSurfaceFill, tokens.popoverBorder, 1.0f);
    list.addText(
        {card.x + 14.0f, card.y, 176.0f, card.height},
        std::string(label),
        tokens.primaryText,
        12.5f,
        kit::TextAlign::Left);
}

} // namespace

kit::UiDrawList SettingsPanelController::buildDrawList(
    const kit::ThemeTokens& tokens,
    kit::LayoutAuditList* audit) const {
    kit::UiDrawList list;
    const auto lo = computeLayout();
    const float cardW = viewportDip_.width - kPadDip * 2.0f;

    kit::RectF tipAnchor{};
    std::string tipText;

    list.addText({kPadDip + 2.0f, 14.0f, 120.0f, 26.0f}, "偏好设置", tokens.primaryText, 15.0f, kit::TextAlign::Left, true);
    kit::drawGlassButton(list, {
        "settings_close", lo.closeBtn, kit::IconId::Close, {}, std::nullopt,
        hoveredId_ == "settings_close", pressedId_ == "settings_close", false, false, 1.0f, 11.5f, 501u,
        "关闭设置 (Esc)"
    }, tokens, audit);
    if (hoveredId_ == "settings_close") { tipAnchor = lo.closeBtn; tipText = "关闭设置 (Esc)"; }

    kit::drawSegmentedPill(list, {
        "settings_tabs",
        lo.tabBar,
        {"外观", "贴边与交互", "常规"},
        static_cast<size_t>(activeTab_),
        hoveredTabIdx_,
        1.0f,
        12.0f,
        502u
    }, tokens, audit);

    auto drawToggleRow = [&](float y, float rowH, std::string_view label, const char* id,
                             kit::RectF rect, bool checked, uint32_t grp) {
        drawRowCard(list, {kPadDip, y, cardW, rowH}, label, tokens);
        kit::drawToggleSwitch(list, {
            id, rect, checked, checked ? 1.0f : 0.0f, hoveredId_ == id, 1.0f, grp
        }, tokens, audit);
    };
    auto drawSliderRow = [&](float y, float rowH, std::string_view label, const char* id,
                             kit::RectF rect, float loV, float hiV, float val, ActiveSlider kind,
                             const std::string& valText, float valW, uint32_t grp) {
        drawRowCard(list, {kPadDip, y, cardW, rowH}, label, tokens);
        kit::drawGlassSlider(list, {
            id, rect, loV, hiV, val, hoveredId_ == id, activeSlider_ == kind, 1.0f, grp
        }, tokens, audit);
        list.addText({rect.right() + 6.0f, y, valW, rowH}, valText,
            tokens.secondaryText, 11.5f, kit::TextAlign::Right, false, true);
    };

    const float r0 = 92.0f;
    if (activeTab_ == SettingsTab::Appearance) {
        const float stride = 56.0f;
        const float rowH = 46.0f;

        drawRowCard(list, {kPadDip, r0, cardW, rowH}, "外观模式", tokens);
        kit::drawSegmentedPill(list, {
            "theme_seg", lo.themeSeg, {"跟随系统", "浅色", "深色"},
            themeModeToIndex(settings_.themeMode), hoveredThemeIdx_, 1.0f, 11.0f, 510u
        }, tokens, audit);

        drawRowCard(list, {kPadDip, r0 + stride, cardW, rowH}, "新建默认配色", tokens);
        for (int i = 0; i < 6; ++i) {
            const std::string sid = "swatch_" + std::to_string(i);
            const auto pal = kit::tintPalette(kAllTints[i], tokens.dark);
            kit::drawGlassButton(list, {
                sid, lo.swatches[i], std::nullopt, {}, pal.capsuleGlow,
                hoveredId_ == sid, pressedId_ == sid, settings_.defaultTint == kAllTints[i],
                false, 1.0f, 11.0f, 511u, kTintNames[i]
            }, tokens, audit);
            if (hoveredId_ == sid) { tipAnchor = lo.swatches[i]; tipText = kTintNames[i]; }
        }

        drawRowCard(list, {kPadDip, r0 + stride * 2.0f, cardW, rowH}, "全局默认字体", tokens);
        kit::drawSegmentedPill(list, {
            "font_seg", lo.fontSeg,
            {std::string(kit::kFontPresets[0].label),
             std::string(kit::kFontPresets[1].label),
             std::string(kit::kFontPresets[2].label)},
            kit::matchFontPresetIndex(settings_.defaultFont.family), hoveredFontIdx_, 1.0f, 11.0f, 512u
        }, tokens, audit);
        kit::drawGlassButton(list, {
            "font_minus", lo.fontMinusBtn, kit::IconId::Minus, {}, std::nullopt,
            hoveredId_ == "font_minus", pressedId_ == "font_minus", false, false, 1.0f, 11.0f, 512u,
            "减小默认字号"
        }, tokens, audit);
        if (hoveredId_ == "font_minus") { tipAnchor = lo.fontMinusBtn; tipText = "减小默认字号"; }
        list.addText(lo.fontSizeLabel,
            std::to_string(static_cast<int>(std::lround(settings_.defaultFont.sizePt))) + " pt",
            tokens.primaryText, 11.5f, kit::TextAlign::Center, false, true);
        kit::drawGlassButton(list, {
            "font_plus", lo.fontPlusBtn, kit::IconId::Plus, {}, std::nullopt,
            hoveredId_ == "font_plus", pressedId_ == "font_plus", false, false, 1.0f, 11.0f, 512u,
            "增大默认字号"
        }, tokens, audit);
        if (hoveredId_ == "font_plus") { tipAnchor = lo.fontPlusBtn; tipText = "增大默认字号"; }

        drawSliderRow(r0 + stride * 3.0f, rowH, "活动透明度", "slider_active", lo.activeSlider,
            domain::limits::kMinOpacity, domain::limits::kMaxOpacity, settings_.activeOpacity,
            ActiveSlider::ActiveOpacity,
            std::to_string(static_cast<int>(std::lround(settings_.activeOpacity * 100.0f))) + "%", 48.0f, 513u);
        drawSliderRow(r0 + stride * 4.0f, rowH, "失焦透明度", "slider_inactive", lo.inactiveSlider,
            domain::limits::kMinOpacity, domain::limits::kMaxOpacity, settings_.inactiveOpacity,
            ActiveSlider::InactiveOpacity,
            std::to_string(static_cast<int>(std::lround(settings_.inactiveOpacity * 100.0f))) + "%", 48.0f, 514u);
        drawToggleRow(r0 + stride * 5.0f, rowH, "失焦时自动淡化", "toggle_fade",
            lo.fadeToggle, settings_.fadeWhenInactive, 515u);
    } else if (activeTab_ == SettingsTab::Dock) {
        const float dStride = 58.0f;
        const float rowH = 48.0f;

        drawToggleRow(r0, rowH, "启用屏边缘贴边胶囊", "toggle_dock", lo.dockToggle, settings_.dockEnabled, 520u);
        drawSliderRow(r0 + dStride, rowH, "贴边吸附阈值", "slider_threshold", lo.thresholdSlider,
            static_cast<float>(domain::limits::kMinDockSnapThresholdDip),
            static_cast<float>(domain::limits::kMaxDockSnapThresholdDip),
            static_cast<float>(settings_.dockSnapThresholdDip), ActiveSlider::DockThreshold,
            std::to_string(settings_.dockSnapThresholdDip) + " px", 54.0f, 521u);
        drawSliderRow(r0 + dStride * 2.0f, rowH, "防误触悬停延迟", "slider_hover_delay", lo.hoverDelaySlider,
            static_cast<float>(domain::limits::kMinDockHoverDelayMs),
            static_cast<float>(domain::limits::kMaxDockHoverDelayMs),
            static_cast<float>(settings_.dockHoverDelayMs), ActiveSlider::DockHoverDelay,
            std::to_string(settings_.dockHoverDelayMs) + " ms", 54.0f, 522u);
        drawSliderRow(r0 + dStride * 3.0f, rowH, "移出自动收起延迟", "slider_collapse_delay", lo.collapseDelaySlider,
            static_cast<float>(domain::limits::kMinDockCollapseDelayMs),
            static_cast<float>(domain::limits::kMaxDockCollapseDelayMs),
            static_cast<float>(settings_.dockCollapseDelayMs), ActiveSlider::DockCollapseDelay,
            std::to_string(settings_.dockCollapseDelayMs) + " ms", 54.0f, 523u);
        drawSliderRow(r0 + dStride * 4.0f, rowH, "顶栏悬停浮现延迟", "slider_toolbar_delay", lo.toolbarDelaySlider,
            static_cast<float>(domain::limits::kMinToolbarRevealDelayMs),
            static_cast<float>(domain::limits::kMaxToolbarRevealDelayMs),
            static_cast<float>(settings_.toolbarRevealDelayMs), ActiveSlider::ToolbarRevealDelay,
            std::to_string(settings_.toolbarRevealDelayMs) + " ms", 54.0f, 524u);
    } else {
        const float dStride = 58.0f;
        const float rowH = 48.0f;

        drawToggleRow(r0, rowH, "开机静默启动", "toggle_startup", lo.startupToggle, settings_.launchAtStartup, 530u);
        drawToggleRow(r0 + dStride, rowH, "减少动效（立即响应）", "toggle_reduce_motion",
            lo.reduceMotionToggle, settings_.reduceMotionOverride, 531u);
        drawToggleRow(r0 + dStride * 2.0f, rowH, "减少透明（高对比实体）", "toggle_reduce_trans",
            lo.reduceTransToggle, settings_.reduceTransparencyOverride, 532u);

        list.addRoundedRect(lo.hotkeyCard, 12.0f, tokens.cardSurfaceFill, tokens.popoverBorder, 1.0f);
        list.addText({lo.hotkeyCard.x + 14.0f, lo.hotkeyCard.y + 10.0f, 240.0f, 22.0f},
            "全局快捷键（点击右侧按键重新录制）", tokens.primaryText, 12.0f, kit::TextAlign::Left, true);

        auto drawHotkeyRow = [&](float rowY, std::string_view label, const char* id,
                                 kit::RectF btnRect, const std::string& spec, bool ok, bool recording) {
            list.addText({lo.hotkeyCard.x + 14.0f, rowY, 150.0f, 26.0f},
                std::string(label), tokens.secondaryText, 12.0f, kit::TextAlign::Left);
            const kit::RgbaColor pillBg = recording
                ? tokens.buttonActiveFill
                : (hoveredId_ == id ? tokens.buttonHoverFill : tokens.inputFill);
            const kit::RgbaColor pillBorder = recording ? tokens.accent : tokens.popoverBorder;
            list.addRoundedRect(btnRect, 7.0f, pillBg, pillBorder, recording ? 1.5f : 1.0f);
            list.addText(btnRect, recording ? "请按组合键..." : spec,
                recording ? tokens.accent : tokens.primaryText, 11.0f, kit::TextAlign::Center, recording, true);
            list.addText({lo.hotkeyCard.right() - 74.0f, rowY, 60.0f, 26.0f},
                ok ? "已启用" : "冲突", ok ? tokens.accent : tokens.dangerAccent, 11.0f, kit::TextAlign::Right);
            if (hoveredId_ == id && !recording) {
                tipAnchor = btnRect;
                tipText = "点击录制新快捷键 (Esc 取消)";
            }
        };

        drawHotkeyRow(lo.hotkeyCard.y + 42.0f, "新建便签", "hotkey_new_note",
            lo.hotkeyNewNoteBtn, settings_.hotkeyNewNote, hotkeyStatus_.newNoteRegistered,
            recordingHotkey_ == HotkeyEditTarget::NewNote);
        drawHotkeyRow(lo.hotkeyCard.y + 74.0f, "显示 / 隐藏全部", "hotkey_toggle_show",
            lo.hotkeyToggleShowBtn, settings_.hotkeyToggleShow, hotkeyStatus_.toggleShowRegistered,
            recordingHotkey_ == HotkeyEditTarget::ToggleShow);
    }

    const std::string footer = "GlassNote v" + std::string(domain::appVersion()) + " · 纯本地零遥测";
    list.addText({kPadDip, viewportDip_.height - 32.0f, cardW, 20.0f},
        footer, tokens.secondaryText, 11.0f, kit::TextAlign::Center, false, true);

    if (!tipText.empty() && tipAnchor.isValid()) {
        kit::drawGlassTooltip(list, viewportDip_, tipAnchor, tipText, tokens);
    }
    return list;
}

} // namespace gn::ui::panels
