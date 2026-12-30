#include "app/app_module.h"
#include "app/note_manager.h"
#include "app/preferences_bus.h"
#include "app/startup_profiler.h"
#include "dock/dock_module.h"
#include "domain/clock.h"
#include "glass_gfx/d2d_device_hub.h"
#include "glass_gfx/glass_window.h"
#include "note/note_module.h"
#include "panels/panels_module.h"
#include "shell/note_window_host.h"
#include "shell/panel_window_hosts.h"
#include "storage/archive_store.h"
#include "storage/cached_preferences.h"
#include "storage/data_paths.h"
#include "storage/file_ops.h"
#include "storage/note_repository.h"
#include "tray/tray_module.h"
#include "win32/global_hotkey.h"
#include "win32/platform_module.h"
#include "win32/process_metrics.h"
#include "win32/screen_bounds.h"
#include "win32/single_instance_ipc.h"
#include "win32/startup_registry.h"
#include "win32/system_prefs_observer.h"
#include "win32/tray_icon_host.h"

#include <algorithm>
#include <cstdio>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr uint32_t kHotkeyIdNewNote = 1u;
constexpr uint32_t kHotkeyIdToggleShow = 2u;

struct LaunchOptions {
    bool profileStartup = false;
    bool exitAfterFirstFrame = false;
    // Keep WARP default for the tiny static swapchain (~6.6 MiB vs ~67 MiB with GPU UMD);
    // DWM still runs HostBackdropBrush blur + saturation 100% on the hardware GPU.
    bool preferHardwareD3D = false;
    bool forceSolidTier3 = false;
    bool silentStart = false;
};

LaunchOptions parseArgs(int argc, char** argv) {
    LaunchOptions opts{};
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--profile-startup") {
            opts.profileStartup = true;
        } else if (arg == "--exit-after-first-frame") {
            opts.exitAfterFirstFrame = true;
        } else if (arg == "--hw-d3d") {
            opts.preferHardwareD3D = true;
        } else if (arg == "--warp") {
            opts.preferHardwareD3D = false;
        } else if (arg == "--solid") {
            opts.forceSolidTier3 = true;
        } else if (arg == "--silent" || arg == "--minimized") {
            opts.silentStart = true;
        }
    }
    return opts;
}

const char* tierName(gn::gfx::BackdropTier tier) noexcept {
    switch (tier) {
        case gn::gfx::BackdropTier::DirectComposition: return "DirectComposition";
        case gn::gfx::BackdropTier::FrostedFallback: return "FrostedFallback";
        case gn::gfx::BackdropTier::HighContrastSolid: return "HighContrastSolid";
    }
    return "Unknown";
}

} // namespace

