#include "catch_amalgamated.hpp"

#include "app/app_module.h"
#include "app/dock_state_machine.h"
#include "app/note_manager.h"
#include "app/preferences_bus.h"
#include "app/startup_profiler.h"
#include "storage/archive_store.h"
#include "storage/cached_preferences.h"
#include "storage/note_repository.h"
#include "support/fake_clock.h"
#include "support/fault_file_ops.h"
#include "support/test_sandbox.h"

#include <string>

using namespace gn::app;
using namespace gn::domain;
using namespace gn::storage;
using namespace gn::test;

TEST_CASE("PreferencesBus isolates fine-grained channels and safely handles RAII lifetimes", "[app]") {
    ScopedDataSandbox sandbox("gn_bus");
    LocalFileOps fileOps;
    CachedPreferences prefs(sandbox.path() / "settings.json", fileOps);
    REQUIRE(prefs.load().status == LoadStatus::NotFound);

    PreferencesBus bus(prefs);

    int themeHits = 0;
    int dockHits = 0;
    int opacityHits = 0;

    auto subTheme = bus.subscribe(SettingsChangeMask::Theme, [&](SettingsChangeMask, const AppSettings&) {
        ++themeHits;
    });
    auto subDock = bus.subscribe(SettingsChangeMask::Dock, [&](SettingsChangeMask, const AppSettings&) {
        ++dockHits;
    });
    {
        auto scopedSub = bus.subscribe(
            SettingsChangeMask::Opacity, [&](SettingsChangeMask, const AppSettings&) {
                ++opacityHits;
            });
        REQUIRE(bus.subscriberCount() == 3);

        std::string err;
        SettingsChangeMask mask = SettingsChangeMask::None;
        REQUIRE(bus.mutate([](AppSettings& s) { s.themeMode = ThemeMode::Dark; }, err, &mask));
        REQUIRE(hasAnyChange(mask, SettingsChangeMask::Theme));
        REQUIRE(themeHits == 1);
        REQUIRE(dockHits == 0);
        REQUIRE(opacityHits == 0);

        REQUIRE(bus.mutate([](AppSettings& s) { s.inactiveOpacity = 0.60f; }, err));
        REQUIRE(themeHits == 1);
        REQUIRE(dockHits == 0);
        REQUIRE(opacityHits == 1);
    }
    // scopedSub auto-unsubscribed cleanly.
    REQUIRE(bus.subscriberCount() == 2);

    std::string err;
    REQUIRE(bus.mutate([](AppSettings& s) { s.inactiveOpacity = 0.55f; }, err));
    REQUIRE(opacityHits == 1);

    // Subscription outliving PreferencesBus must not UAF.
    PreferencesBus::Subscription outlivingSub;
    {
        PreferencesBus tempBus(prefs);
        outlivingSub = tempBus.subscribe(
            SettingsChangeMask::All, [](SettingsChangeMask, const AppSettings&) {});
        REQUIRE(outlivingSub.isActive());
    }
    REQUIRE_FALSE(outlivingSub.isActive());
    outlivingSub.reset();

    // P1-2 regression: unsubscribing a sibling listener during dispatch must NEVER invoke it (0 UAF).
    int siblingHits = 0;
    PreferencesBus::Subscription subSibling;
    auto subDestroyer = bus.subscribe(
        SettingsChangeMask::Theme, [&](SettingsChangeMask, const AppSettings&) {
            subSibling.reset();
        });
    subSibling = bus.subscribe(
        SettingsChangeMask::Theme, [&](SettingsChangeMask, const AppSettings&) {
            ++siblingHits;
        });
    REQUIRE(bus.mutate([](AppSettings& s) { s.themeMode = ThemeMode::Light; }, err));
    REQUIRE(siblingHits == 0);

    // Failed persistence must NOT notify listeners.
    FaultInjectingFileOps failOps;
    CachedPreferences failPrefs(sandbox.path() / "fail_settings.json", failOps);
    REQUIRE(failPrefs.load().status == LoadStatus::NotFound);
    PreferencesBus failBus(failPrefs);
    int failHits = 0;
    auto subFail = failBus.subscribe(
        SettingsChangeMask::All, [&](SettingsChangeMask, const AppSettings&) { ++failHits; });
    failOps.failNextWrite = true;
    REQUIRE_FALSE(failBus.mutate([](AppSettings& s) { s.themeMode = ThemeMode::Dark; }, err));
    REQUIRE(failHits == 0);
}

