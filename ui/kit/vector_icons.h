#pragma once

#include "kit/theme_tokens.h"
#include "kit/ui_draw_list.h"
#include "kit/ui_geometry.h"

#include <cstdint>

namespace gn::ui::kit {

enum class IconId : uint8_t {
    Plus = 0,
    Minus = 1,
    Pin = 2,
    PinFilled = 3,
    Palette = 4,
    Font = 5,
    Checklist = 6,
    CodeBlock = 7,
    DockEdge = 8,
    Undock = 9,
    Archive = 10,
    Close = 11,
    Check = 12,
    Search = 13,
    Settings = 14,
    Restore = 15,
    Trash = 16,
    Eye = 17,
    EyeOff = 18,
    Power = 19,
};

// Emits crisp 1.5px round-cap SF-style geometric vector primitives into UiDrawList.
void drawVectorIcon(
    UiDrawList& list,
    IconId icon,
    RectF boundsDip,
    RgbaColor color,
    float strokeWidthDip = 1.5f);

} // namespace gn::ui::kit
