#include "catch_amalgamated.hpp"

#include "domain/app_settings.h"
#include "domain/note_model.h"
#include "glass_gfx/d2d_device_hub.h"
#include "kit/theme_tokens.h"
#include "kit/ui_geometry.h"
#include "note/note_chrome_controller.h"
#include "note/note_text_helpers.h"
#include "shell/glass_style_adapter.h"
#include "support/fake_clock.h"

#include <array>

using namespace gn::domain;
using namespace gn::gfx;
using namespace gn::shell;
using namespace gn::test;
using namespace gn::ui::kit;
using namespace gn::ui::note;

TEST_CASE("Note text helpers toggle checklist and monospace blocks while preserving LF/CRLF and UTF-8", "[ui_note]") {
    CHECK(toggleChecklistLine("") == "- [ ] ");
    CHECK(toggleChecklistLine("买牛奶") == "- [ ] 买牛奶");
    CHECK(toggleChecklistLine("- [ ] 买牛奶") == "- [x] 买牛奶");
    CHECK(toggleChecklistLine("- [x] 买牛奶") == "买牛奶");

    // Multi-line CRLF preservation.
    const std::string crlf = "第一行\r\n第二行 ✨";
    const std::string crlfChecked = toggleChecklistLine(crlf);
    CHECK(crlfChecked == "第一行\r\n- [ ] 第二行 ✨");
    CHECK(hasChecklistPrefix(crlfChecked));

    // Monospace block wrap & unwrap preserves line endings.
    const std::string lfCode = "int x = 1;\nreturn x;";
    const std::string wrapped = toggleMonospaceBlock(lfCode);
    CHECK(wrapped == "```\nint x = 1;\nreturn x;\n```");
    CHECK(isMonospaceBlock(wrapped));
    CHECK(toggleMonospaceBlock(wrapped) == lfCode);
    CHECK_FALSE(isMonospaceBlock(lfCode));
}

TEST_CASE("NoteChromeController enforces idle 0 buttons, 120ms hover reveal, inactive fade, and Esc chain", "[ui_note]") {
    FakeClock clock(2000);
    NoteChromeController chrome(clock);
    AppSettings settings;
    NoteModel note;
    note.id = "n1";
    note.content = "Hello Liquid Glass";
    chrome.syncInitialOpacity(settings.activeOpacity);

    // 1. Idle state: 0 buttons, 0 pending timers, 0 animations.
    UiDrawList list;
    LayoutAuditList audit;
    const ThemeTokens light = defaultThemeTokens(false);
    chrome.buildDrawList({300.0f, 280.0f}, light, note, settings, list, &audit);
    CHECK(list.empty());
    CHECK(audit.empty());
    CHECK_FALSE(chrome.isToolbarVisible());
    CHECK_FALSE(chrome.isAnimating());
    CHECK_FALSE(chrome.nextDueInMs().has_value());

    // 2. Brief 80ms hover (< 120ms) followed by leave never flashes toolbar.
    chrome.onHoverChanged(true, note, settings);
    CHECK(chrome.nextDueInMs().value() == 120u);
    clock.advanceMs(80);
    CHECK_FALSE(chrome.tick(note, settings));
    CHECK_FALSE(chrome.isToolbarVisible());
    chrome.onHoverChanged(false, note, settings);
    CHECK_FALSE(chrome.nextDueInMs().has_value());

    // 3. Sustained 120ms hover reveals floating GlassPillBar & spring settles to 0 idle timers.
    chrome.onHoverChanged(true, note, settings);
    clock.advanceMs(120);
    CHECK(chrome.tick(note, settings));
    CHECK(chrome.isToolbarVisible());
    for (int i = 0; i < 120 && chrome.isAnimating(); ++i) {
        (void)chrome.advanceAnimations(1.0f / 60.0f);
    }
    CHECK_FALSE(chrome.isAnimating());
    CHECK(chrome.toolbarOpacity() == Catch::Approx(1.0f));

    // 4. Inactive fade & hover restore.
    chrome.onHoverChanged(false, note, settings);
    chrome.onFocusChanged(false, note, settings);
    for (int i = 0; i < 120 && chrome.isAnimating(); ++i) {
        (void)chrome.advanceAnimations(1.0f / 60.0f);
    }
    CHECK(chrome.currentSurfaceOpacity() == Catch::Approx(settings.inactiveOpacity).margin(0.01f));

    chrome.onHoverChanged(true, note, settings);
    for (int i = 0; i < 120 && chrome.isAnimating(); ++i) {
        (void)chrome.advanceAnimations(1.0f / 60.0f);
    }
    CHECK(chrome.currentSurfaceOpacity() == Catch::Approx(settings.activeOpacity).margin(0.01f));

    // 5. Esc responsibility chain: Popover -> Toast -> RequestBlur.
    chrome.openPopover(NotePopoverKind::Appearance, note, settings);
    chrome.showToast("Pinned", 1800u);
    CHECK(chrome.activePopover() == NotePopoverKind::Appearance);
    CHECK(chrome.isToastVisible());

    const auto esc1 = chrome.handleEscapeKey(note, settings);
    CHECK(esc1.kind == NoteChromeEventKind::None);
    CHECK(chrome.activePopover() == NotePopoverKind::None);
    CHECK(chrome.isToastVisible());

    const auto esc2 = chrome.handleEscapeKey(note, settings);
    CHECK(esc2.kind == NoteChromeEventKind::None);
    CHECK_FALSE(chrome.isToastVisible());

    const auto esc3 = chrome.handleEscapeKey(note, settings);
    CHECK(esc3.kind == NoteChromeEventKind::RequestBlur);
}

