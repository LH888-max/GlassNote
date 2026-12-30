#include "tray/tray_menu_controller.h"

#include <algorithm>

namespace gn::ui::tray {

namespace {

constexpr uint32_t kVkReturn = 0x0Du;
constexpr uint32_t kVkEscape = 0x1Bu;
constexpr uint32_t kVkUp = 0x26u;
constexpr uint32_t kVkDown = 0x28u;
constexpr uint32_t kTraySiblingGroup = 210u;

} // namespace

TrayMenuController::TrayMenuController() {
    rebuildItems();
}

void TrayMenuController::updateState(const TrayMenuState& state) {
    state_ = state;
    highlightedIndex_.reset();
    pressedIndex_.reset();
    rebuildItems();
}

void TrayMenuController::rebuildItems() {
    items_.clear();
    items_.reserve(5);

    auto addItem = [&](
        std::string id,
        TrayAction action,
        kit::IconId icon,
        std::string label,
        std::string badge,
        bool destructive,
        bool sepBefore) {
        TrayMenuItem it{};
        it.id = std::move(id);
        it.action = action;
        it.icon = icon;
        it.label = std::move(label);
        it.shortcutOrBadge = std::move(badge);
        it.destructive = destructive;
        it.separatorBefore = sepBefore;
        items_.push_back(std::move(it));
    };

    addItem(
        "tray_new_note",
        TrayAction::NewNote,
        kit::IconId::Plus,
        "新建便签",
        state_.hotkeyNewNote,
        false,
        false);
    addItem(
        "tray_toggle_all",
        TrayAction::ToggleShowAll,
        state_.allNotesVisible ? kit::IconId::EyeOff : kit::IconId::Eye,
        state_.allNotesVisible ? "隐藏全部便签" : "显示全部便签",
        state_.hotkeyToggleShow,
        false,
        false);
    addItem(
        "tray_archive",
        TrayAction::OpenArchive,
        kit::IconId::Archive,
        "打开归档箱",
        state_.archivedCount > 0 ? std::to_string(state_.archivedCount) : std::string{},
        false,
        true);
    addItem(
        "tray_settings",
        TrayAction::OpenSettings,
        kit::IconId::Settings,
        "偏好设置",
        {},
        false,
        false);
    addItem(
        "tray_exit",
        TrayAction::ExitApp,
        kit::IconId::Power,
        "退出 GlassNote",
        {},
        true,
        true);

    float y = kPaddingDip;
    const float itemW = kMenuWidthDip - kPaddingDip * 2.0f;
    for (auto& item : items_) {
        if (item.separatorBefore) {
            y += kDividerHeightDip;
        }
        item.boundsDip = {kPaddingDip, y, itemW, kItemHeightDip};
        y += kItemHeightDip;
    }
    menuSizeDip_ = {kMenuWidthDip, y + kPaddingDip};
}

domain::RectI TrayMenuController::computeAnchoredPhysicalRect(
    domain::PointI anchorScreenPx,
    const domain::DisplayLayout& displays) const noexcept {
    const auto* mon = displays.findMonitorContainingPoint(anchorScreenPx);
    if (mon == nullptr) {
        mon = displays.primaryMonitor();
    }
    const float dpi = (mon != nullptr) ? domain::sanitizeDpiScale(mon->dpiScale) : 1.0f;
    const int32_t wPx = std::max<int32_t>(1, domain::dipToPx(menuSizeDip_.width, dpi));
    const int32_t hPx = std::max<int32_t>(1, domain::dipToPx(menuSizeDip_.height, dpi));
    const int32_t marginPx = domain::dipToPx(8.0f, dpi);

    // Default Apple/Win11 taskbar tray alignment: open above and left of cursor if near bottom-right.
    int32_t x = anchorScreenPx.x;
    int32_t y = anchorScreenPx.y - hPx - marginPx;

    if (mon != nullptr && mon->workArea.isValid()) {
        const domain::RectI wa = mon->workArea;
        if (x + wPx > wa.right() - marginPx) {
            x = anchorScreenPx.x - wPx;
        }
        if (y < wa.top() + marginPx) {
            y = anchorScreenPx.y + marginPx;
        }
        const int32_t minX = wa.left() + marginPx;
        const int32_t maxX = std::max(minX, wa.right() - wPx - marginPx);
        const int32_t minY = wa.top() + marginPx;
        const int32_t maxY = std::max(minY, wa.bottom() - hPx - marginPx);
        x = std::clamp(x, minX, maxX);
        y = std::clamp(y, minY, maxY);
    }

    return {x, y, wPx, hPx};
}

std::optional<size_t> TrayMenuController::hitTestItem(kit::PointF ptDip) const noexcept {
    for (size_t i = 0; i < items_.size(); ++i) {
        if (items_[i].boundsDip.contains(ptDip)) {
            return i;
        }
    }
    return std::nullopt;
}

bool TrayMenuController::hitTestInteractive(kit::PointF ptDip) const noexcept {
    return hitTestItem(ptDip).has_value();
}

TrayMenuEvent TrayMenuController::onPointerMove(kit::PointF ptDip) {
    TrayMenuEvent ev{};
    const auto hit = hitTestItem(ptDip);
    if (hit != highlightedIndex_) {
        highlightedIndex_ = hit;
        ev.visualDirty = true;
    }
    return ev;
}

TrayMenuEvent TrayMenuController::onPointerLeave() {
    TrayMenuEvent ev{};
    if (highlightedIndex_.has_value() || pressedIndex_.has_value()) {
        highlightedIndex_.reset();
        pressedIndex_.reset();
        ev.visualDirty = true;
    }
    return ev;
}

TrayMenuEvent TrayMenuController::onPointerDown(kit::PointF ptDip) {
    TrayMenuEvent ev{};
    const auto hit = hitTestItem(ptDip);
    if (hit != pressedIndex_ || hit != highlightedIndex_) {
        pressedIndex_ = hit;
        highlightedIndex_ = hit;
        ev.visualDirty = true;
    }
    return ev;
}

TrayMenuEvent TrayMenuController::onPointerUp(kit::PointF ptDip) {
    TrayMenuEvent ev{};
    const auto hit = hitTestItem(ptDip);
    const auto wasPressed = pressedIndex_;
    pressedIndex_.reset();
    if (wasPressed.has_value()) {
        ev.visualDirty = true;
    }
    if (hit.has_value() && wasPressed.has_value() && *hit == *wasPressed) {
        ev.action = items_[*hit].action;
        ev.dismissRequested = true;
    }
    return ev;
}

TrayMenuEvent TrayMenuController::onPointerCancel() {
    TrayMenuEvent ev{};
    if (pressedIndex_.has_value()) {
        pressedIndex_.reset();
        ev.visualDirty = true;
    }
    return ev;
}

TrayMenuEvent TrayMenuController::onKeyDown(uint32_t vkCode) {
    TrayMenuEvent ev{};
    if (vkCode == kVkEscape) {
        ev.dismissRequested = true;
        return ev;
    }
    if (items_.empty()) {
        return ev;
    }
    if (vkCode == kVkDown) {
        if (!highlightedIndex_.has_value()) {
            highlightedIndex_ = 0u;
        } else {
            highlightedIndex_ = (*highlightedIndex_ + 1u) % items_.size();
        }
        ev.visualDirty = true;
        return ev;
    }
    if (vkCode == kVkUp) {
        if (!highlightedIndex_.has_value()) {
            highlightedIndex_ = items_.size() - 1u;
        } else {
            highlightedIndex_ = (*highlightedIndex_ + items_.size() - 1u) % items_.size();
        }
        ev.visualDirty = true;
        return ev;
    }
    if (vkCode == kVkReturn && highlightedIndex_.has_value()) {
        ev.action = items_[*highlightedIndex_].action;
        ev.dismissRequested = true;
        return ev;
    }
    return ev;
}

kit::UiDrawList TrayMenuController::buildDrawList(
    const kit::ThemeTokens& tokens,
    kit::LayoutAuditList* audit) const {
    kit::UiDrawList list;

    for (size_t i = 0; i < items_.size(); ++i) {
        const auto& item = items_[i];
        if (item.separatorBefore) {
            const float divY = item.boundsDip.y - kDividerHeightDip * 0.5f;
            list.addLine(
                {kPaddingDip + 8.0f, divY},
                {menuSizeDip_.width - kPaddingDip - 8.0f, divY},
                tokens.dividerLine,
                1.0f);
        }

        const bool hovered = highlightedIndex_.has_value() && *highlightedIndex_ == i;
        const bool pressed = pressedIndex_.has_value() && *pressedIndex_ == i;
        if (pressed || hovered) {
            const kit::RgbaColor fill = item.destructive
                ? kit::scaleAlpha(tokens.dangerAccent, pressed ? 0.28f : 0.16f)
                : (pressed ? tokens.buttonPressedFill : tokens.buttonHoverFill);
            list.addRoundedRect(item.boundsDip, tokens.itemCornerRadiusDip, fill);
        }

        const kit::RgbaColor fg = (item.destructive && hovered)
            ? tokens.dangerAccent
            : tokens.primaryText;

        const kit::RectF iconRect{
            item.boundsDip.x + 10.0f,
            item.boundsDip.y + (item.boundsDip.height - 14.0f) * 0.5f,
            14.0f,
            14.0f,
        };
        kit::drawVectorIcon(list, item.icon, iconRect, fg, tokens.iconStrokeWidthDip);

        const bool hasBadge = !item.shortcutOrBadge.empty();
        const float badgeW = hasBadge ? 64.0f : 0.0f;
        const kit::RectF labelRect{
            iconRect.right() + 8.0f,
            item.boundsDip.y,
            item.boundsDip.width - 36.0f - badgeW,
            item.boundsDip.height,
        };
        list.addText(labelRect, item.label, fg, 12.5f, kit::TextAlign::Left);

        if (audit != nullptr) {
            audit->push_back(kit::LayoutAuditBox{
                item.id,
                kit::LayoutAuditKind::Control,
                kTraySiblingGroup,
                item.boundsDip,
                item.label,
                12.5f,
                hasBadge ? (32.0f + badgeW * 0.5f) : 18.0f,
            });
        }

        if (hasBadge) {
            const kit::RectF badgeRect{
                item.boundsDip.right() - badgeW - 8.0f,
                item.boundsDip.y,
                badgeW,
                item.boundsDip.height,
            };
            list.addText(
                badgeRect,
                item.shortcutOrBadge,
                tokens.secondaryText,
                10.5f,
                kit::TextAlign::Right,
                false,
                true);
        }
    }
    return list;
}

} // namespace gn::ui::tray
