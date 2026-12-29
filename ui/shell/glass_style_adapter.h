#pragma once

#include "domain/note_types.h"
#include "glass_gfx/glass_types.h"
#include "kit/theme_tokens.h"

namespace gn::shell {

[[nodiscard]] gfx::GlassSurfaceStyle makeGlassSurfaceStyle(
    const ui::kit::ThemeTokens& tokens,
    domain::NoteTint tint,
    gfx::BackdropTier tier,
    float surfaceOpacity) noexcept;

} // namespace gn::shell
