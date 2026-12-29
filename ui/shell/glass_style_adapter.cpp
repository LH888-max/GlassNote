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

gfx::OverlayDrawList toOverlayDrawList(const ui::kit::UiDrawList& uiList) {
    gfx::OverlayDrawList out;
    out.commands.reserve(uiList.commands.size());
    for (const auto& src : uiList.commands) {
        gfx::OverlayDrawCommand dst{};
        switch (src.op) {
            case ui::kit::UiDrawOp::RoundedRect: dst.op = gfx::OverlayDrawOp::RoundedRect; break;
            case ui::kit::UiDrawOp::Circle:      dst.op = gfx::OverlayDrawOp::Circle; break;
            case ui::kit::UiDrawOp::Line:        dst.op = gfx::OverlayDrawOp::Line; break;
            case ui::kit::UiDrawOp::Text:        dst.op = gfx::OverlayDrawOp::Text; break;
            case ui::kit::UiDrawOp::PushClip:    dst.op = gfx::OverlayDrawOp::PushClip; break;
            case ui::kit::UiDrawOp::PopClip:     dst.op = gfx::OverlayDrawOp::PopClip; break;
        }
        dst.rect = {src.rect.x, src.rect.y, src.rect.width, src.rect.height};
        dst.p0 = {src.p0.x, src.p0.y};
        dst.p1 = {src.p1.x, src.p1.y};
        dst.radiusDip = src.radiusDip;
        dst.strokeWidthDip = src.strokeWidthDip;
        dst.fill = toGfxRgba(src.fill);
        dst.stroke = toGfxRgba(src.stroke);
        dst.text = src.text;
        dst.fontFamily = src.fontFamily;
        dst.fontSizeDip = src.fontSizeDip;
        dst.bold = src.bold;
        dst.tabularNums = src.tabularNums;
        switch (src.align) {
            case ui::kit::TextAlign::Left:   dst.align = gfx::OverlayTextAlign::Left; break;
            case ui::kit::TextAlign::Center: dst.align = gfx::OverlayTextAlign::Center; break;
            case ui::kit::TextAlign::Right:  dst.align = gfx::OverlayTextAlign::Right; break;
        }
        out.commands.push_back(std::move(dst));
    }
    return out;
}

} // namespace gn::shell
