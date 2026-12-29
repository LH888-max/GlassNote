#pragma once

#include "glass_gfx/glass_types.h"

#include <cstdint>
#include <string>
#include <vector>

namespace gn::gfx {

enum class OverlayDrawOp : uint8_t {
    RoundedRect = 0,
    Circle = 1,
    Line = 2,
    Text = 3,
    PushClip = 4,
    PopClip = 5,
};

enum class OverlayTextAlign : uint8_t {
    Left = 0,
    Center = 1,
    Right = 2,
};

struct OverlayRectF {
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
};

// Pure C++20 overlay draw command in logical DIPs (rendered on top of HLSL + TxDrawD2D).
struct OverlayDrawCommand {
    OverlayDrawOp op = OverlayDrawOp::RoundedRect;
    OverlayRectF rect{};
    PointF p0{};
    PointF p1{};
    float radiusDip = 0.0f;
    float strokeWidthDip = 0.0f;
    RgbaF fill{};
    RgbaF stroke{};
    std::string text;
    std::string fontFamily;
    float fontSizeDip = 12.0f;
    bool bold = false;
    bool tabularNums = false;
    OverlayTextAlign align = OverlayTextAlign::Left;
};

struct OverlayDrawList {
    std::vector<OverlayDrawCommand> commands;

    void clear() noexcept { commands.clear(); }
    [[nodiscard]] bool empty() const noexcept { return commands.empty(); }
};

} // namespace gn::gfx
