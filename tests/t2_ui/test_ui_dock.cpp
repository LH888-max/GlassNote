#include "catch_amalgamated.hpp"

#include "dock/dock_capsule_controller.h"
#include "domain/app_settings.h"
#include "domain/geometry.h"
#include "glass_gfx/d2d_device_hub.h"
#include "kit/theme_tokens.h"
#include "shell/glass_style_adapter.h"
#include "support/fake_clock.h"

#include <array>

using namespace gn::app;
using namespace gn::domain;
using namespace gn::gfx;
using namespace gn::shell;
using namespace gn::test;
using namespace gn::ui::dock;
using namespace gn::ui::kit;

TEST_CASE("DockCapsuleController enforces <=16 dip snap, anti-accidental hover, spring settle to 0 timers, and mixed DPI", "[ui_dock]") {
    FakeClock clock(3000);
    DockCapsuleController dock(clock);

    DisplayLayout dual;
    dual.monitors = {
        MonitorInfo{"LEFT_150", RectI{-1920, 0, 1920, 1040}, RectI{-1920, 0, 1920, 1080}, 1.5f, false},
        MonitorInfo{"PRIMARY_200", RectI{0, 0, 2560, 1400}, RectI{0, 0, 2560, 1440}, 2.0f, true},
    };
    AppSettings settings;
    settings.dockEnabled = true;
    settings.dockSnapThresholdDip = 16;
    settings.dockHoverDelayMs = 180;
    settings.dockCollapseDelayMs = 220;

    // 1. Interior seam at x=0 must NOT snap.
    CHECK_FALSE(dock.onDragEnd({10, 200, 600, 560}, dual, settings));
    CHECK_FALSE(dock.isDocked());

    // 2. Outer right edge on 200% DPI primary monitor (threshold = 16*2 = 32px): distance 24px snaps!
    const RectI nearRight200{2560 - 600 - 24, 240, 600, 560};
    REQUIRE(dock.onDragEnd(nearRight200, dual, settings));
    CHECK(dock.isDocked());
    CHECK(dock.edge() == DockEdge::Right);
    CHECK(dock.isAnimating());

    // Spring settles cleanly from 1.0 -> 0.0 into exact 200%-DPI 7x72 dip capsule (14x144 px) with 0 idle timers.
    int steps = 0;
    while (dock.isAnimating() && steps < 200) {
        (void)dock.advanceSpring(1.0f / 60.0f);
        ++steps;
    }
    CHECK_FALSE(dock.isAnimating());
    CHECK_FALSE(dock.nextDueInMs().has_value());
    CHECK(dock.isCapsuleVisualMode());

    const RectI cap = dock.currentPhysicalBounds();
    CHECK(cap.width == dipToPx(static_cast<float>(limits::kDockCapsuleThicknessDip), 2.0f));
    CHECK(cap.height == dipToPx(static_cast<float>(limits::kDockCapsuleLengthDip), 2.0f));
    CHECK(cap.right() == 2560);

    // 3. Anti-accidental-trigger hover: 100ms (< 180ms) stays collapsed!
    dock.onPointerEnter();
    CHECK(dock.state() == DockState::HoverPending);
    clock.advanceMs(100);
    CHECK_FALSE(dock.tick());
    CHECK_FALSE(dock.isExpanded());
    dock.onPointerLeave();
    CHECK(dock.state() == DockState::DockedCollapsed);
    CHECK_FALSE(dock.nextDueInMs().has_value());

    // 4. Sustained 180ms hover expands smoothly via spring and settles to full bounds.
    dock.onPointerEnter();
    clock.advanceMs(180);
    CHECK(dock.tick());
    CHECK(dock.isExpanded());
    CHECK(dock.isAnimating());
    steps = 0;
    while (dock.isAnimating() && steps < 200) {
        (void)dock.advanceSpring(1.0f / 60.0f);
        ++steps;
    }
    CHECK_FALSE(dock.isAnimating());
    CHECK_FALSE(dock.isCapsuleVisualMode());
    CHECK(dock.currentPhysicalBounds() == dock.expandedPhysicalBounds());

    // 5. Focus protection keeps docked note expanded when pointer leaves while editing.
    dock.onFocusChanged(true);
    dock.onPointerLeave();
    clock.advanceMs(500);
    CHECK_FALSE(dock.tick());
    CHECK(dock.isExpanded());

    // 6. Blur + leave collapses after 220ms back to 7px capsule.
    dock.onFocusChanged(false);
    clock.advanceMs(220);
    CHECK(dock.tick());
    CHECK_FALSE(dock.isExpanded());
    dock.setReduceMotion(true);
    CHECK_FALSE(dock.isAnimating());
    CHECK(dock.isCapsuleVisualMode());
}

