#pragma once

namespace gn::gfx {

enum class BackdropTier {
    DirectComposition = 0,
    FrostedFallback = 1,
    HighContrastSolid = 2,
};

[[nodiscard]] BackdropTier preferredBackdropTier() noexcept;

} // namespace gn::gfx