TEST_CASE("DockStateMachine enforces <=16px snap, negative multi-monitor outer edges, and anti-accidental hover", "[app]") {
    FakeClock clock(5000);
    DockStateMachine fsm(clock, 180, 220);

    DisplayLayout dual;
    dual.monitors = {
        MonitorInfo{"LEFT", RectI{-1920, 0, 1920, 1040}, RectI{-1920, 0, 1920, 1080}, 1.5f, false},
        MonitorInfo{"PRIMARY", RectI{0, 0, 1920, 1040}, RectI{0, 0, 1920, 1080}, 1.0f, true},
    };
    AppSettings settings;
    settings.dockEnabled = true;
    settings.dockSnapThresholdDip = 16;
    settings.dockHoverDelayMs = 180;
    settings.dockCollapseDelayMs = 220;

    // 1. Interior shared seam at x=0 must NOT falsely hijack cross-monitor dragging.
    const RectI nearSharedSeam{5, 200, 300, 280};
    REQUIRE_FALSE(fsm.onDragEnd(nearSharedSeam, dual, settings));
    REQUIRE(fsm.state() == DockState::Floating);

    // 2. Outer left edge on negative-coordinate secondary monitor (x=-1920) within 16 dip snaps!
    const RectI nearNegLeft{-1908, 260, 300, 280};
    REQUIRE(fsm.onDragEnd(nearNegLeft, dual, settings));
    REQUIRE(fsm.state() == DockState::DockedCollapsed);
    REQUIRE(fsm.edge() == DockEdge::Left);
    REQUIRE(fsm.monitorId() == "LEFT");
    REQUIRE_FALSE(fsm.nextDueInMs().has_value());

    const RectI capsule = DockStateMachine::computeCapsuleRect(
        fsm.edge(), fsm.offsetDip(), dual.monitors[0].workArea);
    REQUIRE(capsule.left() == -1920);
    REQUIRE(capsule.width == limits::kDockCapsuleThicknessDip);
    REQUIRE(capsule.height == limits::kDockCapsuleLengthDip);

    // 3. Anti-accidental hover: brief 100ms brush (< 180ms) must NOT expand!
    fsm.onPointerEnterCapsule();
    REQUIRE(fsm.state() == DockState::HoverPending);
    REQUIRE(fsm.nextDueInMs().value() == 180);

    clock.advanceMs(100);
    REQUIRE_FALSE(fsm.tick());
    REQUIRE(fsm.state() == DockState::HoverPending);

    fsm.onPointerLeaveCapsule();
    REQUIRE(fsm.state() == DockState::DockedCollapsed);
    REQUIRE_FALSE(fsm.nextDueInMs().has_value());

    // 4. Sustained 180ms hover expands smoothly.
    fsm.onPointerEnterCapsule();
    clock.advanceMs(179);
    REQUIRE_FALSE(fsm.tick());
    clock.advanceMs(1);
    REQUIRE(fsm.tick());
    REQUIRE(fsm.state() == DockState::DockedExpanded);
    REQUIRE(fsm.isExpanded());
    REQUIRE_FALSE(fsm.nextDueInMs().has_value());

    // 5. While editing (focused), pointer leaving must NOT collapse the note!
    fsm.onPointerEnterExpanded();
    fsm.onPointerLeaveCapsule();
    fsm.onFocusGained();
    fsm.onPointerLeaveExpanded();
    clock.advanceMs(500);
    REQUIRE_FALSE(fsm.tick());
    REQUIRE(fsm.state() == DockState::DockedExpanded);

    // 6. Once focus is lost (and pointer outside), collapse debounce triggers after 220ms.
    fsm.onFocusLost();
    REQUIRE(fsm.state() == DockState::CollapsePending);
    clock.advanceMs(100);
    REQUIRE_FALSE(fsm.tick());
    // Re-entering cancels pending collapse.
    fsm.onPointerEnterExpanded();
    REQUIRE(fsm.state() == DockState::DockedExpanded);
    fsm.onPointerLeaveExpanded();
    clock.advanceMs(220);
    REQUIRE(fsm.tick());
    REQUIRE(fsm.state() == DockState::DockedCollapsed);

    // 7. P1-1 regression: leaving capsule right after hover-expand (never entering expanded) MUST collapse!
    fsm.onPointerEnterCapsule();
    clock.advanceMs(180);
    REQUIRE(fsm.tick());
    REQUIRE(fsm.state() == DockState::DockedExpanded);
    fsm.onPointerLeaveCapsule();
    REQUIRE(fsm.state() == DockState::CollapsePending);
    clock.advanceMs(220);
    REQUIRE(fsm.tick());
    REQUIRE(fsm.state() == DockState::DockedCollapsed);

    // Also: CollapsePending -> enterCapsule -> leaveCapsule MUST NOT deadlock expanded!
    fsm.onPointerEnterCapsule();
    clock.advanceMs(180);
    REQUIRE(fsm.tick());
    fsm.onPointerEnterExpanded();
    fsm.onPointerLeaveCapsule();
    fsm.onPointerLeaveExpanded();
    REQUIRE(fsm.state() == DockState::CollapsePending);
    fsm.onPointerEnterCapsule();
    REQUIRE(fsm.state() == DockState::DockedExpanded);
    fsm.onPointerLeaveCapsule();
    REQUIRE(fsm.state() == DockState::CollapsePending);
    clock.advanceMs(220);
    REQUIRE(fsm.tick());
    REQUIRE(fsm.state() == DockState::DockedCollapsed);

    // 8. P1-6 regression: dragging past outer edge (SC_MOVE penetration beyond -1920) still snaps!
    fsm.undock();
    const RectI pushedPastLeft{-1960, 200, 300, 280};
    REQUIRE(fsm.onDragEnd(pushedPastLeft, dual, settings));
    REQUIRE(fsm.state() == DockState::DockedCollapsed);
    REQUIRE(fsm.edge() == DockEdge::Left);
}

