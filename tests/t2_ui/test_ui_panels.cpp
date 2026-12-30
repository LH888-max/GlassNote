#include "catch_amalgamated.hpp"

#include "app/preferences_bus.h"
#include "domain/app_settings.h"
#include "domain/note_model.h"
#include "glass_gfx/d2d_device_hub.h"
#include "kit/theme_tokens.h"
#include "kit/ui_geometry.h"
#include "panels/archive_panel_controller.h"
#include "panels/settings_panel_controller.h"
#include "shell/glass_style_adapter.h"
#include "storage/cached_preferences.h"
#include "storage/file_ops.h"
#include "support/test_sandbox.h"

using namespace gn::app;
using namespace gn::domain;
using namespace gn::gfx;
using namespace gn::shell;
using namespace gn::storage;
using namespace gn::test;
using namespace gn::ui::kit;
using namespace gn::ui::panels;

TEST_CASE("ArchivePanelController enforces O(visible) virtualization on 1200 notes, live UTF-8 search, and 2-step Cancel-default purge", "[ui_panels]") {
    ArchivePanelController panel;
    panel.setViewportDip({520.0f, 460.0f});

    std::vector<NoteModel> bulk;
    bulk.reserve(1200u);
    for (size_t i = 0; i < 1200u; ++i) {
        NoteModel n{};
        n.id = "arch_" + std::to_string(i);
        n.title = (i == 777u) ? "重要会议纪要" : ("归档便签 #" + std::to_string(i));
        n.content = (i == 777u) ? "Liquid Glass 发布清单与验收项" : ("正文内容行 " + std::to_string(i));
        n.tint = static_cast<NoteTint>(i % 6u);
        n.archived = true;
        bulk.push_back(std::move(n));
    }
    panel.setArchivedNotes(std::move(bulk));
    CHECK(panel.totalCount() == 1200u);
    CHECK(panel.filteredCount() == 1200u);
    CHECK(panel.maxScrollDip() > 90000.0f);

    // 1. O(visible) draw count verification + P0-5 regression: "恢复" and "清除" text labels MUST be emitted!
    for (const bool dark : {false, true}) {
        const ThemeTokens tokens = defaultThemeTokens(dark);
        LayoutAuditList audit;
        const UiDrawList dl = panel.buildDrawList(tokens, &audit);
        REQUIRE_FALSE(dl.empty());
        CHECK(panel.lastRenderedRowCount() <= 7u);
        CHECK(auditLayoutBoxes(audit, {520.0f, 460.0f}).empty());

        bool sawRestoreText = false;
        bool sawPurgeText = false;
        for (const auto& cmd : dl.commands) {
            if (cmd.op == UiDrawOp::Text) {
                if (cmd.text == "恢复") sawRestoreText = true;
                if (cmd.text == "清除") sawPurgeText = true;
            }
        }
        CHECK(sawRestoreText);
        CHECK(sawPurgeText);
    }

    (void)panel.onMouseWheel(-50.0f); // Scroll down
    CHECK(panel.scrollOffsetDip() > 1000.0f);
    (void)panel.buildDrawList(defaultThemeTokens(false));
    CHECK(panel.lastRenderedRowCount() <= 7u);

    // 2. Real-time UTF-8 search via onChar + Chinese IME / Ctrl+V onTextInput + Backspace.
    (void)panel.onTextInput("重要\r\n");
    CHECK(panel.searchQuery() == "重要 ");
    panel.setSearchQuery("");
    (void)panel.onChar(0x91CDu); // '重'
    (void)panel.onChar(0x8981u); // '要'
    CHECK(panel.filteredCount() == 1u);

    // 3. Click Restore on matched row emits exact note ID.
    // Row 0 sits at listViewport.y (94) .. 94+72; restore button is near x = 362..428, y = 116..144.
    const gn::ui::kit::PointF restorePt{390.0f, 130.0f};
    (void)panel.onPointerDown(restorePt);
    auto ev = panel.onPointerUp(restorePt);
    REQUIRE(ev.restoreNoteId.has_value());
    CHECK(*ev.restoreNoteId == "arch_777");

    // 4. Two-step permanent removal safety invariant: default focus MUST be Cancel!
    const gn::ui::kit::PointF removePt{460.0f, 130.0f};
    (void)panel.onPointerDown(removePt);
    ev = panel.onPointerUp(removePt);
    CHECK_FALSE(ev.permanentlyRemoveNoteId.has_value());
    REQUIRE(panel.isConfirmModalOpen());
    CHECK(panel.confirmFocus() == ArchiveConfirmFocus::Cancel);

    // Layout audit with confirmation modal open.
    for (const bool dark : {false, true}) {
        LayoutAuditList audit;
        (void)panel.buildDrawList(defaultThemeTokens(dark), &audit);
        CHECK(auditLayoutBoxes(audit, {520.0f, 460.0f}).empty());
    }

    // Pressing Enter while focused on default Cancel MUST NOT purge!
    ev = panel.onKeyDown(0x0Du, false); // VK_RETURN
    CHECK_FALSE(ev.permanentlyRemoveNoteId.has_value());
    CHECK_FALSE(panel.isConfirmModalOpen());

    // Re-open modal -> Esc cancels without purging.
    (void)panel.onPointerDown(removePt);
    (void)panel.onPointerUp(removePt);
    REQUIRE(panel.isConfirmModalOpen());
    ev = panel.onKeyDown(0x1Bu, false); // VK_ESCAPE
    CHECK_FALSE(ev.permanentlyRemoveNoteId.has_value());
    CHECK_FALSE(panel.isConfirmModalOpen());

    // Re-open modal -> P0-2 regression: pointer down on ConfirmPurge then capture cancel MUST NOT purge!
    (void)panel.onPointerDown(removePt);
    (void)panel.onPointerUp(removePt);
    REQUIRE(panel.isConfirmModalOpen());
    // Modal card click outside buttons is absorbed without dismissing; scrim is non-interactive cursor.
    CHECK_FALSE(panel.hitTestInteractive({10.0f, 10.0f}));
    const gn::ui::kit::PointF modalConfirmPt{360.0f, 280.0f};
    CHECK(panel.hitTestInteractive(modalConfirmPt));
    (void)panel.onPointerDown(modalConfirmPt);
    ev = panel.onPointerCancel();
    CHECK_FALSE(ev.permanentlyRemoveNoteId.has_value());
    CHECK(panel.isConfirmModalOpen());

    // Tab moves focus to ConfirmPurge -> Enter confirms permanent removal.
    (void)panel.onKeyDown(0x09u, false); // VK_TAB
    CHECK(panel.confirmFocus() == ArchiveConfirmFocus::ConfirmPurge);
    ev = panel.onKeyDown(0x0Du, false); // VK_RETURN
    REQUIRE(ev.permanentlyRemoveNoteId.has_value());
    CHECK(*ev.permanentlyRemoveNoteId == "arch_777");
    CHECK_FALSE(panel.isConfirmModalOpen());

    // P1-4 regression: setSearchQuery truncates long CJK input cleanly on UTF-8 codepoint boundaries (never mid-char).
    std::string longCjk;
    for (int i = 0; i < 60; ++i) longCjk.append("玻"); // 180 bytes (3 bytes each)
    panel.setSearchQuery(longCjk);
    CHECK(panel.searchQuery().size() <= 128u);
    CHECK((panel.searchQuery().size() % 3u) == 0u);

    // P1-8 regression: resetTransientState clears query, scroll, and modal state cleanly across reopen.
    panel.resetTransientState();
    CHECK(panel.searchQuery().empty());
    CHECK(panel.scrollOffsetDip() == Catch::Approx(0.0f));
    CHECK(panel.filteredCount() == 1200u);
    CHECK_FALSE(panel.isConfirmModalOpen());
}

