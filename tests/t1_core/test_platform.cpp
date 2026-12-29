#include "catch_amalgamated.hpp"

#include "domain/geometry.h"
#include "domain/note_model.h"
#include "win32/process_metrics.h"
#include "win32/screen_bounds.h"
#include "win32/system_prefs_observer.h"

#include <limits>

using namespace gn::domain;
using namespace gn::platform;

namespace {

class FakeSystemPrefsProvider final : public ISystemPrefsProvider {
public:
    SystemPrefsSnapshot snapshot{};
    [[nodiscard]] SystemPrefsSnapshot querySnapshot() const noexcept override { return snapshot; }
};

} // namespace

TEST_CASE("ScreenBounds DPI helpers sanitize invalid scales, NaN/Inf/overflow, and round accurately", "[platform]") {
    CHECK(ScreenBounds::sanitizeDpiScale(0.0f) == Catch::Approx(1.0f));
    CHECK(ScreenBounds::sanitizeDpiScale(-2.0f) == Catch::Approx(1.0f));
    CHECK(ScreenBounds::sanitizeDpiScale(std::numeric_limits<float>::quiet_NaN()) == Catch::Approx(1.0f));
    CHECK(ScreenBounds::sanitizeDpiScale(std::numeric_limits<float>::infinity()) == Catch::Approx(1.0f));
    CHECK(ScreenBounds::sanitizeDpiScale(0.2f) == Catch::Approx(0.5f));
    CHECK(ScreenBounds::sanitizeDpiScale(9.0f) == Catch::Approx(5.0f));

    CHECK(ScreenBounds::dipToPx(320.0f, 1.0f) == 320);
    CHECK(ScreenBounds::dipToPx(320.0f, 1.5f) == 480);
    CHECK(ScreenBounds::dipToPx(320.0f, 2.0f) == 640);
    CHECK(ScreenBounds::dipToPx(std::numeric_limits<float>::quiet_NaN(), 1.5f) == 0);
    CHECK(ScreenBounds::dipToPx(std::numeric_limits<float>::infinity(), 1.5f) == 0);
    CHECK(ScreenBounds::dipToPx(1.0e12f, 2.0f) == std::numeric_limits<int32_t>::max());
    CHECK(ScreenBounds::dipToPx(-1.0e12f, 2.0f) == std::numeric_limits<int32_t>::min());
    CHECK(ScreenBounds::pxToDip(480, 1.5f) == Catch::Approx(320.0f));
    CHECK(ScreenBounds::physicalSizeToDip({480, 540}, 1.5f) == SizeI{320, 360});
}

