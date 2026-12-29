#include "catch_amalgamated.hpp"

#include "domain/app_settings.h"
#include "domain/geometry.h"
#include "domain/note_model.h"
#include "domain/note_types.h"
#include "domain/version_info.h"

#include <cmath>
#include <limits>
#include <string>

using namespace gn::domain;

TEST_CASE("Domain version and enum serialization roundtrips", "[domain]") {
    REQUIRE_FALSE(appVersion().empty());

    const NoteTint allTints[] = {
        NoteTint::Frost, NoteTint::Sunbeam, NoteTint::Mist,
        NoteTint::Sage, NoteTint::Blush, NoteTint::Lavender,
    };
    REQUIRE(std::size(allTints) == kNoteTintCount);
    for (NoteTint tint : allTints) {
        const auto key = toKey(tint);
        REQUIRE_FALSE(key.empty());
        const auto parsed = noteTintFromKey(key);
        REQUIRE(parsed.has_value());
        REQUIRE(*parsed == tint);
    }
    REQUIRE_FALSE(noteTintFromKey("unknown_tint").has_value());
    REQUIRE_FALSE(noteTintFromKey("").has_value());

    for (DockEdge edge : {DockEdge::None, DockEdge::Left, DockEdge::Right, DockEdge::Top}) {
        REQUIRE(dockEdgeFromKey(toKey(edge)) == edge);
    }
    REQUIRE_FALSE(dockEdgeFromKey("bottom").has_value());

    for (ThemeMode mode : {ThemeMode::System, ThemeMode::Light, ThemeMode::Dark}) {
        REQUIRE(themeModeFromKey(toKey(mode)) == mode);
    }
    REQUIRE_FALSE(themeModeFromKey("neon").has_value());
}

TEST_CASE("Domain clamps opacity, font size, bounds, and NaN/Inf safely", "[domain]") {
    const float nanVal = std::numeric_limits<float>::quiet_NaN();
    const float infVal = std::numeric_limits<float>::infinity();
    const float negInfVal = -std::numeric_limits<float>::infinity();

    REQUIRE(clampOpacity(nanVal, 0.94f) == Catch::Approx(0.94f));
    REQUIRE(clampOpacity(infVal, 0.72f) == Catch::Approx(0.72f));
    REQUIRE(clampOpacity(negInfVal, 0.72f) == Catch::Approx(0.72f));
    REQUIRE(clampOpacity(0.0f, 0.94f) == Catch::Approx(limits::kMinOpacity));
    REQUIRE(clampOpacity(-5.0f, 0.94f) == Catch::Approx(limits::kMinOpacity));
    REQUIRE(clampOpacity(2.5f, 0.94f) == Catch::Approx(limits::kMaxOpacity));

    AppSettings s;
    s.themeMode = static_cast<ThemeMode>(99);
    s.defaultTint = static_cast<NoteTint>(77);
    s.defaultFont = FontSpec{"   \t  ", nanVal};
    s.monoFontFamily = "   ";
    s.activeOpacity = -1.0f;
    s.inactiveOpacity = 9.0f;
    s.dockSnapThresholdDip = 999;
    s.dockHoverDelayMs = 10;
    s.dockCollapseDelayMs = 99999;
    s.toolbarRevealDelayMs = 5000;
    s.saveDebounceMs = 1;
    s.hotkeyNewNote = "";
    s.hotkeyToggleShow = "  ";
    sanitize(s);

    REQUIRE(s.themeMode == ThemeMode::System);
    REQUIRE(s.defaultTint == NoteTint::Frost);
    REQUIRE(s.defaultFont.family == limits::kDefaultFontFamily);
    REQUIRE(s.defaultFont.sizePt == Catch::Approx(limits::kDefaultFontSizePt));
    REQUIRE(s.monoFontFamily == limits::kDefaultMonoFontFamily);
    REQUIRE(s.activeOpacity == Catch::Approx(limits::kMinOpacity));
    REQUIRE(s.inactiveOpacity == Catch::Approx(limits::kMaxOpacity));
    REQUIRE(s.dockSnapThresholdDip == limits::kMaxDockSnapThresholdDip);
    REQUIRE(s.dockHoverDelayMs == limits::kMinDockHoverDelayMs);
    REQUIRE(s.dockCollapseDelayMs == limits::kMaxDockCollapseDelayMs);
    REQUIRE(s.toolbarRevealDelayMs == limits::kMaxToolbarRevealDelayMs);
    REQUIRE(s.saveDebounceMs == limits::kMinSaveDebounceMs);
    REQUIRE(s.hotkeyNewNote == limits::kDefaultHotkeyNewNote);
    REQUIRE(s.hotkeyToggleShow == limits::kDefaultHotkeyToggleShow);
}

