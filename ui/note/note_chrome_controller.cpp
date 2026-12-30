#include "note/note_chrome_controller.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace gn::ui::note {

NoteChromeController::NoteChromeController(const domain::IClock& clock) noexcept
    : clock_(clock),
      toast_(clock),
      toolbarSpring_(0.0f, {
          kit::defaultThemeTokens(false).toolbarSpringStiffness,
          kit::defaultThemeTokens(false).toolbarSpringDamping,
          1.0f, 0.005f, 0.005f}),
      opacitySpring_(domain::limits::kDefaultActiveOpacity, {
          kit::defaultThemeTokens(false).opacitySpringStiffness,
          kit::defaultThemeTokens(false).opacitySpringDamping,
          1.0f, 0.002f, 0.002f}) {}

void NoteChromeController::setReduceMotion(bool reduceMotion) noexcept {
    reduceMotion_ = reduceMotion;
    if (reduceMotion_) {
        toolbarSpring_.snapTo(toolbarSpring_.target());
        opacitySpring_.snapTo(opacitySpring_.target());
    }
}

void NoteChromeController::syncInitialOpacity(float opacity) noexcept {
    opacitySpring_.snapTo(std::clamp(opacity, domain::limits::kMinOpacity, domain::limits::kMaxOpacity));
}

void NoteChromeController::updateOpacityTarget(
    const domain::NoteModel& note, const domain::AppSettings& settings) noexcept {
    const bool bright = focused_ || hovering_ || popover_ != NotePopoverKind::None || !settings.fadeWhenInactive;
    const float target = bright
        ? domain::effectiveActiveOpacity(note, settings)
        : domain::effectiveInactiveOpacity(note, settings);
    opacitySpring_.setTarget(target, reduceMotion_);
}

void NoteChromeController::onFocusChanged(
    bool focused, const domain::NoteModel& note, const domain::AppSettings& settings) noexcept {
    focused_ = focused;
    if (!focused_) {
        contextMenuOpen_ = false;
        hoveredContextIdx_.reset();
    }
    if (!focused_ && popover_ != NotePopoverKind::None) {
        popover_ = NotePopoverKind::None;
        dragTarget_ = ActiveDragTarget::None;
        if (!hovering_) {
            toolbarRevealed_ = false;
            revealPending_ = false;
            toolbarSpring_.setTarget(0.0f, reduceMotion_);
        }
    }
    updateOpacityTarget(note, settings);
}

void NoteChromeController::refreshHoverFromLastPointer() noexcept {
    hoveredToolbar_.reset();
    if (toolbarRevealed_ || toolbarSpring_.value() > 0.05f) {
        for (const auto& slot : layout_.toolbarButtons) {
            if (slot.rect.contains(lastPointerDip_)) {
                hoveredToolbar_ = slot.id;
                break;
            }
        }
    }
}

void NoteChromeController::onHoverChanged(
    bool hovering, const domain::NoteModel& note, const domain::AppSettings& settings) noexcept {
    revealDelayMs_ = std::clamp(
        settings.toolbarRevealDelayMs,
        domain::limits::kMinToolbarRevealDelayMs,
        domain::limits::kMaxToolbarRevealDelayMs);
    hovering_ = hovering;
    if (hovering_) {
        if (!toolbarRevealed_) {
            if (revealDelayMs_ == 0u) {
                toolbarRevealed_ = true;
                revealPending_ = false;
                toolbarSpring_.setTarget(1.0f, reduceMotion_);
                refreshHoverFromLastPointer();
            } else if (!revealPending_) {
                revealPending_ = true;
                revealPendingSinceMs_ = clock_.monotonicMs();
            }
        } else {
            refreshHoverFromLastPointer();
        }
    } else {
        hoveredToolbar_.reset();
        pressedToolbar_.reset();
        revealPending_ = false;
        if (popover_ == NotePopoverKind::None && dragTarget_ == ActiveDragTarget::None) {
            toolbarRevealed_ = false;
            toolbarSpring_.setTarget(0.0f, reduceMotion_);
        }
    }
    updateOpacityTarget(note, settings);
}

void NoteChromeController::onSettingsChanged(
    const domain::NoteModel& note, const domain::AppSettings& settings) noexcept {
    updateOpacityTarget(note, settings);
}

