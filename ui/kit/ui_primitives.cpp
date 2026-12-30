#include "kit/ui_primitives.h"

#include <algorithm>
#include <cmath>

namespace gn::ui::kit {

void drawGlassPillBar(
    UiDrawList& list,
    RectF boundsDip,
    const ThemeTokens& tokens,
    float opacity,
    LayoutAuditList* audit,
    std::string_view auditId) {
    const float alpha = std::clamp(opacity, 0.0f, 1.0f);
    if (!boundsDip.isValid() || alpha <= 0.001f) {
        return;
    }
    const float pillR = std::min(tokens.pillCornerRadiusDip, boundsDip.height * 0.5f);
    list.addRoundedRect(
        boundsDip,
        pillR,
        scaleAlpha(tokens.popoverPillFill, alpha),
        scaleAlpha(tokens.outerHairline, alpha),
        1.0f);
    const RectF inner = boundsDip.inset(1.0f, 1.0f);
    if (inner.isValid()) {
        list.addRoundedRect(
            inner,
            std::max(1.0f, pillR - 1.0f),
            {0.0f, 0.0f, 0.0f, 0.0f},
            scaleAlpha(tokens.fresnelTopLeft, alpha * 0.55f),
            1.0f);
    }
    if (audit != nullptr) {
        audit->push_back({std::string(auditId), LayoutAuditKind::Container, 0u, boundsDip, {}, 0.0f, 0.0f});
    }
}

void drawGlassButton(
    UiDrawList& list,
    const GlassButtonSpec& spec,
    const ThemeTokens& tokens,
    LayoutAuditList* audit) {
    const float alpha = std::clamp(spec.opacity, 0.0f, 1.0f);
    if (!spec.boundsDip.isValid() || alpha <= 0.001f) {
        return;
    }

    const float radius = std::min(tokens.pillCornerRadiusDip, spec.boundsDip.height * 0.5f);
    RgbaColor bg{0.0f, 0.0f, 0.0f, 0.0f};
    if (spec.pressed) {
        bg = scaleAlpha(tokens.buttonPressedFill, alpha);
    } else if (spec.active && !spec.swatchFill.has_value()) {
        bg = scaleAlpha(tokens.buttonActiveFill, alpha);
    } else if (spec.hovered) {
        bg = scaleAlpha(tokens.buttonHoverFill, alpha);
    }
    if (bg.a > 0.001f) {
        list.addRoundedRect(spec.boundsDip, radius, bg);
    }

    const RgbaColor fg = spec.destructive
        ? tokens.dangerAccent
        : (spec.active ? tokens.accent : tokens.primaryText);
    float auditHPad = 3.0f;

    if (spec.swatchFill.has_value()) {
        const PointF c = spec.boundsDip.center();
        const float r = std::max(4.0f, std::min(spec.boundsDip.width, spec.boundsDip.height) * 0.36f);
        list.addCircle(
            c, r, scaleAlpha(*spec.swatchFill, alpha), scaleAlpha(tokens.outerHairline, alpha), 1.0f);
        if (spec.active) {
            list.addCircle(c, r + 2.2f, {0.0f, 0.0f, 0.0f, 0.0f}, scaleAlpha(tokens.accent, alpha), 1.75f);
        }
    } else if (spec.icon.has_value() && !spec.label.empty()) {
        if (bg.a <= 0.001f) {
            list.addRoundedRect(
                spec.boundsDip,
                radius,
                scaleAlpha(tokens.inputFill, alpha * 0.7f),
                scaleAlpha(tokens.popoverBorder, alpha * 0.8f),
                0.75f);
        }
        const float iconSide = std::clamp(spec.boundsDip.height - 14.0f, 10.0f, 14.0f);
        const float gap = 4.0f;
        const float textW = estimateTextWidthDip(spec.label, spec.fontSizeDip);
        const float contentW = std::min(spec.boundsDip.width - 10.0f, iconSide + gap + textW);
        const float startX = spec.boundsDip.x + std::max(5.0f, (spec.boundsDip.width - contentW) * 0.5f);
        const RectF iconRect{
            startX,
            spec.boundsDip.center().y - iconSide * 0.5f,
            iconSide,
            iconSide,
        };
        drawVectorIcon(list, *spec.icon, iconRect, scaleAlpha(fg, alpha), tokens.iconStrokeWidthDip);
        const float labelX = iconRect.right() + gap;
        const RectF labelRect{
            labelX,
            spec.boundsDip.y,
            std::max(1.0f, spec.boundsDip.right() - labelX - 4.0f),
            spec.boundsDip.height,
        };
        list.addText(labelRect, spec.label, scaleAlpha(fg, alpha), spec.fontSizeDip, TextAlign::Left, spec.active);
        auditHPad = (iconSide + gap) * 0.5f + 4.0f;
    } else if (spec.icon.has_value()) {
        const float iconSide = std::max(8.0f, std::min(spec.boundsDip.width, spec.boundsDip.height) - 8.0f);
        const RectF iconRect{
            spec.boundsDip.center().x - iconSide * 0.5f,
            spec.boundsDip.center().y - iconSide * 0.5f,
            iconSide,
            iconSide,
        };
        drawVectorIcon(list, *spec.icon, iconRect, scaleAlpha(fg, alpha), tokens.iconStrokeWidthDip);
    } else if (!spec.label.empty()) {
        if (bg.a <= 0.001f) {
            list.addRoundedRect(
                spec.boundsDip,
                radius,
                scaleAlpha(tokens.inputFill, alpha * 0.7f),
                scaleAlpha(tokens.popoverBorder, alpha * 0.8f),
                0.75f);
        }
        list.addText(
            spec.boundsDip,
            spec.label,
            scaleAlpha(fg, alpha),
            spec.fontSizeDip,
            TextAlign::Center,
            spec.active);
    }

    if (audit != nullptr) {
        const bool isIconOnly = (spec.icon.has_value() && spec.label.empty()) || spec.swatchFill.has_value();
        audit->push_back({
            spec.id,
            LayoutAuditKind::Control,
            spec.siblingGroup,
            spec.boundsDip,
            spec.label,
            spec.fontSizeDip,
            auditHPad,
            spec.tooltip,
            isIconOnly,
        });
    }
}

void drawToggleSwitch(
    UiDrawList& list,
    const ToggleSwitchSpec& spec,
    const ThemeTokens& tokens,
    LayoutAuditList* audit) {
    const float alpha = std::clamp(spec.opacity, 0.0f, 1.0f);
    if (!spec.boundsDip.isValid() || alpha <= 0.001f) {
        return;
    }
    const float t = std::clamp(spec.knobProgress, 0.0f, 1.0f);
    const float trackR = spec.boundsDip.height * 0.5f;
    const RgbaColor trackColor = spec.checked ? tokens.accent : tokens.trackFill;
    list.addRoundedRect(
        spec.boundsDip,
        trackR,
        scaleAlpha(trackColor, alpha),
        scaleAlpha(tokens.outerHairline, alpha),
        1.0f);

    const float pad = 2.0f;
    const float knobR = std::max(3.0f, (spec.boundsDip.height - pad * 2.0f) * 0.5f);
    const float minCx = spec.boundsDip.left() + pad + knobR;
    const float maxCx = spec.boundsDip.right() - pad - knobR;
    const float cx = minCx + (maxCx - minCx) * t;
    list.addCircle(
        {cx, spec.boundsDip.center().y},
        knobR,
        scaleAlpha(tokens.knobFill, alpha),
        scaleAlpha(tokens.outerHairline, alpha * 0.8f),
        0.75f);

    if (audit != nullptr) {
        audit->push_back({spec.id, LayoutAuditKind::Control, spec.siblingGroup, spec.boundsDip, {}, 0.0f, 0.0f});
    }
}

void drawGlassSlider(
    UiDrawList& list,
    const GlassSliderSpec& spec,
    const ThemeTokens& tokens,
    LayoutAuditList* audit) {
    const float alpha = std::clamp(spec.opacity, 0.0f, 1.0f);
    if (!spec.boundsDip.isValid() || alpha <= 0.001f) {
        return;
    }
    const float span = std::max(1e-5f, spec.maxValue - spec.minValue);
    const float ratio = std::clamp((spec.value - spec.minValue) / span, 0.0f, 1.0f);

    const float thumbR = std::clamp(spec.boundsDip.height * 0.36f, 5.0f, 8.0f);
    const float trackH = 4.0f;
    const float trackLeft = spec.boundsDip.left() + thumbR;
    const float trackW = std::max(4.0f, spec.boundsDip.width - thumbR * 2.0f);
    const float trackTop = spec.boundsDip.center().y - trackH * 0.5f;

    list.addRoundedRect(
        {trackLeft, trackTop, trackW, trackH},
        trackH * 0.5f,
        scaleAlpha(tokens.trackFill, alpha));

    const float fillW = std::max(trackH, trackW * ratio);
    list.addRoundedRect(
        {trackLeft, trackTop, std::min(trackW, fillW), trackH},
        trackH * 0.5f,
        scaleAlpha(tokens.accent, alpha));

    const float thumbCx = trackLeft + trackW * ratio;
    const float activeThumbR = (spec.dragging || spec.hovered) ? (thumbR + 1.0f) : thumbR;
    list.addCircle(
        {thumbCx, spec.boundsDip.center().y},
        activeThumbR,
        scaleAlpha(tokens.knobFill, alpha),
        scaleAlpha(spec.dragging ? tokens.accent : tokens.outerHairline, alpha),
        spec.dragging ? 1.5f : 1.0f);

    if (audit != nullptr) {
        audit->push_back({spec.id, LayoutAuditKind::Control, spec.siblingGroup, spec.boundsDip, {}, 0.0f, 0.0f});
    }
}

float glassSliderValueFromX(
    RectF boundsDip, float xDip, float minValue, float maxValue) noexcept {
    if (!boundsDip.isValid() || maxValue <= minValue) {
        return minValue;
    }
    const float thumbR = std::clamp(boundsDip.height * 0.36f, 5.0f, 8.0f);
    const float trackLeft = boundsDip.left() + thumbR;
    const float trackW = std::max(1.0f, boundsDip.width - thumbR * 2.0f);
    const float t = std::clamp((xDip - trackLeft) / trackW, 0.0f, 1.0f);
    return minValue + t * (maxValue - minValue);
}

void drawSegmentedPill(
    UiDrawList& list,
    const SegmentedPillSpec& spec,
    const ThemeTokens& tokens,
    LayoutAuditList* audit) {
    const float alpha = std::clamp(spec.opacity, 0.0f, 1.0f);
    if (!spec.boundsDip.isValid() || spec.options.empty() || alpha <= 0.001f) {
        return;
    }
    const float outerR = std::min(tokens.itemCornerRadiusDip, spec.boundsDip.height * 0.5f);
    list.addRoundedRect(
        spec.boundsDip,
        outerR,
        scaleAlpha(tokens.trackFill, alpha * 0.85f),
        scaleAlpha(tokens.outerHairline, alpha),
        1.0f);

    const float pad = 2.0f;
    const float segW = std::max(1.0f, (spec.boundsDip.width - pad * 2.0f) / static_cast<float>(spec.options.size()));
    const float segH = std::max(1.0f, spec.boundsDip.height - pad * 2.0f);
    const float innerR = std::max(4.0f, outerR - pad);

    for (size_t i = 0; i < spec.options.size(); ++i) {
        const RectF segRect{
            spec.boundsDip.left() + pad + segW * static_cast<float>(i),
            spec.boundsDip.top() + pad,
            segW,
            segH,
        };
        const bool selected = (i == spec.selectedIndex);
        const bool hovered = spec.hoveredIndex.has_value() && (*spec.hoveredIndex == i);
        if (selected) {
            list.addRoundedRect(
                segRect,
                innerR,
                scaleAlpha(tokens.popoverSurfaceFill, alpha),
                scaleAlpha(tokens.popoverBorder, alpha),
                1.0f);
        } else if (hovered) {
            list.addRoundedRect(segRect, innerR, scaleAlpha(tokens.buttonHoverFill, alpha));
        }

        const RgbaColor fg = selected ? tokens.primaryText : tokens.secondaryText;
        list.addText(segRect, spec.options[i], scaleAlpha(fg, alpha), spec.fontSizeDip, TextAlign::Center, selected);

        if (audit != nullptr) {
            audit->push_back({
                spec.id + "_" + std::to_string(i),
                LayoutAuditKind::Control,
                spec.siblingGroup,
                segRect,
                spec.options[i],
                spec.fontSizeDip,
                3.0f,
            });
        }
    }
}

std::optional<size_t> segmentedPillHitTest(
    RectF boundsDip, size_t optionCount, PointF pt) noexcept {
    if (optionCount == 0 || !boundsDip.contains(pt)) {
        return std::nullopt;
    }
    const float rel = (pt.x - boundsDip.left()) / std::max(1.0f, boundsDip.width);
    const size_t idx = static_cast<size_t>(std::clamp(
        std::floor(rel * static_cast<float>(optionCount)),
        0.0f,
        static_cast<float>(optionCount - 1u)));
    return idx;
}

void ToastController::show(std::string message, uint32_t durationMs) {
    if (message.empty()) {
        dismiss();
        return;
    }
    message_ = std::move(message);
    expiresAtMs_ = clock_.monotonicMs() + std::clamp<uint32_t>(durationMs, 300u, 10000u);
    visible_ = true;
}

void ToastController::dismiss() noexcept {
    visible_ = false;
    message_.clear();
    expiresAtMs_ = 0;
}

bool ToastController::tick() noexcept {
    if (!visible_) {
        return false;
    }
    if (clock_.monotonicMs() >= expiresAtMs_) {
        dismiss();
        return true;
    }
    return false;
}

std::optional<uint64_t> ToastController::nextDueInMs() const noexcept {
    if (!visible_) {
        return std::nullopt;
    }
    const uint64_t now = clock_.monotonicMs();
    return expiresAtMs_ > now ? (expiresAtMs_ - now) : 0u;
}

RectF computeToastPillRect(
    SizeF viewportDip, std::string_view message, float fontSizeDip) noexcept {
    if (viewportDip.width <= 20.0f || viewportDip.height <= 40.0f || message.empty()) {
        return {};
    }
    const float maxW = std::max(40.0f, viewportDip.width - 24.0f);
    const float neededW = estimateTextWidthDip(message, fontSizeDip) + 24.0f;
    const float w = std::clamp(neededW, std::min(72.0f, maxW), maxW);
    const float h = 26.0f;
    const float x = (viewportDip.width - w) * 0.5f;
    const float y = std::max(8.0f, viewportDip.height - h - 12.0f);
    return {x, y, w, h};
}

void drawToastPill(
    UiDrawList& list,
    SizeF viewportDip,
    std::string_view message,
    const ThemeTokens& tokens,
    float opacity,
    LayoutAuditList* audit) {
    const float alpha = std::clamp(opacity, 0.0f, 1.0f);
    if (message.empty() || alpha <= 0.001f) {
        return;
    }
    const RectF rect = computeToastPillRect(viewportDip, message, 11.5f);
    if (!rect.isValid()) {
        return;
    }
    list.addRoundedRect(
        rect,
        rect.height * 0.5f,
        scaleAlpha(tokens.toastFill, alpha),
        scaleAlpha(tokens.popoverBorder, alpha),
        1.0f);
    list.addText(rect, std::string(message), scaleAlpha(tokens.toastText, alpha), 11.5f, TextAlign::Center, false);

    if (audit != nullptr) {
        audit->push_back({"toast_pill", LayoutAuditKind::Label, 0u, rect, std::string(message), 11.5f, 8.0f});
    }
}

RectF computeTooltipRect(
    SizeF viewportDip, RectF anchorDip, std::string_view text, float fontSizeDip) noexcept {
    if (text.empty() || !anchorDip.isValid() || viewportDip.width < 40.0f || viewportDip.height < 40.0f) {
        return {};
    }
    const float maxW = std::max(40.0f, viewportDip.width - 12.0f);
    const float w = std::clamp(estimateTextWidthDip(text, fontSizeDip) + 18.0f, std::min(44.0f, maxW), maxW);
    const float h = 24.0f;
    float x = anchorDip.center().x - w * 0.5f;
    x = std::clamp(x, 6.0f, std::max(6.0f, viewportDip.width - w - 6.0f));
    float y = anchorDip.bottom() + 6.0f;
    if (y + h > viewportDip.height - 6.0f) {
        y = std::max(6.0f, anchorDip.top() - h - 6.0f);
    }
    return {x, y, w, h};
}

void drawGlassTooltip(
    UiDrawList& list,
    SizeF viewportDip,
    RectF anchorDip,
    std::string_view text,
    const ThemeTokens& tokens,
    float opacity) {
    const float alpha = std::clamp(opacity, 0.0f, 1.0f);
    if (text.empty() || alpha <= 0.01f) {
        return;
    }
    const RectF rect = computeTooltipRect(viewportDip, anchorDip, text, 11.0f);
    if (!rect.isValid()) {
        return;
    }
    list.addRoundedRect(
        rect,
        8.0f,
        scaleAlpha(tokens.toastFill, alpha * 0.96f),
        scaleAlpha(tokens.popoverBorder, alpha),
        1.0f);
    list.addText(rect, std::string(text), scaleAlpha(tokens.toastText, alpha), 11.0f, TextAlign::Center, false);
}

} // namespace gn::ui::kit
