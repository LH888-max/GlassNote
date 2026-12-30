#include "kit/ui_geometry.h"

#include <cmath>

namespace gn::ui::kit {

namespace {

constexpr float kHalfPi = 1.5707963267948966f;

} // namespace

bool RectF::intersects(const RectF& other, float toleranceDip) const noexcept {
    if (!isValid() || !other.isValid()) {
        return false;
    }
    const float tol = std::max(0.0f, toleranceDip);
    return (left() + tol < other.right())
        && (right() - tol > other.left())
        && (top() + tol < other.bottom())
        && (bottom() - tol > other.top());
}

std::vector<PointF> sampleSquircleDip(
    RectF bounds, float cornerRadiusDip, uint32_t cornerSegments) {
    if (!bounds.isValid()) {
        return {};
    }
    const uint32_t segs = std::clamp<uint32_t>(cornerSegments, 4u, 64u);
    const float r = std::clamp(
        cornerRadiusDip, 0.0f, std::min(bounds.width, bounds.height) * 0.5f);
    if (r <= 0.01f) {
        return {
            {bounds.left(), bounds.top()},
            {bounds.right(), bounds.top()},
            {bounds.right(), bounds.bottom()},
            {bounds.left(), bounds.bottom()},
        };
    }

    const float expInv = 2.0f / kSquircleExponent;
    std::vector<PointF> pts;
    pts.reserve(static_cast<size_t>(segs + 1u) * 4u);

    auto appendArc = [&](float cx, float cy, float signX, float signY, bool reverse) {
        for (uint32_t i = 0; i <= segs; ++i) {
            const uint32_t idx = reverse ? (segs - i) : i;
            const float t = (static_cast<float>(idx) / static_cast<float>(segs)) * kHalfPi;
            const float c = std::pow(std::max(0.0f, std::cos(t)), expInv);
            const float s = std::pow(std::max(0.0f, std::sin(t)), expInv);
            pts.push_back({cx + signX * r * c, cy + signY * r * s});
        }
    };

    appendArc(bounds.right() - r, bounds.top() + r, 1.0f, -1.0f, true);
    appendArc(bounds.right() - r, bounds.bottom() - r, 1.0f, 1.0f, false);
    appendArc(bounds.left() + r, bounds.bottom() - r, -1.0f, 1.0f, true);
    appendArc(bounds.left() + r, bounds.top() + r, -1.0f, -1.0f, false);
    return pts;
}

float estimateTextWidthDip(std::string_view utf8, float fontSizeDip) noexcept {
    if (utf8.empty() || fontSizeDip <= 0.0f) {
        return 0.0f;
    }
    float units = 0.0f;
    size_t i = 0;
    while (i < utf8.size()) {
        const uint8_t b = static_cast<uint8_t>(utf8[i]);
        if (b < 0x80u) {
            if (b == 'i' || b == 'l' || b == '.' || b == ':' || b == ' ') {
                units += 0.34f;
            } else if (b == 'W' || b == 'M' || b == '%') {
                units += 0.78f;
            } else {
                units += 0.54f;
            }
            ++i;
        } else if ((b & 0xE0u) == 0xC0u) {
            units += 0.58f;
            i += 2;
        } else if ((b & 0xF0u) == 0xE0u) {
            // CJK / full-width characters.
            units += 1.00f;
            i += 3;
        } else if ((b & 0xF8u) == 0xF0u) {
            // Emoji / astral plane.
            units += 1.10f;
            i += 4;
        } else {
            ++i;
        }
    }
    return units * fontSizeDip;
}

std::vector<LayoutAuditIssue> auditLayoutBoxes(
    const std::vector<LayoutAuditBox>& boxes,
    SizeF viewportDip,
    float edgeToleranceDip) {
    std::vector<LayoutAuditIssue> issues;
    const float tol = std::max(0.0f, edgeToleranceDip);

    for (const auto& box : boxes) {
        if (!box.bounds.isValid()) {
            issues.push_back({LayoutAuditIssueKind::ZeroSize, box.id, {}, "non-positive bounds"});
            continue;
        }
        if (box.bounds.left() < -tol
            || box.bounds.top() < -tol
            || box.bounds.right() > viewportDip.width + tol
            || box.bounds.bottom() > viewportDip.height + tol) {
            issues.push_back({LayoutAuditIssueKind::OutOfBounds, box.id, {}, "exceeds viewport"});
        }
        if (box.requireTooltip && box.tooltip.empty()) {
            issues.push_back({
                LayoutAuditIssueKind::MissingTooltip,
                box.id,
                {},
                "icon-only button missing hover tooltip",
            });
        }
        if (!box.text.empty()) {
            const float avail = std::max(0.0f, box.bounds.width - box.horizontalPaddingDip * 2.0f);
            const float needed = estimateTextWidthDip(box.text, box.fontSizeDip);
            if (needed > avail + 1.0f) {
                issues.push_back({
                    LayoutAuditIssueKind::TextTruncated,
                    box.id,
                    {},
                    "text width exceeds box width",
                });
            }
        }
    }

    for (size_t i = 0; i < boxes.size(); ++i) {
        const auto& a = boxes[i];
        if (a.siblingGroup == 0 || !a.bounds.isValid()) {
            continue;
        }
        for (size_t j = i + 1; j < boxes.size(); ++j) {
            const auto& b = boxes[j];
            if (b.siblingGroup != a.siblingGroup || !b.bounds.isValid()) {
                continue;
            }
            if (a.bounds.intersects(b.bounds, tol)) {
                issues.push_back({
                    LayoutAuditIssueKind::SiblingOverlap,
                    a.id,
                    b.id,
                    "sibling controls overlap",
                });
            }
        }
    }
    return issues;
}

} // namespace gn::ui::kit