bool NoteChromeController::tick(
    const domain::NoteModel& note, const domain::AppSettings& settings) noexcept {
    bool changed = toast_.tick();
    if (revealPending_ && hovering_) {
        const uint64_t now = clock_.monotonicMs();
        if (now >= revealPendingSinceMs_ && (now - revealPendingSinceMs_) >= revealDelayMs_) {
            revealPending_ = false;
            toolbarRevealed_ = true;
            toolbarSpring_.setTarget(1.0f, reduceMotion_);
            refreshHoverFromLastPointer();
            changed = true;
        }
    }
    updateOpacityTarget(note, settings);
    return changed;
}

bool NoteChromeController::advanceAnimations(float dtSec) noexcept {
    const bool a = toolbarSpring_.step(dtSec, reduceMotion_);
    const bool b = opacitySpring_.step(dtSec, reduceMotion_);
    return a || b;
}

NoteChromeEvent NoteChromeController::handleEscapeKey(
    const domain::NoteModel& note, const domain::AppSettings& settings) noexcept {
    if (contextMenuOpen_) {
        closeContextMenu();
        return {};
    }
    if (popover_ != NotePopoverKind::None) {
        closePopover(note, settings);
        return {};
    }
    if (toast_.isVisible()) {
        toast_.dismiss();
        return {};
    }
    NoteChromeEvent ev{};
    ev.kind = NoteChromeEventKind::RequestBlur;
    return ev;
}

void NoteChromeController::openPopover(
    NotePopoverKind kind, const domain::NoteModel& note, const domain::AppSettings& settings) noexcept {
    contextMenuOpen_ = false;
    hoveredContextIdx_.reset();
    popover_ = (popover_ == kind) ? NotePopoverKind::None : kind;
    dragTarget_ = ActiveDragTarget::None;
    if (popover_ != NotePopoverKind::None) {
        toolbarRevealed_ = true;
        revealPending_ = false;
        toolbarSpring_.setTarget(1.0f, reduceMotion_);
    } else if (!hovering_) {
        toolbarRevealed_ = false;
        toolbarSpring_.setTarget(0.0f, reduceMotion_);
    }
    updateOpacityTarget(note, settings);
    if (layout_.viewport.isValid()) {
        recomputeLayout(layout_.viewport);
    }
}

void NoteChromeController::closePopover(
    const domain::NoteModel& note, const domain::AppSettings& settings) noexcept {
    if (popover_ == NotePopoverKind::None) {
        return;
    }
    popover_ = NotePopoverKind::None;
    dragTarget_ = ActiveDragTarget::None;
    if (!hovering_) {
        toolbarRevealed_ = false;
        toolbarSpring_.setTarget(0.0f, reduceMotion_);
    }
    updateOpacityTarget(note, settings);
    if (layout_.viewport.isValid()) {
        recomputeLayout(layout_.viewport);
    }
}

void NoteChromeController::openContextMenu(
    kit::PointF anchorDip,
    bool canUndo,
    bool canRedo,
    const domain::NoteModel& note,
    const domain::AppSettings& settings) noexcept {
    closePopover(note, settings);
    contextMenuOpen_ = true;
    ctxCanUndo_ = canUndo;
    ctxCanRedo_ = canRedo;
    contextMenuAnchorDip_ = anchorDip;
    hoveredContextIdx_.reset();
    if (layout_.viewport.isValid()) {
        recomputeLayout(layout_.viewport);
    }
}

void NoteChromeController::closeContextMenu() noexcept {
    contextMenuOpen_ = false;
    hoveredContextIdx_.reset();
}

void NoteChromeController::showToast(std::string message, uint32_t durationMs) {
    toast_.show(std::move(message), durationMs);
}

bool NoteChromeController::hitTestInteractive(kit::PointF ptDip) const noexcept {
    if (contextMenuOpen_ && layout_.contextMenuRect.contains(ptDip)) {
        return true;
    }
    if (popover_ != NotePopoverKind::None && layout_.popoverRect.contains(ptDip)) {
        return true;
    }
    if ((toolbarRevealed_ || toolbarSpring_.value() > 0.05f) && layout_.pillBar.contains(ptDip)) {
        return true;
    }
    return false;
}

