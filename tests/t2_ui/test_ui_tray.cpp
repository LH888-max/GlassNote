#include "catch_amalgamated.hpp"

#include "domain/geometry.h"
#include "glass_gfx/d2d_device_hub.h"
#include "kit/theme_tokens.h"
#include "kit/ui_geometry.h"
#include "shell/glass_style_adapter.h"
#include "tray/tray_menu_controller.h"

using namespace gn::domain;
using namespace gn::gfx;
using namespace gn::shell;
using namespace gn::ui::kit;
using namespace gn::ui::tray;

TEST_CASE("TrayMenuController passes layout audit, keyboard/pointer navigation, and multi-monitor clamping", "[ui_tray]") {
    TrayMenuController menu;
    TrayMenuState st{};
    st.allNotesVisible = true;
    st.archivedCount = 128;
    st.hotkeyNewNote = "Alt+N";
    st.hotkeyToggleShow = "Alt+S";
    menu.updateState(st);

    REQUIRE(menu.items().size() == 5u);

    // 1. Layout audit across Light/Dark & visible/hidden toggle labels.
    for (const bool visible : {true, false}) {
        st.allNotesVisible = visible;
        menu.updateState(st);
        for (const bool dark : {false, true}) {
            const ThemeTokens tokens = defaultThemeTokens(dark);
            LayoutAuditList audit;
            const UiDrawList dl = menu.buildDrawList(tokens, &audit);
            REQUIRE_FALSE(dl.empty());
            CHECK(auditLayoutBoxes(audit, menu.preferredSizeDip()).empty());
        }
    }

    // 2. Multi-monitor & negative-coordinate anchor clamping (200% primary bottom-right + 150% left negative).
    DisplayLayout dual;
    dual.monitors = {
        MonitorInfo{"LEFT_150", RectI{-1920, 0, 1920, 1040}, RectI{-1920, 0, 1920, 1080}, 1.5f, false},
        MonitorInfo{"PRIMARY_200", RectI{0, 0, 2560, 1400}, RectI{0, 0, 2560, 1440}, 2.0f, true},
    };
    const RectI bottomRight = menu.computeAnchoredPhysicalRect({2550, 1435}, dual);
    CHECK(bottomRight.left() >= 0);
    CHECK(bottomRight.right() <= 2560);
    CHECK(bottomRight.top() >= 0);
    CHECK(bottomRight.bottom() <= 1400);

    const RectI leftNeg = menu.computeAnchoredPhysicalRect({-20, 1060}, dual);
    CHECK(leftNeg.left() >= -1920);
    CHECK(leftNeg.right() <= 0);
    CHECK(leftNeg.top() >= 0);
    CHECK(leftNeg.bottom() <= 1040);

    // 3. Keyboard navigation: Down -> Down -> Enter triggers ToggleShowAll; Esc dismisses.
    auto ev = menu.onKeyDown(0x28u); // VK_DOWN -> item 0 (NewNote)
    CHECK(ev.visualDirty);
    REQUIRE(menu.highlightedIndex().has_value());
    CHECK(*menu.highlightedIndex() == 0u);

    ev = menu.onKeyDown(0x28u); // VK_DOWN -> item 1 (ToggleShowAll)
    CHECK(*menu.highlightedIndex() == 1u);

    ev = menu.onKeyDown(0x0Du); // VK_RETURN
    CHECK(ev.action == TrayAction::ToggleShowAll);
    CHECK(ev.dismissRequested);

    ev = menu.onKeyDown(0x1Bu); // VK_ESCAPE
    CHECK(ev.action == TrayAction::None);
    CHECK(ev.dismissRequested);

    // 4. P0-2 regression: pointer down -> capture cancel MUST NOT fire ExitApp!
    const RectF exitRect = menu.items().back().boundsDip;
    const gn::ui::kit::PointF exitCenter{exitRect.x + exitRect.width * 0.5f, exitRect.y + exitRect.height * 0.5f};
    CHECK(menu.hitTestInteractive(exitCenter));
    (void)menu.onPointerMove(exitCenter);
    (void)menu.onPointerDown(exitCenter);
    ev = menu.onPointerCancel();
    CHECK(ev.action == TrayAction::None);
    CHECK_FALSE(ev.dismissRequested);
    CHECK(ev.visualDirty);

    // Pointer click (down + up) on last item triggers ExitApp.
    (void)menu.onPointerDown(exitCenter);
    ev = menu.onPointerUp(exitCenter);
    CHECK(ev.action == TrayAction::ExitApp);
    CHECK(ev.dismissRequested);
}

TEST_CASE("TrayMenuController renders crisp Liquid Glass pixels in WARP offscreen mode", "[ui_tray]") {
    TrayMenuController menu;
    TrayMenuState st{};
    st.allNotesVisible = true;
    st.archivedCount = 7;
    menu.updateState(st);
    (void)menu.onKeyDown(0x28u); // Highlight first row for hover pill verification

    D2DDeviceHub hub;
    std::string err;
    REQUIRE(hub.initialize({.preferHardwareD3D = false, .offscreenOnly = true}, err));

    const SizeF sz = menu.preferredSizeDip();
    const float dpi = 1.5f;
    const int32_t wPx = dipToPx(sz.width, dpi);
    const int32_t hPx = dipToPx(sz.height, dpi);

    for (const bool dark : {false, true}) {
        const ThemeTokens tokens = defaultThemeTokens(dark);
        const UiDrawList uiList = menu.buildDrawList(tokens);

        GlassFrameInput frame{};
        frame.widthPx = wPx;
        frame.heightPx = hPx;
        frame.dpiScale = dpi;
        frame.applyOpacityInShader = true;
        frame.style = makeGlassSurfaceStyle(tokens, NoteTint::Frost, BackdropTier::HighContrastSolid, 0.96f);
        frame.style.cornerRadiusDip = tokens.popoverCornerRadiusDip;

        const auto img = hub.renderOffscreenGlassWithOverlay(frame, toOverlayDrawList(uiList));
        REQUIRE(img.ok);
        CHECK(img.widthPx == wPx);
        CHECK(img.heightPx == hPx);

        const size_t centerIdx = (static_cast<size_t>(hPx / 2) * static_cast<size_t>(wPx)
            + static_cast<size_t>(wPx / 2)) * 4u;
        CHECK(img.bgraPixels[centerIdx + 3] >= 220u);
    }
}
