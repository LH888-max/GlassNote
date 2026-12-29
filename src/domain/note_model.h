#pragma once

#include "domain/app_settings.h"
#include "domain/geometry.h"
#include "domain/note_types.h"

#include <cstdint>
#include <optional>
#include <string>

namespace gn::domain {

struct NoteModel {
    std::string id;
    std::string title;
    // Exact UTF-8 bytes (Emoji, CRLF/LF, Markdown). Never altered by sanitize().
    std::string content;

    NoteTint tint = NoteTint::Frost;
    RectI bounds{
        limits::kDefaultNoteOriginDip,
        limits::kDefaultNoteOriginDip,
        limits::kDefaultNoteWidthDip,
        limits::kDefaultNoteHeightDip,
    };

    bool alwaysOnTop = false;
    DockEdge dockEdge = DockEdge::None;
    bool dockCollapsed = false;
    int32_t dockOffsetDip = 0;

    // Optional per-note overrides; nullopt inherits AppSettings global defaults.
    std::optional<FontSpec> customFont;
    std::optional<float> activeOpacityOverride;
    std::optional<float> inactiveOpacityOverride;

    bool archived = false;
    int64_t createdAtMs = 0;
    int64_t updatedAtMs = 0;
    int64_t archivedAtMs = 0;
    uint64_t revision = 0;

    [[nodiscard]] bool operator==(const NoteModel& other) const noexcept;
};

// Clamps numeric & enum invariants while preserving exact content/title UTF-8 bytes.
void sanitize(NoteModel& note);

[[nodiscard]] FontSpec effectiveFont(
    const NoteModel& note, const AppSettings& settings);
[[nodiscard]] float effectiveActiveOpacity(
    const NoteModel& note, const AppSettings& settings) noexcept;
[[nodiscard]] float effectiveInactiveOpacity(
    const NoteModel& note, const AppSettings& settings) noexcept;

} // namespace gn::domain