TEST_CASE("SettingsPanelController passes layout audit across all tabs and propagates mutations via PreferencesBus", "[ui_panels]") {
    ScopedDataSandbox sandbox("settings_panel_t2");
    LocalFileOps fileOps;
    CachedPreferences prefs(sandbox.path() / "settings.json", fileOps);
    PreferencesBus bus(prefs);

    SettingsChangeMask receivedMask = SettingsChangeMask::None;
    const auto sub = bus.subscribe(SettingsChangeMask::All,
        [&](SettingsChangeMask mask, const AppSettings&) { receivedMask |= mask; });
    (void)sub;

    SettingsPanelController panel;
    panel.setViewportDip({500.0f, 520.0f});
    panel.setSettings(prefs.get());
    panel.setHotkeyStatus({true, {}, false, "快捷键已被占用"});

    // 1. All 3 tabs pass layout audit in Light & Dark modes.
    for (const SettingsTab tab : {SettingsTab::Appearance, SettingsTab::Dock, SettingsTab::General}) {
        panel.setActiveTab(tab);
        for (const bool dark : {false, true}) {
            LayoutAuditList audit;
            const UiDrawList dl = panel.buildDrawList(defaultThemeTokens(dark), &audit);
            REQUIRE_FALSE(dl.empty());
            CHECK(auditLayoutBoxes(audit, {500.0f, 520.0f}).empty());
        }
    }

    // 2. Toggle Dark mode via Theme segmented pill (Tab 0, right-most segment).
    panel.setActiveTab(SettingsTab::Appearance);
    const gn::ui::kit::PointF darkSegPt{430.0f, 115.0f};
    (void)panel.onPointerDown(darkSegPt);
    auto ev = panel.onPointerUp(darkSegPt);
    REQUIRE(ev.updatedSettings.has_value());
    CHECK(ev.updatedSettings->themeMode == ThemeMode::Dark);
    std::string err;
    REQUIRE(bus.apply(*ev.updatedSettings, err));
    CHECK(hasAnyChange(receivedMask, SettingsChangeMask::Theme));

    // 3. P1-1 regression: Slider drag defers disk persistence (persistImmediately=false) and commits on pointerUp.
    const gn::ui::kit::PointF activeSliderPt{320.0f, 283.0f};
    (void)panel.onPointerDown(activeSliderPt);
    CHECK(panel.isDragging());
    ev = panel.onPointerMove({900.0f, 283.0f}); // Far right -> clamps to 1.0
    REQUIRE(ev.updatedSettings.has_value());
    CHECK_FALSE(ev.persistImmediately);
    ev = panel.onPointerUp({900.0f, 283.0f});
    CHECK(ev.persistImmediately);
    CHECK_FALSE(panel.isDragging());
    CHECK(panel.settings().activeOpacity == Catch::Approx(limits::kMaxOpacity));

    // P0-2 & P1-8 regression: pointerCancel ends drag cleanly; resetTransientState resets tab/hover.
    (void)panel.onPointerDown(activeSliderPt);
    CHECK(panel.isDragging());
    ev = panel.onPointerCancel();
    CHECK_FALSE(panel.isDragging());
    CHECK(ev.persistImmediately);

    // 4. Switch to General tab, toggle launchAtStartup, and test interactive hotkey rebinding!
    panel.setActiveTab(SettingsTab::General);
    const gn::ui::kit::PointF startupTogglePt{452.0f, 116.0f};
    (void)panel.onPointerDown(startupTogglePt);
    ev = panel.onPointerUp(startupTogglePt);
    REQUIRE(ev.updatedSettings.has_value());
    CHECK(ev.updatedSettings->launchAtStartup);
    REQUIRE(bus.apply(*ev.updatedSettings, err));
    CHECK(hasAnyChange(receivedMask, SettingsChangeMask::Behavior));

    // Click "新建便签" hotkey pill -> enters recording mode -> Esc cancels without closing Settings.
    const gn::ui::kit::PointF hkNewPt{340.0f, 322.0f};
    (void)panel.onPointerDown(hkNewPt);
    (void)panel.onPointerUp(hkNewPt);
    CHECK(panel.isRecordingHotkey());
    ev = panel.onKeyDown(0x1Bu);
    CHECK_FALSE(ev.closeRequested);
    CHECK_FALSE(panel.isRecordingHotkey());

    // Re-enter recording -> bare Shift+A MUST be rejected (never hijacks typing); duplicate Alt+S rejected;
    // valid Ctrl+Shift+K -> emits updatedSettings with "Ctrl+Shift+K".
    (void)panel.onPointerDown(hkNewPt);
    (void)panel.onPointerUp(hkNewPt);
    REQUIRE(panel.isRecordingHotkey());
    ev = panel.onKeyDown('A', false, true, false);
    CHECK(panel.isRecordingHotkey());
    CHECK_FALSE(ev.updatedSettings.has_value());

    ev = panel.onKeyDown('S', false, false, true); // Conflicts with default hotkeyToggleShow = "Alt+S"
    CHECK_FALSE(panel.isRecordingHotkey());
    CHECK_FALSE(ev.updatedSettings.has_value());

    (void)panel.onPointerDown(hkNewPt);
    (void)panel.onPointerUp(hkNewPt);
    REQUIRE(panel.isRecordingHotkey());
    ev = panel.onKeyDown('K', true, true, false);
    CHECK_FALSE(panel.isRecordingHotkey());
    REQUIRE(ev.updatedSettings.has_value());
    CHECK(ev.updatedSettings->hotkeyNewNote == "Ctrl+Shift+K");

    // 5. Esc closes Settings panel cleanly when not recording.
    ev = panel.onKeyDown(0x1Bu);
    CHECK(ev.closeRequested);
}

