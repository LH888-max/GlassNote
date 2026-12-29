#include "domain/note_model.h"

#include <algorithm>
#include <cmath>

namespace gn::domain {

namespace {

[[nodiscard]] bool approxOptFloat(
    const std::optional<float>& a, const std::optional<float>& b) noexcept {
    if (a.has_value() != b.has_value()) {
        return false;
    }
    return !a.has_value() || std::fabs(*a - *b) < 1e-4f;
}

[[nodiscard]] NoteTint sanitizeTint(NoteTint tint) noexcept {
    switch (tint) {
        case NoteTint::Frost:
        case NoteTint::Sunbeam:
        case NoteTint::Mist:
        case NoteTint::Sage:
        case NoteTint::Blush:
        case NoteTint::Lavender:
            return tint;
    }
    return NoteTint::Frost;
}

[[nodiscard]] DockEdge sanitizeDockEdge(DockEdge edge) noexcept {
    switch (edge) {
        case DockEdge::None:
        case DockEdge::Left:
        case DockEdge::Right:
        case DockEdge::Top:
            return edge;
    }
    return DockEdge::None;
}

} // namespace

bool NoteModel::operator==(const NoteModel& other) const noexcept {
    return id == other.id
        && title == other.title
        && content == other.content
        && tint == other.tint
        && bounds == other.bounds
        && alwaysOnTop == other.alwaysOnTop
        && dockEdge == other.dockEdge
        && dockCollapsed == other.dockCollapsed
        && dockOffsetDip == other.dockOffsetDip
        && customFont == other.customFont
        && approxOptFloat(activeOpacityOverride, other.activeOpacityOverride)
        && approxOptFloat(inactiveOpacityOverride, other.inactiveOpacityOverride)
        && archived == other.archived
        && createdAtMs == other.createdAtMs
        && updatedAtMs == other.updatedAtMs
        && archivedAtMs == other.archivedAtMs
        && revision == other.revision;
}

void sanitize(NoteModel& note) {
    note.tint = sanitizeTint(note.tint);
    note.bounds.width = std::clamp(
        note.bounds.width, limits::kMinNoteWidthDip, limits::kMaxNoteWidthDip);
    note.bounds.height = std::clamp(
        note.bounds.height, limits::kMinNoteHeightDip, limits::kMaxNoteHeightDip);

    note.dockEdge = sanitizeDockEdge(note.dockEdge);
    if (note.dockEdge == DockEdge::None) {
        note.dockCollapsed = false;
    }

    if (note.customFont.has_value()) {
        sanitize(*note.customFont, limits::kDefaultFontFamily);
    }
    if (note.activeOpacityOverride.has_value()) {
        note.activeOpacityOverride = clampOpacity(
            *note.activeOpacityOverride, limits::kDefaultActiveOpacity);
    }
    if (note.inactiveOpacityOverride.has_value()) {
        note.inactiveOpacityOverride = clampOpacity(
            *note.inactiveOpacityOverride, limits::kDefaultInactiveOpacity);
    }

    if (note.createdAtMs < 0) {
        note.createdAtMs = 0;
    }
    if (note.updatedAtMs < 0) {
        note.updatedAtMs = 0;
    }
    if (!note.archived) {
        note.archivedAtMs = 0;
    } else if (note.archivedAtMs < 0) {
        note.archivedAtMs = 0;
    }
}

FontSpec effectiveFont(const NoteModel& note, const AppSettings& settings) {
    FontSpec result = note.customFont.has_value() ? *note.customFont : settings.defaultFont;
    sanitize(result, settings.defaultFont.family.empty()
        ? limits::kDefaultFontFamily
        : std::string_view(settings.defaultFont.family));
    return result;
}

float effectiveActiveOpacity(
    const NoteModel& note, const AppSettings& settings) noexcept {
    if (note.activeOpacityOverride.has_value()) {
        return clampOpacity(*note.activeOpacityOverride, settings.activeOpacity);
    }
    return clampOpacity(settings.activeOpacity, limits::kDefaultActiveOpacity);
}

float effectiveInactiveOpacity(
    const NoteModel& note, const AppSettings& settings) noexcept {
    if (note.inactiveOpacityOverride.has_value()) {
        return clampOpacity(*note.inactiveOpacityOverride, settings.inactiveOpacity);
    }
    return clampOpacity(settings.inactiveOpacity, limits::kDefaultInactiveOpacity);
}

} // namespace gn::domain
