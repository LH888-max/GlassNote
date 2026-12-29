#include "domain/note_types.h"

#include <algorithm>
#include <cmath>

namespace gn::domain {

bool FontSpec::operator==(const FontSpec& other) const noexcept {
    return family == other.family && std::fabs(sizePt - other.sizePt) < 1e-4f;
}

std::string_view toKey(NoteTint tint) noexcept {
    switch (tint) {
        case NoteTint::Frost:    return "frost";
        case NoteTint::Sunbeam:  return "sunbeam";
        case NoteTint::Mist:     return "mist";
        case NoteTint::Sage:     return "sage";
        case NoteTint::Blush:    return "blush";
        case NoteTint::Lavender: return "lavender";
    }
    return "frost";
}

std::optional<NoteTint> noteTintFromKey(std::string_view key) noexcept {
    if (key == "frost")    return NoteTint::Frost;
    if (key == "sunbeam")  return NoteTint::Sunbeam;
    if (key == "mist")     return NoteTint::Mist;
    if (key == "sage")     return NoteTint::Sage;
    if (key == "blush")    return NoteTint::Blush;
    if (key == "lavender") return NoteTint::Lavender;
    return std::nullopt;
}

std::string_view toKey(DockEdge edge) noexcept {
    switch (edge) {
        case DockEdge::None:  return "none";
        case DockEdge::Left:  return "left";
        case DockEdge::Right: return "right";
        case DockEdge::Top:   return "top";
    }
    return "none";
}

std::optional<DockEdge> dockEdgeFromKey(std::string_view key) noexcept {
    if (key == "none")  return DockEdge::None;
    if (key == "left")  return DockEdge::Left;
    if (key == "right") return DockEdge::Right;
    if (key == "top")   return DockEdge::Top;
    return std::nullopt;
}

std::string_view toKey(ThemeMode mode) noexcept {
    switch (mode) {
        case ThemeMode::System: return "system";
        case ThemeMode::Light:  return "light";
        case ThemeMode::Dark:   return "dark";
    }
    return "system";
}

std::optional<ThemeMode> themeModeFromKey(std::string_view key) noexcept {
    if (key == "system") return ThemeMode::System;
    if (key == "light")  return ThemeMode::Light;
    if (key == "dark")   return ThemeMode::Dark;
    return std::nullopt;
}

float clampOpacity(float value, float fallback) noexcept {
    if (!std::isfinite(value)) {
        return std::clamp(fallback, limits::kMinOpacity, limits::kMaxOpacity);
    }
    return std::clamp(value, limits::kMinOpacity, limits::kMaxOpacity);
}

float clampFontSizePt(float value, float fallback) noexcept {
    if (!std::isfinite(value)) {
        return std::clamp(fallback, limits::kMinFontSizePt, limits::kMaxFontSizePt);
    }
    return std::clamp(value, limits::kMinFontSizePt, limits::kMaxFontSizePt);
}

void sanitize(FontSpec& spec, std::string_view fallbackFamily) {
    // Strip leading/trailing whitespace so blank-only family falls back cleanly.
    const auto trimView = [](std::string_view sv) -> std::string_view {
        const auto first = sv.find_first_not_of(" \t\r\n");
        if (first == std::string_view::npos) {
            return {};
        }
        const auto last = sv.find_last_not_of(" \t\r\n");
        return sv.substr(first, last - first + 1);
    };

    const std::string_view trimmed = trimView(spec.family);
    if (trimmed.empty()) {
        const std::string_view safeFallback = trimView(fallbackFamily);
        spec.family.assign(safeFallback.empty() ? limits::kDefaultFontFamily : safeFallback);
    } else {
        spec.family = std::string(trimmed);
    }
    spec.sizePt = clampFontSizePt(spec.sizePt, limits::kDefaultFontSizePt);
}

} // namespace gn::domain
