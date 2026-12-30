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
    recordingHotkey_ = HotkeyEditTarget::None;
    hoveredId_.clear();
    pressedId_.clear();
}

void SettingsPanelController::resetTransientState() {
    activeTab_ = SettingsTab::Appearance;
    activeSlider_ = ActiveSlider::None;
    recordingHotkey_ = HotkeyEditTarget::None;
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
    lo.hotkeyNewNoteBtn = {lo.hotkeyCard.right() - 186.0f, lo.hotkeyCard.y + 44.0f, 108.0f, 24.0f};
    lo.hotkeyToggleShowBtn = {lo.hotkeyCard.right() - 186.0f, lo.hotkeyCard.y + 76.0f, 108.0f, 24.0f};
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
        if (lo.hotkeyNewNoteBtn.contains(ptDip)) return "hotkey_new_note";
        if (lo.hotkeyToggleShowBtn.contains(ptDip)) return "hotkey_toggle_show";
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
        recordingHotkey_ = HotkeyEditTarget::None;
        ev.closeRequested = true;
        return ev;
    }
    if (hit == "settings_tabs") {
        if (const auto idx = kit::segmentedPillHitTest(lo.tabBar, 3u, ptDip)) {
            activeTab_ = static_cast<SettingsTab>(*idx);
            recordingHotkey_ = HotkeyEditTarget::None;
            ev.visualDirty = true;
        }
        return ev;
    }
    if (hit == "hotkey_new_note") {
        recordingHotkey_ = (recordingHotkey_ == HotkeyEditTarget::NewNote)
            ? HotkeyEditTarget::None : HotkeyEditTarget::NewNote;
        ev.visualDirty = true;
        return ev;
    }
    if (hit == "hotkey_toggle_show") {
        recordingHotkey_ = (recordingHotkey_ == HotkeyEditTarget::ToggleShow)
            ? HotkeyEditTarget::None : HotkeyEditTarget::ToggleShow;
        ev.visualDirty = true;
        return ev;
    }
    if (recordingHotkey_ != HotkeyEditTarget::None) {
        recordingHotkey_ = HotkeyEditTarget::None;
        ev.visualDirty = true;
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

SettingsPanelEvent SettingsPanelController::onKeyDown(
    uint32_t vkCode, bool ctrlDown, bool shiftDown, bool altDown) {
    SettingsPanelEvent ev{};
    if (recordingHotkey_ != HotkeyEditTarget::None) {
        if (vkCode == kVkEscape) {
            recordingHotkey_ = HotkeyEditTarget::None;
            ev.visualDirty = true;
            return ev;
        }
        // Ignore pure modifier presses until an actual key is pressed with at least one modifier.
        if (vkCode == 0x10u || vkCode == 0x11u || vkCode == 0x12u
            || vkCode == 0xA0u || vkCode == 0xA1u || vkCode == 0xA2u || vkCode == 0xA3u
            || vkCode == 0xA4u || vkCode == 0xA5u) {
            return ev;
        }
        if (!ctrlDown && !altDown && !shiftDown) {
            return ev;
        }
        std::string keyName;
        if (vkCode >= 'A' && vkCode <= 'Z') {
            keyName.push_back(static_cast<char>(vkCode));
        } else if (vkCode >= '0' && vkCode <= '9') {
            keyName.push_back(static_cast<char>(vkCode));
        } else if (vkCode >= 0x70u && vkCode <= 0x7Bu) {
            keyName = "F" + std::to_string(vkCode - 0x70u + 1u);
        } else {
            return ev;
        }
        std::string spec;
        if (ctrlDown) spec += "Ctrl+";
        if (altDown) spec += "Alt+";
        if (shiftDown) spec += "Shift+";
        spec += keyName;

        const domain::AppSettings before = settings_;
        if (recordingHotkey_ == HotkeyEditTarget::NewNote) {
            settings_.hotkeyNewNote = spec;
        } else if (recordingHotkey_ == HotkeyEditTarget::ToggleShow) {
            settings_.hotkeyToggleShow = spec;
        }
        recordingHotkey_ = HotkeyEditTarget::None;
        domain::sanitize(settings_);
        if (!(settings_ == before)) {
            ev.updatedSettings = settings_;
        }
        ev.visualDirty = true;
        return ev;
    }
    if (vkCode == kVkEscape) {
        ev.closeRequested = true;
    }
    return ev;
}

} // namespace gn::ui::panels
