#pragma once

#include "app/dock_state_machine.h"
#include "domain/app_settings.h"
#include "domain/clock.h"
#include "domain/geometry.h"
#include "domain/note_types.h"
#include "kit/spring_physics.h"
#include "kit/theme_tokens.h"
#include "kit/ui_draw_list.h"
#include "kit/ui_geometry.h"
#include "kit/ui_primitives.h"

#include <cstdint>
#include <optional>

namespace gn::ui::dock {

// Horizontally isolated edge-docking & 7px glowing capsule spring controller (0 Win32 headers).
class DockCapsuleController final {
public:
    explicit DockCapsuleController(const domain::IClock& clock) noexcept;

    void setReduceMotion(bool reduceMotion) noexcept;
    void onSettingsChanged(const domain::AppSettings& settings) noexcept;

    // Evaluates drag end for <=16 dip outer-edge snapping; returns true if docked.
    bool onDragEnd(
        const domain::RectI& physicalNoteBounds,
        const domain::DisplayLayout& displays,
        const domain::AppSettings& settings);

    // Programmatically docks to a specific edge on the note's current monitor.
    bool dockToEdge(
        domain::DockEdge edge,
        const domain::RectI& physicalNoteBounds,
        const domain::DisplayLayout& displays,
        const domain::AppSettings& settings);

    // Restores persisted docked state on startup cleanly (collapsed 7px capsule).
    void restoreDockedState(
        domain::DockEdge edge,
        int32_t offsetPx,
        bool collapsed,
        const domain::RectI& expandedPhysicalBounds,
        const domain::DisplayLayout& displays,
        const domain::AppSettings& settings);

    void undock() noexcept;

    // Updates expanded physical bounds when user resizes a docked-expanded note.
    void updateExpandedPhysicalBounds(
        const domain::RectI& physicalNoteBounds,
        const domain::DisplayLayout& displays) noexcept;

    // Re-anchors a docked capsule/note onto a valid monitor after WM_DISPLAYCHANGE.
    bool reclampToDisplays(const domain::DisplayLayout& displays) noexcept;

    void onPointerEnter() noexcept;
    void onPointerLeave() noexcept;
    void onFocusChanged(bool focused) noexcept;

    // Advances anti-accidental hover/collapse timers based on IClock.
    bool tick() noexcept;

    // Advances 2nd-order damped spring (stiffness=380, damping=30); settles to 0 idle timers.
    bool advanceSpring(float dtSec) noexcept;

    // Computes interpolated physical window bounds between 7x72 dip capsule and expanded note.
    [[nodiscard]] domain::RectI currentPhysicalBounds() const noexcept;
    [[nodiscard]] domain::RectI capsulePhysicalBounds() const noexcept;
    [[nodiscard]] domain::RectI expandedPhysicalBounds() const noexcept { return expandedPhysBounds_; }

    // True when window should render the 7px colored glow capsule instead of full note chrome/editor.
    [[nodiscard]] bool isCapsuleVisualMode() const noexcept;
    // True while docked and either collapsed or mid-spring (allows shrinking below min note size).
    [[nodiscard]] bool needsCompactWindowMinSize() const noexcept;

    // Emits the 7x72 dip Liquid Glass colored glow capsule into UiDrawList.
    void buildCapsuleDrawList(
        kit::SizeF viewportDip,
        domain::NoteTint tint,
        const kit::ThemeTokens& tokens,
        kit::UiDrawList& outList,
        kit::LayoutAuditList* outAudit = nullptr) const;

    [[nodiscard]] app::DockState state() const noexcept { return fsm_.state(); }
    [[nodiscard]] domain::DockEdge edge() const noexcept { return fsm_.edge(); }
    [[nodiscard]] int32_t offsetPx() const noexcept { return fsm_.offsetDip(); }
    [[nodiscard]] bool isDocked() const noexcept { return fsm_.isDocked(); }
    [[nodiscard]] bool isExpanded() const noexcept { return fsm_.isExpanded(); }
    [[nodiscard]] float expandProgress() const noexcept { return expandSpring_.value(); }
    [[nodiscard]] bool isAnimating() const noexcept { return expandSpring_.isAnimating(); }
    [[nodiscard]] std::optional<uint64_t> nextDueInMs() const noexcept { return fsm_.nextDueInMs(); }

private:
    void captureMonitorGeometry(
        const domain::RectI& physicalNoteBounds,
        const domain::DisplayLayout& displays) noexcept;
    void alignExpandedBoundsToEdge() noexcept;

    app::DockStateMachine fsm_;
    kit::SpringPhysics expandSpring_;
    bool reduceMotion_ = false;

    domain::RectI expandedPhysBounds_{};
    domain::RectI monitorWorkArea_{};
    float monitorDpiScale_ = 1.0f;
};

} // namespace gn::ui::dock
