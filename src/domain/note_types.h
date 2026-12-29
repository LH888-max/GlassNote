#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace gn::domain {

// Single source of truth for domain limits and defaults (zero magic numbers elsewhere).
namespace limits {

inline constexpr int32_t kCurrentSchemaVersion = 1;
inline constexpr size_t kMaxJsonFileBytes = 64ULL * 1024ULL * 1024ULL;

inline constexpr int32_t kMinNoteWidthDip = 200;
inline constexpr int32_t kMinNoteHeightDip = 160;
inline constexpr int32_t kMaxNoteWidthDip = 2400;
inline constexpr int32_t kMaxNoteHeightDip = 2000;
inline constexpr int32_t kDefaultNoteWidthDip = 300;
inline constexpr int32_t kDefaultNoteHeightDip = 280;
inline constexpr int32_t kDefaultNoteOriginDip = 120;
inline constexpr int32_t kNoteCascadeStepDip = 28;

inline constexpr float kMinOpacity = 0.20f;
inline constexpr float kMaxOpacity = 1.00f;
inline constexpr float kDefaultActiveOpacity = 0.94f;
inline constexpr float kDefaultInactiveOpacity = 0.72f;

inline constexpr float kMinFontSizePt = 11.0f;
inline constexpr float kMaxFontSizePt = 24.0f;
inline constexpr float kDefaultFontSizePt = 14.0f;
inline constexpr std::string_view kDefaultFontFamily = "Segoe UI Variable Text";
inline constexpr std::string_view kDefaultCjkFontFamily = "Microsoft YaHei UI";
inline constexpr std::string_view kDefaultMonoFontFamily = "Cascadia Mono";

inline constexpr int32_t kMinDockSnapThresholdDip = 4;
inline constexpr int32_t kMaxDockSnapThresholdDip = 48;
inline constexpr int32_t kDefaultDockSnapThresholdDip = 16;

inline constexpr uint32_t kMinDockHoverDelayMs = 80;
inline constexpr uint32_t kMaxDockHoverDelayMs = 400;
inline constexpr uint32_t kDefaultDockHoverDelayMs = 180;

inline constexpr uint32_t kMinDockCollapseDelayMs = 50;
inline constexpr uint32_t kMaxDockCollapseDelayMs = 1000;
inline constexpr uint32_t kDefaultDockCollapseDelayMs = 220;

inline constexpr uint32_t kMinToolbarRevealDelayMs = 0;
inline constexpr uint32_t kMaxToolbarRevealDelayMs = 500;
inline constexpr uint32_t kDefaultToolbarRevealDelayMs = 120;

inline constexpr uint32_t kMinSaveDebounceMs = 50;
inline constexpr uint32_t kMaxSaveDebounceMs = 5000;
inline constexpr uint32_t kDefaultSaveDebounceMs = 300;

inline constexpr int32_t kDockCapsuleThicknessDip = 7;
inline constexpr int32_t kDockCapsuleLengthDip = 72;
inline constexpr float kDockCapsuleCornerRadiusDip = 4.0f;
inline constexpr int32_t kDockCapsuleMinWindowDip = 4;

inline constexpr std::string_view kDefaultHotkeyNewNote = "Alt+N";
inline constexpr std::string_view kDefaultHotkeyToggleShow = "Alt+S";

} // namespace limits

// 6 Morandi Liquid Glass tints (DESIGN_SYSTEM.md §2).
enum class NoteTint : uint8_t {
    Frost = 0,
    Sunbeam = 1,
    Mist = 2,
    Sage = 3,
    Blush = 4,
    Lavender = 5,
};

inline constexpr uint8_t kNoteTintCount = 6;

enum class DockEdge : uint8_t {
    None = 0,
    Left = 1,
    Right = 2,
    Top = 3,
};

enum class ThemeMode : uint8_t {
    System = 0,
    Light = 1,
    Dark = 2,
};

struct FontSpec {
    std::string family{limits::kDefaultFontFamily};
    float sizePt = limits::kDefaultFontSizePt;

    [[nodiscard]] bool operator==(const FontSpec& other) const noexcept;
};

[[nodiscard]] std::string_view toKey(NoteTint tint) noexcept;
[[nodiscard]] std::optional<NoteTint> noteTintFromKey(std::string_view key) noexcept;

[[nodiscard]] std::string_view toKey(DockEdge edge) noexcept;
[[nodiscard]] std::optional<DockEdge> dockEdgeFromKey(std::string_view key) noexcept;

[[nodiscard]] std::string_view toKey(ThemeMode mode) noexcept;
[[nodiscard]] std::optional<ThemeMode> themeModeFromKey(std::string_view key) noexcept;

[[nodiscard]] float clampOpacity(float value, float fallback) noexcept;
[[nodiscard]] float clampFontSizePt(float value, float fallback = limits::kDefaultFontSizePt) noexcept;
void sanitize(FontSpec& spec, std::string_view fallbackFamily = limits::kDefaultFontFamily);

} // namespace gn::domain