NoteChromeEvent NoteChromeController::applySliderDrag(
    float xDip, const domain::NoteModel& note, const domain::AppSettings& settings) const noexcept {
    NoteChromeEvent ev{};
    if (dragTarget_ == ActiveDragTarget::ActiveOpacitySlider) {
        ev.kind = NoteChromeEventKind::ChangeActiveOpacity;
        ev.opacityValue = kit::glassSliderValueFromX(
            layout_.activeSliderRect, xDip, domain::limits::kMinOpacity, domain::limits::kMaxOpacity);
    } else if (dragTarget_ == ActiveDragTarget::InactiveOpacitySlider) {
        ev.kind = NoteChromeEventKind::ChangeInactiveOpacity;
        ev.opacityValue = kit::glassSliderValueFromX(
            layout_.inactiveSliderRect, xDip, domain::limits::kMinOpacity, domain::limits::kMaxOpacity);
    } else if (dragTarget_ == ActiveDragTarget::FontSizeSlider) {
        ev.kind = NoteChromeEventKind::ChangeFontSpec;
        ev.fontSpec = domain::effectiveFont(note, settings);
        ev.fontSpec.sizePt = std::round(kit::glassSliderValueFromX(
            layout_.fontSizeSliderRect, xDip, domain::limits::kMinFontSizePt, domain::limits::kMaxFontSizePt));
    }
    return ev;
}

NoteChromeEvent NoteChromeController::onPointerMove(
    kit::PointF ptDip,
    const domain::NoteModel& note,
    const domain::AppSettings& settings,
    bool* outVisualDirty) noexcept {
    const bool prevInPopover = popover_ != NotePopoverKind::None && layout_.popoverRect.contains(lastPointerDip_);
    const auto prevHovered = hoveredToolbar_;
    const auto prevCtxHover = hoveredContextIdx_;
    lastPointerDip_ = ptDip;
    if (contextMenuOpen_) {
        hoveredContextIdx_.reset();
        for (size_t i = 0; i < layout_.contextMenuItems.size(); ++i) {
            if (layout_.contextMenuItems[i].rect.contains(ptDip)) {
                hoveredContextIdx_ = i;
                break;
            }
        }
        if (outVisualDirty != nullptr) {
            *outVisualDirty = (hoveredContextIdx_ != prevCtxHover);
        }
        return {};
    }
    if (dragTarget_ != ActiveDragTarget::None) {
        if (outVisualDirty != nullptr) *outVisualDirty = true;
        return applySliderDrag(ptDip.x, note, settings);
    }
    hoveredToolbar_.reset();
    if (toolbarRevealed_ || toolbarSpring_.value() > 0.05f) {
        for (const auto& slot : layout_.toolbarButtons) {
            if (slot.rect.contains(ptDip)) {
                hoveredToolbar_ = slot.id;
                break;
            }
        }
    }
    const bool nowInPopover = popover_ != NotePopoverKind::None && layout_.popoverRect.contains(ptDip);
    if (outVisualDirty != nullptr) {
        *outVisualDirty = (hoveredToolbar_ != prevHovered) || prevInPopover || nowInPopover;
    }
    return {};
}

