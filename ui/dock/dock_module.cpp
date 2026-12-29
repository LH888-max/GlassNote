#include "dock/dock_module.h"

#include "kit/theme_tokens.h"

namespace gn::ui::dock {

bool isDockModuleLinked() noexcept {
    return kit::defaultThemeTokens(true).defaultHoverDelayMs == 180;
}

} // namespace gn::ui::dock
