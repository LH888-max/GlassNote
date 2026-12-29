#include "app/dock_state_machine.h"

#include <algorithm>
#include <cstdlib>
#include <limits>
#include <utility>

namespace gn::app {

namespace {

[[nodiscard]] bool rangesOverlap(int64_t a0, int64_t a1, int64_t b0, int64_t b1) noexcept {
    return std::max(a0, b0) < std::min(a1, b1);
}

[[nodiscard]] bool hasAdjacentMonitorOnEdge(
    const domain::MonitorInfo& self,
    const domain::RectI& noteRect,
    const domain::DisplayLayout& displays,
    domain::DockEdge edge) noexcept {
    constexpr int32_t kSeamToleranceDip = 4;
    for (const auto& other : displays.monitors) {
        if (&other == &self || !other.workArea.isValid()) {
            continue;
        }
        const auto& a = self.monitorArea.isValid() ? self.monitorArea : self.workArea;
        const auto& b = other.monitorArea.isValid() ? other.monitorArea : other.workArea;
        switch (edge) {
            case domain::DockEdge::Left:
                if (std::llabs(b.right64() - static_cast<int64_t>(a.left())) <= kSeamToleranceDip
                    && rangesOverlap(noteRect.top(), noteRect.bottom64(), b.top(), b.bottom64())) {
                    return true;
                }
                break;
            case domain::DockEdge::Right:
                if (std::llabs(static_cast<int64_t>(b.left()) - a.right64()) <= kSeamToleranceDip
                    && rangesOverlap(noteRect.top(), noteRect.bottom64(), b.top(), b.bottom64())) {
                    return true;
                }
                break;
            case domain::DockEdge::Top:
                if (std::llabs(b.bottom64() - static_cast<int64_t>(a.top())) <= kSeamToleranceDip
                    && rangesOverlap(noteRect.left(), noteRect.right64(), b.left(), b.right64())) {
                    return true;
                }
                break;
            case domain::DockEdge::None:
                break;
        }
    }
    return false;
}

} // namespace

DockStateMachine::DockStateMachine(
    const domain::IClock& clock,
    uint32_t hoverDelayMs,
    uint32_t collapseDelayMs) noexcept
    : clock_(clock),
      hoverDelayMs_(std::clamp(
          hoverDelayMs, domain::limits::kMinDockHoverDelayMs, domain::limits::kMaxDockHoverDelayMs)),
      collapseDelayMs_(std::clamp(
          collapseDelayMs, domain::limits::kMinDockCollapseDelayMs, domain::limits::kMaxDockCollapseDelayMs)) {}

DockSnapCandidate DockStateMachine::detectSnapCandidate(
    const domain::RectI& noteRect,
    const domain::DisplayLayout& displays,
    int32_t snapThresholdDip) {
    DockSnapCandidate best;
    const domain::MonitorInfo* mon = displays.findMonitorForRect(noteRect);
    if (mon == nullptr || !mon->workArea.isValid()) {
        return best;
    }

    const int32_t threshold = std::clamp(
        snapThresholdDip,
        domain::limits::kMinDockSnapThresholdDip,
        domain::limits::kMaxDockSnapThresholdDip);
    const float dpi = domain::sanitizeDpiScale(mon->dpiScale);
    const int32_t thresholdPx = std::max<int32_t>(1, domain::dipToPx(static_cast<float>(threshold), dpi));

    const domain::RectI& wa = mon->workArea;
    const int64_t capsuleLen = std::max<int32_t>(
        1, domain::dipToPx(static_cast<float>(domain::limits::kDockCapsuleLengthDip), dpi));
    int64_t bestDist = std::numeric_limits<int64_t>::max();

    auto consider = [&](domain::DockEdge edge, int64_t signedInwardDist, int32_t offset) {
        // Negative signedInwardDist means user pushed past outer edge (common under SC_MOVE):
        // clamp penetration to 0 so edge docking still triggers reliably.
        if (signedInwardDist > thresholdPx) {
            return;
        }
        const int64_t effectiveDist = std::max<int64_t>(0, signedInwardDist);
        if (effectiveDist >= bestDist) {
            return;
        }
        if (hasAdjacentMonitorOnEdge(*mon, noteRect, displays, edge)) {
            return;
        }
        bestDist = effectiveDist;
        best.edge = edge;
        best.monitorId = mon->id;
        best.offsetDip = offset;
        best.distanceDip = static_cast<int32_t>(effectiveDist);
    };

    const int64_t distLeft = static_cast<int64_t>(noteRect.left()) - static_cast<int64_t>(wa.left());
    const int64_t distRight = wa.right64() - noteRect.right64();
    const int64_t distTop = static_cast<int64_t>(noteRect.top()) - static_cast<int64_t>(wa.top());

    const int64_t maxOffsetY = std::max<int64_t>(wa.top(), wa.bottom64() - capsuleLen);
    const int64_t maxOffsetX = std::max<int64_t>(wa.left(), wa.right64() - capsuleLen);
    const int32_t clampedY = static_cast<int32_t>(std::clamp<int64_t>(
        noteRect.centerY64() - capsuleLen / 2, wa.top(), maxOffsetY));
    const int32_t clampedX = static_cast<int32_t>(std::clamp<int64_t>(
        noteRect.centerX64() - capsuleLen / 2, wa.left(), maxOffsetX));

    consider(domain::DockEdge::Left, distLeft, clampedY);
    consider(domain::DockEdge::Right, distRight, clampedY);
    consider(domain::DockEdge::Top, distTop, clampedX);

    return best;
}

domain::RectI DockStateMachine::computeCapsuleRect(
    domain::DockEdge edge,
    int32_t offsetPx,
    const domain::RectI& wa,
    float dpiScale) noexcept {
    const float dpi = domain::sanitizeDpiScale(dpiScale);
    const int32_t thick = std::max<int32_t>(
        1, domain::dipToPx(static_cast<float>(domain::limits::kDockCapsuleThicknessDip), dpi));
    const int32_t len = std::max<int32_t>(
        1, domain::dipToPx(static_cast<float>(domain::limits::kDockCapsuleLengthDip), dpi));
    switch (edge) {
        case domain::DockEdge::Left: {
            const int64_t y = std::clamp<int64_t>(
                offsetPx, wa.top(), std::max<int64_t>(wa.top(), wa.bottom64() - len));
            return {wa.left(), static_cast<int32_t>(y), thick, len};
        }
        case domain::DockEdge::Right: {
            const int64_t y = std::clamp<int64_t>(
                offsetPx, wa.top(), std::max<int64_t>(wa.top(), wa.bottom64() - len));
            return {static_cast<int32_t>(wa.right64() - thick), static_cast<int32_t>(y), thick, len};
        }
        case domain::DockEdge::Top: {
            const int64_t x = std::clamp<int64_t>(
                offsetPx, wa.left(), std::max<int64_t>(wa.left(), wa.right64() - len));
            return {static_cast<int32_t>(x), wa.top(), len, thick};
        }
        case domain::DockEdge::None:
            return {};
    }
    return {};
}

bool DockStateMachine::onDragEnd(
    const domain::RectI& noteRect,
    const domain::DisplayLayout& displays,
    const domain::AppSettings& settings) {
    setDelays(settings.dockHoverDelayMs, settings.dockCollapseDelayMs);
    if (!settings.dockEnabled) {
        undock();
        return false;
    }

    const auto candidate = detectSnapCandidate(noteRect, displays, settings.dockSnapThresholdDip);
    if (!candidate.shouldSnap()) {
        undock();
        return false;
    }

    dockToEdge(candidate.edge, candidate.offsetDip, candidate.monitorId);
    return true;
}

void DockStateMachine::dockToEdge(
    domain::DockEdge edge, int32_t offsetDip, std::string monitorId) {
    if (edge == domain::DockEdge::None) {
        undock();
        return;
    }
    edge_ = edge;
    offsetDip_ = offsetDip;
    monitorId_ = std::move(monitorId);
    state_ = DockState::DockedCollapsed;
    pointerInsideCapsule_ = false;
    pointerInsideExpanded_ = false;
    hasFocus_ = false;
    pendingSinceMs_ = 0;
}

void DockStateMachine::undock() noexcept {
    state_ = DockState::Floating;
    edge_ = domain::DockEdge::None;
    monitorId_.clear();
    offsetDip_ = 0;
    pendingSinceMs_ = 0;
    pointerInsideCapsule_ = false;
    pointerInsideExpanded_ = false;
    hasFocus_ = false;
}

void DockStateMachine::onPointerEnterCapsule() noexcept {
    pointerInsideCapsule_ = true;
    if (state_ == DockState::DockedCollapsed) {
        state_ = DockState::HoverPending;
        pendingSinceMs_ = clock_.monotonicMs();
    } else if (state_ == DockState::CollapsePending) {
        state_ = DockState::DockedExpanded;
    }
}

void DockStateMachine::onPointerLeaveCapsule() noexcept {
    pointerInsideCapsule_ = false;
    if (state_ == DockState::HoverPending) {
        state_ = DockState::DockedCollapsed;
    } else if (state_ == DockState::DockedExpanded && !pointerInsideExpanded_ && !hasFocus_) {
        state_ = DockState::CollapsePending;
        pendingSinceMs_ = clock_.monotonicMs();
    }
}

void DockStateMachine::onPointerEnterExpanded() noexcept {
    pointerInsideExpanded_ = true;
    if (state_ == DockState::CollapsePending) {
        state_ = DockState::DockedExpanded;
    }
}

void DockStateMachine::onPointerLeaveExpanded() noexcept {
    pointerInsideExpanded_ = false;
    if (state_ == DockState::DockedExpanded && !hasFocus_ && !pointerInsideCapsule_) {
        state_ = DockState::CollapsePending;
        pendingSinceMs_ = clock_.monotonicMs();
    }
}

void DockStateMachine::onFocusGained() noexcept {
    hasFocus_ = true;
    if (state_ == DockState::CollapsePending) {
        state_ = DockState::DockedExpanded;
    }
}

void DockStateMachine::onFocusLost() noexcept {
    hasFocus_ = false;
    if (state_ == DockState::DockedExpanded && !pointerInsideExpanded_ && !pointerInsideCapsule_) {
        state_ = DockState::CollapsePending;
        pendingSinceMs_ = clock_.monotonicMs();
    }
}

bool DockStateMachine::tick() noexcept {
    const uint64_t now = clock_.monotonicMs();
    if (state_ == DockState::HoverPending) {
        if (now >= pendingSinceMs_ && (now - pendingSinceMs_) >= hoverDelayMs_) {
            state_ = DockState::DockedExpanded;
            return true;
        }
    } else if (state_ == DockState::CollapsePending) {
        if (now >= pendingSinceMs_ && (now - pendingSinceMs_) >= collapseDelayMs_) {
            state_ = DockState::DockedCollapsed;
            return true;
        }
    }
    return false;
}

void DockStateMachine::setDelays(uint32_t hoverDelayMs, uint32_t collapseDelayMs) noexcept {
    hoverDelayMs_ = std::clamp(
        hoverDelayMs, domain::limits::kMinDockHoverDelayMs, domain::limits::kMaxDockHoverDelayMs);
    collapseDelayMs_ = std::clamp(
        collapseDelayMs, domain::limits::kMinDockCollapseDelayMs, domain::limits::kMaxDockCollapseDelayMs);
}

std::optional<uint64_t> DockStateMachine::nextDueInMs() const noexcept {
    const uint64_t now = clock_.monotonicMs();
    if (state_ == DockState::HoverPending) {
        const uint64_t target = pendingSinceMs_ + hoverDelayMs_;
        return target > now ? (target - now) : 0u;
    }
    if (state_ == DockState::CollapsePending) {
        const uint64_t target = pendingSinceMs_ + collapseDelayMs_;
        return target > now ? (target - now) : 0u;
    }
    return std::nullopt;
}

} // namespace gn::app