NoteChromeEvent NoteChromeController::onPointerDown(
    kit::PointF ptDip, const domain::NoteModel& note, const domain::AppSettings& settings) noexcept {
    lastPointerDip_ = ptDip;

    if (contextMenuOpen_) {
        if (!layout_.contextMenuRect.contains(ptDip)) {
            closeContextMenu();
            return {};
        }
        for (const auto& item : layout_.contextMenuItems) {
            if (item.rect.contains(ptDip)) {
                closeContextMenu();
                if (!item.enabled) {
                    return {};
                }
                NoteChromeEvent ev{};
                ev.kind = item.action;
                return ev;
            }
        }
        return {};
    }

    if (popover_ == NotePopoverKind::Appearance) {
        if (!layout_.popoverRect.contains(ptDip) && !layout_.pillBar.contains(ptDip)) {
            closePopover(note, settings);
            return {};
        }
        for (const auto& [tint, rect] : layout_.tintSwatches) {
            if (rect.contains(ptDip)) {
                NoteChromeEvent ev{};
                ev.kind = NoteChromeEventKind::ChangeTint;
                ev.tint = tint;
                return ev;
            }
        }
        if (layout_.activeSliderRect.contains(ptDip)) {
            dragTarget_ = ActiveDragTarget::ActiveOpacitySlider;
            return applySliderDrag(ptDip.x, note, settings);
        }
        if (layout_.inactiveSliderRect.contains(ptDip)) {
            dragTarget_ = ActiveDragTarget::InactiveOpacitySlider;
            return applySliderDrag(ptDip.x, note, settings);
        }
        if (layout_.fadeToggleRect.contains(ptDip)) {
            NoteChromeEvent ev{};
            ev.kind = NoteChromeEventKind::ToggleFadeWhenInactive;
            ev.flagValue = !settings.fadeWhenInactive;
            return ev;
        }
        if (layout_.popoverRect.contains(ptDip)) {
            return {};
        }
    } else if (popover_ == NotePopoverKind::Font) {
        if (!layout_.popoverRect.contains(ptDip) && !layout_.pillBar.contains(ptDip)) {
            closePopover(note, settings);
            return {};
        }
        if (const auto seg = kit::segmentedPillHitTest(
                layout_.fontSegmentRect, std::size(kit::kFontPresets), ptDip)) {
            NoteChromeEvent ev{};
            ev.kind = NoteChromeEventKind::ChangeFontSpec;
            ev.fontSpec = domain::effectiveFont(note, settings);
            ev.fontSpec.family = std::string(kit::kFontPresets[*seg].family);
            return ev;
        }
        if (layout_.fontSizeMinusRect.contains(ptDip)) {
            NoteChromeEvent ev{};
            ev.kind = NoteChromeEventKind::ChangeFontSpec;
            ev.fontSpec = domain::effectiveFont(note, settings);
            ev.fontSpec.sizePt = domain::clampFontSizePt(ev.fontSpec.sizePt - 1.0f);
            return ev;
        }
        if (layout_.fontSizePlusRect.contains(ptDip)) {
            NoteChromeEvent ev{};
            ev.kind = NoteChromeEventKind::ChangeFontSpec;
            ev.fontSpec = domain::effectiveFont(note, settings);
            ev.fontSpec.sizePt = domain::clampFontSizePt(ev.fontSpec.sizePt + 1.0f);
            return ev;
        }
        if (layout_.fontSizeSliderRect.contains(ptDip)) {
            dragTarget_ = ActiveDragTarget::FontSizeSlider;
            return applySliderDrag(ptDip.x, note, settings);
        }
        if (layout_.popoverRect.contains(ptDip)) {
            return {};
        }
    }

    if (toolbarRevealed_ || toolbarSpring_.value() > 0.05f) {
        for (const auto& slot : layout_.toolbarButtons) {
            if (!slot.rect.contains(ptDip)) {
                continue;
            }
            pressedToolbar_ = slot.id;
            NoteChromeEvent ev{};
            switch (slot.id) {
                case ToolbarItemId::Plus:      ev.kind = NoteChromeEventKind::CreateNewNote; break;
                case ToolbarItemId::Pin:
                    ev.kind = NoteChromeEventKind::TogglePin;
                    ev.flagValue = !note.alwaysOnTop;
                    break;
                case ToolbarItemId::Palette:   openPopover(NotePopoverKind::Appearance, note, settings); break;
                case ToolbarItemId::Font:      openPopover(NotePopoverKind::Font, note, settings); break;
                case ToolbarItemId::Checklist: ev.kind = NoteChromeEventKind::ToggleChecklist; break;
                case ToolbarItemId::CodeBlock: ev.kind = NoteChromeEventKind::ToggleCodeBlock; break;
                case ToolbarItemId::Dock:      ev.kind = NoteChromeEventKind::ToggleDockEdge; break;
                case ToolbarItemId::Archive:   ev.kind = NoteChromeEventKind::ArchiveNote; break;
            }
            return ev;
        }
    }
    return {};
}

NoteChromeEvent NoteChromeController::onPointerUp(kit::PointF ptDip) noexcept {
    lastPointerDip_ = ptDip;
    pressedToolbar_.reset();
    dragTarget_ = ActiveDragTarget::None;
    return {};
}

bool NoteChromeController::isAnimating() const noexcept {
    return toolbarSpring_.isAnimating() || opacitySpring_.isAnimating();
}

std::optional<uint64_t> NoteChromeController::nextDueInMs() const noexcept {
    std::optional<uint64_t> soonest = toast_.nextDueInMs();
    if (revealPending_ && hovering_) {
        const uint64_t now = clock_.monotonicMs();
        const uint64_t target = revealPendingSinceMs_ + revealDelayMs_;
        const uint64_t due = target > now ? (target - now) : 0u;
        if (!soonest.has_value() || due < *soonest) {
            soonest = due;
        }
    }
    return soonest;
}

} // namespace gn::ui::note
