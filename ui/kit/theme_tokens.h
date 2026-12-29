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

struct ThemeTokens {
    float windowCornerRadiusDip = 20.0f;
    float popoverCornerRadiusDip = 14.0f;
    float contentPaddingDip = 14.0f;
    float dockSnapThresholdDip = static_cast<float>(domain::limits::kDefaultDockSnapThresholdDip);
    uint32_t defaultHoverDelayMs = domain::limits::kDefaultDockHoverDelayMs;
    RgbaColor primaryText{};
    RgbaColor accent{};
};

[[nodiscard]] ThemeTokens defaultThemeTokens(bool dark) noexcept;

} // namespace gn::ui::kit
