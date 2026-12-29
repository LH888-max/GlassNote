#pragma once

#include "domain/note_types.h"
#include "glass_gfx/glass_types.h"
#include "glass_gfx/overlay_draw_list.h"
#include "kit/theme_tokens.h"
#include "kit/ui_draw_list.h"

namespace gn::shell {

[[nodiscard]] gfx::GlassSurfaceStyle makeGlassSurfaceStyle(
    const ui::kit::ThemeTokens& tokens,
    domain::NoteTint tint,
    gfx::BackdropTier tier,
    float surfaceOpacity) noexcept;

[[nodiscard]] gfx::OverlayDrawList toOverlayDrawList(
    const ui::kit::UiDrawList& uiList);

} // namespace gn::shell