TEST_CASE("DockCapsuleController maintains compact min size during spring, supports drag-undock, resize, display reclamp, and restore sync", "[ui_dock]") {
    FakeClock clock(4000);
    DockCapsuleController dock(clock);
    DisplayLayout dual;
    dual.monitors = {
        MonitorInfo{"LEFT", RectI{-1920, 0, 1920, 1040}, RectI{-1920, 0, 1920, 1080}, 1.0f, false},
        MonitorInfo{"PRIMARY", RectI{0, 0, 1920, 1040}, RectI{0, 0, 1920, 1080}, 1.0f, true},
    };
    AppSettings settings;

    // 1. P0-4 regression: needsCompactWindowMinSize stays true throughout collapse AND expand springs!
    REQUIRE(dock.dockToEdge(DockEdge::Left, {-1880, 200, 300, 280}, dual, settings));
    CHECK(dock.needsCompactWindowMinSize());
    for (int i = 0; i < 120 && dock.isAnimating(); ++i) {
        (void)dock.advanceSpring(1.0f / 60.0f);
    }
    CHECK(dock.isCapsuleVisualMode());
    CHECK(dock.needsCompactWindowMinSize());

    dock.onPointerEnter();
    clock.advanceMs(180);
    REQUIRE(dock.tick());
    CHECK(dock.isExpanded());
    CHECK(dock.isAnimating());
    CHECK(dock.needsCompactWindowMinSize()); // Still true mid-expand spring!
    for (int i = 0; i < 120 && dock.isAnimating(); ++i) {
        (void)dock.advanceSpring(1.0f / 60.0f);
    }
    CHECK_FALSE(dock.needsCompactWindowMinSize()); // Restored once settled expanded!

    // 2. P0-3 regression: resize while docked expanded persists in expandedPhysicalBounds.
    dock.updateExpandedPhysicalBounds({-1920, 200, 420, 360}, dual);
    CHECK(dock.expandedPhysicalBounds().width == 420);
    CHECK(dock.expandedPhysicalBounds().height == 360);

    // 3. P1-4 regression: unplugging secondary monitor re-anchors docked capsule onto primary monitor.
    DisplayLayout primaryOnly;
    primaryOnly.monitors = {dual.monitors[1]};
    CHECK(dock.reclampToDisplays(primaryOnly));
    CHECK(dock.isCapsuleVisualMode());
    const RectI reclampedCap = dock.currentPhysicalBounds();
    CHECK(reclampedCap.left() >= 0);
    CHECK(reclampedCap.right() <= 1920);

    // 4. P1-9 regression: restoreDockedState(..., collapsed=false) keeps FSM & spring 100% synced.
    dock.restoreDockedState(DockEdge::Right, 200, false, {1600, 200, 320, 280}, primaryOnly, settings);
    CHECK(dock.isDocked());
    CHECK_FALSE(dock.isExpanded());
    CHECK(dock.isCapsuleVisualMode());
    CHECK(dock.expandProgress() == Catch::Approx(0.0f));

    // 5. P0-3 regression: dragging away from edge undocks cleanly.
    CHECK_FALSE(dock.onDragEnd({500, 300, 320, 280}, primaryOnly, settings));
    CHECK_FALSE(dock.isDocked());
    CHECK_FALSE(dock.needsCompactWindowMinSize());
}

TEST_CASE("All 6 Morandi dock capsules pass layout audit and render luminous WARP pixels", "[ui_dock]") {
    FakeClock clock(9000);
    DockCapsuleController dock(clock);
    dock.setReduceMotion(true);

    DisplayLayout single;
    single.monitors = {
        MonitorInfo{"P", RectI{0, 0, 1920, 1040}, RectI{0, 0, 1920, 1080}, 1.5f, true},
    };
    AppSettings settings;
    REQUIRE(dock.dockToEdge(DockEdge::Right, {1500, 200, 450, 420}, single, settings));
    CHECK(dock.isCapsuleVisualMode());

    D2DDeviceHub hub;
    std::string err;
    REQUIRE(hub.initialize({.preferHardwareD3D = false, .offscreenOnly = true}, err));

    constexpr std::array<NoteTint, 6> kTints = {
        NoteTint::Frost, NoteTint::Sunbeam, NoteTint::Mist,
        NoteTint::Sage, NoteTint::Blush, NoteTint::Lavender,
    };

    const SizeF capDip{
        static_cast<float>(limits::kDockCapsuleThicknessDip),
        static_cast<float>(limits::kDockCapsuleLengthDip),
    };
    const int32_t capW = dipToPx(capDip.width, 1.5f);
    const int32_t capH = dipToPx(capDip.height, 1.5f);

    for (const bool dark : {false, true}) {
        const ThemeTokens tokens = defaultThemeTokens(dark);
        for (const NoteTint tint : kTints) {
            UiDrawList uiList;
            LayoutAuditList audit;
            dock.buildCapsuleDrawList(capDip, tint, tokens, uiList, &audit);
            REQUIRE_FALSE(uiList.empty());
            CHECK(auditLayoutBoxes(audit, capDip).empty());

            GlassFrameInput frame{};
            frame.widthPx = capW;
            frame.heightPx = capH;
            frame.dpiScale = 1.5f;
            frame.applyOpacityInShader = true;
            frame.style = makeGlassSurfaceStyle(tokens, tint, BackdropTier::HighContrastSolid, 0.94f);
            frame.style.cornerRadiusDip = 4.0f;

            const auto img = hub.renderOffscreenGlassWithOverlay(frame, toOverlayDrawList(uiList));
            REQUIRE(img.ok);

            // Center of 7x72 dip capsule must be visibly opaque (alpha >= 200).
            const size_t centerIdx = (static_cast<size_t>(capH / 2) * static_cast<size_t>(capW) + static_cast<size_t>(capW / 2)) * 4u;
            CHECK(img.bgraPixels[centerIdx + 3] >= 200u);
        }
    }
}
