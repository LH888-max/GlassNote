#pragma once

#include "domain/note_types.h"

#include <cstdint>
#include <string_view>

namespace gn::ui::kit {

struct RgbaColor {
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    float a = 1.0f;
};

struct TintPalette {
    RgbaColor glassFill{};
    RgbaColor solidFill{};
    RgbaColor capsuleGlow{};
};

struct ThemeTokens {
    bool dark = false;

    // Geometry (concentric radii: inner = max(6, outer - padding))
    float windowCornerRadiusDip = 20.0f;
    float popoverCornerRadiusDip = 14.0f;
    float itemCornerRadiusDip = 10.0f;
    float pillCornerRadiusDip = 999.0f;
    float contentPaddingDip = 14.0f;
    float topDragBarHeightDip = 28.0f;
    float iconStrokeWidthDip = 1.5f;

    // L0 Backdrop optical parameters
    float backdropBlurDip = 24.0f;
    float backdropSaturation = 1.35f;

    // L1 Adaptive luminance safety veil (guarantees WCAG >= 4.5:1 on any wallpaper)
    RgbaColor safetyVeil{};

    // L2 Fresnel specular inner highlight, outer hairline, cursor sheen, popover pill
    RgbaColor fresnelTopLeft{};
    RgbaColor fresnelBottomRight{};
    RgbaColor outerHairline{};
    RgbaColor cursorSheen{};
    float cursorSheenRadiusDip = 160.0f;
    RgbaColor dragHandlePill{};
    RgbaColor popoverPillFill{};
    RgbaColor popoverSurfaceFill{};
    RgbaColor popoverBorder{};
    RgbaColor shadowOuter{};
    RgbaColor shadowInner{};
    RgbaColor cardSurfaceFill{};
    RgbaColor inputFill{};
    RgbaColor modalScrim{};
    RgbaColor dividerLine{};
    RgbaColor buttonHoverFill{};
    RgbaColor buttonPressedFill{};
    RgbaColor buttonActiveFill{};
    RgbaColor trackFill{};
    RgbaColor knobFill{};
    RgbaColor toastFill{};
    RgbaColor toastText{};
    RgbaColor dangerAccent{};

    // L3 Typography & semantic colors
    RgbaColor primaryText{};
    RgbaColor secondaryText{};
    RgbaColor accent{};
    RgbaColor selectionFill{};

    // Spring & interaction timing (single source of truth)
    float springStiffness = 380.0f;
    float springDamping = 30.0f;
    float toolbarSpringStiffness = 420.0f;
    float toolbarSpringDamping = 34.0f;
    float opacitySpringStiffness = 360.0f;
    float opacitySpringDamping = 32.0f;
    uint32_t toastDurationMs = 1800u;
    float dockSnapThresholdDip = static_cast<float>(domain::limits::kDefaultDockSnapThresholdDip);
    uint32_t defaultHoverDelayMs = domain::limits::kDefaultDockHoverDelayMs;
    uint32_t toolbarRevealDelayMs = domain::limits::kDefaultToolbarRevealDelayMs;
};

struct FontPreset {
    std::string_view label;
    std::string_view family;
};

inline constexpr FontPreset kFontPresets[3] = {
    {"标准", domain::limits::kDefaultFontFamily},
    {"雅黑", domain::limits::kDefaultCjkFontFamily},
    {"等宽", domain::limits::kDefaultMonoFontFamily},
};

[[nodiscard]] inline size_t matchFontPresetIndex(std::string_view family) noexcept {
    if (family == domain::limits::kDefaultMonoFontFamily
        || family.find("Mono") != std::string_view::npos
        || family.find("Consolas") != std::string_view::npos) {
        return 2u;
    }
    if (family == domain::limits::kDefaultCjkFontFamily
        || family.find("YaHei") != std::string_view::npos) {
        return 1u;
    }
    return 0u;
}

[[nodiscard]] ThemeTokens defaultThemeTokens(bool dark) noexcept;
[[nodiscard]] TintPalette tintPalette(domain::NoteTint tint, bool dark) noexcept;
[[nodiscard]] RgbaColor scaleAlpha(RgbaColor color, float alphaFactor) noexcept;

// WCAG 2.1 color & contrast utilities (used by adaptive readability and T2 contract gates).
[[nodiscard]] RgbaColor alphaBlendOver(RgbaColor fg, RgbaColor bg) noexcept;
[[nodiscard]] float relativeLuminance(RgbaColor srgb) noexcept;
[[nodiscard]] float contrastRatio(RgbaColor fg, RgbaColor bg) noexcept;

} // namespace gn::ui::kit
