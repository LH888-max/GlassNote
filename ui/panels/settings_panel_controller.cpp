#include "panels/settings_panel_controller.h"

#include "domain/version_info.h"

#include <algorithm>
#include <cmath>

namespace gn::ui::panels {

namespace {

constexpr uint32_t kVkEscape = 0x1Bu;
constexpr float kPadDip = 16.0f;

constexpr domain::NoteTint kAllTints[6] = {
    domain::NoteTint::Frost,
    domain::NoteTint::Sunbeam,
    domain::NoteTint::Mist,
    domain::NoteTint::Sage,
    domain::NoteTint::Blush,
    domain::NoteTint::Lavender,
};

[[nodiscard]] size_t themeModeToIndex(domain::ThemeMode mode) noexcept {
    switch (mode) {
        case domain::ThemeMode::System: return 0u;
        case domain::ThemeMode::Light: return 1u;
        case domain::ThemeMode::Dark: return 2u;
    }
    return 0u;
}

[[nodiscard]] domain::ThemeMode indexToThemeMode(size_t idx) noexcept {
    switch (idx) {
        case 1u: return domain::ThemeMode::Light;
        case 2u: return domain::ThemeMode::Dark;
        default: return domain::ThemeMode::System;
    }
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

void SettingsPanelController::setViewportDip(kit::SizeF sizeDip) {
    viewportDip_.width = std::max(kMinWidthDip, sizeDip.width);
    viewportDip_.height = std::max(kMinHeightDip, sizeDip.height);
}

void SettingsPanelController::setSettings(const domain::AppSettings& settings) {
    settings_ = settings;
    domain::sanitize(settings_);
}

void SettingsPanelController::setHotkeyStatus(HotkeyDisplayStatus status) {
    hotkeyStatus_ = std::move(status);
}

void SettingsPanelController::setActiveTab(SettingsTab tab) {
    activeTab_ = tab;
    activeSlider_ = ActiveSlider::None;
    hoveredId_.clear();
    pressedId_.clear();
}

void SettingsPanelController::resetTransientState() {
    activeTab_ = SettingsTab::Appearance;
    activeSlider_ = ActiveSlider::None;
    hoveredId_.clear();
    pressedId_.clear();
    hoveredTabIdx_.reset();
    hoveredThemeIdx_.reset();
    hoveredFontIdx_.reset();
}

SettingsPanelController::Layout SettingsPanelController::computeLayout() const noexcept {
    Layout lo{};
    const float w = viewportDip_.width;
    const float cardW = w - kPadDip * 2.0f;
    const float rightEdge = kPadDip + cardW - 14.0f;

    lo.closeBtn = {w - kPadDip - 26.0f, 14.0f, 26.0f, 26.0f};
    lo.tabBar = {kPadDip, 50.0f, cardW, 30.0f};

    // Tab 0: Appearance (6 rows, y = 92, stride = 56)
    const float r0 = 92.0f;
    const float stride = 56.0f;
    lo.themeSeg = {rightEdge - 216.0f, r0 + 9.0f, 216.0f, 28.0f};

    const float swatchR = r0 + stride;
    const float swatchTotalW = 6.0f * 24.0f + 5.0f * 8.0f;
    const float swatchX0 = rightEdge - swatchTotalW;
    for (int i = 0; i < 6; ++i) {
        lo.swatches[i] = {swatchX0 + static_cast<float>(i) * 32.0f, swatchR + 11.0f, 24.0f, 24.0f};
    }

    const float fontR = r0 + stride * 2.0f;
    lo.fontPlusBtn = {rightEdge - 26.0f, fontR + 10.0f, 26.0f, 26.0f};
    lo.fontSizeLabel = {lo.fontPlusBtn.x - 42.0f, fontR + 10.0f, 40.0f, 26.0f};
    lo.fontMinusBtn = {lo.fontSizeLabel.x - 28.0f, fontR + 10.0f, 26.0f, 26.0f};
    lo.fontSeg = {lo.fontMinusBtn.x - 10.0f - 156.0f, fontR + 9.0f, 156.0f, 28.0f};

    const float actR = r0 + stride * 3.0f;
    lo.activeSlider = {rightEdge - 56.0f - 168.0f, actR + 13.0f, 168.0f, 20.0f};
    const float inactR = r0 + stride * 4.0f;
    lo.inactiveSlider = {rightEdge - 56.0f - 168.0f, inactR + 13.0f, 168.0f, 20.0f};
    const float fadeR = r0 + stride * 5.0f;
    lo.fadeToggle = {rightEdge - 36.0f, fadeR + 13.0f, 36.0f, 20.0f};

    // Tab 1: Dock & Interaction (5 rows, y = 92, stride = 58)
    const float dStride = 58.0f;
    lo.dockToggle = {rightEdge - 36.0f, r0 + 14.0f, 36.0f, 20.0f};
    lo.thresholdSlider = {rightEdge - 62.0f - 168.0f, r0 + dStride + 14.0f, 168.0f, 20.0f};
    lo.hoverDelaySlider = {rightEdge - 62.0f - 168.0f, r0 + dStride * 2.0f + 14.0f, 168.0f, 20.0f};
    lo.collapseDelaySlider = {rightEdge - 62.0f - 168.0f, r0 + dStride * 3.0f + 14.0f, 168.0f, 20.0f};
    lo.toolbarDelaySlider = {rightEdge - 62.0f - 168.0f, r0 + dStride * 4.0f + 14.0f, 168.0f, 20.0f};

    // Tab 2: General (3 toggle rows + hotkey card)
    lo.startupToggle = {rightEdge - 36.0f, r0 + 14.0f, 36.0f, 20.0f};
    lo.reduceMotionToggle = {rightEdge - 36.0f, r0 + dStride + 14.0f, 36.0f, 20.0f};
    lo.reduceTransToggle = {rightEdge - 36.0f, r0 + dStride * 2.0f + 14.0f, 36.0f, 20.0f};
    lo.hotkeyCard = {kPadDip, r0 + dStride * 3.0f, cardW, 114.0f};
    return lo;
}

std::string SettingsPanelController::hitTestControlId(
    kit::PointF ptDip, const Layout& lo) const {
    if (lo.closeBtn.contains(ptDip)) return "settings_close";
    if (lo.tabBar.contains(ptDip)) return "settings_tabs";

    if (activeTab_ == SettingsTab::Appearance) {
        if (lo.themeSeg.contains(ptDip)) return "theme_seg";
        for (int i = 0; i < 6; ++i) {
            if (lo.swatches[i].contains(ptDip)) return "swatch_" + std::to_string(i);
        }
        if (lo.fontSeg.contains(ptDip)) return "font_seg";
        if (lo.fontMinusBtn.contains(ptDip)) return "font_minus";
        if (lo.fontPlusBtn.contains(ptDip)) return "font_plus";
        if (lo.activeSlider.contains(ptDip)) return "slider_active";
        if (lo.inactiveSlider.contains(ptDip)) return "slider_inactive";
        if (lo.fadeToggle.contains(ptDip)) return "toggle_fade";
    } else if (activeTab_ == SettingsTab::Dock) {
        if (lo.dockToggle.contains(ptDip)) return "toggle_dock";
        if (lo.thresholdSlider.contains(ptDip)) return "slider_threshold";
        if (lo.hoverDelaySlider.contains(ptDip)) return "slider_hover_delay";
        if (lo.collapseDelaySlider.contains(ptDip)) return "slider_collapse_delay";
        if (lo.toolbarDelaySlider.contains(ptDip)) return "slider_toolbar_delay";
    } else {
        if (lo.startupToggle.contains(ptDip)) return "toggle_startup";
        if (lo.reduceMotionToggle.contains(ptDip)) return "toggle_reduce_motion";
        if (lo.reduceTransToggle.contains(ptDip)) return "toggle_reduce_trans";
    }
    return {};
}

bool SettingsPanelController::hitTestInteractive(kit::PointF ptDip) const noexcept {
    if (activeSlider_ != ActiveSlider::None) {
        return true;
    }
    const auto lo = computeLayout();
    return !hitTestControlId(ptDip, lo).empty();
}

bool SettingsPanelController::updateSliderValue(
    ActiveSlider slider, float xDip, const Layout& lo) {
    const domain::AppSettings before = settings_;
    switch (slider) {
        case ActiveSlider::None:
            return false;
        case ActiveSlider::ActiveOpacity:
            settings_.activeOpacity = kit::glassSliderValueFromX(
                lo.activeSlider, xDip, domain::limits::kMinOpacity, domain::limits::kMaxOpacity);
            break;
        case ActiveSlider::InactiveOpacity:
            settings_.inactiveOpacity = kit::glassSliderValueFromX(
                lo.inactiveSlider, xDip, domain::limits::kMinOpacity, domain::limits::kMaxOpacity);
            break;
        case ActiveSlider::DockThreshold:
            settings_.dockSnapThresholdDip = static_cast<int32_t>(std::lround(
                kit::glassSliderValueFromX(
                    lo.thresholdSlider, xDip,
                    static_cast<float>(domain::limits::kMinDockSnapThresholdDip),
                    static_cast<float>(domain::limits::kMaxDockSnapThresholdDip))));
            break;
        case ActiveSlider::DockHoverDelay:
            settings_.dockHoverDelayMs = static_cast<uint32_t>(std::lround(
                kit::glassSliderValueFromX(
                    lo.hoverDelaySlider, xDip,
                    static_cast<float>(domain::limits::kMinDockHoverDelayMs),
                    static_cast<float>(domain::limits::kMaxDockHoverDelayMs))));
            break;
        case ActiveSlider::DockCollapseDelay:
            settings_.dockCollapseDelayMs = static_cast<uint32_t>(std::lround(
                kit::glassSliderValueFromX(
                    lo.collapseDelaySlider, xDip,
                    static_cast<float>(domain::limits::kMinDockCollapseDelayMs),
                    static_cast<float>(domain::limits::kMaxDockCollapseDelayMs))));
            break;
        case ActiveSlider::ToolbarRevealDelay:
            settings_.toolbarRevealDelayMs = static_cast<uint32_t>(std::lround(
                kit::glassSliderValueFromX(
                    lo.toolbarDelaySlider, xDip,
                    static_cast<float>(domain::limits::kMinToolbarRevealDelayMs),
                    static_cast<float>(domain::limits::kMaxToolbarRevealDelayMs))));
            break;
    }
    domain::sanitize(settings_);
    return !(settings_ == before);
}

SettingsPanelEvent SettingsPanelController::onPointerMove(kit::PointF ptDip) {
    SettingsPanelEvent ev{};
    const auto lo = computeLayout();
    if (activeSlider_ != ActiveSlider::None) {
        if (updateSliderValue(activeSlider_, ptDip.x, lo)) {
            ev.updatedSettings = settings_;
            ev.persistImmediately = false;
            ev.visualDirty = true;
        }
        return ev;
    }

    const std::string hit = hitTestControlId(ptDip, lo);
    const auto tabIdx = kit::segmentedPillHitTest(lo.tabBar, 3u, ptDip);
    const auto themeIdx = (activeTab_ == SettingsTab::Appearance)
        ? kit::segmentedPillHitTest(lo.themeSeg, 3u, ptDip) : std::nullopt;
    const auto fontIdx = (activeTab_ == SettingsTab::Appearance)
        ? kit::segmentedPillHitTest(lo.fontSeg, 3u, ptDip) : std::nullopt;

    if (hit != hoveredId_ || tabIdx != hoveredTabIdx_
        || themeIdx != hoveredThemeIdx_ || fontIdx != hoveredFontIdx_) {
        hoveredId_ = hit;
        hoveredTabIdx_ = tabIdx;
        hoveredThemeIdx_ = themeIdx;
        hoveredFontIdx_ = fontIdx;
        ev.visualDirty = true;
    }
    return ev;
}

SettingsPanelEvent SettingsPanelController::onPointerLeave() {
    SettingsPanelEvent ev{};
    if (activeSlider_ != ActiveSlider::None) {
        return ev;
    }
    if (!hoveredId_.empty() || hoveredTabIdx_.has_value()
        || hoveredThemeIdx_.has_value() || hoveredFontIdx_.has_value()) {
        hoveredId_.clear();
        hoveredTabIdx_.reset();
        hoveredThemeIdx_.reset();
        hoveredFontIdx_.reset();
        ev.visualDirty = true;
    }
    return ev;
}

SettingsPanelEvent SettingsPanelController::onPointerDown(kit::PointF ptDip) {
    SettingsPanelEvent ev{};
    const auto lo = computeLayout();
    const std::string hit = hitTestControlId(ptDip, lo);
    pressedId_ = hit;
    hoveredId_ = hit;
    ev.visualDirty = !hit.empty();

    auto startSlider = [&](ActiveSlider s) {
        activeSlider_ = s;
        if (updateSliderValue(s, ptDip.x, lo)) {
            ev.updatedSettings = settings_;
            ev.persistImmediately = false;
        }
        ev.visualDirty = true;
    };

    if (hit == "slider_active") startSlider(ActiveSlider::ActiveOpacity);
    else if (hit == "slider_inactive") startSlider(ActiveSlider::InactiveOpacity);
    else if (hit == "slider_threshold") startSlider(ActiveSlider::DockThreshold);
    else if (hit == "slider_hover_delay") startSlider(ActiveSlider::DockHoverDelay);
    else if (hit == "slider_collapse_delay") startSlider(ActiveSlider::DockCollapseDelay);
    else if (hit == "slider_toolbar_delay") startSlider(ActiveSlider::ToolbarRevealDelay);
    return ev;
}

SettingsPanelEvent SettingsPanelController::onPointerUp(kit::PointF ptDip) {
    SettingsPanelEvent ev{};
    const auto lo = computeLayout();
    if (activeSlider_ != ActiveSlider::None) {
        (void)updateSliderValue(activeSlider_, ptDip.x, lo);
        ev.updatedSettings = settings_;
        ev.persistImmediately = true;
        activeSlider_ = ActiveSlider::None;
        pressedId_.clear();
        ev.visualDirty = true;
        return ev;
    }

    const std::string hit = hitTestControlId(ptDip, lo);
    const std::string wasPressed = pressedId_;
    pressedId_.clear();
    if (!wasPressed.empty()) {
        ev.visualDirty = true;
    }
    if (hit.empty() || hit != wasPressed) {
        return ev;
    }

    if (hit == "settings_close") {
        ev.closeRequested = true;
        return ev;
    }
    if (hit == "settings_tabs") {
        if (const auto idx = kit::segmentedPillHitTest(lo.tabBar, 3u, ptDip)) {
            activeTab_ = static_cast<SettingsTab>(*idx);
            ev.visualDirty = true;
        }
        return ev;
    }

    const domain::AppSettings before = settings_;
    if (hit == "theme_seg") {
        if (const auto idx = kit::segmentedPillHitTest(lo.themeSeg, 3u, ptDip)) {
            settings_.themeMode = indexToThemeMode(*idx);
        }
    } else if (hit.rfind("swatch_", 0) == 0) {
        const int idx = std::clamp(std::stoi(hit.substr(7)), 0, 5);
        settings_.defaultTint = kAllTints[idx];
    } else if (hit == "font_seg") {
        if (const auto idx = kit::segmentedPillHitTest(lo.fontSeg, 3u, ptDip)) {
            settings_.defaultFont.family = std::string(kit::kFontPresets[*idx].family);
        }
    } else if (hit == "font_minus") {
        settings_.defaultFont.sizePt = std::max(
            domain::limits::kMinFontSizePt, settings_.defaultFont.sizePt - 1.0f);
    } else if (hit == "font_plus") {
        settings_.defaultFont.sizePt = std::min(
            domain::limits::kMaxFontSizePt, settings_.defaultFont.sizePt + 1.0f);
    } else if (hit == "toggle_fade") {
        settings_.fadeWhenInactive = !settings_.fadeWhenInactive;
    } else if (hit == "toggle_dock") {
        settings_.dockEnabled = !settings_.dockEnabled;
    } else if (hit == "toggle_startup") {
        settings_.launchAtStartup = !settings_.launchAtStartup;
    } else if (hit == "toggle_reduce_motion") {
        settings_.reduceMotionOverride = !settings_.reduceMotionOverride;
    } else if (hit == "toggle_reduce_trans") {
        settings_.reduceTransparencyOverride = !settings_.reduceTransparencyOverride;
    }

    domain::sanitize(settings_);
    if (!(settings_ == before)) {
        ev.updatedSettings = settings_;
        ev.visualDirty = true;
    }
    return ev;
}

SettingsPanelEvent SettingsPanelController::onPointerCancel() {
    SettingsPanelEvent ev{};
    if (activeSlider_ != ActiveSlider::None) {
        ev.updatedSettings = settings_;
        ev.persistImmediately = true;
        activeSlider_ = ActiveSlider::None;
        ev.visualDirty = true;
    }
    if (!pressedId_.empty()) {
        pressedId_.clear();
        ev.visualDirty = true;
    }
    return ev;
}

SettingsPanelEvent SettingsPanelController::onKeyDown(uint32_t vkCode) {
    SettingsPanelEvent ev{};
    if (vkCode == kVkEscape) {
        ev.closeRequested = true;
    }
    return ev;
}

kit::UiDrawList SettingsPanelController::buildDrawList(
    const kit::ThemeTokens& tokens,
    kit::LayoutAuditList* audit) const {
    kit::UiDrawList list;
    const auto lo = computeLayout();
    const float cardW = viewportDip_.width - kPadDip * 2.0f;

    // Header
    list.addText({kPadDip + 2.0f, 14.0f, 120.0f, 26.0f}, "偏好设置", tokens.primaryText, 15.0f, kit::TextAlign::Left, true);
    kit::drawGlassButton(list, {
        "settings_close", lo.closeBtn, kit::IconId::Close, {}, std::nullopt,
        hoveredId_ == "settings_close", pressedId_ == "settings_close", false, false, 1.0f, 11.5f, 501u
    }, tokens, audit);

    // Unified Panel category SegmentedPill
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
                false, 1.0f, 11.0f, 511u
            }, tokens, audit);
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
            hoveredId_ == "font_minus", pressedId_ == "font_minus", false, false, 1.0f, 11.0f, 512u
        }, tokens, audit);
        list.addText(lo.fontSizeLabel,
            std::to_string(static_cast<int>(std::lround(settings_.defaultFont.sizePt))) + " pt",
            tokens.primaryText, 11.5f, kit::TextAlign::Center, false, true);
        kit::drawGlassButton(list, {
            "font_plus", lo.fontPlusBtn, kit::IconId::Plus, {}, std::nullopt,
            hoveredId_ == "font_plus", pressedId_ == "font_plus", false, false, 1.0f, 11.0f, 512u
        }, tokens, audit);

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

        // Hotkey summary card
        list.addRoundedRect(lo.hotkeyCard, 12.0f, tokens.cardSurfaceFill, tokens.popoverBorder, 1.0f);
        list.addText({lo.hotkeyCard.x + 14.0f, lo.hotkeyCard.y + 10.0f, 140.0f, 22.0f},
            "全局快捷键", tokens.primaryText, 12.5f, kit::TextAlign::Left, true);

        auto drawHotkeyRow = [&](float rowY, std::string_view label, const std::string& spec, bool ok) {
            list.addText({lo.hotkeyCard.x + 14.0f, rowY, 150.0f, 26.0f},
                std::string(label), tokens.secondaryText, 12.0f, kit::TextAlign::Left);
            const kit::RectF keyPill{lo.hotkeyCard.right() - 156.0f, rowY + 2.0f, 74.0f, 22.0f};
            list.addRoundedRect(keyPill, 6.0f, tokens.inputFill, tokens.popoverBorder, 1.0f);
            list.addText(keyPill, spec, tokens.primaryText, 11.0f, kit::TextAlign::Center, false, true);
            list.addText({lo.hotkeyCard.right() - 74.0f, rowY, 60.0f, 26.0f},
                ok ? "已启用" : "冲突", ok ? tokens.accent : tokens.dangerAccent, 11.0f, kit::TextAlign::Right);
        };

        drawHotkeyRow(lo.hotkeyCard.y + 42.0f, "新建便签", settings_.hotkeyNewNote, hotkeyStatus_.newNoteRegistered);
        drawHotkeyRow(lo.hotkeyCard.y + 74.0f, "显示 / 隐藏全部", settings_.hotkeyToggleShow, hotkeyStatus_.toggleShowRegistered);
    }

    // Version footer (Single Source of Truth from domain::appVersion)
    const std::string footer = "GlassNote v" + std::string(domain::appVersion()) + " · 纯本地零遥测";
    list.addText({kPadDip, viewportDip_.height - 32.0f, cardW, 20.0f},
        footer, tokens.secondaryText, 11.0f, kit::TextAlign::Center, false, true);

    return list;
}

} // namespace gn::ui::panels
