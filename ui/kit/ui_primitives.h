#pragma once

#include "domain/clock.h"
#include "kit/theme_tokens.h"
#include "kit/ui_draw_list.h"
#include "kit/ui_geometry.h"
#include "kit/vector_icons.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gn::ui::kit {

using LayoutAuditList = std::vector<LayoutAuditBox>;

// 1. GlassPillBar — floating Liquid Glass pill container (radius = 999 dip).
void drawGlassPillBar(
    UiDrawList& list,
    RectF boundsDip,
    const ThemeTokens& tokens,
    float opacity = 1.0f,
    LayoutAuditList* audit = nullptr,
    std::string_view auditId = "glass_pill_bar");

// 2. GlassButton — circular/pill icon, label, or Morandi color swatch button.
struct GlassButtonSpec {
    std::string id;
    RectF boundsDip{};
    std::optional<IconId> icon;
    std::string label;
    std::optional<RgbaColor> swatchFill;
    bool hovered = false;
    bool pressed = false;
    bool active = false;
    bool destructive = false;
    float opacity = 1.0f;
    float fontSizeDip = 11.5f;
    uint32_t siblingGroup = 0;
    std::string tooltip;
};

void drawGlassButton(
    UiDrawList& list,
    const GlassButtonSpec& spec,
    const ThemeTokens& tokens,
    LayoutAuditList* audit = nullptr);

// 3. ToggleSwitch — Apple-style 36x20 dip pill switch.
struct ToggleSwitchSpec {
    std::string id;
    RectF boundsDip{};
    bool checked = false;
    float knobProgress = 0.0f; // 0.0 = off, 1.0 = on
    bool hovered = false;
    float opacity = 1.0f;
    uint32_t siblingGroup = 0;
};

void drawToggleSwitch(
    UiDrawList& list,
    const ToggleSwitchSpec& spec,
    const ThemeTokens& tokens,
    LayoutAuditList* audit = nullptr);

// 4. GlassSlider — translucent track + accent fill + glass thumb.
struct GlassSliderSpec {
    std::string id;
    RectF boundsDip{};
    float minValue = 0.0f;
    float maxValue = 1.0f;
    float value = 0.5f;
    bool hovered = false;
    bool dragging = false;
    float opacity = 1.0f;
    uint32_t siblingGroup = 0;
};

void drawGlassSlider(
    UiDrawList& list,
    const GlassSliderSpec& spec,
    const ThemeTokens& tokens,
    LayoutAuditList* audit = nullptr);

[[nodiscard]] float glassSliderValueFromX(
    RectF boundsDip, float xDip, float minValue, float maxValue) noexcept;

// 5. SegmentedPill — multi-choice glass pill selector.
struct SegmentedPillSpec {
    std::string id;
    RectF boundsDip{};
    std::vector<std::string> options;
    size_t selectedIndex = 0;
    std::optional<size_t> hoveredIndex;
    float opacity = 1.0f;
    float fontSizeDip = 11.0f;
    uint32_t siblingGroup = 0;
};

void drawSegmentedPill(
    UiDrawList& list,
    const SegmentedPillSpec& spec,
    const ThemeTokens& tokens,
    LayoutAuditList* audit = nullptr);

[[nodiscard]] std::optional<size_t> segmentedPillHitTest(
    RectF boundsDip, size_t optionCount, PointF pt) noexcept;

// 6. ToastPill — non-blocking 1.8s floating notification pill (zero polling timers).
class ToastController final {
public:
    explicit ToastController(const domain::IClock& clock) noexcept : clock_(clock) {}

    void show(std::string message, uint32_t durationMs = 1800u);
    void dismiss() noexcept;
    bool tick() noexcept;

    [[nodiscard]] bool isVisible() const noexcept { return visible_; }
    [[nodiscard]] const std::string& message() const noexcept { return message_; }
    [[nodiscard]] std::optional<uint64_t> nextDueInMs() const noexcept;

private:
    const domain::IClock& clock_;
    std::string message_;
    uint64_t expiresAtMs_ = 0;
    bool visible_ = false;
};

[[nodiscard]] RectF computeToastPillRect(
    SizeF viewportDip, std::string_view message, float fontSizeDip = 11.5f) noexcept;

void drawToastPill(
    UiDrawList& list,
    SizeF viewportDip,
    std::string_view message,
    const ThemeTokens& tokens,
    float opacity = 1.0f,
    LayoutAuditList* audit = nullptr);

// 7. GlassTooltip — compact Liquid Glass hover tooltip pill anchored near a button.
[[nodiscard]] RectF computeTooltipRect(
    SizeF viewportDip, RectF anchorDip, std::string_view text, float fontSizeDip = 11.0f) noexcept;

void drawGlassTooltip(
    UiDrawList& list,
    SizeF viewportDip,
    RectF anchorDip,
    std::string_view text,
    const ThemeTokens& tokens,
    float opacity = 1.0f);

} // namespace gn::ui::kit