TEST_CASE("NoteModel preserves exact UTF-8, Emoji, and CRLF while sanitizing invariants", "[domain]") {
    const std::string exactContent =
        "第一行中文标题 🚀\r\n"
        "- [x] 完成 Liquid Glass 核验\n"
        "Emoji 组合: 👨‍👩‍👧‍👦 🇨🇳 ✨\r\n"
        "Quotes: \"hello\" \\ path\\to\\note\r\n";

    NoteModel note;
    note.id = "n-utf8";
    note.content = exactContent;
    note.bounds = {-1800, -400, 10, 99999};
    note.dockEdge = DockEdge::None;
    note.dockCollapsed = true;
    note.customFont = FontSpec{"  Cascadia Code  ", 48.0f};
    note.activeOpacityOverride = 0.05f;
    note.inactiveOpacityOverride = std::numeric_limits<float>::quiet_NaN();
    note.archived = false;
    note.archivedAtMs = 12345;
    note.createdAtMs = -50;
    sanitize(note);

    REQUIRE(note.content == exactContent);
    REQUIRE(note.bounds.x == -1800);
    REQUIRE(note.bounds.y == -400);
    REQUIRE(note.bounds.width == limits::kMinNoteWidthDip);
    REQUIRE(note.bounds.height == limits::kMaxNoteHeightDip);
    REQUIRE_FALSE(note.dockCollapsed);
    REQUIRE(note.customFont.has_value());
    REQUIRE(note.customFont->family == "Cascadia Code");
    REQUIRE(note.customFont->sizePt == Catch::Approx(limits::kMaxFontSizePt));
    REQUIRE(note.activeOpacityOverride.value() == Catch::Approx(limits::kMinOpacity));
    REQUIRE(note.inactiveOpacityOverride.value() == Catch::Approx(limits::kDefaultInactiveOpacity));
    REQUIRE(note.archivedAtMs == 0);
    REQUIRE(note.createdAtMs == 0);

    AppSettings defaults;
    defaults.defaultFont = FontSpec{"Microsoft YaHei UI", 15.0f};
    defaults.activeOpacity = 0.92f;
    defaults.inactiveOpacity = 0.68f;

    REQUIRE(effectiveFont(note, defaults).family == "Cascadia Code");
    REQUIRE(effectiveActiveOpacity(note, defaults) == Catch::Approx(limits::kMinOpacity));

    NoteModel inherited;
    inherited.id = "n-inh";
    REQUIRE(effectiveFont(inherited, defaults).family == "Microsoft YaHei UI");
    REQUIRE(effectiveFont(inherited, defaults).sizePt == Catch::Approx(15.0f));
    REQUIRE(effectiveActiveOpacity(inherited, defaults) == Catch::Approx(0.92f));
    REQUIRE(effectiveInactiveOpacity(inherited, defaults) == Catch::Approx(0.68f));
}

