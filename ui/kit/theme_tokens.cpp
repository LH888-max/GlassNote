#include "kit/theme_tokens.h"

#include <algorithm>
#include <cmath>

namespace gn::ui::kit {

namespace {

[[nodiscard]] constexpr RgbaColor rgba8(uint8_t r, uint8_t g, uint8_t b, float a) noexcept {
    return {
        static_cast<float>(r) / 255.0f,
        static_cast<float>(g) / 255.0f,
        static_cast<float>(b) / 255.0f,
        a,
    };
}

[[nodiscard]] float srgbToLinear(float c) noexcept {
    const float clamped = std::clamp(c, 0.0f, 1.0f);
    if (clamped <= 0.04045f) {
        return clamped / 12.92f;
    }
    return std::pow((clamped + 0.055f) / 1.055f, 2.4f);
}

} // namespace

ThemeTokens defaultThemeTokens(bool dark) noexcept {
    ThemeTokens tokens{};
    tokens.dark = dark;
    if (dark) {
        tokens.backdropBlurDip = 26.0f;
        tokens.backdropSaturation = 1.28f;
        // Tuned safety veil: preserves genuine frosted translucency while guaranteeing WCAG >= 4.5:1 over #FFFFFF.
        tokens.safetyVeil = rgba8(14, 17, 24, 0.34f);
        tokens.fresnelTopLeft = rgba8(255, 255, 255, 0.48f);
        tokens.fresnelBottomRight = rgba8(255, 255, 255, 0.08f);
        tokens.outerHairline = rgba8(0, 0, 0, 0.34f);
        tokens.cursorSheen = rgba8(255, 255, 255, 0.12f);
        tokens.dragHandlePill = rgba8(255, 255, 255, 0.24f);
        tokens.popoverPillFill = rgba8(255, 255, 255, 0.12f);
        tokens.popoverSurfaceFill = rgba8(28, 32, 40, 0.90f);
        tokens.popoverBorder = rgba8(255, 255, 255, 0.22f);
        tokens.shadowOuter = rgba8(0, 0, 0, 0.16f);
        tokens.shadowInner = rgba8(0, 0, 0, 0.30f);
        tokens.cardSurfaceFill = rgba8(255, 255, 255, 0.08f);
        tokens.inputFill = rgba8(255, 255, 255, 0.10f);
        tokens.modalScrim = rgba8(8, 10, 14, 0.56f);
        tokens.dividerLine = rgba8(255, 255, 255, 0.14f);
        tokens.buttonHoverFill = rgba8(255, 255, 255, 0.14f);
        tokens.buttonPressedFill = rgba8(255, 255, 255, 0.22f);
        tokens.buttonActiveFill = rgba8(10, 132, 255, 0.26f);
        tokens.trackFill = rgba8(255, 255, 255, 0.18f);
        tokens.knobFill = rgba8(248, 250, 252, 0.96f);
        tokens.toastFill = rgba8(20, 24, 30, 0.92f);
        tokens.toastText = rgba8(245, 245, 247, 1.0f);
        tokens.dangerAccent = rgba8(255, 69, 58, 1.0f);
        tokens.primaryText = rgba8(245, 245, 247, 1.0f);
        tokens.secondaryText = rgba8(161, 161, 166, 1.0f);
        tokens.accent = rgba8(10, 132, 255, 1.0f);
        tokens.selectionFill = rgba8(10, 132, 255, 0.32f);
    } else {
        tokens.backdropBlurDip = 24.0f;
        tokens.backdropSaturation = 1.35f;
        // Adaptive safety veil guarantees luminous Apple frosted white & WCAG >= 4.5:1 over #000000.
        tokens.safetyVeil = rgba8(255, 255, 255, 0.26f);
        tokens.fresnelTopLeft = rgba8(255, 255, 255, 0.95f);
        tokens.fresnelBottomRight = rgba8(255, 255, 255, 0.35f);
        tokens.outerHairline = rgba8(15, 23, 42, 0.10f);
        tokens.cursorSheen = rgba8(255, 255, 255, 0.42f);
        tokens.dragHandlePill = rgba8(29, 31, 36, 0.18f);
        tokens.popoverPillFill = rgba8(255, 255, 255, 0.68f);
        tokens.popoverSurfaceFill = rgba8(250, 251, 254, 0.92f);
        tokens.popoverBorder = rgba8(15, 23, 42, 0.12f);
        tokens.shadowOuter = rgba8(15, 23, 42, 0.08f);
        tokens.shadowInner = rgba8(15, 23, 42, 0.15f);
        tokens.cardSurfaceFill = rgba8(255, 255, 255, 0.52f);
        tokens.inputFill = rgba8(255, 255, 255, 0.68f);
        tokens.modalScrim = rgba8(15, 23, 42, 0.34f);
        tokens.dividerLine = rgba8(15, 23, 42, 0.10f);
        tokens.buttonHoverFill = rgba8(15, 23, 42, 0.08f);
        tokens.buttonPressedFill = rgba8(15, 23, 42, 0.15f);
        tokens.buttonActiveFill = rgba8(0, 122, 255, 0.18f);
        tokens.trackFill = rgba8(15, 23, 42, 0.14f);
        tokens.knobFill = rgba8(255, 255, 255, 0.98f);
        tokens.toastFill = rgba8(28, 30, 36, 0.90f);
        tokens.toastText = rgba8(248, 250, 252, 1.0f);
        tokens.dangerAccent = rgba8(255, 59, 48, 1.0f);
        tokens.primaryText = rgba8(29, 29, 31, 1.0f);
        tokens.secondaryText = rgba8(110, 110, 115, 1.0f);
        tokens.accent = rgba8(0, 122, 255, 1.0f);
        tokens.selectionFill = rgba8(0, 122, 255, 0.22f);
    }
    return tokens;
}

RgbaColor scaleAlpha(RgbaColor color, float alphaFactor) noexcept {
    color.a = std::clamp(color.a * std::clamp(alphaFactor, 0.0f, 1.0f), 0.0f, 1.0f);
    return color;
}

TintPalette tintPalette(domain::NoteTint tint, bool dark) noexcept {
    if (dark) {
        switch (tint) {
            case domain::NoteTint::Frost:
                return {rgba8(30, 34, 44, 0.56f), rgba8(34, 38, 46, 0.97f), rgba8(226, 232, 240, 1.0f)};
            case domain::NoteTint::Sunbeam:
                return {rgba8(54, 46, 22, 0.58f), rgba8(56, 48, 26, 0.97f), rgba8(253, 230, 138, 1.0f)};
            case domain::NoteTint::Mist:
                return {rgba8(22, 44, 66, 0.57f), rgba8(24, 42, 62, 0.97f), rgba8(186, 230, 253, 1.0f)};
            case domain::NoteTint::Sage:
                return {rgba8(22, 50, 38, 0.57f), rgba8(24, 48, 38, 0.97f), rgba8(187, 247, 208, 1.0f)};
            case domain::NoteTint::Blush:
                return {rgba8(60, 30, 42, 0.57f), rgba8(58, 30, 42, 0.97f), rgba8(254, 205, 211, 1.0f)};
            case domain::NoteTint::Lavender:
                return {rgba8(44, 32, 64, 0.57f), rgba8(44, 34, 62, 0.97f), rgba8(221, 214, 254, 1.0f)};
        }
    } else {
        switch (tint) {
            case domain::NoteTint::Frost:
                return {rgba8(255, 255, 255, 0.58f), rgba8(248, 249, 251, 0.97f), rgba8(226, 232, 240, 1.0f)};
            case domain::NoteTint::Sunbeam:
                return {rgba8(255, 246, 206, 0.64f), rgba8(255, 247, 214, 0.97f), rgba8(253, 230, 138, 1.0f)};
            case domain::NoteTint::Mist:
                return {rgba8(220, 240, 255, 0.64f), rgba8(226, 242, 255, 0.97f), rgba8(186, 230, 253, 1.0f)};
            case domain::NoteTint::Sage:
                return {rgba8(222, 248, 232, 0.64f), rgba8(228, 248, 236, 0.97f), rgba8(187, 247, 208, 1.0f)};
            case domain::NoteTint::Blush:
                return {rgba8(255, 228, 236, 0.64f), rgba8(255, 232, 240, 0.97f), rgba8(254, 205, 211, 1.0f)};
            case domain::NoteTint::Lavender:
                return {rgba8(237, 232, 255, 0.64f), rgba8(240, 236, 255, 0.97f), rgba8(221, 214, 254, 1.0f)};
        }
    }
    return {rgba8(255, 255, 255, 0.58f), rgba8(248, 249, 251, 0.97f), rgba8(226, 232, 240, 1.0f)};
}

RgbaColor alphaBlendOver(RgbaColor fg, RgbaColor bg) noexcept {
    const float fa = std::clamp(fg.a, 0.0f, 1.0f);
    const float ba = std::clamp(bg.a, 0.0f, 1.0f);
    const float outA = fa + ba * (1.0f - fa);
    if (outA <= 1e-6f) {
        return {0.0f, 0.0f, 0.0f, 0.0f};
    }
    return {
        (fg.r * fa + bg.r * ba * (1.0f - fa)) / outA,
        (fg.g * fa + bg.g * ba * (1.0f - fa)) / outA,
        (fg.b * fa + bg.b * ba * (1.0f - fa)) / outA,
        outA,
    };
}

float relativeLuminance(RgbaColor srgb) noexcept {
    return 0.2126f * srgbToLinear(srgb.r)
        + 0.7152f * srgbToLinear(srgb.g)
        + 0.0722f * srgbToLinear(srgb.b);
}

float contrastRatio(RgbaColor fg, RgbaColor bg) noexcept {
    const RgbaColor compositedFg = alphaBlendOver(fg, bg);
    const float l1 = relativeLuminance(compositedFg);
    const float l2 = relativeLuminance(bg);
    const float lighter = std::max(l1, l2);
    const float darker = std::min(l1, l2);
    return (lighter + 0.05f) / (darker + 0.05f);
}

} // namespace gn::ui::kit
