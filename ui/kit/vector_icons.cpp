#include "kit/vector_icons.h"

#include <algorithm>

namespace gn::ui::kit {

namespace {

struct IconCoordMapper {
    float x0 = 0.0f;
    float y0 = 0.0f;
    float scale = 1.0f;

    [[nodiscard]] PointF pt(float nx, float ny) const noexcept {
        return {x0 + nx * scale, y0 + ny * scale};
    }
    [[nodiscard]] float len(float n) const noexcept { return n * scale; }
};

IconCoordMapper makeMapper(RectF boundsDip) noexcept {
    const float side = std::max(1.0f, std::min(boundsDip.width, boundsDip.height));
    return {
        boundsDip.x + (boundsDip.width - side) * 0.5f,
        boundsDip.y + (boundsDip.height - side) * 0.5f,
        side / 16.0f,
    };
}

} // namespace

void drawVectorIcon(
    UiDrawList& list,
    IconId icon,
    RectF boundsDip,
    RgbaColor color,
    float strokeWidthDip) {
    if (!boundsDip.isValid() || color.a <= 0.001f) {
        return;
    }
    const auto m = makeMapper(boundsDip);
    const float sw = std::max(0.75f, strokeWidthDip);
    const RgbaColor noFill{0.0f, 0.0f, 0.0f, 0.0f};

    switch (icon) {
        case IconId::Plus:
            list.addLine(m.pt(8.0f, 3.0f), m.pt(8.0f, 13.0f), color, sw);
            list.addLine(m.pt(3.0f, 8.0f), m.pt(13.0f, 8.0f), color, sw);
            break;

        case IconId::Minus:
            list.addLine(m.pt(3.5f, 8.0f), m.pt(12.5f, 8.0f), color, sw);
            break;

        case IconId::Pin:
            list.addLine(m.pt(5.5f, 3.0f), m.pt(10.5f, 3.0f), color, sw);
            list.addLine(m.pt(6.2f, 3.0f), m.pt(5.2f, 8.5f), color, sw);
            list.addLine(m.pt(9.8f, 3.0f), m.pt(10.8f, 8.5f), color, sw);
            list.addLine(m.pt(4.0f, 8.5f), m.pt(12.0f, 8.5f), color, sw);
            list.addLine(m.pt(8.0f, 8.5f), m.pt(8.0f, 13.5f), color, sw);
            break;

        case IconId::PinFilled: {
            const RectF head{m.pt(5.0f, 2.8f).x, m.pt(5.0f, 2.8f).y, m.len(6.0f), m.len(5.8f)};
            list.addRoundedRect(head, m.len(1.8f), color);
            list.addLine(m.pt(3.8f, 8.8f), m.pt(12.2f, 8.8f), color, sw);
            list.addLine(m.pt(8.0f, 8.8f), m.pt(8.0f, 13.6f), color, sw);
            break;
        }

        case IconId::Palette:
            // Crisp overlapping 3-droplet color-swatch icon (distinct from bowling-ball/smiley shapes).
            list.addCircle(m.pt(8.0f, 5.2f), m.len(2.6f), noFill, color, sw);
            list.addCircle(m.pt(5.2f, 10.2f), m.len(2.6f), noFill, color, sw);
            list.addCircle(m.pt(10.8f, 10.2f), m.len(2.6f), color);
            break;

        case IconId::Font:
            list.addLine(m.pt(3.5f, 13.0f), m.pt(8.0f, 3.0f), color, sw);
            list.addLine(m.pt(8.0f, 3.0f), m.pt(12.5f, 13.0f), color, sw);
            list.addLine(m.pt(5.2f, 9.5f), m.pt(10.8f, 9.5f), color, sw);
            break;

        case IconId::Checklist:
            list.addLine(m.pt(2.6f, 5.2f), m.pt(4.0f, 6.6f), color, sw);
            list.addLine(m.pt(4.0f, 6.6f), m.pt(6.2f, 3.8f), color, sw);
            list.addLine(m.pt(8.0f, 5.2f), m.pt(13.5f, 5.2f), color, sw);
            list.addRoundedRect(
                {m.pt(2.8f, 9.4f).x, m.pt(2.8f, 9.4f).y, m.len(3.0f), m.len(3.0f)},
                m.len(0.8f), noFill, color, sw);
            list.addLine(m.pt(8.0f, 10.9f), m.pt(13.5f, 10.9f), color, sw);
            break;

        case IconId::CodeBlock:
            list.addLine(m.pt(5.8f, 4.5f), m.pt(2.6f, 8.0f), color, sw);
            list.addLine(m.pt(2.6f, 8.0f), m.pt(5.8f, 11.5f), color, sw);
            list.addLine(m.pt(10.2f, 4.5f), m.pt(13.4f, 8.0f), color, sw);
            list.addLine(m.pt(13.4f, 8.0f), m.pt(10.2f, 11.5f), color, sw);
            list.addLine(m.pt(9.0f, 3.5f), m.pt(7.0f, 12.5f), color, sw);
            break;

        case IconId::DockEdge:
            list.addRoundedRect(
                {m.pt(2.5f, 3.0f).x, m.pt(2.5f, 3.0f).y, m.len(11.0f), m.len(10.0f)},
                m.len(2.0f), noFill, color, sw);
            list.addLine(m.pt(10.5f, 3.2f), m.pt(10.5f, 12.8f), color, sw);
            break;

        case IconId::Undock:
            list.addRoundedRect(
                {m.pt(2.5f, 3.0f).x, m.pt(2.5f, 3.0f).y, m.len(11.0f), m.len(10.0f)},
                m.len(2.0f), noFill, color, sw);
            list.addLine(m.pt(9.5f, 8.0f), m.pt(5.2f, 8.0f), color, sw);
            list.addLine(m.pt(7.2f, 6.0f), m.pt(5.2f, 8.0f), color, sw);
            list.addLine(m.pt(7.2f, 10.0f), m.pt(5.2f, 8.0f), color, sw);
            break;

        case IconId::Archive:
            list.addRoundedRect(
                {m.pt(2.2f, 3.0f).x, m.pt(2.2f, 3.0f).y, m.len(11.6f), m.len(3.0f)},
                m.len(1.0f), noFill, color, sw);
            list.addRoundedRect(
                {m.pt(3.2f, 6.0f).x, m.pt(3.2f, 6.0f).y, m.len(9.6f), m.len(7.0f)},
                m.len(1.4f), noFill, color, sw);
            list.addLine(m.pt(6.4f, 9.0f), m.pt(9.6f, 9.0f), color, sw);
            break;

        case IconId::Close:
            list.addLine(m.pt(4.0f, 4.0f), m.pt(12.0f, 12.0f), color, sw);
            list.addLine(m.pt(12.0f, 4.0f), m.pt(4.0f, 12.0f), color, sw);
            break;

        case IconId::Check:
            list.addLine(m.pt(3.2f, 8.4f), m.pt(6.6f, 11.6f), color, sw);
            list.addLine(m.pt(6.6f, 11.6f), m.pt(12.8f, 4.4f), color, sw);
            break;

        case IconId::Search:
            list.addCircle(m.pt(7.0f, 7.0f), m.len(4.0f), noFill, color, sw);
            list.addLine(m.pt(10.0f, 10.0f), m.pt(13.2f, 13.2f), color, sw);
            break;

        case IconId::Settings:
            list.addCircle(m.pt(8.0f, 8.0f), m.len(2.4f), noFill, color, sw);
            list.addCircle(m.pt(8.0f, 8.0f), m.len(5.0f), noFill, color, sw);
            list.addLine(m.pt(8.0f, 1.8f), m.pt(8.0f, 3.0f), color, sw);
            list.addLine(m.pt(8.0f, 13.0f), m.pt(8.0f, 14.2f), color, sw);
            list.addLine(m.pt(1.8f, 8.0f), m.pt(3.0f, 8.0f), color, sw);
            list.addLine(m.pt(13.0f, 8.0f), m.pt(14.2f, 8.0f), color, sw);
            break;

        case IconId::Restore:
            list.addCircle(m.pt(8.5f, 8.5f), m.len(4.5f), noFill, color, sw);
            list.addLine(m.pt(3.2f, 4.0f), m.pt(3.2f, 7.6f), color, sw);
            list.addLine(m.pt(3.2f, 7.6f), m.pt(6.8f, 7.6f), color, sw);
            break;

        case IconId::Trash:
            list.addLine(m.pt(3.0f, 4.5f), m.pt(13.0f, 4.5f), color, sw);
            list.addLine(m.pt(6.0f, 2.8f), m.pt(10.0f, 2.8f), color, sw);
            list.addRoundedRect(
                {m.pt(4.2f, 4.5f).x, m.pt(4.5f, 4.5f).y, m.len(7.6f), m.len(8.8f)},
                m.len(1.4f), noFill, color, sw);
            list.addLine(m.pt(6.8f, 7.0f), m.pt(6.8f, 11.2f), color, sw);
            list.addLine(m.pt(9.2f, 7.0f), m.pt(9.2f, 11.2f), color, sw);
            break;

        case IconId::Eye:
            list.addRoundedRect(
                {m.pt(2.0f, 4.8f).x, m.pt(2.0f, 4.8f).y, m.len(12.0f), m.len(6.4f)},
                m.len(3.2f), noFill, color, sw);
            list.addCircle(m.pt(8.0f, 8.0f), m.len(1.8f), color);
            break;

        case IconId::EyeOff:
            list.addRoundedRect(
                {m.pt(2.0f, 4.8f).x, m.pt(2.0f, 4.8f).y, m.len(12.0f), m.len(6.4f)},
                m.len(3.2f), noFill, color, sw);
            list.addLine(m.pt(2.8f, 13.0f), m.pt(13.2f, 3.0f), color, sw);
            break;

        case IconId::Power:
            list.addCircle(m.pt(8.0f, 8.6f), m.len(4.6f), noFill, color, sw);
            list.addLine(m.pt(8.0f, 2.4f), m.pt(8.0f, 7.8f), color, sw);
            break;
    }
}

} // namespace gn::ui::kit