int main(int argc, char** argv) {
    const LaunchOptions opts = parseArgs(argc, argv);

    gn::domain::SystemClock clock;
    gn::app::StartupProfiler profiler(clock);
    profiler.mark("entry");

    if (gn::app::runtimeVersion().empty()
        || !gn::platform::isPlatformSupported()
        || !gn::ui::note::isNoteModuleLinked()
        || !gn::ui::dock::isDockModuleLinked()
        || !gn::ui::tray::isTrayModuleLinked()
        || !gn::ui::panels::isPanelsModuleLinked()) {
        return 1;
    }

    // 1. Storage, Single-Instance IPC & Headless App Core
    gn::storage::LocalFileOps fileOps;
    const gn::storage::DataPaths paths = gn::storage::resolveDataPaths();

    // Declare callback BEFORE singleInstance so stack unwinding never leaves a dangling reference.
    std::function<void()> onWakeFromSecondary;
    gn::platform::SingleInstanceIpc singleInstance;
    {
        std::string ipcErr;
        const std::string channelKey = gn::platform::computeInstanceChannelKey(
            paths.rootDir.string());
        const auto role = singleInstance.acquireOrNotifyPrimary(
            channelKey,
            "wake",
            [&onWakeFromSecondary](std::string_view) {
                if (onWakeFromSecondary) {
                    onWakeFromSecondary();
                }
            },
            ipcErr);
        if (role == gn::platform::SingleInstanceRole::SecondaryNotified) {
            return 0;
        }
    }

    gn::storage::CachedPreferences prefs(paths.settingsFile, fileOps);
    (void)prefs.load();
    gn::app::PreferencesBus prefsBus(prefs);

    gn::platform::Win32RegistryRunStore registryStore;
    gn::platform::StartupRegistration startupReg(registryStore);
    auto syncStartupPrefFromRegistry = [&]() {
        bool regEnabled = false;
        std::string regErr;
        if (startupReg.isEnabled(regEnabled, regErr) && regEnabled != prefs.get().launchAtStartup) {
            std::string saveErr;
            (void)prefsBus.mutate(
                [regEnabled](gn::domain::AppSettings& s) { s.launchAtStartup = regEnabled; },
                saveErr);
        }
    };
    if (!opts.exitAfterFirstFrame) {
        syncStartupPrefFromRegistry();
    }

    gn::storage::JsonNoteRepository noteRepo(paths.notesFile, fileOps);
    gn::storage::JsonArchiveStore archiveStore(paths.archiveFile, fileOps);
    gn::app::NoteManager noteManager(noteRepo, archiveStore, prefs, clock);

    gn::platform::ScreenBounds screenBounds;
    const gn::domain::DisplayLayout displays = screenBounds.queryDisplayLayout();
    (void)noteManager.load(&displays);
    profiler.mark("core_loaded");

    if (noteManager.activeNotes().empty()) {
        (void)noteManager.createNote(
            "GlassNote",
            "欢迎使用 GlassNote 液态玻璃便签\r\n"
            "• 悬停 120ms 浮现顶部控制胶囊（配色/透明/字体/清单/贴边/归档）\r\n"
            "• 拖近屏边缘 ≤16px 自动弹簧收起为 7px 色光胶囊\r\n"
            "• 全局快捷键 Alt+N 新建 · Alt+S 显隐 · 右键托盘开归档箱与设置",
            &displays);
    }

    // 2. Shared Single GPU Device Hub (D3D11 + D2D1 + DWrite + DComp + HLSL)
    gn::gfx::D2DDeviceHub deviceHub;
    std::string err;
    if (!deviceHub.initialize({opts.preferHardwareD3D, false}, err)) {
        std::fprintf(stderr, "GlassNote GPU init failed: %s\n", err.c_str());
        singleInstance.release();
        return 2;
    }
    profiler.mark("gpu_hub_ready");

    // 3. Multi-Note Floating Hosts + Lazy Panel Hosts + Tray + Global Hotkeys
    gn::platform::SystemPrefsObserver sysPrefs;
    gn::platform::GlobalHotkeyHost hotkeyHost;
    gn::platform::TrayIconHost trayIconHost;
    gn::ui::panels::HotkeyDisplayStatus hotkeyStatus{};

    std::vector<std::unique_ptr<gn::shell::NoteWindowHost>> hosts;
    std::vector<std::unique_ptr<gn::shell::NoteWindowHost>> retiredHosts;
    std::string taskbarOwnerId;
    bool allNotesVisible = !opts.silentStart;
    bool firstFrameLogged = false;

    gn::shell::ShellHostServices services{};
    services.clock = &clock;
    services.noteManager = &noteManager;
    services.prefs = &prefs;
    services.prefsBus = &prefsBus;
    services.sysPrefs = &sysPrefs;
    services.screenBounds = &screenBounds;
    services.deviceHub = &deviceHub;
    services.forceSolidTier3 = opts.forceSolidTier3;
    services.exitAfterFirstFrame = opts.exitAfterFirstFrame;

    std::unique_ptr<gn::shell::PanelHostsManager> panelHosts;

    auto drainDeferredCleanups = [&]() {
        if (!retiredHosts.empty()) {
            for (auto& h : retiredHosts) {
                h->destroy();
            }
            retiredHosts.clear();
        }
        if (panelHosts) {
            panelHosts->drainPendingDestroys();
        }
    };

    auto spawnHostForNote = [&](const std::string& id, bool showNow, bool activate) -> bool {
        const auto freshDisplays = screenBounds.queryDisplayLayout();
        const bool isTaskbarOwner = hosts.empty();
        hosts.push_back(std::make_unique<gn::shell::NoteWindowHost>(id, services));
        std::string winErr;
        if (!hosts.back()->createAndShow(freshDisplays, isTaskbarOwner, showNow, activate, winErr)) {
            hosts.pop_back();
            std::fprintf(stderr, "GlassNote window create failed: %s\n", winErr.c_str());
            return false;
        }
        if (isTaskbarOwner) {
            taskbarOwnerId = id;
        }
        return true;
    };

    auto showAllNotes = [&](bool activateFirst) {
        // Reconcile any active notes without a host (e.g. previously closed via Alt+F4) instead of duplicating.
        const auto activeSnapshot = noteManager.activeNotes();
        if (activeSnapshot.empty()) {
            const auto freshDisplays = screenBounds.queryDisplayLayout();
            const auto created = noteManager.createNote("GlassNote", "", &freshDisplays);
            (void)spawnHostForNote(created.id, true, activateFirst);
            allNotesVisible = !hosts.empty();
            return;
        }
        for (const auto& note : activeSnapshot) {
            const bool alreadyHosted = std::any_of(hosts.begin(), hosts.end(),
                [&](const auto& h) { return h->noteId() == note.id; });
            if (!alreadyHosted) {
                (void)spawnHostForNote(note.id, false, false);
            }
        }
        bool activatedAny = false;
        for (auto& host : hosts) {
            const bool shouldActivate = activateFirst && !activatedAny && !host->isCapsuleVisualMode();
            host->window().show(shouldActivate);
            if (shouldActivate) {
                activatedAny = true;
            }
        }
        allNotesVisible = !hosts.empty();
    };

    auto hideAllNotes = [&]() {
        for (auto& h : hosts) {
            h->window().hide();
        }
        allNotesVisible = false;
    };

    auto toggleShowAllNotes = [&]() {
        if (allNotesVisible && !hosts.empty()) {
            hideAllNotes();
        } else {
            showAllNotes(true);
        }
    };

    auto createAndShowNewNote = [&]() {
        if (!allNotesVisible) {
            showAllNotes(false);
        }
        const auto freshDisplays = screenBounds.queryDisplayLayout();
        const auto created = noteManager.createNote("GlassNote", "", &freshDisplays);
        (void)spawnHostForNote(created.id, true, true);
    };

    auto retireHostById = [&](std::string_view noteId) {
        const std::string idCopy(noteId);
        auto it = std::find_if(hosts.begin(), hosts.end(),
            [&idCopy](const auto& h) { return h->noteId() == idCopy; });
        if (it != hosts.end()) {
            (*it)->window().cancelOneShot();
            (*it)->window().stopAnimationLoop();
            (*it)->window().hide();
            retiredHosts.push_back(std::move(*it));
            hosts.erase(it);
        }
        if (!hosts.empty() && taskbarOwnerId == idCopy) {
            taskbarOwnerId = hosts.front()->noteId();
            hosts.front()->window().setShowInTaskbar(true);
        }
        if (hosts.empty() && !trayIconHost.isCreated()) {
            (void)noteManager.flushNow();
            gn::gfx::GlassEventLoop::postQuit(0);
        }
    };

    auto refreshAllVisuals = [&]() {
        for (auto& host : hosts) {
            host->handleSystemPrefsChanged();
        }
        if (panelHosts) {
            panelHosts->refreshAllStyles(hotkeyStatus);
        }
    };

    auto rebindGlobalHotkeys = [&]() {
        const auto& s = prefs.get();
        hotkeyStatus = {};
        std::string hkErr;
        hotkeyStatus.newNoteRegistered = hotkeyHost.registerHotkey(
            kHotkeyIdNewNote, s.hotkeyNewNote, createAndShowNewNote, hkErr);
        hotkeyStatus.newNoteError = hkErr;

        hkErr.clear();
        hotkeyStatus.toggleShowRegistered = hotkeyHost.registerHotkey(
            kHotkeyIdToggleShow, s.hotkeyToggleShow, toggleShowAllNotes, hkErr);
        hotkeyStatus.toggleShowError = hkErr;
    };

    onWakeFromSecondary = [&]() { showAllNotes(true); };

    services.onCreateNewNoteRequested = createAndShowNewNote;
    services.onArchiveRequested = [&](std::string_view noteId) {
        const std::string idCopy(noteId);
        std::string archiveErr;
        if (!noteManager.archiveNote(idCopy, archiveErr)) {
            return;
        }
        retireHostById(idCopy);
        if (panelHosts) {
            panelHosts->refreshArchiveData();
        }
        if (!hosts.empty()) {
            hosts.front()->showToast("已移入归档箱");
        }
    };
    services.onCloseRequested = [&](std::string_view noteId) {
        const std::string idCopy(noteId);
        retireHostById(idCopy);
    };
    services.onGlobalSettingsChanged = refreshAllVisuals;
    services.onFirstFramePresented = [&](gn::gfx::GlassNoteWindow& win) {
        if (firstFrameLogged) return;
        firstFrameLogged = true;
        profiler.mark("first_frame");
        if (opts.profileStartup) {
            const auto metrics = gn::platform::queryCurrentProcessMetrics();
            std::printf(
                "%s\n"
                "metrics: private_mib=%.2f working_set_mib=%.2f gdi=%u user=%u handles=%u "
                "frame_ms=%.3f timers=%u tier=%s host_backdrop=%d blur_active=%d d3d_hw=%d "
                "dpi=%.2f windows=%zu backdrop_diag=%s\n",
                profiler.formatSummary().c_str(),
                metrics.privateMiB(),
                metrics.workingSetMiB(),
                metrics.gdiObjects,
                metrics.userObjects,
                metrics.handleCount,
                win.lastFrameDurationMs(),
                win.activeTimerCount(),
                tierName(win.activeTier()),
                win.isUsingHostBackdrop() ? 1 : 0,
                win.hasActiveBlurEffect() ? 1 : 0,
                deviceHub.isWarp() ? 0 : 1,
                win.dpiScale(),
                hosts.size(),
                win.backdropDiagnostic().c_str());
            std::fflush(stdout);
        }
        if (opts.exitAfterFirstFrame) {
            (void)noteManager.flushNow();
            gn::gfx::GlassEventLoop::postQuit(0);
        }
    };

    // Panel Hosts Manager (lazy Archive Box, Settings Panel, and Liquid Glass Tray Menu)
    gn::shell::PanelHostCallbacks panelCb{};
    panelCb.onTrayAction = [&](gn::ui::tray::TrayAction action) {
        switch (action) {
            case gn::ui::tray::TrayAction::None:
                break;
            case gn::ui::tray::TrayAction::NewNote:
                createAndShowNewNote();
                break;
            case gn::ui::tray::TrayAction::ToggleShowAll:
                toggleShowAllNotes();
                break;
            case gn::ui::tray::TrayAction::OpenArchive:
                if (panelHosts) panelHosts->openOrFocusArchive();
                break;
            case gn::ui::tray::TrayAction::OpenSettings:
                syncStartupPrefFromRegistry();
                if (panelHosts) panelHosts->openOrFocusSettings(hotkeyStatus);
                break;
            case gn::ui::tray::TrayAction::ExitApp:
                (void)noteManager.flushNow();
                gn::gfx::GlassEventLoop::postQuit(0);
                break;
        }
    };
    panelCb.onRestoreArchivedNote = [&](std::string_view noteId) {
        const auto freshDisplays = screenBounds.queryDisplayLayout();
        std::string restoreErr;
        if (noteManager.restoreNote(noteId, restoreErr, &freshDisplays)) {
            if (spawnHostForNote(std::string(noteId), true, true) && !hosts.empty()) {
                allNotesVisible = true;
                hosts.back()->showToast("已恢复便签");
            }
        }
    };
    panelCb.onPermanentlyRemoveArchivedNote = [&](std::string_view noteId) {
        std::string purgeErr;
        (void)noteManager.permanentlyDeleteArchived(noteId, true, purgeErr);
    };
    panelCb.onApplySettings = [&](gn::domain::AppSettings nextSettings) -> bool {
        const bool prevStartup = prefs.get().launchAtStartup;
        const bool desiredStartup = nextSettings.launchAtStartup;
        if (desiredStartup != prevStartup) {
            std::string regErr;
            if (!startupReg.setEnabled(desiredStartup, {}, regErr)) {
                return false;
            }
        }
        std::string saveErr;
        gn::domain::SettingsChangeMask changed = gn::domain::SettingsChangeMask::None;
        if (!prefsBus.apply(std::move(nextSettings), saveErr, &changed)) {
            if (desiredStartup != prevStartup) {
                std::string rollbackErr;
                (void)startupReg.setEnabled(prevStartup, {}, rollbackErr);
            }
            return false;
        }
        return true;
    };
    panelCb.onSessionEnding = [&]() { (void)noteManager.flushNow(); };
    panelCb.onSystemPrefsChanged = [&]() {
        (void)sysPrefs.refresh();
        refreshAllVisuals();
    };

    panelHosts = std::make_unique<gn::shell::PanelHostsManager>(
        noteManager, prefs, sysPrefs, screenBounds, deviceHub, opts.forceSolidTier3, std::move(panelCb));

    // Fine-grained PreferencesBus subscriptions
    const auto prefVisualSub = prefsBus.subscribe(
        gn::domain::SettingsChangeMask::Theme
            | gn::domain::SettingsChangeMask::DefaultTint
            | gn::domain::SettingsChangeMask::DefaultFont
            | gn::domain::SettingsChangeMask::Opacity
            | gn::domain::SettingsChangeMask::Dock
            | gn::domain::SettingsChangeMask::Behavior,
        [&](gn::domain::SettingsChangeMask, const gn::domain::AppSettings&) {
            refreshAllVisuals();
        });
    const auto prefHotkeySub = prefsBus.subscribe(
        gn::domain::SettingsChangeMask::Hotkeys,
        [&](gn::domain::SettingsChangeMask, const gn::domain::AppSettings&) {
            rebindGlobalHotkeys();
            if (panelHosts) {
                panelHosts->refreshAllStyles(hotkeyStatus);
            }
        });
    (void)prefVisualSub;
    (void)prefHotkeySub;

    // Register global hotkeys & system tray icon (graceful degradation if headless/CI session)
    rebindGlobalHotkeys();
    {
        gn::platform::TrayIconCallbacks trayCb{};
        trayCb.onLeftClick = toggleShowAllNotes;
        trayCb.onDoubleClick = createAndShowNewNote;
        trayCb.onRightClick = [&](gn::domain::PointI screenPx) {
            if (!panelHosts) return;
            gn::ui::tray::TrayMenuState st{};
            st.allNotesVisible = allNotesVisible && !hosts.empty();
            st.archivedCount = noteManager.archivedNotes().size();
            st.hotkeyNewNote = prefs.get().hotkeyNewNote;
            st.hotkeyToggleShow = prefs.get().hotkeyToggleShow;
            panelHosts->openTrayMenu(screenPx, st);
        };
        trayCb.onSessionEnding = [&]() { (void)noteManager.flushNow(); };
        trayCb.onSessionEnded = [&]() {
            (void)noteManager.flushNow();
            gn::gfx::GlassEventLoop::postQuit(0);
        };
        trayCb.onSystemPrefsChanged = [&]() {
            (void)sysPrefs.refresh();
            refreshAllVisuals();
        };
        trayCb.onDisplayChanged = [&]() {
            const auto freshDisplays = screenBounds.queryDisplayLayout();
            for (auto& host : hosts) {
                host->handleDisplayChanged(freshDisplays);
            }
        };
        std::string trayErr;
        (void)trayIconHost.create("GlassNote 液态玻璃便签", std::move(trayCb), trayErr);
    }

    const bool showOnLaunch = !opts.silentStart || !trayIconHost.isCreated();
    allNotesVisible = showOnLaunch;
    const auto initialSnapshot = noteManager.activeNotes();
    for (size_t i = 0; i < initialSnapshot.size(); ++i) {
        const bool activate = showOnLaunch && (i == 0) && !opts.exitAfterFirstFrame;
        if (!spawnHostForNote(initialSnapshot[i].id, showOnLaunch, activate)) {
            trayIconHost.destroy();
            hotkeyHost.shutdown();
            singleInstance.release();
            return 3;
        }
        if (opts.exitAfterFirstFrame && firstFrameLogged) {
            break;
        }
    }
    profiler.mark("window_created");

    const int exitCode = gn::gfx::GlassEventLoop::run(drainDeferredCleanups);
    trayIconHost.destroy();
    hotkeyHost.shutdown();
    if (panelHosts) {
        panelHosts->destroyAllNow();
        panelHosts.reset();
    }
    for (auto& host : hosts) host->destroy();
    drainDeferredCleanups();
    hosts.clear();
    (void)noteManager.flushNow();
    singleInstance.release();
    deviceHub.shutdown();
    return exitCode;
}
