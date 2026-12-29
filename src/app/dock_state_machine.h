#pragma once

#include "domain/app_settings.h"
#include "domain/clock.h"
#include "domain/geometry.h"
#include "domain/note_types.h"

#include <cstdint>
#include <optional>
#include <string>

namespace gn::app {

enum class DockState : uint8_t {
    Floating = 0,
    DockedCollapsed = 1,
    HoverPending = 2,
    DockedExpanded = 3,
    CollapsePending = 4,
};

struct DockSnapCandidate {
    domain::DockEdge edge = domain::DockEdge::None;
    std::string monitorId;
    int32_t offsetDip = 0;
    int32_t distanceDip = 0;

    [[nodiscard]] bool shouldSnap() const noexcept {
        return edge != domain::DockEdge::None;
    }
};

// Pure deterministic edge-docking & anti-accidental-hover state machine (zero timers/sleep).
class DockStateMachine final {
public:
    explicit DockStateMachine(
        const domain::IClock& clock,
        uint32_t hoverDelayMs = domain::limits::kDefaultDockHoverDelayMs,
        uint32_t collapseDelayMs = domain::limits::kDefaultDockCollapseDelayMs) noexcept;

    // Evaluates whether noteRect is within <= snapThresholdDip of an outer monitor edge.
    // Supports negative-coordinate monitors and ignores shared seams between adjacent monitors.
    [[nodiscard]] static DockSnapCandidate detectSnapCandidate(
        const domain::RectI& noteRect,
        const domain::DisplayLayout& displays,
        int32_t snapThresholdDip = domain::limits::kDefaultDockSnapThresholdDip);

    // Computes the 7x72 dip capsule geometry on the docked edge of monitorWorkArea.
    // Pass dpiScale (default 1.0f for DIP space) to obtain physical pixel capsule dimensions.
    [[nodiscard]] static domain::RectI computeCapsuleRect(
        domain::DockEdge edge,
        int32_t offsetPx,
        const domain::RectI& monitorWorkArea,
        float dpiScale = 1.0f) noexcept;

    bool onDragEnd(
        const domain::RectI& noteRect,
        const domain::DisplayLayout& displays,
        const domain::AppSettings& settings);

    void dockToEdge(domain::DockEdge edge, int32_t offsetDip, std::string monitorId = {});
    void undock() noexcept;

    void onPointerEnterCapsule() noexcept;
    void onPointerLeaveCapsule() noexcept;
    void onPointerEnterExpanded() noexcept;
    void onPointerLeaveExpanded() noexcept;
    void onFocusGained() noexcept;
    void onFocusLost() noexcept;

    // Advances pending hover/collapse transitions based on IClock; returns true if state changed.
    bool tick() noexcept;

    void setDelays(uint32_t hoverDelayMs, uint32_t collapseDelayMs) noexcept;

    [[nodiscard]] DockState state() const noexcept { return state_; }
    [[nodiscard]] domain::DockEdge edge() const noexcept { return edge_; }
    [[nodiscard]] int32_t offsetDip() const noexcept { return offsetDip_; }
    [[nodiscard]] const std::string& monitorId() const noexcept { return monitorId_; }
    [[nodiscard]] bool isDocked() const noexcept { return state_ != DockState::Floating; }
    [[nodiscard]] bool isExpanded() const noexcept {
        return state_ == DockState::DockedExpanded || state_ == DockState::CollapsePending;
    }

    // Returns ms until next state transition, or nullopt when stable (0 idle timers).
    [[nodiscard]] std::optional<uint64_t> nextDueInMs() const noexcept;

private:
    const domain::IClock& clock_;
    uint32_t hoverDelayMs_;
    uint32_t collapseDelayMs_;

    DockState state_ = DockState::Floating;
    domain::DockEdge edge_ = domain::DockEdge::None;
    std::string monitorId_;
    int32_t offsetDip_ = 0;

    uint64_t pendingSinceMs_ = 0;
    bool pointerInsideCapsule_ = false;
    bool pointerInsideExpanded_ = false;
    bool hasFocus_ = false;
};

} // namespace gn::app
