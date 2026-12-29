#pragma once

#include "domain/note_types.h"

#include <cstdint>
#include <string>

namespace gn::domain {

enum class SettingsChangeMask : uint32_t {
    None        = 0,
    Theme       = 1u << 0,
    DefaultTint = 1u << 1,
    DefaultFont = 1u << 2,
    Opacity     = 1u << 3,
    Dock        = 1u << 4,
    Behavior    = 1u << 5,
    Hotkeys     = 1u << 6,
    All         = 0x7Fu,
};

[[nodiscard]] constexpr SettingsChangeMask operator|(
    SettingsChangeMask a, SettingsChangeMask b) noexcept {
    return static_cast<SettingsChangeMask>(
        static_cast<uint32_t>(a) | static_cast<uint32_t>(b));
}

[[nodiscard]] constexpr SettingsChangeMask operator&(
    SettingsChangeMask a, SettingsChangeMask b) noexcept {
    return static_cast<SettingsChangeMask>(
        static_cast<uint32_t>(a) & static_cast<uint32_t>(b));
}

constexpr SettingsChangeMask& operator|=(
    SettingsChangeMask& a, SettingsChangeMask b) noexcept {
    a = a | b;
    return a;
}

[[nodiscard]] constexpr bool hasAnyChange(
    SettingsChangeMask mask, SettingsChangeMask filter) noexcept {
    return (static_cast<uint32_t>(mask) & static_cast<uint32_t>(filter)) != 0u;
}

struct AppSettings {
    ThemeMode themeMode = ThemeMode::System;
    NoteTint defaultTint = NoteTint::Frost;
    FontSpec defaultFont{};
    std::string monoFontFamily{limits::kDefaultMonoFontFamily};

    float activeOpacity = limits::kDefaultActiveOpacity;
    float inactiveOpacity = limits::kDefaultInactiveOpacity;
    bool fadeWhenInactive = true;

    bool dockEnabled = true;
    int32_t dockSnapThresholdDip = limits::kDefaultDockSnapThresholdDip;
    uint32_t dockHoverDelayMs = limits::kDefaultDockHoverDelayMs;
    uint32_t dockCollapseDelayMs = limits::kDefaultDockCollapseDelayMs;

    uint32_t toolbarRevealDelayMs = limits::kDefaultToolbarRevealDelayMs;
    uint32_t saveDebounceMs = limits::kDefaultSaveDebounceMs;
    bool launchAtStartup = false;
    bool reduceMotionOverride = false;
    bool reduceTransparencyOverride = false;

    std::string hotkeyNewNote{limits::kDefaultHotkeyNewNote};
    std::string hotkeyToggleShow{limits::kDefaultHotkeyToggleShow};

    [[nodiscard]] bool operator==(const AppSettings& other) const noexcept;
};

void sanitize(AppSettings& settings);
[[nodiscard]] SettingsChangeMask diffSettings(
    const AppSettings& before, const AppSettings& after) noexcept;

} // namespace gn::domain