TEST_CASE("NoteChromeController passes 0-truncation/0-overlap/0-oob audit across min/default/large viewports and renders on WARP", "[ui_note]") {
    FakeClock clock(5000);
    NoteChromeController chrome(clock);
    chrome.setReduceMotion(true);

    AppSettings settings;
    NoteModel note;
    note.id = "audit-note";
    note.tint = NoteTint::Mist;
    note.alwaysOnTop = true;
    note.content = "- [ ] Audit test";

    chrome.onHoverChanged(true, note, settings);
    clock.advanceMs(120);
    (void)chrome.tick(note, settings);
    chrome.showToast("Saved", 1800u);

    constexpr std::array<SizeF, 3> kViewports = {{
        {static_cast<float>(limits::kMinNoteWidthDip), static_cast<float>(limits::kMinNoteHeightDip)},
        {static_cast<float>(limits::kDefaultNoteWidthDip), static_cast<float>(limits::kDefaultNoteHeightDip)},
        {460.0f, 380.0f},
    }};
    constexpr std::array<NotePopoverKind, 3> kPopovers = {
        NotePopoverKind::None,
        NotePopoverKind::Appearance,
        NotePopoverKind::Font,
    };

    for (const bool dark : {false, true}) {
        const ThemeTokens tokens = defaultThemeTokens(dark);
        for (const SizeF& vp : kViewports) {
            for (const NotePopoverKind pop : kPopovers) {
                chrome.closePopover(note, settings);
                if (pop != NotePopoverKind::None) {
                    chrome.openPopover(pop, note, settings);
                }
                UiDrawList list;
                LayoutAuditList audit;
                chrome.buildDrawList(vp, tokens, note, settings, list, &audit);
                REQUIRE_FALSE(list.empty());
                const auto issues = auditLayoutBoxes(audit, vp);
                INFO("dark=" << dark << " vp=" << vp.width << "x" << vp.height
                    << " pop=" << static_cast<int>(pop) << " issues=" << issues.size());
                CHECK(issues.empty());
            }
        }
    }

    // Verify WARP offscreen render of note + open Appearance popover produces real overlay pixels.
    D2DDeviceHub hub;
    std::string err;
    REQUIRE(hub.initialize({.preferHardwareD3D = false, .offscreenOnly = true}, err));

    chrome.closePopover(note, settings);
    chrome.openPopover(NotePopoverKind::Appearance, note, settings);
    UiDrawList uiList;
    const ThemeTokens tokens = defaultThemeTokens(true);
    chrome.buildDrawList({300.0f, 280.0f}, tokens, note, settings, uiList);

    GlassFrameInput frame{};
    frame.widthPx = 450;
    frame.heightPx = 420;
    frame.dpiScale = 1.5f;
    frame.applyOpacityInShader = true;
    frame.style = makeGlassSurfaceStyle(tokens, note.tint, BackdropTier::DirectComposition, 0.94f);

    const auto bare = hub.renderOffscreenGlass(frame);
    const auto withPopover = hub.renderOffscreenGlassWithOverlay(frame, toOverlayDrawList(uiList));
    REQUIRE(bare.ok);
    REQUIRE(withPopover.ok);

    size_t diffPx = 0;
    for (size_t i = 0; i < bare.bgraPixels.size(); i += 4) {
        if (bare.bgraPixels[i] != withPopover.bgraPixels[i]
            || bare.bgraPixels[i + 1] != withPopover.bgraPixels[i + 1]
            || bare.bgraPixels[i + 2] != withPopover.bgraPixels[i + 2]) {
            ++diffPx;
        }
    }
    CHECK(diffPx > 10000u);
}

