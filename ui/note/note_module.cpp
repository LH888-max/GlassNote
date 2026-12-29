#include "note/note_module.h"

#include "kit/theme_tokens.h"

namespace gn::ui::note {

bool isNoteModuleLinked() noexcept {
    return kit::defaultThemeTokens(true).windowCornerRadiusDip > 0.0f;
}

} // namespace gn::ui::note
