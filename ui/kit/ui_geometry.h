#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace gn::ui::kit {

struct PointF {
    float x = 0.0f;
    float y = 0.0f;
};

struct SizeF {
    float width = 0.0f;
    float height = 0.0f;

    [[nodiscard]] constexpr bool isValid() const noexcept { return width > 0.0f && height > 0.0f; }
};

struct RectF {
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;

    [[nodiscard]] constexpr float left() const noexcept { return x; }
    [[nodiscard]] constexpr float top() const noexcept { return y; }
    [[nodiscard]] constexpr float right() const noexcept { return x + width; }
    [[nodiscard]] constexpr float bottom() const noexcept { return y + height; }
    [[nodiscard]] constexpr PointF center() const noexcept {
        return {x + width * 0.5f, y + height * 0.5f};
    }
    [[nodiscard]] constexpr bool isValid() const noexcept { return width > 0.0f && height > 0.0f; }

    [[nodiscard]] constexpr bool contains(PointF pt) const noexcept {
        return isValid() && pt.x >= left() && pt.x <= right() && pt.y >= top() && pt.y <= bottom();
    }

    [[nodiscard]] constexpr RectF inset(float dx, float dy) const noexcept {
        return {
            x + dx,
            y + dy,
            std::max(0.0f, width - dx * 2.0f),
            std::max(0.0f, height - dy * 2.0f),
        };
    }

    [[nodiscard]] bool intersects(const RectF& other, float toleranceDip = 0.5f) const noexcept;
};

// Concentric Apple corner radius law: inner = max(6 dip, outer - padding).
[[nodiscard]] constexpr float concentricCornerRadius(float outerDip, float paddingDip) noexcept {
    return std::max(6.0f, outerDip - paddingDip);
}

// Single Source of Truth G2 continuous Apple Squircle exponent.
inline constexpr float kSquircleExponent = 4.4f;

// Samples closed G2 continuous Apple Squircle perimeter points in DIPs.
[[nodiscard]] std::vector<PointF> sampleSquircleDip(
    RectF bounds, float cornerRadiusDip, uint32_t cornerSegments = 16);

// Estimates rendered text width in DIPs for layout & truncation audit (ASCII + CJK wide glyphs).
[[nodiscard]] float estimateTextWidthDip(std::string_view utf8, float fontSizeDip) noexcept;

enum class LayoutAuditKind : uint8_t {
    Container = 0,
    Control = 1,
    Label = 2,
};

struct LayoutAuditBox {
    std::string id;
    LayoutAuditKind kind = LayoutAuditKind::Control;
    uint32_t siblingGroup = 0; // Controls sharing a non-zero group must not overlap each other.
    RectF bounds{};
    std::string text;
    float fontSizeDip = 12.0f;
    float horizontalPaddingDip = 4.0f;
    std::string tooltip;
    bool requireTooltip = false;
};

enum class LayoutAuditIssueKind : uint8_t {
    ZeroSize = 0,
    OutOfBounds = 1,
    SiblingOverlap = 2,
    TextTruncated = 3,
    MissingTooltip = 4,
};

struct LayoutAuditIssue {
    LayoutAuditIssueKind kind = LayoutAuditIssueKind::ZeroSize;
    std::string boxId;
    std::string peerId;
    std::string detail;
};

[[nodiscard]] std::vector<LayoutAuditIssue> auditLayoutBoxes(
    const std::vector<LayoutAuditBox>& boxes,
    SizeF viewportDip,
    float edgeToleranceDip = 0.5f);

} // namespace gn::ui::kit
