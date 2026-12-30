#pragma once

#include "domain/note_model.h"
#include "kit/theme_tokens.h"
#include "kit/ui_draw_list.h"
#include "kit/ui_geometry.h"
#include "kit/ui_primitives.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gn::ui::panels {

enum class ArchiveConfirmFocus : uint8_t {
    Cancel = 0,
    ConfirmPurge = 1,
};

struct ArchivePanelEvent {
    bool visualDirty = false;
    bool closeRequested = false;
    std::optional<std::string> restoreNoteId;
    std::optional<std::string> permanentlyRemoveNoteId;
};

// Pure C++20 O(visible) virtualized Liquid Glass Archive Box controller.
class ArchivePanelController final {
public:
    static constexpr float kDefaultWidthDip = 520.0f;
    static constexpr float kDefaultHeightDip = 460.0f;
    static constexpr float kMinWidthDip = 420.0f;
    static constexpr float kMinHeightDip = 340.0f;
    static constexpr float kRowHeightDip = 72.0f;
    static constexpr float kRowGapDip = 8.0f;
    static constexpr float kRowStrideDip = kRowHeightDip + kRowGapDip;

    void setViewportDip(kit::SizeF sizeDip);
    void setArchivedNotes(std::vector<domain::NoteModel> notes);
    void setSearchQuery(std::string queryUtf8);
    void resetTransientState();

    [[nodiscard]] bool hitTestInteractive(kit::PointF ptDip) const noexcept;
    ArchivePanelEvent onPointerMove(kit::PointF ptDip);
    ArchivePanelEvent onPointerLeave();
    ArchivePanelEvent onPointerDown(kit::PointF ptDip);
    ArchivePanelEvent onPointerUp(kit::PointF ptDip);
    ArchivePanelEvent onPointerCancel();
    ArchivePanelEvent onMouseWheel(float wheelSteps);
    ArchivePanelEvent onKeyDown(uint32_t vkCode, bool ctrlDown);
    ArchivePanelEvent onChar(uint32_t codepoint);
    ArchivePanelEvent onTextInput(std::string_view utf8);

    [[nodiscard]] kit::UiDrawList buildDrawList(
        const kit::ThemeTokens& tokens,
        kit::LayoutAuditList* audit = nullptr) const;

    [[nodiscard]] size_t totalCount() const noexcept { return allNotes_.size(); }
    [[nodiscard]] size_t filteredCount() const noexcept { return filteredIndices_.size(); }
    [[nodiscard]] const std::string& searchQuery() const noexcept { return searchQuery_; }
    [[nodiscard]] float scrollOffsetDip() const noexcept { return scrollOffsetDip_; }
    [[nodiscard]] float maxScrollDip() const noexcept;
    [[nodiscard]] std::pair<size_t, size_t> visibleRowRange() const noexcept;
    [[nodiscard]] size_t lastRenderedRowCount() const noexcept { return lastRenderedRows_; }

    [[nodiscard]] bool isConfirmModalOpen() const noexcept { return pendingRemoveId_.has_value(); }
    [[nodiscard]] ArchiveConfirmFocus confirmFocus() const noexcept { return confirmFocus_; }
    [[nodiscard]] const std::optional<std::string>& pendingRemoveId() const noexcept {
        return pendingRemoveId_;
    }

private:
    struct LayoutRects {
        kit::RectF closeBtn{};
        kit::RectF searchBox{};
        kit::RectF searchClearBtn{};
        kit::RectF listViewport{};
        kit::RectF modalCard{};
        kit::RectF modalCancelBtn{};
        kit::RectF modalConfirmBtn{};
    };

    struct RowRects {
        kit::RectF card{};
        kit::RectF restoreBtn{};
        kit::RectF removeBtn{};
    };

    [[nodiscard]] LayoutRects computeLayout() const noexcept;
    [[nodiscard]] RowRects computeRowRects(size_t filteredIdx, const LayoutRects& lo) const noexcept;
    void rebuildFilter();
    void clampScroll() noexcept;
    [[nodiscard]] std::string hitTestControlId(kit::PointF ptDip) const;

    kit::SizeF viewportDip_{kDefaultWidthDip, kDefaultHeightDip};
    std::vector<domain::NoteModel> allNotes_;
    std::vector<size_t> filteredIndices_;
    std::string searchQuery_;
    float scrollOffsetDip_ = 0.0f;

    std::string hoveredId_;
    std::string pressedId_;

    std::optional<std::string> pendingRemoveId_;
    std::string pendingRemoveTitle_;
    ArchiveConfirmFocus confirmFocus_ = ArchiveConfirmFocus::Cancel;

    mutable size_t lastRenderedRows_ = 0;
};

} // namespace gn::ui::panels
