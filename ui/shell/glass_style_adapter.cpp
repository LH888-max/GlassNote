#include "shell/glass_style_adapter.h"

#include <algorithm>

namespace gn::shell {

namespace {

[[nodiscard]] constexpr gfx::RgbaF toGfxRgba(ui::kit::RgbaColor c) noexcept {
    return {c.r, c.g, c.b, c.a};
}

} // namespace

gfx::GlassSurfaceStyle makeGlassSurfaceStyle(
    const ui::kit::ThemeTokens& tokens,
    domain::NoteTint tint,
    gfx::BackdropTier tier,
    float surfaceOpacity) noexcept {
    const ui::kit::TintPalette pal = ui::kit::tintPalette(tint, tokens.dark);

    gfx::GlassSurfaceStyle style{};
    style.cornerRadiusDip = tokens.windowCornerRadiusDip;
    style.backdropBlurDip = tokens.backdropBlurDip;
    style.backdropSaturation = tokens.backdropSaturation;
    style.tier = tier;
    style.dark = tokens.dark;
    style.surfaceOpacity = std::clamp(
        surfaceOpacity, domain::limits::kMinOpacity, domain::limits::kMaxOpacity);

    if (tier == gfx::BackdropTier::HighContrastSolid) {
        style.tintFill = toGfxRgba(pal.solidFill);
        style.safetyVeil = {0.0f, 0.0f, 0.0f, 0.0f};
    } else if (tier == gfx::BackdropTier::FrostedFallback) {
        ui::kit::RgbaColor frosted = pal.glassFill;
        frosted.a = std::min(0.88f, frosted.a + 0.22f);
        style.tintFill = toGfxRgba(frosted);
        style.safetyVeil = toGfxRgba(tokens.safetyVeil);
    } else {
        style.tintFill = toGfxRgba(pal.glassFill);
        style.safetyVeil = toGfxRgba(tokens.safetyVeil);
    }

    style.fresnelTopLeft = toGfxRgba(tokens.fresnelTopLeft);
    style.fresnelBottomRight = toGfxRgba(tokens.fresnelBottomRight);
    style.outerHairline = toGfxRgba(tokens.outerHairline);
    style.cursorSheen = toGfxRgba(tokens.cursorSheen);
    style.cursorSheenRadiusDip = tokens.cursorSheenRadiusDip;
    style.dragHandlePill = toGfxRgba(tokens.dragHandlePill);

    style.primaryText = toGfxRgba(tokens.primaryText);
    style.secondaryText = toGfxRgba(tokens.secondaryText);
    style.accent = toGfxRgba(tokens.accent);
    style.selectionFill = toGfxRgba(tokens.selectionFill);
    return style;
}

} // namespace gn::shell