TEST_CASE("NoteManager coordinates debounced saves, transactional archive/restore, and permanent delete guard", "[app]") {
    ScopedDataSandbox sandbox("gn_mgr");
    FaultInjectingFileOps fileOps;
    FakeClock clock(2000);

    JsonNoteRepository repo(sandbox.path() / "notes.json", fileOps);
    JsonArchiveStore archive(sandbox.path() / "archive.json", fileOps);
    CachedPreferences prefs(sandbox.path() / "settings.json", fileOps);
    REQUIRE(prefs.load().status == LoadStatus::NotFound);

    NoteManager mgr(repo, archive, prefs, clock);
    REQUIRE(mgr.load().notesOutcome.status == LoadStatus::NotFound);

    const std::string id = mgr.createNote("计划", "初始正文").id;
    REQUIRE(mgr.activeNotes().size() == 1);
    REQUIRE(mgr.hasUnsavedChanges());

    // 100 rapid content edits coalesce into a single disk write.
    fileOps.resetCounters();
    for (int i = 0; i < 100; ++i) {
        REQUIRE(mgr.updateContent(id, "更新 #" + std::to_string(i)));
        (void)mgr.tick();
        clock.advanceMs(3);
    }
    REQUIRE(mgr.persistedSaveCount() == 0);
    clock.advanceMs(300);
    REQUIRE(mgr.tick());
    REQUIRE(mgr.persistedSaveCount() == 1);
    REQUIRE_FALSE(mgr.hasUnsavedChanges());

    // Move note onto secondary negative monitor (-1600) so we can verify real unplugged-display clamping on restore!
    REQUIRE(mgr.updateBounds(id, RectI{-1600, 150, 320, 280}));
    REQUIRE(mgr.flushNow());

    // Transactional rollback phase 1: archive.json save fails -> note stays safely active.
    std::string err;
    fileOps.resetFaults();
    fileOps.failWriteExactFilename = "archive.json.tmp";
    REQUIRE_FALSE(mgr.archiveNote(id, err));
    fileOps.resetFaults();
    REQUIRE(mgr.activeNotes().size() == 1);
    REQUIRE(mgr.archivedNotes().empty());

    // Transactional rollback phase 2: archive.json succeeds, notes.json fails -> both active and archive roll back!
    fileOps.failWriteExactFilename = "notes.json.tmp";
    REQUIRE_FALSE(mgr.archiveNote(id, err));
    fileOps.resetFaults();
    REQUIRE(mgr.activeNotes().size() == 1);
    REQUIRE(mgr.archivedNotes().empty());

    // Real soft-delete into archive.
    REQUIRE(mgr.archiveNote(id, err));
    REQUIRE(mgr.activeNotes().empty());
    REQUIRE(mgr.archivedNotes().size() == 1);
    REQUIRE(mgr.searchArchive("更新 #99").size() == 1);

    // Permanent delete MUST reject confirmed == false.
    REQUIRE_FALSE(mgr.permanentlyDeleteArchived(id, false, err));
    REQUIRE(mgr.archivedNotes().size() == 1);

    // Restore phase-1 failure (notes.json fails) -> rolls back cleanly to archive.
    DisplayLayout primaryOnly;
    primaryOnly.monitors = {
        MonitorInfo{"P", RectI{0, 0, 1920, 1040}, RectI{0, 0, 1920, 1080}, 1.0f, true},
    };
    fileOps.failWriteExactFilename = "notes.json.tmp";
    REQUIRE_FALSE(mgr.restoreNote(id, err, &primaryOnly));
    fileOps.resetFaults();
    REQUIRE(mgr.activeNotes().empty());
    REQUIRE(mgr.archivedNotes().size() == 1);

    // Restore phase-2 failure (notes.json succeeds, archive.json fails) -> rolls back symmetrically!
    fileOps.failWriteExactFilename = "archive.json.tmp";
    REQUIRE_FALSE(mgr.restoreNote(id, err, &primaryOnly));
    fileOps.resetFaults();
    REQUIRE(mgr.activeNotes().empty());
    REQUIRE(mgr.archivedNotes().size() == 1);

    // Real restore back to active with unplugged display clamping (x=-1600 -> clamped inside [0, 1920]).
    REQUIRE(mgr.restoreNote(id, err, &primaryOnly));
    REQUIRE(mgr.activeNotes().size() == 1);
    REQUIRE(mgr.archivedNotes().empty());
    const NoteModel* restored = mgr.findActive(id);
    REQUIRE(restored != nullptr);
    REQUIRE(restored->bounds.left() >= 0);
    REQUIRE(restored->bounds.right() <= 1920);
    REQUIRE(restored->bounds.top() >= 0);
    REQUIRE(restored->bounds.bottom() <= 1040);

    // P1-5 regression: load() must clear stale dirty flag so corrupt load never overwrites disk.
    REQUIRE(mgr.updateContent(id, "unsaved edit"));
    REQUIRE(mgr.hasUnsavedChanges());
    (void)mgr.load();
    REQUIRE_FALSE(mgr.hasUnsavedChanges());

    // Archive again, test permanent-delete save failure rollback, then confirmed permanent delete.
    REQUIRE(mgr.archiveNote(id, err));
    fileOps.failWriteExactFilename = "archive.json.tmp";
    REQUIRE_FALSE(mgr.permanentlyDeleteArchived(id, true, err));
    fileOps.resetFaults();
    REQUIRE(mgr.archivedNotes().size() == 1);

    REQUIRE(mgr.permanentlyDeleteArchived(id, true, err));
    REQUIRE(mgr.archivedNotes().empty());
}

