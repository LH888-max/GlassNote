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
#include "storage/archive_store.h"
#include "storage/cached_preferences.h"
#include "storage/data_paths.h"
#include "storage/file_ops.h"
#include "storage/note_repository.h"
#include "tray/tray_module.h"
#include "win32/platform_module.h"
#include "win32/process_metrics.h"
#include "win32/screen_bounds.h"
#include "win32/system_prefs_observer.h"

#include <algorithm>
#include <cstdio>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

struct LaunchOptions {
    bool profileStartup = false;
    bool exitAfterFirstFrame = false;
    bool preferHardwareD3D = false;
    bool forceSolidTier3 = false;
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
        } else if (arg == "--solid") {
            opts.forceSolidTier3 = true;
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

    // 1. Storage & Headless App Core
    gn::storage::LocalFileOps fileOps;
    const gn::storage::DataPaths paths = gn::storage::resolveDataPaths();
    gn::storage::CachedPreferences prefs(paths.settingsFile, fileOps);
    (void)prefs.load();
    gn::app::PreferencesBus prefsBus(prefs);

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
            "• 双击顶部置顶 · Esc 逐级关闭弹层/失焦",
            &displays);
    }

    // 2. Shared Single GPU Device Hub (D3D11 + D2D1 + DWrite + DComp + HLSL)
    gn::gfx::D2DDeviceHub deviceHub;
    std::string err;
    if (!deviceHub.initialize({opts.preferHardwareD3D, false}, err)) {
        std::fprintf(stderr, "GlassNote GPU init failed: %s\n", err.c_str());
        return 2;
    }
    profiler.mark("gpu_hub_ready");

    // 3. Multi-Note Floating Host Collection (sharing single D2DDeviceHub)
    gn::platform::SystemPrefsObserver sysPrefs;
    std::vector<std::unique_ptr<gn::shell::NoteWindowHost>> hosts;
    std::vector<std::unique_ptr<gn::shell::NoteWindowHost>> retiredHosts;
    std::string taskbarOwnerId;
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

    auto drainRetiredHosts = [&]() {
        if (retiredHosts.empty()) return;
        for (auto& h : retiredHosts) {
            h->destroy();
        }
        retiredHosts.clear();
    };

    auto spawnHostForNote = [&](const std::string& id, bool activate) -> bool {
        const auto freshDisplays = screenBounds.queryDisplayLayout();
        const bool isTaskbarOwner = hosts.empty();
        hosts.push_back(std::make_unique<gn::shell::NoteWindowHost>(id, services));
        std::string winErr;
        if (!hosts.back()->createAndShow(freshDisplays, isTaskbarOwner, activate, winErr)) {
            hosts.pop_back();
            std::fprintf(stderr, "GlassNote window create failed: %s\n", winErr.c_str());
            return false;
        }
        if (isTaskbarOwner) {
            taskbarOwnerId = id;
        }
        return true;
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
        if (hosts.empty()) {
            (void)noteManager.flushNow();
            gn::gfx::GlassEventLoop::postQuit(0);
        }
    };

    services.onCreateNewNoteRequested = [&]() {
        const auto freshDisplays = screenBounds.queryDisplayLayout();
        const auto created = noteManager.createNote("GlassNote", "", &freshDisplays);
        (void)spawnHostForNote(created.id, true);
    };
    services.onArchiveRequested = [&](std::string_view noteId) {
        const std::string idCopy(noteId);
        std::string archiveErr;
        if (!noteManager.archiveNote(idCopy, archiveErr)) {
            return;
        }
        retireHostById(idCopy);
        if (!hosts.empty()) {
            hosts.front()->showToast("已移入归档箱");
        }
    };
    services.onCloseRequested = [&](std::string_view noteId) {
        const std::string idCopy(noteId);
        retireHostById(idCopy);
    };
    services.onGlobalSettingsChanged = [&]() {
        for (auto& host : hosts) {
            host->handleSystemPrefsChanged();
        }
    };
    services.onFirstFramePresented = [&](gn::gfx::GlassNoteWindow& win) {
        if (firstFrameLogged) return;
        firstFrameLogged = true;
        profiler.mark("first_frame");
        if (opts.profileStartup) {
            const auto metrics = gn::platform::queryCurrentProcessMetrics();
            std::printf(
                "%s\n"
                "metrics: private_mib=%.2f working_set_mib=%.2f gdi=%u user=%u handles=%u "
                "frame_ms=%.3f timers=%u tier=%s host_backdrop=%d dpi=%.2f windows=%zu\n",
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
                win.dpiScale(),
                hosts.size());
            std::fflush(stdout);
        }
        if (opts.exitAfterFirstFrame) {
            (void)noteManager.flushNow();
            gn::gfx::GlassEventLoop::postQuit(0);
        }
    };

    const auto initialSnapshot = noteManager.activeNotes();
    for (size_t i = 0; i < initialSnapshot.size(); ++i) {
        const bool activate = (i == 0) && !opts.exitAfterFirstFrame;
        if (!spawnHostForNote(initialSnapshot[i].id, activate)) {
            return 3;
        }
        if (opts.exitAfterFirstFrame && firstFrameLogged) {
            break;
        }
    }
    profiler.mark("window_created");

    const int exitCode = gn::gfx::GlassEventLoop::run(drainRetiredHosts);
    for (auto& host : hosts) host->destroy();
    drainRetiredHosts();
    hosts.clear();
    (void)noteManager.flushNow();
    deviceHub.shutdown();
    return exitCode;
}
