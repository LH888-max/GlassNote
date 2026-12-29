#include "tray/tray_module.h"

#include "kit/theme_tokens.h"

namespace gn::ui::tray {

bool isTrayModuleLinked() noexcept {
    return kit::defaultThemeTokens(false).accent.a > 0.0f;
}

} // namespace gn::ui::tray