TEST_CASE("ScreenBounds handles negative-coordinate, 200% mixed-DPI, empty layout, and disconnected monitors", "[platform]") {
    DisplayLayout layout;
    layout.monitors.push_back(MonitorInfo{
        .id = "left-150",
        .workArea = {-1920, 0, 1920, 1040},
        .monitorArea = {-1920, 0, 1920, 1080},
        .dpiScale = 1.5f,
        .isPrimary = false,
    });
    layout.monitors.push_back(MonitorInfo{
        .id = "primary-200",
        .workArea = {0, 0, 2560, 1400},
        .monitorArea = {0, 0, 2560, 1440},
        .dpiScale = 2.0f,
        .isPrimary = true,
    });

    SECTION("Empty DisplayLayout returns non-degenerate clamped rect safely") {
        DisplayLayout emptyLayout;
        const RectI res = ScreenBounds::clampPhysicalRectToLayout(
            {40, 50, 100, 100}, {220, 180}, {1200, 1200}, emptyLayout);
        CHECK(res.x == 40);
        CHECK(res.y == 50);
        CHECK(res.width == 220);
        CHECK(res.height == 180);
    }

    SECTION("Negative-coordinate 150% DPI monitor scales bounds physically without misrouting monitor") {
        NoteModel note;
        note.bounds = {-1600, 120, 320, 360};
        const RectI phys = ScreenBounds::computeInitialPhysicalBounds(note, layout);
        CHECK(phys.x == -1600);
        CHECK(phys.y == 120);
        CHECK(phys.width == 480);  // 320 * 1.5
        CHECK(phys.height == 540); // 360 * 1.5
    }

    SECTION("clampNoteBoundsToDisplay preserves valid 200% DPI note and clamps offscreen/oversized notes in DIP") {
        NoteModel validNote;
        validNote.bounds = {100, 100, 320, 360};
        CHECK_FALSE(ScreenBounds::clampNoteBoundsToDisplay(validNote, layout));
        CHECK(validNote.bounds == RectI{100, 100, 320, 360});

        NoteModel offscreenNote;
        offscreenNote.bounds = {5200, 300, 900, 800}; // 800*2.0 = 1600px > 1400px workArea height
        CHECK(ScreenBounds::clampNoteBoundsToDisplay(offscreenNote, layout));
        CHECK(offscreenNote.bounds.x >= 0);
        CHECK(offscreenNote.bounds.x < 2560);
        CHECK(offscreenNote.bounds.height <= 700); // 1400px / 2.0 = 700 DIP
        const RectI clampedPhys = ScreenBounds::computeInitialPhysicalBounds(offscreenNote, layout);
        CHECK(clampedPhys.bottom() <= 1400);
        CHECK(clampedPhys.right() <= 2560);
    }

    SECTION("Disconnected monitor coordinates clamp cleanly back onto nearest surviving screen") {
        const RectI offscreen{5200, 300, 680, 760};
        const RectI clamped = ScreenBounds::clampPhysicalRectToLayout(
            offscreen, {220, 180}, {1200, 1200}, layout);
        CHECK(clamped.x >= 0);
        CHECK(clamped.right() <= 2560);
        CHECK(clamped.y >= 0);
        CHECK(clamped.bottom() <= 1400);
    }

    SECTION("Live desktop monitor query returns valid display geometry and DPI") {
        ScreenBounds realBounds;
        const DisplayLayout live = realBounds.queryDisplayLayout();
        REQUIRE_FALSE(live.empty());
        const MonitorInfo* primary = live.primaryMonitor();
        REQUIRE(primary != nullptr);
        CHECK(primary->workArea.isValid());
        CHECK(primary->dpiScale >= 0.5f);
        CHECK(primary->dpiScale <= 5.0f);
        CHECK(realBounds.dpiScaleForPoint(primary->workArea.center()) >= 0.5f);
        CHECK(realBounds.dpiScaleForRect(primary->workArea) >= 0.5f);
    }
}

TEST_CASE("SystemPrefsObserver resolves effective theme/accessibility and deduplicates refresh", "[platform]") {
    SystemPrefsSnapshot sys{};
    sys.systemDarkMode = true;
    sys.transparencyEnabled = true;
    sys.animationsEnabled = true;
    sys.highContrastEnabled = false;

    CHECK(resolveEffectiveDarkMode(ThemeMode::System, sys));
    CHECK_FALSE(resolveEffectiveDarkMode(ThemeMode::Light, sys));
    CHECK(resolveEffectiveDarkMode(ThemeMode::Dark, sys));
    CHECK_FALSE(resolveEffectiveReduceMotion(false, sys));
    CHECK(resolveEffectiveReduceMotion(true, sys));
    CHECK_FALSE(resolveEffectiveReduceTransparency(false, sys));
    CHECK(resolveEffectiveReduceTransparency(true, sys));

    // Windows "Transparency effects = Off" forces reduce transparency even without HighContrast.
    sys.transparencyEnabled = false;
    CHECK(resolveEffectiveReduceTransparency(false, sys));
    sys.transparencyEnabled = true;

    sys.animationsEnabled = false;
    sys.highContrastEnabled = true;
    CHECK(resolveEffectiveReduceMotion(false, sys));
    CHECK(resolveEffectiveReduceTransparency(false, sys));

    FakeSystemPrefsProvider provider;
    provider.snapshot = sys;
    SystemPrefsObserver observer(&provider);
    int notifyCount = 0;
    observer.setChangeCallback([&](const SystemPrefsSnapshot&) { ++notifyCount; });

    CHECK_FALSE(observer.refresh());
    CHECK(notifyCount == 0);

    provider.snapshot.systemDarkMode = false;
    CHECK(observer.refresh());
    CHECK(notifyCount == 1);
    CHECK_FALSE(observer.current().systemDarkMode);

    // Live OS query matches constructor snapshot and does not spuriously fire change events.
    SystemPrefsObserver liveObserver;
    const auto liveSnap = liveObserver.querySnapshot();
    CHECK(liveObserver.current() == liveSnap);
    CHECK_FALSE(liveObserver.refresh());
}

TEST_CASE("ProcessMetricsSnapshot reports real non-zero process memory and handles", "[platform]") {
    const auto metrics = queryCurrentProcessMetrics();
    CHECK(metrics.privateBytes > 0);
    CHECK(metrics.workingSetBytes > 0);
    CHECK(metrics.handleCount > 0);
}
