#pragma once

#include "domain/geometry.h"
#include "domain/note_types.h"
#include "kit/theme_tokens.h"
#include "kit/ui_draw_list.h"
#include "kit/ui_geometry.h"
#include "kit/ui_primitives.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace gn::ui::tray {

enum class TrayAction : uint8_t {
    None = 0,
    NewNote = 1,
    ToggleShowAll = 2,
    OpenArchive = 3,
    OpenSettings = 4,
    ExitApp = 5,
};

struct TrayMenuState {
    bool allNotesVisible = true;
    size_t archivedCount = 0;
    std::string hotkeyNewNote{domain::limits::kDefaultHotkeyNewNote};
    std::string hotkeyToggleShow{domain::limits::kDefaultHotkeyToggleShow};
};

struct TrayMenuEvent {
    TrayAction action = TrayAction::None;
    bool dismissRequested = false;
    bool visualDirty = false;
};

struct TrayMenuItem {
    std::string id;
    TrayAction action = TrayAction::None;
    kit::IconId icon = kit::IconId::Plus;
    std::string label;
    std::string shortcutOrBadge;
    bool destructive = false;
    bool separatorBefore = false;
    kit::RectF boundsDip{};
};

// Pure C++20 custom-drawn Liquid Glass tray context menu (zero Win32 TrackPopupMenu).
class TrayMenuController final {
public:
    static constexpr float kMenuWidthDip = 232.0f;
    static constexpr float kItemHeightDip = 32.0f;
    static constexpr float kDividerHeightDip = 9.0f;
    static constexpr float kPaddingDip = 6.0f;

    TrayMenuController();

    void updateState(const TrayMenuState& state);
    [[nodiscard]] kit::SizeF preferredSizeDip() const noexcept { return menuSizeDip_; }

    // Clamps the popup menu cleanly inside the monitor work area containing anchorScreenPx.
    [[nodiscard]] domain::RectI computeAnchoredPhysicalRect(
        domain::PointI anchorScreenPx,
        const domain::DisplayLayout& displays) const noexcept;

    [[nodiscard]] bool hitTestInteractive(kit::PointF ptDip) const noexcept;
    TrayMenuEvent onPointerMove(kit::PointF ptDip);
    TrayMenuEvent onPointerLeave();
    TrayMenuEvent onPointerDown(kit::PointF ptDip);
    TrayMenuEvent onPointerUp(kit::PointF ptDip);
    TrayMenuEvent onPointerCancel();
    TrayMenuEvent onKeyDown(uint32_t vkCode);

    [[nodiscard]] kit::UiDrawList buildDrawList(
        const kit::ThemeTokens& tokens,
        kit::LayoutAuditList* audit = nullptr) const;

    [[nodiscard]] const std::vector<TrayMenuItem>& items() const noexcept { return items_; }
    [[nodiscard]] std::optional<size_t> highlightedIndex() const noexcept { return highlightedIndex_; }

private:
    void rebuildItems();
    [[nodiscard]] std::optional<size_t> hitTestItem(kit::PointF ptDip) const noexcept;

    TrayMenuState state_{};
    std::vector<TrayMenuItem> items_;
    kit::SizeF menuSizeDip_{kMenuWidthDip, 190.0f};
    std::optional<size_t> highlightedIndex_;
    std::optional<size_t> pressedIndex_;
};

} // namespace gn::ui::tray
