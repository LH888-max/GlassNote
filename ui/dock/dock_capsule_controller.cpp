#include "dock/dock_capsule_controller.h"

#include <algorithm>
#include <cmath>

namespace gn::ui::dock {

DockCapsuleController::DockCapsuleController(const domain::IClock& clock) noexcept
    : fsm_(clock),
      expandSpring_(1.0f, {
          kit::defaultThemeTokens(false).springStiffness,
          kit::defaultThemeTokens(false).springDamping,
          1.0f, 0.002f, 0.002f}) {}

void DockCapsuleController::setReduceMotion(bool reduceMotion) noexcept {
    reduceMotion_ = reduceMotion;
    if (reduceMotion_) {
        expandSpring_.snapTo(expandSpring_.target());
    }
}

void DockCapsuleController::onSettingsChanged(const domain::AppSettings& settings) noexcept {
    fsm_.setDelays(settings.dockHoverDelayMs, settings.dockCollapseDelayMs);
}

void DockCapsuleController::captureMonitorGeometry(
    const domain::RectI& physicalNoteBounds,
    const domain::DisplayLayout& displays) noexcept {
    expandedPhysBounds_ = physicalNoteBounds;
    if (const auto* mon = displays.findMonitorForRect(physicalNoteBounds); mon != nullptr && mon->workArea.isValid()) {
        monitorWorkArea_ = mon->workArea;
        monitorDpiScale_ = domain::sanitizeDpiScale(mon->dpiScale);
    } else if (const auto* primary = displays.primaryMonitor(); primary != nullptr && primary->workArea.isValid()) {
        monitorWorkArea_ = primary->workArea;
        monitorDpiScale_ = domain::sanitizeDpiScale(primary->dpiScale);
    }
}

void DockCapsuleController::alignExpandedBoundsToEdge() noexcept {
    if (!monitorWorkArea_.isValid() || !expandedPhysBounds_.isValid()) {
        return;
    }
    const auto& wa = monitorWorkArea_;
    const int32_t w = std::min(expandedPhysBounds_.width, wa.width);
    const int32_t h = std::min(expandedPhysBounds_.height, wa.height);
    expandedPhysBounds_.width = std::max<int32_t>(1, w);
    expandedPhysBounds_.height = std::max<int32_t>(1, h);

    const int32_t maxX = static_cast<int32_t>(std::max<int64_t>(wa.left(), wa.right64() - expandedPhysBounds_.width));
    const int32_t maxY = static_cast<int32_t>(std::max<int64_t>(wa.top(), wa.bottom64() - expandedPhysBounds_.height));
    switch (fsm_.edge()) {
        case domain::DockEdge::Left:
            expandedPhysBounds_.x = wa.left();
            expandedPhysBounds_.y = std::clamp(expandedPhysBounds_.y, wa.top(), maxY);
            break;
        case domain::DockEdge::Right:
            expandedPhysBounds_.x = maxX;
            expandedPhysBounds_.y = std::clamp(expandedPhysBounds_.y, wa.top(), maxY);
            break;
        case domain::DockEdge::Top:
            expandedPhysBounds_.x = std::clamp(expandedPhysBounds_.x, wa.left(), maxX);
            expandedPhysBounds_.y = wa.top();
            break;
        case domain::DockEdge::None:
            break;
    }
}

bool DockCapsuleController::onDragEnd(
    const domain::RectI& physicalNoteBounds,
    const domain::DisplayLayout& displays,
    const domain::AppSettings& settings) {
    captureMonitorGeometry(physicalNoteBounds, displays);
    if (!fsm_.onDragEnd(physicalNoteBounds, displays, settings)) {
        expandSpring_.snapTo(1.0f);
        return false;
    }
    alignExpandedBoundsToEdge();
    expandSpring_.snapTo(1.0f);
    expandSpring_.setTarget(0.0f, reduceMotion_);
    return true;
}

bool DockCapsuleController::dockToEdge(
    domain::DockEdge edge,
    const domain::RectI& physicalNoteBounds,
    const domain::DisplayLayout& displays,
    const domain::AppSettings& settings) {
    if (edge == domain::DockEdge::None || !settings.dockEnabled) {
        undock();
        return false;
    }
    fsm_.setDelays(settings.dockHoverDelayMs, settings.dockCollapseDelayMs);
    captureMonitorGeometry(physicalNoteBounds, displays);
    const int32_t capLen = domain::dipToPx(
        static_cast<float>(domain::limits::kDockCapsuleLengthDip), monitorDpiScale_);
    int32_t offset = 0;
    if (edge == domain::DockEdge::Top) {
        offset = static_cast<int32_t>(std::clamp<int64_t>(
            physicalNoteBounds.centerX64() - capLen / 2,
            monitorWorkArea_.left(),
            std::max<int64_t>(monitorWorkArea_.left(), monitorWorkArea_.right64() - capLen)));
    } else {
        offset = static_cast<int32_t>(std::clamp<int64_t>(
            physicalNoteBounds.centerY64() - capLen / 2,
            monitorWorkArea_.top(),
            std::max<int64_t>(monitorWorkArea_.top(), monitorWorkArea_.bottom64() - capLen)));
    }
    fsm_.dockToEdge(edge, offset);
    alignExpandedBoundsToEdge();
    expandSpring_.snapTo(1.0f);
    expandSpring_.setTarget(0.0f, reduceMotion_);
    return true;
}

void DockCapsuleController::restoreDockedState(
    domain::DockEdge edge,
    int32_t offsetPx,
    bool /*collapsed*/,
    const domain::RectI& expandedPhysicalBounds,
    const domain::DisplayLayout& displays,
    const domain::AppSettings& settings) {
    captureMonitorGeometry(expandedPhysicalBounds, displays);
    fsm_.setDelays(settings.dockHoverDelayMs, settings.dockCollapseDelayMs);
    if (edge == domain::DockEdge::None || !settings.dockEnabled) {
        undock();
        return;
    }
    // Always restore docked notes cleanly into DockedCollapsed so FSM and spring stay 100% in sync.
    fsm_.dockToEdge(edge, offsetPx);
    alignExpandedBoundsToEdge();
    expandSpring_.snapTo(0.0f);
}

void DockCapsuleController::undock() noexcept {
    fsm_.undock();
    expandSpring_.snapTo(1.0f);
}

void DockCapsuleController::updateExpandedPhysicalBounds(
    const domain::RectI& physicalNoteBounds,
    const domain::DisplayLayout& displays) noexcept {
    if (!physicalNoteBounds.isValid()) {
        return;
    }
    captureMonitorGeometry(physicalNoteBounds, displays);
    if (fsm_.isDocked()) {
        alignExpandedBoundsToEdge();
    }
}

bool DockCapsuleController::reclampToDisplays(const domain::DisplayLayout& displays) noexcept {
    if (!fsm_.isDocked() || displays.empty()) {
        return false;
    }
    const domain::MonitorInfo* target = displays.findMonitorForRect(expandedPhysBounds_);
    if (target == nullptr || !target->workArea.isValid()) {
        target = displays.primaryMonitor();
    }
    if (target == nullptr || !target->workArea.isValid()) {
        return false;
    }
    monitorWorkArea_ = target->workArea;
    monitorDpiScale_ = domain::sanitizeDpiScale(target->dpiScale);
    alignExpandedBoundsToEdge();

    const int32_t capLen = domain::dipToPx(
        static_cast<float>(domain::limits::kDockCapsuleLengthDip), monitorDpiScale_);
    const int32_t clampedOffset = (fsm_.edge() == domain::DockEdge::Top)
        ? static_cast<int32_t>(std::clamp<int64_t>(
              fsm_.offsetDip(),
              monitorWorkArea_.left(),
              std::max<int64_t>(monitorWorkArea_.left(), monitorWorkArea_.right64() - capLen)))
        : static_cast<int32_t>(std::clamp<int64_t>(
              fsm_.offsetDip(),
              monitorWorkArea_.top(),
              std::max<int64_t>(monitorWorkArea_.top(), monitorWorkArea_.bottom64() - capLen)));

    fsm_.dockToEdge(fsm_.edge(), clampedOffset, target->id);
    expandSpring_.snapTo(0.0f);
    return true;
}

void DockCapsuleController::onPointerEnter() noexcept {
    if (!fsm_.isDocked()) {
        return;
    }
    if (fsm_.isExpanded()) {
        fsm_.onPointerEnterExpanded();
    } else {
        fsm_.onPointerEnterCapsule();
    }
}

void DockCapsuleController::onPointerLeave() noexcept {
    if (!fsm_.isDocked()) {
        return;
    }
    if (fsm_.isExpanded()) {
        fsm_.onPointerLeaveExpanded();
        fsm_.onPointerLeaveCapsule();
    } else {
        fsm_.onPointerLeaveCapsule();
    }
}

void DockCapsuleController::onFocusChanged(bool focused) noexcept {
    if (!fsm_.isDocked()) {
        return;
    }
    if (focused) {
        fsm_.onFocusGained();
    } else {
        fsm_.onFocusLost();
    }
}

bool DockCapsuleController::tick() noexcept {
    const bool changed = fsm_.tick();
    if (changed) {
        expandSpring_.setTarget(fsm_.isExpanded() ? 1.0f : 0.0f, reduceMotion_);
    }
    return changed;
}

bool DockCapsuleController::advanceSpring(float dtSec) noexcept {
    return expandSpring_.step(dtSec, reduceMotion_);
}

domain::RectI DockCapsuleController::capsulePhysicalBounds() const noexcept {
    if (!fsm_.isDocked()) {
        return expandedPhysBounds_;
    }
    return app::DockStateMachine::computeCapsuleRect(
        fsm_.edge(), fsm_.offsetDip(), monitorWorkArea_, monitorDpiScale_);
}

domain::RectI DockCapsuleController::currentPhysicalBounds() const noexcept {
    if (!fsm_.isDocked()) {
        return expandedPhysBounds_;
    }
    const domain::RectI cap = capsulePhysicalBounds();
    const float t = std::clamp(expandSpring_.value(), 0.0f, 1.0f);
    if (t <= 0.001f) {
        return cap;
    }
    if (t >= 0.999f) {
        return expandedPhysBounds_;
    }
    auto lerpI = [t](int32_t a, int32_t b) noexcept -> int32_t {
        return static_cast<int32_t>(std::lround(static_cast<float>(a) + (static_cast<float>(b) - static_cast<float>(a)) * t));
    };
    return {
        lerpI(cap.x, expandedPhysBounds_.x),
        lerpI(cap.y, expandedPhysBounds_.y),
        std::max<int32_t>(cap.width, lerpI(cap.width, expandedPhysBounds_.width)),
        std::max<int32_t>(cap.height, lerpI(cap.height, expandedPhysBounds_.height)),
    };
}

bool DockCapsuleController::isCapsuleVisualMode() const noexcept {
    return fsm_.isDocked() && !fsm_.isExpanded() && expandSpring_.value() < 0.15f;
}

bool DockCapsuleController::needsCompactWindowMinSize() const noexcept {
    return fsm_.isDocked() && (!fsm_.isExpanded() || expandSpring_.isAnimating());
}

void DockCapsuleController::buildCapsuleDrawList(
    kit::SizeF viewportDip,
    domain::NoteTint tint,
    const kit::ThemeTokens& tokens,
    kit::UiDrawList& outList,
    kit::LayoutAuditList* outAudit) const {
    outList.clear();
    if (viewportDip.width <= 0.0f || viewportDip.height <= 0.0f) {
        return;
    }
    const auto pal = kit::tintPalette(tint, tokens.dark);
    const bool hoverPending = (fsm_.state() == app::DockState::HoverPending);
    const kit::RectF full{0.0f, 0.0f, viewportDip.width, viewportDip.height};
    const float radius = std::min(viewportDip.width, viewportDip.height) * 0.5f;

    // Outer Morandi glow capsule + specular highlight core.
    const kit::RgbaColor fill = hoverPending
        ? kit::alphaBlendOver(kit::scaleAlpha(tokens.accent, 0.25f), pal.capsuleGlow)
        : pal.capsuleGlow;
    outList.addRoundedRect(
        full,
        radius,
        kit::scaleAlpha(fill, hoverPending ? 0.98f : 0.90f),
        kit::scaleAlpha(tokens.fresnelTopLeft, hoverPending ? 0.95f : 0.70f),
        1.0f);

    const kit::RectF core = full.inset(1.5f, 4.0f);
    if (core.isValid()) {
        outList.addRoundedRect(
            core,
            std::min(core.width, core.height) * 0.5f,
            kit::scaleAlpha(tokens.fresnelTopLeft, hoverPending ? 0.45f : 0.28f));
    }

    if (outAudit != nullptr) {
        outAudit->push_back({"dock_capsule", kit::LayoutAuditKind::Control, 0u, full, {}, 0.0f, 0.0f});
    }
}

} // namespace gn::ui::dock
