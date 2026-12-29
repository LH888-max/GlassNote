#include "kit/theme_tokens.h"

namespace gn::ui::kit {

ThemeTokens defaultThemeTokens(bool dark) noexcept {
    ThemeTokens tokens{};
    if (dark) {
        tokens.primaryText = {0.961f, 0.961f, 0.969f, 1.0f};
        tokens.accent = {0.039f, 0.518f, 1.0f, 1.0f};
    } else {
        tokens.primaryText = {0.114f, 0.114f, 0.122f, 1.0f};
        tokens.accent = {0.0f, 0.478f, 1.0f, 1.0f};
    }
    return tokens;
}

} // namespace gn::ui::kit