TEST_CASE("NoteManager DPI-aware clamping handles 200% DPI creation, restoration, and display change", "[app]") {
    ScopedDataSandbox sandbox("gn_mgr_dpi");
    LocalFileOps fileOps;
    FakeClock clock(3000);

    JsonNoteRepository repo(sandbox.path() / "notes.json", fileOps);
    JsonArchiveStore archive(sandbox.path() / "archive.json", fileOps);
    CachedPreferences prefs(sandbox.path() / "settings.json", fileOps);
    (void)prefs.load();

    NoteManager mgr(repo, archive, prefs, clock);
    (void)mgr.load();

    DisplayLayout hiDpi;
    hiDpi.monitors = {
        MonitorInfo{"PRIMARY_200", RectI{0, 0, 2560, 1400}, RectI{0, 0, 2560, 1440}, 2.0f, true},
    };

    const NoteModel created = mgr.createNote("HiDPI", "body", &hiDpi);
    CHECK(created.bounds.x == dipToPx(static_cast<float>(limits::kDefaultNoteOriginDip), 2.0f));
    CHECK(created.bounds.y == dipToPx(static_cast<float>(limits::kDefaultNoteOriginDip), 2.0f));
    CHECK(created.bounds.width == limits::kDefaultNoteWidthDip);
    CHECK(created.bounds.height == limits::kDefaultNoteHeightDip);

    // Oversized DIP height (800 DIP * 2.0 = 1600px > 1400px workArea) must clamp to <= 700 DIP!
    REQUIRE(mgr.updateBounds(created.id, RectI{4000, 100, 500, 800}));
    CHECK(mgr.clampAllNotesToDisplay(hiDpi) == 1);
    const NoteModel* clamped = mgr.findActive(created.id);
    REQUIRE(clamped != nullptr);
    CHECK(clamped->bounds.x >= 0);
    CHECK(clamped->bounds.x < 2560);
    CHECK(clamped->bounds.height <= 700);

    // P1-8 regression: mixed-DPI seam (origin on 100% left monitor, >50% overlapping 200% primary)
    // must NOT halve DIP width/height when clamping!
    DisplayLayout mixedSeam;
    mixedSeam.monitors = {
        MonitorInfo{"LEFT_100", RectI{-1920, 0, 1920, 1040}, RectI{-1920, 0, 1920, 1080}, 1.0f, false},
        MonitorInfo{"PRIMARY_200", RectI{0, 0, 2560, 1400}, RectI{0, 0, 2560, 1440}, 2.0f, true},
    };
    const RectI seamClamped = mixedSeam.clampNoteBounds(
        RectI{-50, 100, 300, 280},
        {limits::kMinNoteWidthDip, limits::kMinNoteHeightDip},
        {limits::kMaxNoteWidthDip, limits::kMaxNoteHeightDip});
    CHECK(seamClamped.width == 300);
    CHECK(seamClamped.height == 280);
}

TEST_CASE("StartupProfiler records deterministic milestones and summary", "[app]") {
    REQUIRE_FALSE(runtimeVersion().empty());
    FakeClock clock(100);
    StartupProfiler profiler(clock);

    clock.advanceMs(12);
    profiler.mark("storage_loaded");
    clock.advanceMs(25);
    profiler.mark("first_frame");

    REQUIRE(profiler.elapsedMs("storage_loaded") == 12);
    REQUIRE(profiler.elapsedMs("first_frame") == 37);
    REQUIRE(profiler.totalElapsedMs() == 37);
    REQUIRE_FALSE(profiler.elapsedMs("missing").has_value());

    const std::string summary = profiler.formatSummary();
    REQUIRE(summary.find("startup_total_ms=37") != std::string::npos);
    REQUIRE(summary.find("storage_loaded=12ms") != std::string::npos);
    REQUIRE(summary.find("first_frame=37ms") != std::string::npos);
}
