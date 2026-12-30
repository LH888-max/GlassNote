#pragma once

#include "domain/app_settings.h"
#include "domain/clock.h"
#include "domain/note_model.h"
#include "domain/note_types.h"
#include "kit/spring_physics.h"
#include "kit/theme_tokens.h"
#include "kit/ui_draw_list.h"
#include "kit/ui_geometry.h"
#include "kit/ui_primitives.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace gn::ui::note {

enum class NotePopoverKind : uint8_t {
    None = 0,
    Appearance = 1,
    Font = 2,
};

enum class NoteChromeEventKind : uint8_t {
    None = 0,
    CreateNewNote = 1,
    TogglePin = 2,
    ChangeTint = 3,
    ChangeActiveOpacity = 4,
    ChangeInactiveOpacity = 5,
    ToggleFadeWhenInactive = 6,
    ChangeFontSpec = 7,
    ResetFontToGlobal = 8,
    ToggleChecklist = 9,
    ToggleCodeBlock = 10,
    ToggleDockEdge = 11,
    ArchiveNote = 12,
    RequestBlur = 13,
    ContextUndo = 14,
    ContextRedo = 15,
    ContextCut = 16,
    ContextCopy = 17,
    ContextPaste = 18,
    ContextSelectAll = 19,
};

struct NoteChromeEvent {
    NoteChromeEventKind kind = NoteChromeEventKind::None;
    domain::NoteTint tint = domain::NoteTint::Frost;
    float opacityValue = domain::limits::kDefaultActiveOpacity;
    bool flagValue = false;
    domain::FontSpec fontSpec{};
};

// Pure deterministic Liquid Glass note chrome controller (0 OS timers, 0 Win32 headers).
class NoteChromeController final {
public:
    explicit NoteChromeController(const domain::IClock& clock) noexcept;

    void setReduceMotion(bool reduceMotion) noexcept;
    void syncInitialOpacity(float opacity) noexcept;

    void onFocusChanged(
        bool focused,
        const domain::NoteModel& note,
        const domain::AppSettings& settings) noexcept;

    void onHoverChanged(
        bool hovering,
        const domain::NoteModel& note,
        const domain::AppSettings& settings) noexcept;

    void onSettingsChanged(
        const domain::NoteModel& note,
        const domain::AppSettings& settings) noexcept;

    // Advances toolbar reveal delay & toast expiry based on IClock; returns true if visual state changed.
    bool tick(const domain::NoteModel& note, const domain::AppSettings& settings) noexcept;

    // Advances smooth spring animations (toolbar fade + inactive/active opacity); returns true if dirty.
    bool advanceAnimations(float dtSec) noexcept;

    // Esc responsibility chain: Popover -> Toast -> RequestBlur.
    [[nodiscard]] NoteChromeEvent handleEscapeKey(
        const domain::NoteModel& note, const domain::AppSettings& settings) noexcept;

    void openPopover(
        NotePopoverKind kind,
        const domain::NoteModel& note,
        const domain::AppSettings& settings) noexcept;
    void closePopover(
        const domain::NoteModel& note, const domain::AppSettings& settings) noexcept;

    void openContextMenu(
        kit::PointF anchorDip,
        bool canUndo,
        bool canRedo,
        const domain::NoteModel& note,
        const domain::AppSettings& settings) noexcept;
    void closeContextMenu() noexcept;
    [[nodiscard]] bool isContextMenuOpen() const noexcept { return contextMenuOpen_; }

    void showToast(std::string message, uint32_t durationMs = 1800u);

    // Hit-testing & pointer events in window-local logical DIPs.
    [[nodiscard]] bool hitTestInteractive(kit::PointF ptDip) const noexcept;
    [[nodiscard]] bool isDragging() const noexcept { return dragTarget_ != ActiveDragTarget::None; }
    [[nodiscard]] NoteChromeEvent onPointerMove(
        kit::PointF ptDip,
        const domain::NoteModel& note,
        const domain::AppSettings& settings,
        bool* outVisualDirty = nullptr) noexcept;
    [[nodiscard]] NoteChromeEvent onPointerDown(
        kit::PointF ptDip,
        const domain::NoteModel& note,
        const domain::AppSettings& settings) noexcept;
    [[nodiscard]] NoteChromeEvent onPointerUp(kit::PointF ptDip) noexcept;

