#pragma once

#include "domain/note_types.h"

#include <cstdint>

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
    float contentPaddingDip = 14.0f;
    float topDragBarHeightDip = 28.0f;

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

    // L3 Typography & semantic colors
    RgbaColor primaryText{};
    RgbaColor secondaryText{};
    RgbaColor accent{};
    RgbaColor selectionFill{};

    // Interaction thresholds (single source of truth derived from gn::domain::limits)
    float dockSnapThresholdDip = static_cast<float>(domain::limits::kDefaultDockSnapThresholdDip);
    uint32_t defaultHoverDelayMs = domain::limits::kDefaultDockHoverDelayMs;
    uint32_t toolbarRevealDelayMs = domain::limits::kDefaultToolbarRevealDelayMs;
};

[[nodiscard]] ThemeTokens defaultThemeTokens(bool dark) noexcept;
[[nodiscard]] TintPalette tintPalette(domain::NoteTint tint, bool dark) noexcept;

// WCAG 2.1 color & contrast utilities (used by adaptive readability and T2 contract gates).
[[nodiscard]] RgbaColor alphaBlendOver(RgbaColor fg, RgbaColor bg) noexcept;
[[nodiscard]] float relativeLuminance(RgbaColor srgb) noexcept;
[[nodiscard]] float contrastRatio(RgbaColor fg, RgbaColor bg) noexcept;

} // namespace gn::ui::kit