TEST_CASE("NoteChromeController handles slider drag outside bounds, hover dirty flag, toolbar dispatch, and settings sync", "[ui_note]") {
    FakeClock clock(7000);
    NoteChromeController chrome(clock);
    chrome.setReduceMotion(true);
    AppSettings settings;
    NoteModel note;
    note.id = "n2";
    const ThemeTokens tokens = defaultThemeTokens(false);

    chrome.onHoverChanged(true, note, settings);
    clock.advanceMs(120);
    (void)chrome.tick(note, settings);

    UiDrawList list;
    LayoutAuditList audit;
    chrome.buildDrawList({300.0f, 280.0f}, tokens, note, settings, list, &audit);

    auto findBox = [&](std::string_view id) -> RectF {
        for (const auto& b : audit) {
            if (b.id == id) return b.bounds;
        }
        return {};
    };

    // Hovering into then out of a button reports visualDirty=true on both transitions (P1-3).
    const RectF pillRect = findBox("note_toolbar_pill");
    const RectF pinRect = findBox("btn_pin");
    REQUIRE(pillRect.isValid());
    REQUIRE(pinRect.isValid());
    // Toolbar button must have >= 3 dip vertical breathing room inside parent pill container.
    CHECK((pillRect.height - pinRect.height) * 0.5f >= 3.0f);
    bool dirty = false;
    (void)chrome.onPointerMove(pinRect.center(), note, settings, &dirty);
    CHECK(dirty);
    // Hovering a toolbar button emits a visible Liquid Glass tooltip with Chinese hint text.
    {
        UiDrawList tipList;
        chrome.buildDrawList({300.0f, 280.0f}, tokens, note, settings, tipList);
        bool sawTooltip = false;
        for (const auto& cmd : tipList.commands) {
            if (cmd.op == UiDrawOp::Text && cmd.text.find("置顶") != std::string::npos) {
                sawTooltip = true;
            }
        }
        CHECK(sawTooltip);
    }
    dirty = false;
    (void)chrome.onPointerMove({10.0f, 200.0f}, note, settings, &dirty);
    CHECK(dirty);

    // Liquid Glass editor context menu: open -> click Copy -> Esc dismiss.
    chrome.openContextMenu({100.0f, 120.0f}, true, false, note, settings);
    CHECK(chrome.isContextMenuOpen());
    {
        UiDrawList ctxList;
        chrome.buildDrawList({300.0f, 280.0f}, tokens, note, settings, ctxList);
        bool sawPaste = false;
        for (const auto& cmd : ctxList.commands) {
            if (cmd.op == UiDrawOp::Text && cmd.text == "粘贴") sawPaste = true;
        }
        CHECK(sawPaste);
    }
    const auto ctxEsc = chrome.handleEscapeKey(note, settings);
    CHECK(ctxEsc.kind == NoteChromeEventKind::None);
    CHECK_FALSE(chrome.isContextMenuOpen());

    // Clicking Pin / Plus / Checklist / CodeBlock / Dock / Archive dispatches exact events.
    CHECK(chrome.onPointerDown(pinRect.center(), note, settings).kind == NoteChromeEventKind::TogglePin);
    CHECK(chrome.onPointerDown(findBox("btn_plus").center(), note, settings).kind == NoteChromeEventKind::CreateNewNote);
    CHECK(chrome.onPointerDown(findBox("btn_checklist").center(), note, settings).kind == NoteChromeEventKind::ToggleChecklist);
    CHECK(chrome.onPointerDown(findBox("btn_code").center(), note, settings).kind == NoteChromeEventKind::ToggleCodeBlock);
    CHECK(chrome.onPointerDown(findBox("btn_dock").center(), note, settings).kind == NoteChromeEventKind::ToggleDockEdge);
    CHECK(chrome.onPointerDown(findBox("btn_archive").center(), note, settings).kind == NoteChromeEventKind::ArchiveNote);

    // Open Appearance popover, click swatch, drag active opacity slider OUTSIDE window bounds (P1-1).
    (void)chrome.onPointerDown(findBox("btn_palette").center(), note, settings);
    REQUIRE(chrome.activePopover() == NotePopoverKind::Appearance);
    audit.clear();
    chrome.buildDrawList({300.0f, 280.0f}, tokens, note, settings, list, &audit);

    const auto swEv = chrome.onPointerDown(findBox("swatch_2").center(), note, settings);
    CHECK(swEv.kind == NoteChromeEventKind::ChangeTint);
    CHECK(swEv.tint == NoteTint::Mist);

    const RectF actSlider = findBox("slider_active");
    REQUIRE(actSlider.isValid());
    (void)chrome.onPointerDown(actSlider.center(), note, settings);
    CHECK(chrome.isDragging());
    // Simulated mouse leave while dragging must NOT cancel drag.
    chrome.onHoverChanged(false, note, settings);
    CHECK(chrome.isDragging());
    const auto dragEv = chrome.onPointerMove({500.0f, -20.0f}, note, settings);
    CHECK(dragEv.kind == NoteChromeEventKind::ChangeActiveOpacity);
    CHECK(dragEv.opacityValue == Catch::Approx(limits::kMaxOpacity));
    (void)chrome.onPointerUp({500.0f, -20.0f});
    CHECK_FALSE(chrome.isDragging());

    // Clicking outside popover closes it cleanly.
    (void)chrome.onPointerDown({10.0f, 250.0f}, note, settings);
    CHECK(chrome.activePopover() == NotePopoverKind::None);

    // Toggling fadeWhenInactive=false restores unfocused note opacity (P1-7).
    chrome.onFocusChanged(false, note, settings);
    CHECK(chrome.currentSurfaceOpacity() == Catch::Approx(settings.inactiveOpacity));
    settings.fadeWhenInactive = false;
    chrome.onSettingsChanged(note, settings);
    CHECK(chrome.currentSurfaceOpacity() == Catch::Approx(settings.activeOpacity));
}