    // Recomputes layout for viewportDip and emits complete Liquid Glass overlay draw list.
    void buildDrawList(
        kit::SizeF viewportDip,
        const kit::ThemeTokens& tokens,
        const domain::NoteModel& note,
        const domain::AppSettings& settings,
        kit::UiDrawList& outList,
        kit::LayoutAuditList* outAudit = nullptr,
        std::optional<bool> selectionInChecklistOverride = std::nullopt);

    [[nodiscard]] bool isFocused() const noexcept { return focused_; }
    [[nodiscard]] bool isHovering() const noexcept { return hovering_; }
    [[nodiscard]] bool isToolbarVisible() const noexcept { return toolbarRevealed_ || popover_ != NotePopoverKind::None; }
    [[nodiscard]] float toolbarOpacity() const noexcept { return toolbarSpring_.value(); }
    [[nodiscard]] float currentSurfaceOpacity() const noexcept { return opacitySpring_.value(); }
    [[nodiscard]] NotePopoverKind activePopover() const noexcept { return popover_; }
    [[nodiscard]] bool isToastVisible() const noexcept { return toast_.isVisible(); }
    [[nodiscard]] bool isAnimating() const noexcept;
    [[nodiscard]] std::optional<uint64_t> nextDueInMs() const noexcept;

private:
    enum class ToolbarItemId : uint8_t {
        Plus = 0,
        Pin = 1,
        Palette = 2,
        Font = 3,
        Checklist = 4,
        CodeBlock = 5,
        Dock = 6,
        Archive = 7,
    };

    enum class ActiveDragTarget : uint8_t {
        None = 0,
        ActiveOpacitySlider = 1,
        InactiveOpacitySlider = 2,
        FontSizeSlider = 3,
    };

    struct ToolbarButtonSlot {
        ToolbarItemId id = ToolbarItemId::Plus;
        kit::RectF rect{};
    };

    struct ContextMenuSlot {
        NoteChromeEventKind action = NoteChromeEventKind::None;
        std::string label;
        std::string shortcut;
        bool enabled = true;
        bool destructive = false;
        bool dividerBefore = false;
        kit::RectF rect{};
    };

    struct LayoutCache {
        kit::SizeF viewport{};
        kit::RectF pillBar{};
        std::vector<ToolbarButtonSlot> toolbarButtons;
        kit::RectF popoverRect{};
        std::vector<std::pair<domain::NoteTint, kit::RectF>> tintSwatches;
        kit::RectF activeSliderRect{};
        kit::RectF inactiveSliderRect{};
        kit::RectF fadeToggleRect{};
        kit::RectF fontSegmentRect{};
        kit::RectF fontSizeMinusRect{};
        kit::RectF fontSizePlusRect{};
        kit::RectF fontSizeSliderRect{};
        kit::RectF contextMenuRect{};
        std::vector<ContextMenuSlot> contextMenuItems;
    };

    void updateOpacityTarget(
        const domain::NoteModel& note, const domain::AppSettings& settings) noexcept;
    void refreshHoverFromLastPointer() noexcept;
    void recomputeLayout(kit::SizeF viewportDip);
    [[nodiscard]] NoteChromeEvent applySliderDrag(
        float xDip, const domain::NoteModel& note, const domain::AppSettings& settings) const noexcept;

    const domain::IClock& clock_;
    kit::ToastController toast_;
    kit::SpringPhysics toolbarSpring_;
    kit::SpringPhysics opacitySpring_;

    bool reduceMotion_ = false;
    bool focused_ = true;
    bool hovering_ = false;
    bool revealPending_ = false;
    uint64_t revealPendingSinceMs_ = 0;
    uint32_t revealDelayMs_ = domain::limits::kDefaultToolbarRevealDelayMs;
    bool toolbarRevealed_ = false;
    NotePopoverKind popover_ = NotePopoverKind::None;

    kit::PointF lastPointerDip_{-1000.0f, -1000.0f};
    std::optional<ToolbarItemId> hoveredToolbar_;
    std::optional<ToolbarItemId> pressedToolbar_;
    ActiveDragTarget dragTarget_ = ActiveDragTarget::None;

    bool contextMenuOpen_ = false;
    bool ctxCanUndo_ = false;
    bool ctxCanRedo_ = false;
    kit::PointF contextMenuAnchorDip_{};
    std::optional<size_t> hoveredContextIdx_;

    LayoutCache layout_{};
};

} // namespace gn::ui::note
