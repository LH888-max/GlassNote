#include "app/app_module.h"
#include "app/note_manager.h"
#include "app/startup_profiler.h"
#include "dock/dock_module.h"
#include "domain/clock.h"
#include "glass_gfx/d2d_device_hub.h"
#include "glass_gfx/glass_window.h"
#include "kit/theme_tokens.h"
#include "note/note_module.h"
#include "panels/panels_module.h"
#include "shell/glass_style_adapter.h"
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
#include <functional>
#include <optional>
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

// Clamps every active note using DPI-aware physical+DIP bounds (never mixes DIP size with physical workArea).
size_t clampAllActiveNotesDpiAware(
    gn::app::NoteManager& noteManager,
    const gn::domain::DisplayLayout& displays) {
    if (displays.empty()) {
        return 0;
    }
    std::vector<gn::domain::NoteModel> snapshot = noteManager.activeNotes();
    size_t clampedCount = 0;
    for (auto& note : snapshot) {
        if (gn::platform::ScreenBounds::clampNoteBoundsToDisplay(note, displays)) {
            if (noteManager.updateBounds(note.id, note.bounds)) {
                ++clampedCount;
            }
        }
    }
    return clampedCount;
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

    gn::storage::JsonNoteRepository noteRepo(paths.notesFile, fileOps);
    gn::storage::JsonArchiveStore archiveStore(paths.archiveFile, fileOps);
    gn::app::NoteManager noteManager(noteRepo, archiveStore, prefs, clock);

    gn::platform::ScreenBounds screenBounds;
    const gn::domain::DisplayLayout displays = screenBounds.queryDisplayLayout();
    (void)noteManager.load(nullptr);
    (void)clampAllActiveNotesDpiAware(noteManager, displays);
    profiler.mark("core_loaded");

    std::string activeNoteId;
    if (noteManager.activeNotes().empty()) {
        auto welcome = noteManager.createNote(
            "GlassNote",
            "欢迎使用 GlassNote 液态玻璃便签\r\n"
            "• 拖动顶部即可原生零抖动移动\r\n"
            "• 双击顶部切换置顶状态\r\n"
            "• 支持中文拼音 IME、Emoji ✨ 与自动防抖保存",
            nullptr);
        if (const auto* primary = displays.primaryMonitor(); primary != nullptr) {
            const int32_t offsetPx = gn::platform::ScreenBounds::dipToPx(
                static_cast<float>(gn::domain::limits::kDefaultNoteOriginDip), primary->dpiScale);
            welcome.bounds.x = primary->workArea.left() + offsetPx;
            welcome.bounds.y = primary->workArea.top() + offsetPx;
            (void)gn::platform::ScreenBounds::clampNoteBoundsToDisplay(welcome, displays);
            (void)noteManager.updateBounds(welcome.id, welcome.bounds);
        }
        activeNoteId = welcome.id;
    } else {
        activeNoteId = noteManager.activeNotes().front().id;
    }

    // 2. Shared Single GPU Device Hub (D3D11 + D2D1 + DWrite + DComp + HLSL)
    gn::gfx::D2DDeviceHub deviceHub;
    std::string err;
    if (!deviceHub.initialize({opts.preferHardwareD3D, false}, err)) {
        std::fprintf(stderr, "GlassNote GPU init failed: %s\n", err.c_str());
        return 2;
    }
    profiler.mark("gpu_hub_ready");

    // 3. System Theme / Accessibility Preferences & Optical Style
    gn::platform::SystemPrefsObserver sysPrefs;
    const auto computeOpacity = [&](bool active) -> float {
        const auto* note = noteManager.findActive(activeNoteId);
        const auto& settings = prefs.get();
        if (note == nullptr) {
            return settings.activeOpacity;
        }
        return (active || !settings.fadeWhenInactive)
            ? gn::domain::effectiveActiveOpacity(*note, settings)
            : gn::domain::effectiveInactiveOpacity(*note, settings);
    };

    const auto computeStyle = [&](bool active, std::optional<gn::gfx::BackdropTier> tierOverride = std::nullopt)
        -> gn::gfx::GlassSurfaceStyle {
        const auto* note = noteManager.findActive(activeNoteId);
        const auto& settings = prefs.get();
        const auto& sys = sysPrefs.current();

        const bool dark = gn::platform::resolveEffectiveDarkMode(settings.themeMode, sys);
        const bool reduceTrans = gn::platform::resolveEffectiveReduceTransparency(
            settings.reduceTransparencyOverride, sys);
        const auto caps = deviceHub.capabilities();
        const auto tier = tierOverride.value_or(gn::gfx::resolveBackdropTier(
            caps.directComposition || caps.hostBackdropBrush,
            caps.hostBackdropBrush,
            reduceTrans,
            sys.highContrastEnabled,
            opts.forceSolidTier3));

        const gn::ui::kit::ThemeTokens tokens = gn::ui::kit::defaultThemeTokens(dark);
        const gn::domain::NoteTint tint = note != nullptr ? note->tint : settings.defaultTint;
        return gn::shell::makeGlassSurfaceStyle(tokens, tint, tier, computeOpacity(active));
    };

    const auto* initialNote = noteManager.findActive(activeNoteId);
    gn::gfx::GlassWindowConfig winCfg{};
    winCfg.windowTitle = "GlassNote";
    winCfg.alwaysOnTop = initialNote != nullptr && initialNote->alwaysOnTop;
    winCfg.showInTaskbar = true;
    winCfg.initialPhysicalBounds = (initialNote != nullptr)
        ? gn::platform::ScreenBounds::computeInitialPhysicalBounds(*initialNote, displays)
        : gn::domain::RectI{
              gn::domain::limits::kDefaultNoteOriginDip,
              gn::domain::limits::kDefaultNoteOriginDip,
              gn::domain::limits::kDefaultNoteWidthDip,
              gn::domain::limits::kDefaultNoteHeightDip};

    gn::gfx::GlassNoteWindow window;
    std::function<void()> scheduleSaveIfNeeded;
    scheduleSaveIfNeeded = [&]() {
        if (const auto dueMs = noteManager.nextSaveDueInMs()) {
            // Pad by Win32 timer resolution (+16ms) and always re-check after tick() for early wakeups / retries.
            const uint32_t delayMs = static_cast<uint32_t>(std::min<uint64_t>(*dueMs + 16u, 60000u));
            window.scheduleOneShot(delayMs, [&]() {
                (void)noteManager.tick();
                scheduleSaveIfNeeded();
            });
        }
    };

    bool windowFocused = !opts.exitAfterFirstFrame;
    bool windowHovering = false;
    const auto refreshVisualStyle = [&]() {
        const auto desiredStyle = computeStyle(windowFocused || windowHovering);
        window.setStyle(desiredStyle);
        if (window.activeTier() != desiredStyle.tier) {
            window.setStyle(computeStyle(windowFocused || windowHovering, window.activeTier()));
        }
    };
    const auto refreshVisualOpacity = [&]() {
        window.setOpacity(computeOpacity(windowFocused || windowHovering));
    };

    gn::gfx::GlassWindowCallbacks callbacks{};
    callbacks.onTextChanged = [&](std::string_view utf8) {
        if (noteManager.updateContent(activeNoteId, std::string(utf8))) {
            scheduleSaveIfNeeded();
        }
    };
    callbacks.onBoundsChanged = [&](gn::domain::RectI physBounds, float dpiScale) {
        const auto dipSize = gn::platform::ScreenBounds::physicalSizeToDip(
            {physBounds.width, physBounds.height}, dpiScale);
        if (noteManager.updateBounds(activeNoteId, {physBounds.x, physBounds.y, dipSize.width, dipSize.height})) {
            scheduleSaveIfNeeded();
        }
    };
    callbacks.onFocusChanged = [&](bool focused) {
        windowFocused = focused;
        refreshVisualOpacity();
    };
    callbacks.onHoverChanged = [&](bool hovering) {
        windowHovering = hovering;
        refreshVisualOpacity();
    };
    callbacks.onTopBarDoubleClicked = [&]() {
        if (const auto* note = noteManager.findActive(activeNoteId)) {
            const bool nextTop = !note->alwaysOnTop;
            if (noteManager.updateAlwaysOnTop(activeNoteId, nextTop)) {
                window.setAlwaysOnTop(nextTop);
                scheduleSaveIfNeeded();
            }
        }
    };
    callbacks.onSystemPrefsChanged = [&]() {
        if (sysPrefs.refresh()) {
            refreshVisualStyle();
        }
    };
    callbacks.onDisplayChanged = [&]() {
        const auto freshDisplays = screenBounds.queryDisplayLayout();
        if (clampAllActiveNotesDpiAware(noteManager, freshDisplays) > 0) {
            if (const auto* note = noteManager.findActive(activeNoteId)) {
                window.setBoundsPhysical(
                    gn::platform::ScreenBounds::computeInitialPhysicalBounds(*note, freshDisplays));
            }
            scheduleSaveIfNeeded();
        }
    };
    callbacks.onSessionEnding = [&]() {
        (void)noteManager.flushNow();
    };
    callbacks.onCloseRequested = [&]() {
        window.cancelOneShot();
        (void)noteManager.flushNow();
        gn::gfx::GlassEventLoop::postQuit(0);
    };
    callbacks.onFirstFramePresented = [&]() {
        profiler.mark("first_frame");
        if (opts.profileStartup) {
            const auto metrics = gn::platform::queryCurrentProcessMetrics();
            std::printf(
                "%s\n"
                "metrics: private_mib=%.2f working_set_mib=%.2f gdi=%u user=%u handles=%u "
                "frame_ms=%.3f timers=%u tier=%s host_backdrop=%d dpi=%.2f\n",
                profiler.formatSummary().c_str(),
                metrics.privateMiB(),
                metrics.workingSetMiB(),
                metrics.gdiObjects,
                metrics.userObjects,
                metrics.handleCount,
                window.lastFrameDurationMs(),
                window.activeTimerCount(),
                tierName(window.activeTier()),
                window.isUsingHostBackdrop() ? 1 : 0,
                window.dpiScale());
            std::fflush(stdout);
        }
        if (opts.exitAfterFirstFrame) {
            window.cancelOneShot();
            (void)noteManager.flushNow();
            gn::gfx::GlassEventLoop::postQuit(0);
        }
    };

    const auto initialStyle = computeStyle(windowFocused);
    if (!window.create(deviceHub, winCfg, initialStyle, std::move(callbacks), err)) {
        std::fprintf(stderr, "GlassNote window create failed: %s\n", err.c_str());
        return 3;
    }
    if (window.activeTier() != initialStyle.tier) {
        window.setStyle(computeStyle(windowFocused, window.activeTier()));
    }
    profiler.mark("window_created");

    if (auto* surface = window.textSurface(); surface != nullptr && initialNote != nullptr) {
        surface->setFont(gn::domain::effectiveFont(*initialNote, prefs.get()));
        surface->setTextUtf8(initialNote->content);
    }

    // Persist newly created welcome note or startup display-clamped bounds via debounced save.
    if (!opts.exitAfterFirstFrame) {
        scheduleSaveIfNeeded();
    }

    window.show(!opts.exitAfterFirstFrame);
    const int exitCode = gn::gfx::GlassEventLoop::run();
    window.destroy();
    (void)noteManager.flushNow();
    deviceHub.shutdown();
    return exitCode;
}
