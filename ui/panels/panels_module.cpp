#include "panels/panels_module.h"

#include "kit/theme_tokens.h"

namespace gn::ui::panels {

bool isPanelsModuleLinked() noexcept {
    return kit::defaultThemeTokens(true).popoverCornerRadiusDip > 0.0f;
}

} // namespace gn::ui::panels