TEST_CASE("Archive Box and Settings Panel render cleanly via WARP offscreen pipeline at 150% DPI", "[ui_panels]") {
    D2DDeviceHub hub;
    std::string err;
    REQUIRE(hub.initialize({.preferHardwareD3D = false, .offscreenOnly = true}, err));

    ArchivePanelController archive;
    archive.setViewportDip({520.0f, 460.0f});
    NoteModel sample{};
    sample.id = "sample_1";
    sample.title = "液态玻璃归档样例";
    sample.content = "验证 Direct2D + DirectWrite 离屏像素输出";
    sample.tint = NoteTint::Mist;
    archive.setArchivedNotes({sample});

    SettingsPanelController settings;
    settings.setViewportDip({500.0f, 520.0f});

    const float dpi = 1.5f;
    for (const bool dark : {false, true}) {
        const ThemeTokens tokens = defaultThemeTokens(dark);

        // Archive WARP render
        {
            const int32_t wPx = dipToPx(520.0f, dpi);
            const int32_t hPx = dipToPx(460.0f, dpi);
            GlassFrameInput frame{};
            frame.widthPx = wPx;
            frame.heightPx = hPx;
            frame.dpiScale = dpi;
            frame.applyOpacityInShader = true;
            frame.style = makeGlassSurfaceStyle(tokens, NoteTint::Frost, BackdropTier::HighContrastSolid, 0.96f);
            const auto img = hub.renderOffscreenGlassWithOverlay(frame, toOverlayDrawList(archive.buildDrawList(tokens)));
            REQUIRE(img.ok);
            const size_t c = (static_cast<size_t>(hPx / 2) * static_cast<size_t>(wPx) + static_cast<size_t>(wPx / 2)) * 4u;
            CHECK(img.bgraPixels[c + 3] >= 220u);
        }

        // Settings WARP render
        {
            const int32_t wPx = dipToPx(500.0f, dpi);
            const int32_t hPx = dipToPx(520.0f, dpi);
            GlassFrameInput frame{};
            frame.widthPx = wPx;
            frame.heightPx = hPx;
            frame.dpiScale = dpi;
            frame.applyOpacityInShader = true;
            frame.style = makeGlassSurfaceStyle(tokens, NoteTint::Frost, BackdropTier::HighContrastSolid, 0.96f);
            const auto img = hub.renderOffscreenGlassWithOverlay(frame, toOverlayDrawList(settings.buildDrawList(tokens)));
            REQUIRE(img.ok);
            const size_t c = (static_cast<size_t>(hPx / 2) * static_cast<size_t>(wPx) + static_cast<size_t>(wPx / 2)) * 4u;
            CHECK(img.bgraPixels[c + 3] >= 220u);
        }
    }
}