TEST_CASE("DisplayLayout handles negative multi-monitor, mixed DPI, and unplugged clamping", "[domain]") {
    DisplayLayout dual;
    dual.monitors = {
        MonitorInfo{"LEFT", RectI{-1920, 0, 1920, 1040}, RectI{-1920, 0, 1920, 1080}, 1.5f, false},
        MonitorInfo{"PRIMARY", RectI{0, 0, 2560, 1400}, RectI{0, 0, 2560, 1440}, 1.0f, true},
    };

    const SizeI minSz{limits::kMinNoteWidthDip, limits::kMinNoteHeightDip};
    const SizeI maxSz{limits::kMaxNoteWidthDip, limits::kMaxNoteHeightDip};

    // Valid position on negative-coordinate secondary monitor stays untouched.
    const RectI onLeft{-1600, 120, 320, 300};
    REQUIRE(dual.clampWindowRect(onLeft, minSz, maxSz) == onLeft);

    // Unplug LEFT monitor -> note at x=-1600 must be clamped cleanly onto PRIMARY work area.
    DisplayLayout singleAfterUnplug;
    singleAfterUnplug.monitors = {dual.monitors[1]};
    const RectI clamped = singleAfterUnplug.clampWindowRect(onLeft, minSz, maxSz);
    REQUIRE(clamped.left() >= 0);
    REQUIRE(clamped.top() >= 0);
    REQUIRE(clamped.right() <= 2560);
    REQUIRE(clamped.bottom() <= 1400);
    REQUIRE(clamped.width == 320);
    REQUIRE(clamped.height == 300);

    // Title bar pushed above top edge is pulled back to workArea.top().
    const RectI aboveTop{400, -100, 300, 260};
    const RectI fixedTop = singleAfterUnplug.clampWindowRect(aboveTop, minSz, maxSz);
    REQUIRE(fixedTop.top() == 0);

    // Empty layout degrades safely without crashing.
    DisplayLayout emptyLayout;
    const RectI raw{10, 20, 50, 50};
    const RectI clampedEmpty = emptyLayout.clampWindowRect(raw, minSz, maxSz);
    REQUIRE(clampedEmpty.width == minSz.width);
    REQUIRE(clampedEmpty.height == minSz.height);

    // P0-2 regression: extreme INT32_MIN coordinates & tiny <16px monitor workArea must not UB/crash.
    const RectI extremeOffscreen{
        std::numeric_limits<int32_t>::min(),
        std::numeric_limits<int32_t>::min(),
        300,
        280};
    const RectI clampedExtreme = dual.clampWindowRect(extremeOffscreen, minSz, maxSz);
    REQUIRE(clampedExtreme.left() >= -1920);
    REQUIRE(clampedExtreme.right() <= 0);
    REQUIRE(clampedExtreme.top() >= 0);

    DisplayLayout tinyMon;
    tinyMon.monitors = {
        MonitorInfo{"TINY", RectI{0, 0, 10, 10}, RectI{0, 0, 10, 10}, 1.0f, true},
    };
    const RectI clampedTiny = tinyMon.clampWindowRect(RectI{2, 2, 300, 280}, minSz, maxSz);
    REQUIRE(clampedTiny.width == 10);
    REQUIRE(clampedTiny.height == 10);

    // P2-3 regression: whitespace-only settings defaultFont family must still fall back to default.
    AppSettings blankSettings;
    blankSettings.defaultFont.family = "   \t ";
    NoteModel blankNote;
    blankNote.id = "blank-font";
    REQUIRE(effectiveFont(blankNote, blankSettings).family == limits::kDefaultFontFamily);
}

TEST_CASE("diffSettings isolates granular setting change categories", "[domain]") {
    AppSettings a;
    AppSettings b = a;
    REQUIRE(diffSettings(a, b) == SettingsChangeMask::None);

    b.themeMode = ThemeMode::Dark;
    const auto themeMask = diffSettings(a, b);
    REQUIRE(hasAnyChange(themeMask, SettingsChangeMask::Theme));
    REQUIRE_FALSE(hasAnyChange(themeMask, SettingsChangeMask::Dock));
    REQUIRE_FALSE(hasAnyChange(themeMask, SettingsChangeMask::Opacity));

    b = a;
    b.dockHoverDelayMs = 260;
    const auto dockMask = diffSettings(a, b);
    REQUIRE(hasAnyChange(dockMask, SettingsChangeMask::Dock));
    REQUIRE_FALSE(hasAnyChange(dockMask, SettingsChangeMask::Theme));

    b = a;
    b.defaultFont.sizePt = 18.0f;
    b.activeOpacity = 0.85f;
    const auto multiMask = diffSettings(a, b);
    REQUIRE(hasAnyChange(multiMask, SettingsChangeMask::DefaultFont));
    REQUIRE(hasAnyChange(multiMask, SettingsChangeMask::Opacity));
    REQUIRE_FALSE(hasAnyChange(multiMask, SettingsChangeMask::Hotkeys));
}
