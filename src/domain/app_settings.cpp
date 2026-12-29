#include "domain/app_settings.h"

#include <algorithm>
#include <cmath>

namespace gn::domain {

namespace {

[[nodiscard]] bool approxEqual(float a, float b) noexcept {
    return std::fabs(a - b) < 1e-4f;
}

void trimOrFallback(std::string& value, std::string_view fallback) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        value.assign(fallback);
    } else {
        const auto last = value.find_last_not_of(" \t\r\n");
        value = value.substr(first, last - first + 1);
    }
}

[[nodiscard]] ThemeMode sanitizeThemeMode(ThemeMode mode) noexcept {
    switch (mode) {
        case ThemeMode::System:
        case ThemeMode::Light:
        case ThemeMode::Dark:
            return mode;
    }
    return ThemeMode::System;
}

[[nodiscard]] NoteTint sanitizeNoteTint(NoteTint tint) noexcept {
    switch (tint) {
        case NoteTint::Frost:
        case NoteTint::Sunbeam:
        case NoteTint::Mist:
        case NoteTint::Sage:
        case NoteTint::Blush:
        case NoteTint::Lavender:
            return tint;
    }
    return NoteTint::Frost;
}

} // namespace

bool AppSettings::operator==(const AppSettings& other) const noexcept {
    return themeMode == other.themeMode
        && defaultTint == other.defaultTint
        && defaultFont == other.defaultFont
        && monoFontFamily == other.monoFontFamily
        && approxEqual(activeOpacity, other.activeOpacity)
        && approxEqual(inactiveOpacity, other.inactiveOpacity)
        && fadeWhenInactive == other.fadeWhenInactive
        && dockEnabled == other.dockEnabled
        && dockSnapThresholdDip == other.dockSnapThresholdDip
        && dockHoverDelayMs == other.dockHoverDelayMs
        && dockCollapseDelayMs == other.dockCollapseDelayMs
        && toolbarRevealDelayMs == other.toolbarRevealDelayMs
        && saveDebounceMs == other.saveDebounceMs
        && launchAtStartup == other.launchAtStartup
        && reduceMotionOverride == other.reduceMotionOverride
        && reduceTransparencyOverride == other.reduceTransparencyOverride
        && hotkeyNewNote == other.hotkeyNewNote
        && hotkeyToggleShow == other.hotkeyToggleShow;
}

void sanitize(AppSettings& settings) {
    settings.themeMode = sanitizeThemeMode(settings.themeMode);
    settings.defaultTint = sanitizeNoteTint(settings.defaultTint);
    sanitize(settings.defaultFont, limits::kDefaultFontFamily);
    trimOrFallback(settings.monoFontFamily, limits::kDefaultMonoFontFamily);

    settings.activeOpacity = clampOpacity(settings.activeOpacity, limits::kDefaultActiveOpacity);
    settings.inactiveOpacity = clampOpacity(settings.inactiveOpacity, limits::kDefaultInactiveOpacity);

    settings.dockSnapThresholdDip = std::clamp(
        settings.dockSnapThresholdDip,
        limits::kMinDockSnapThresholdDip,
        limits::kMaxDockSnapThresholdDip);
    settings.dockHoverDelayMs = std::clamp(
        settings.dockHoverDelayMs,
        limits::kMinDockHoverDelayMs,
        limits::kMaxDockHoverDelayMs);
    settings.dockCollapseDelayMs = std::clamp(
        settings.dockCollapseDelayMs,
        limits::kMinDockCollapseDelayMs,
        limits::kMaxDockCollapseDelayMs);

    settings.toolbarRevealDelayMs = std::clamp(
        settings.toolbarRevealDelayMs,
        limits::kMinToolbarRevealDelayMs,
        limits::kMaxToolbarRevealDelayMs);
    settings.saveDebounceMs = std::clamp(
        settings.saveDebounceMs,
        limits::kMinSaveDebounceMs,
        limits::kMaxSaveDebounceMs);

    trimOrFallback(settings.hotkeyNewNote, limits::kDefaultHotkeyNewNote);
    trimOrFallback(settings.hotkeyToggleShow, limits::kDefaultHotkeyToggleShow);
}

SettingsChangeMask diffSettings(
    const AppSettings& before, const AppSettings& after) noexcept {
    SettingsChangeMask mask = SettingsChangeMask::None;

    if (before.themeMode != after.themeMode
        || before.reduceMotionOverride != after.reduceMotionOverride
        || before.reduceTransparencyOverride != after.reduceTransparencyOverride) {
        mask |= SettingsChangeMask::Theme;
    }
    if (before.defaultTint != after.defaultTint) {
        mask |= SettingsChangeMask::DefaultTint;
    }
    if (!(before.defaultFont == after.defaultFont)
        || before.monoFontFamily != after.monoFontFamily) {
        mask |= SettingsChangeMask::DefaultFont;
    }
    if (!approxEqual(before.activeOpacity, after.activeOpacity)
        || !approxEqual(before.inactiveOpacity, after.inactiveOpacity)
        || before.fadeWhenInactive != after.fadeWhenInactive) {
        mask |= SettingsChangeMask::Opacity;
    }
    if (before.dockEnabled != after.dockEnabled
        || before.dockSnapThresholdDip != after.dockSnapThresholdDip
        || before.dockHoverDelayMs != after.dockHoverDelayMs
        || before.dockCollapseDelayMs != after.dockCollapseDelayMs) {
        mask |= SettingsChangeMask::Dock;
    }
    if (before.toolbarRevealDelayMs != after.toolbarRevealDelayMs
        || before.saveDebounceMs != after.saveDebounceMs
        || before.launchAtStartup != after.launchAtStartup) {
        mask |= SettingsChangeMask::Behavior;
    }
    if (before.hotkeyNewNote != after.hotkeyNewNote
        || before.hotkeyToggleShow != after.hotkeyToggleShow) {
        mask |= SettingsChangeMask::Hotkeys;
    }
    return mask;
}

} // namespace gn::domain
