#pragma once

#include "kit/theme_tokens.h"
#include "kit/ui_geometry.h"

#include <cstdint>
#include <string>
#include <vector>

namespace gn::ui::kit {

enum class UiDrawOp : uint8_t {
    RoundedRect = 0,
    Circle = 1,
    Line = 2,
    Text = 3,
    PushClip = 4,
    PopClip = 5,
};

enum class TextAlign : uint8_t {
    Left = 0,
    Center = 1,
    Right = 2,
};

// Pure C++20 UI overlay command buffer in logical DIPs (zero Win32/D2D headers).
struct UiDrawCommand {
    UiDrawOp op = UiDrawOp::RoundedRect;
    RectF rect{};
    PointF p0{};
    PointF p1{};
    float radiusDip = 0.0f;
    float strokeWidthDip = 0.0f;
    RgbaColor fill{};
    RgbaColor stroke{};
    std::string text;
    std::string fontFamily;
    float fontSizeDip = 12.0f;
    bool bold = false;
    bool tabularNums = false;
    TextAlign align = TextAlign::Left;
};

struct UiDrawList {
    std::vector<UiDrawCommand> commands;

    void clear() noexcept { commands.clear(); }
    [[nodiscard]] bool empty() const noexcept { return commands.empty(); }

    void addRoundedRect(
        RectF rect,
        float radiusDip,
        RgbaColor fill,
        RgbaColor stroke = {0.0f, 0.0f, 0.0f, 0.0f},
        float strokeWidthDip = 0.0f) {
        UiDrawCommand cmd{};
        cmd.op = UiDrawOp::RoundedRect;
        cmd.rect = rect;
        cmd.radiusDip = radiusDip;
        cmd.fill = fill;
        cmd.stroke = stroke;
        cmd.strokeWidthDip = strokeWidthDip;
        commands.push_back(std::move(cmd));
    }

    void addCircle(
        PointF center,
        float radiusDip,
        RgbaColor fill,
        RgbaColor stroke = {0.0f, 0.0f, 0.0f, 0.0f},
        float strokeWidthDip = 0.0f) {
        UiDrawCommand cmd{};
        cmd.op = UiDrawOp::Circle;
        cmd.p0 = center;
        cmd.radiusDip = radiusDip;
        cmd.fill = fill;
        cmd.stroke = stroke;
        cmd.strokeWidthDip = strokeWidthDip;
        commands.push_back(std::move(cmd));
    }

    void addLine(PointF p0, PointF p1, RgbaColor stroke, float strokeWidthDip = 1.5f) {
        UiDrawCommand cmd{};
        cmd.op = UiDrawOp::Line;
        cmd.p0 = p0;
        cmd.p1 = p1;
        cmd.stroke = stroke;
        cmd.strokeWidthDip = strokeWidthDip;
        commands.push_back(std::move(cmd));
    }

    void addText(
        RectF rect,
        std::string text,
        RgbaColor color,
        float fontSizeDip = 12.0f,
        TextAlign align = TextAlign::Left,
        bool bold = false,
        bool tabularNums = false,
        std::string fontFamily = {}) {
        UiDrawCommand cmd{};
        cmd.op = UiDrawOp::Text;
        cmd.rect = rect;
        cmd.text = std::move(text);
        cmd.fill = color;
        cmd.fontSizeDip = fontSizeDip;
        cmd.align = align;
        cmd.bold = bold;
        cmd.tabularNums = tabularNums;
        cmd.fontFamily = std::move(fontFamily);
        commands.push_back(std::move(cmd));
    }

    void pushClip(RectF rect, float radiusDip = 0.0f) {
        UiDrawCommand cmd{};
        cmd.op = UiDrawOp::PushClip;
        cmd.rect = rect;
        cmd.radiusDip = radiusDip;
        commands.push_back(std::move(cmd));
    }

    void popClip() {
        UiDrawCommand cmd{};
        cmd.op = UiDrawOp::PopClip;
        commands.push_back(std::move(cmd));
    }
};

} // namespace gn::ui::kit
