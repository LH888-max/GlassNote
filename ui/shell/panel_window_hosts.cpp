#include "shell/panel_window_hosts.h"

#include "shell/glass_style_adapter.h"

#include <algorithm>
#include <cstdio>

namespace gn::shell {

PanelHostsManager::PanelHostsManager(
    app::NoteManager& noteManager,
    storage::CachedPreferences& prefs,
    platform::SystemPrefsObserver& sysPrefs,
    platform::ScreenBounds& screenBounds,
    gfx::D2DDeviceHub& deviceHub,
    bool forceSolidTier3,
    PanelHostCallbacks callbacks)
    : noteManager_(noteManager)
    , prefs_(prefs)
    , sysPrefs_(sysPrefs)
    , screenBounds_(screenBounds)
    , deviceHub_(deviceHub)
    , forceSolidTier3_(forceSolidTier3)
    , callbacks_(std::move(callbacks)) {}

PanelHostsManager::~PanelHostsManager() {
    destroyAllNow();
}

ui::kit::ThemeTokens PanelHostsManager::currentTokens() const noexcept {
    const auto& s = prefs_.get();
    const bool dark = platform::resolveEffectiveDarkMode(s.themeMode, sysPrefs_.current());
    return ui::kit::defaultThemeTokens(dark);
}

gfx::GlassSurfaceStyle PanelHostsManager::makePanelStyle(
    float cornerRadiusDip,
    std::optional<gfx::BackdropTier> tierOverride) const noexcept {
    const auto& s = prefs_.get();
    const auto& sys = sysPrefs_.current();
    const auto tokens = currentTokens();
    const bool reduceTrans = platform::resolveEffectiveReduceTransparency(
        s.reduceTransparencyOverride, sys);
    const auto caps = deviceHub_.capabilities();
    const gfx::BackdropTier tier = tierOverride.has_value()
        ? *tierOverride
        : gfx::resolveBackdropTier(
            caps.directComposition || caps.hostBackdropBrush,
            caps.hostBackdropBrush,
            reduceTrans,
            sys.highContrastEnabled,
            forceSolidTier3_);
    auto style = makeGlassSurfaceStyle(tokens, domain::NoteTint::Frost, tier, 0.96f);
    style.cornerRadiusDip = cornerRadiusDip;
    return style;
}

domain::RectI PanelHostsManager::computeCenteredPhysicalRect(
    float widthDip, float heightDip) const noexcept {
    const auto displays = screenBounds_.queryDisplayLayout();
    const auto* mon = displays.primaryMonitor();
    const float dpi = (mon != nullptr) ? domain::sanitizeDpiScale(mon->dpiScale) : 1.0f;
    int32_t wPx = std::max<int32_t>(1, domain::dipToPx(widthDip, dpi));
    int32_t hPx = std::max<int32_t>(1, domain::dipToPx(heightDip, dpi));
    if (mon != nullptr && mon->workArea.isValid()) {
        const auto wa = mon->workArea;
        wPx = std::min(wPx, std::max<int32_t>(1, wa.width - 16));
        hPx = std::min(hPx, std::max<int32_t>(1, wa.height - 16));
        const int32_t x = wa.x + std::max<int32_t>(0, (wa.width - wPx) / 2);
        const int32_t y = wa.y + std::max<int32_t>(0, (wa.height - hPx) / 2);
        return {x, y, wPx, hPx};
    }
    return {120, 120, wPx, hPx};
}

void PanelHostsManager::openTrayMenu(
    domain::PointI anchorScreenPx, const ui::tray::TrayMenuState& state) {
    if (trayMenuWin_) {
        trayMenuWin_->destroy();
        trayMenuWin_.reset();
    }
    trayMenuPendingDestroy_ = false;
    trayMenuCtrl_.updateState(state);

    const auto displays = screenBounds_.queryDisplayLayout();
    const auto menuRect = trayMenuCtrl_.computeAnchoredPhysicalRect(anchorScreenPx, displays);
    const auto menuSize = trayMenuCtrl_.preferredSizeDip();
    const auto tokens = currentTokens();

    gfx::GlassWindowConfig cfg{};
    cfg.windowTitle = "GlassNote 托盘菜单";
    cfg.initialPhysicalBounds = menuRect;
    cfg.alwaysOnTop = true;
    cfg.showInTaskbar = false;
    cfg.enableRichEdit = false;
    cfg.topDragHeightDip = 0.0f;
    cfg.resizeBorderDip = 0.0f;
    cfg.minSizeDip = {static_cast<int32_t>(menuSize.width), static_cast<int32_t>(menuSize.height)};
    cfg.maxSizeDip = cfg.minSizeDip;

    auto handleTrayEvent = [this](const ui::tray::TrayMenuEvent& ev) {
        if (ev.visualDirty) {
            rebuildTrayMenuOverlay();
        }
        if (ev.dismissRequested) {
            scheduleDismissTrayMenu();
        }
        if (ev.action != ui::tray::TrayAction::None && callbacks_.onTrayAction) {
            callbacks_.onTrayAction(ev.action);
        }
    };

    gfx::GlassWindowCallbacks cb{};
    cb.onHitTestInteractive = [this](float x, float y) {
        return trayMenuCtrl_.hitTestInteractive({x, y});
    };
    cb.onPointerMove = [this, handleTrayEvent](float x, float y) {
        handleTrayEvent(trayMenuCtrl_.onPointerMove({x, y}));
        return true;
    };
    cb.onHoverChanged = [this, handleTrayEvent](bool hovering) {
        if (!hovering) {
            handleTrayEvent(trayMenuCtrl_.onPointerLeave());
        }
    };
    cb.onPointerDown = [this, handleTrayEvent](float x, float y) {
        handleTrayEvent(trayMenuCtrl_.onPointerDown({x, y}));
        return true;
    };
    cb.onPointerUp = [this, handleTrayEvent](float x, float y) {
        handleTrayEvent(trayMenuCtrl_.onPointerUp({x, y}));
        return true;
    };
    cb.onPointerCancel = [this, handleTrayEvent]() {
        handleTrayEvent(trayMenuCtrl_.onPointerCancel());
    };
    cb.onKeyDown = [this, handleTrayEvent](uint32_t vk, bool, bool, bool) {
        handleTrayEvent(trayMenuCtrl_.onKeyDown(vk));
        return true;
    };
    cb.onFocusChanged = [this](bool focused) {
        if (!focused) {
            scheduleDismissTrayMenu();
        }
    };
    cb.onCloseRequested = [this]() { scheduleDismissTrayMenu(); };

    trayMenuWin_ = std::make_unique<gfx::GlassNoteWindow>();
    std::string err;
    const auto initialStyle = makePanelStyle(tokens.popoverCornerRadiusDip);
    if (!trayMenuWin_->create(deviceHub_, cfg, initialStyle, std::move(cb), err)) {
        std::fprintf(stderr, "GlassNote tray menu create failed: %s\n", err.c_str());
        trayMenuWin_.reset();
        return;
    }
    if (trayMenuWin_->activeTier() != initialStyle.tier) {
        trayMenuWin_->setStyle(makePanelStyle(tokens.popoverCornerRadiusDip, trayMenuWin_->activeTier()));
    }
    trayMenuWin_->setDragAndResizeEnabled(false, false);
    trayMenuWin_->setTopDragHintVisible(false);
    rebuildTrayMenuOverlay();
    trayMenuWin_->show(true);
}

void PanelHostsManager::scheduleDismissTrayMenu() {
    if (trayMenuWin_ && !trayMenuPendingDestroy_) {
        trayMenuPendingDestroy_ = true;
        trayMenuWin_->hide();
    }
}

void PanelHostsManager::openOrFocusArchive() {
    archiveCtrl_.setArchivedNotes(noteManager_.archivedNotes());
    if (archiveWin_ && !archivePendingDestroy_) {
        rebuildArchiveOverlay();
        archiveWin_->show(true);
        return;
    }
    if (archiveWin_) {
        archiveWin_->destroy();
        archiveWin_.reset();
    }
    archivePendingDestroy_ = false;
    archiveCtrl_.resetTransientState();
    archiveCtrl_.setArchivedNotes(noteManager_.archivedNotes());
    archiveCtrl_.setViewportDip({
        ui::panels::ArchivePanelController::kDefaultWidthDip,
        ui::panels::ArchivePanelController::kDefaultHeightDip});

    const auto tokens = currentTokens();
    gfx::GlassWindowConfig cfg{};
    cfg.windowTitle = "GlassNote 归档箱";
    cfg.initialPhysicalBounds = computeCenteredPhysicalRect(
        ui::panels::ArchivePanelController::kDefaultWidthDip,
        ui::panels::ArchivePanelController::kDefaultHeightDip);
    cfg.alwaysOnTop = false;
    cfg.showInTaskbar = true;
    cfg.enableRichEdit = false;
    cfg.topDragHeightDip = 44.0f;
    cfg.resizeBorderDip = 6.0f;
    cfg.minSizeDip = {
        static_cast<int32_t>(ui::panels::ArchivePanelController::kMinWidthDip),
        static_cast<int32_t>(ui::panels::ArchivePanelController::kMinHeightDip)};
    cfg.maxSizeDip = {900, 820};

    auto handleEvent = [this](const ui::panels::ArchivePanelEvent& ev) {
        if (ev.restoreNoteId.has_value() && callbacks_.onRestoreArchivedNote) {
            callbacks_.onRestoreArchivedNote(*ev.restoreNoteId);
            archiveCtrl_.setArchivedNotes(noteManager_.archivedNotes());
            rebuildArchiveOverlay();
        } else if (ev.permanentlyRemoveNoteId.has_value() && callbacks_.onPermanentlyRemoveArchivedNote) {
            callbacks_.onPermanentlyRemoveArchivedNote(*ev.permanentlyRemoveNoteId);
            archiveCtrl_.setArchivedNotes(noteManager_.archivedNotes());
            rebuildArchiveOverlay();
        } else if (ev.visualDirty) {
            rebuildArchiveOverlay();
        }
        if (ev.closeRequested && archiveWin_ && !archivePendingDestroy_) {
            archivePendingDestroy_ = true;
            archiveWin_->hide();
        }
    };

    gfx::GlassWindowCallbacks cb{};
    cb.onViewportChanged = [this](int32_t wPx, int32_t hPx, float dpi) {
        const float safeDpi = std::max(0.5f, dpi);
        archiveCtrl_.setViewportDip({
            static_cast<float>(wPx) / safeDpi, static_cast<float>(hPx) / safeDpi});
        rebuildArchiveOverlay(false);
    };
    cb.onHitTestInteractive = [this](float x, float y) {
        return archiveCtrl_.hitTestInteractive({x, y});
    };
    cb.onPointerMove = [this, handleEvent](float x, float y) {
        handleEvent(archiveCtrl_.onPointerMove({x, y}));
        return true;
    };
    cb.onHoverChanged = [this, handleEvent](bool hovering) {
        if (!hovering) {
            handleEvent(archiveCtrl_.onPointerLeave());
        }
    };
    cb.onPointerDown = [this, handleEvent](float x, float y) {
        handleEvent(archiveCtrl_.onPointerDown({x, y}));
        return true;
    };
    cb.onPointerUp = [this, handleEvent](float x, float y) {
        handleEvent(archiveCtrl_.onPointerUp({x, y}));
        return true;
    };
    cb.onPointerCancel = [this, handleEvent]() {
        handleEvent(archiveCtrl_.onPointerCancel());
    };
    cb.onMouseWheel = [this, handleEvent](float steps, float, float) {
        handleEvent(archiveCtrl_.onMouseWheel(steps));
        return true;
    };
    cb.onKeyDown = [this, handleEvent](uint32_t vk, bool ctrl, bool, bool) {
        handleEvent(archiveCtrl_.onKeyDown(vk, ctrl));
        return true;
    };
    cb.onChar = [this, handleEvent](uint32_t cp) {
        handleEvent(archiveCtrl_.onChar(cp));
        return true;
    };
    cb.onTextInput = [this, handleEvent](std::string_view utf8) {
        handleEvent(archiveCtrl_.onTextInput(utf8));
        return true;
    };
    cb.onSessionEnding = [this]() {
        if (callbacks_.onSessionEnding) callbacks_.onSessionEnding();
    };
    cb.onSystemPrefsChanged = [this]() {
        if (callbacks_.onSystemPrefsChanged) callbacks_.onSystemPrefsChanged();
    };
    cb.onCloseRequested = [this]() {
        if (archiveWin_ && !archivePendingDestroy_) {
            archivePendingDestroy_ = true;
            archiveWin_->hide();
        }
    };

    archiveWin_ = std::make_unique<gfx::GlassNoteWindow>();
    std::string err;
    const auto initialStyle = makePanelStyle(tokens.windowCornerRadiusDip);
    if (!archiveWin_->create(deviceHub_, cfg, initialStyle, std::move(cb), err)) {
        std::fprintf(stderr, "GlassNote archive window create failed: %s\n", err.c_str());
        archiveWin_.reset();
        return;
    }
    if (archiveWin_->activeTier() != initialStyle.tier) {
        archiveWin_->setStyle(makePanelStyle(tokens.windowCornerRadiusDip, archiveWin_->activeTier()));
    }
    archiveWin_->setTopDragHintVisible(false);
    rebuildArchiveOverlay();
    archiveWin_->show(true);
}

void PanelHostsManager::openOrFocusSettings(const ui::panels::HotkeyDisplayStatus& hkStatus) {
    settingsCtrl_.setSettings(prefs_.get());
    settingsCtrl_.setHotkeyStatus(hkStatus);
    if (settingsWin_ && !settingsPendingDestroy_) {
        rebuildSettingsOverlay();
        settingsWin_->show(true);
        return;
    }
    if (settingsWin_) {
        settingsWin_->destroy();
        settingsWin_.reset();
    }
    settingsPendingDestroy_ = false;
    pendingSettingsCommit_.reset();
    settingsCtrl_.resetTransientState();
    settingsCtrl_.setSettings(prefs_.get());
    settingsCtrl_.setHotkeyStatus(hkStatus);
    settingsCtrl_.setViewportDip({
        ui::panels::SettingsPanelController::kDefaultWidthDip,
        ui::panels::SettingsPanelController::kDefaultHeightDip});

    const auto tokens = currentTokens();
    gfx::GlassWindowConfig cfg{};
    cfg.windowTitle = "GlassNote 偏好设置";
    cfg.initialPhysicalBounds = computeCenteredPhysicalRect(
        ui::panels::SettingsPanelController::kDefaultWidthDip,
        ui::panels::SettingsPanelController::kDefaultHeightDip);
    cfg.alwaysOnTop = false;
    cfg.showInTaskbar = true;
    cfg.enableRichEdit = false;
    cfg.topDragHeightDip = 44.0f;
    cfg.resizeBorderDip = 0.0f;
    cfg.minSizeDip = {
        static_cast<int32_t>(ui::panels::SettingsPanelController::kDefaultWidthDip),
        static_cast<int32_t>(ui::panels::SettingsPanelController::kDefaultHeightDip)};
    cfg.maxSizeDip = cfg.minSizeDip;

    auto handleEvent = [this](const ui::panels::SettingsPanelEvent& ev) {
        if (ev.updatedSettings.has_value()) {
            if (ev.persistImmediately) {
                pendingSettingsCommit_ = *ev.updatedSettings;
                if (settingsWin_) {
                    settingsWin_->cancelOneShot();
                }
                flushPendingSettingsCommit();
            } else {
                // Slider drag: keep 60Hz smooth overlay updates and debounce atomic disk flush (180ms).
                pendingSettingsCommit_ = *ev.updatedSettings;
                if (settingsWin_) {
                    settingsWin_->scheduleOneShot(180u, [this]() { flushPendingSettingsCommit(); });
                }
            }
        }
        if (ev.visualDirty) {
            rebuildSettingsOverlay();
        }
        if (ev.closeRequested && settingsWin_ && !settingsPendingDestroy_) {
            flushPendingSettingsCommit();
            settingsPendingDestroy_ = true;
            settingsWin_->hide();
        }
    };

    gfx::GlassWindowCallbacks cb{};
    cb.onViewportChanged = [this](int32_t wPx, int32_t hPx, float dpi) {
        const float safeDpi = std::max(0.5f, dpi);
        settingsCtrl_.setViewportDip({
            static_cast<float>(wPx) / safeDpi, static_cast<float>(hPx) / safeDpi});
        rebuildSettingsOverlay(false);
    };
    cb.onHitTestInteractive = [this](float x, float y) {
        return settingsCtrl_.hitTestInteractive({x, y});
    };
    cb.onPointerMove = [this, handleEvent](float x, float y) {
        handleEvent(settingsCtrl_.onPointerMove({x, y}));
        return true;
    };
    cb.onHoverChanged = [this, handleEvent](bool hovering) {
        if (!hovering && !settingsCtrl_.isDragging()) {
            handleEvent(settingsCtrl_.onPointerLeave());
        }
    };
    cb.onPointerDown = [this, handleEvent](float x, float y) {
        handleEvent(settingsCtrl_.onPointerDown({x, y}));
        return true;
    };
    cb.onPointerUp = [this, handleEvent](float x, float y) {
        handleEvent(settingsCtrl_.onPointerUp({x, y}));
        return true;
    };
    cb.onPointerCancel = [this, handleEvent]() {
        handleEvent(settingsCtrl_.onPointerCancel());
    };
    cb.onKeyDown = [this, handleEvent](uint32_t vk, bool ctrl, bool shift, bool alt) {
        handleEvent(settingsCtrl_.onKeyDown(vk, ctrl, shift, alt));
        return true;
    };
    cb.onSessionEnding = [this]() {
        flushPendingSettingsCommit();
        if (callbacks_.onSessionEnding) callbacks_.onSessionEnding();
    };
    cb.onSystemPrefsChanged = [this]() {
        if (callbacks_.onSystemPrefsChanged) callbacks_.onSystemPrefsChanged();
    };
    cb.onCloseRequested = [this]() {
        flushPendingSettingsCommit();
        if (settingsWin_ && !settingsPendingDestroy_) {
            settingsPendingDestroy_ = true;
            settingsWin_->hide();
        }
    };

    settingsWin_ = std::make_unique<gfx::GlassNoteWindow>();
    std::string err;
    const auto initialStyle = makePanelStyle(tokens.windowCornerRadiusDip);
    if (!settingsWin_->create(deviceHub_, cfg, initialStyle, std::move(cb), err)) {
        std::fprintf(stderr, "GlassNote settings window create failed: %s\n", err.c_str());
        settingsWin_.reset();
        return;
    }
    if (settingsWin_->activeTier() != initialStyle.tier) {
        settingsWin_->setStyle(makePanelStyle(tokens.windowCornerRadiusDip, settingsWin_->activeTier()));
    }
    settingsWin_->setDragAndResizeEnabled(true, false);
    settingsWin_->setTopDragHintVisible(false);
    rebuildSettingsOverlay();
    settingsWin_->show(true);
}

void PanelHostsManager::refreshArchiveData() {
    if (archiveWin_ && !archivePendingDestroy_) {
        archiveCtrl_.setArchivedNotes(noteManager_.archivedNotes());
        rebuildArchiveOverlay();
    }
}

void PanelHostsManager::refreshAllStyles(const ui::panels::HotkeyDisplayStatus& hkStatus) {
    const auto tokens = currentTokens();
    auto applyPanelStyle = [&](gfx::GlassNoteWindow& win, float cornerRadiusDip) {
        const auto desired = makePanelStyle(cornerRadiusDip);
        win.setStyle(desired);
        if (win.activeTier() != desired.tier) {
            win.setStyle(makePanelStyle(cornerRadiusDip, win.activeTier()));
        }
    };
    if (trayMenuWin_ && !trayMenuPendingDestroy_) {
        applyPanelStyle(*trayMenuWin_, tokens.popoverCornerRadiusDip);
        rebuildTrayMenuOverlay();
    }
    if (archiveWin_ && !archivePendingDestroy_) {
        applyPanelStyle(*archiveWin_, tokens.windowCornerRadiusDip);
        rebuildArchiveOverlay();
    }
    if (settingsWin_ && !settingsPendingDestroy_) {
        settingsCtrl_.setSettings(prefs_.get());
        settingsCtrl_.setHotkeyStatus(hkStatus);
        applyPanelStyle(*settingsWin_, tokens.windowCornerRadiusDip);
        rebuildSettingsOverlay();
    }
}

void PanelHostsManager::drainPendingDestroys() {
    if (trayMenuPendingDestroy_) {
        if (trayMenuWin_) {
            trayMenuWin_->destroy();
            trayMenuWin_.reset();
        }
        trayMenuPendingDestroy_ = false;
    }
    if (archivePendingDestroy_) {
        if (archiveWin_) {
            archiveWin_->destroy();
            archiveWin_.reset();
        }
        archivePendingDestroy_ = false;
    }
    if (settingsPendingDestroy_) {
        if (settingsWin_) {
            settingsWin_->destroy();
            settingsWin_.reset();
        }
        settingsPendingDestroy_ = false;
    }
}

void PanelHostsManager::destroyAllNow() noexcept {
    flushPendingSettingsCommit();
    if (trayMenuWin_) {
        trayMenuWin_->destroy();
        trayMenuWin_.reset();
    }
    if (archiveWin_) {
        archiveWin_->destroy();
        archiveWin_.reset();
    }
    if (settingsWin_) {
        settingsWin_->destroy();
        settingsWin_.reset();
    }
    trayMenuPendingDestroy_ = false;
    archivePendingDestroy_ = false;
    settingsPendingDestroy_ = false;
}

void PanelHostsManager::flushPendingSettingsCommit() {
    if (!pendingSettingsCommit_.has_value() || inApplySettings_) {
        return;
    }
    auto next = std::move(*pendingSettingsCommit_);
    pendingSettingsCommit_.reset();
    if (!callbacks_.onApplySettings) {
        return;
    }
    inApplySettings_ = true;
    const bool ok = callbacks_.onApplySettings(std::move(next));
    inApplySettings_ = false;
    if (!ok) {
        settingsCtrl_.setSettings(prefs_.get());
        rebuildSettingsOverlay(true);
    }
}

void PanelHostsManager::rebuildTrayMenuOverlay(bool repaint) {
    if (!trayMenuWin_ || trayMenuPendingDestroy_) return;
    trayMenuWin_->setOverlayDrawList(
        toOverlayDrawList(trayMenuCtrl_.buildDrawList(currentTokens())), repaint);
}

void PanelHostsManager::rebuildArchiveOverlay(bool repaint) {
    if (!archiveWin_ || archivePendingDestroy_) return;
    archiveWin_->setOverlayDrawList(
        toOverlayDrawList(archiveCtrl_.buildDrawList(currentTokens())), repaint);
}

void PanelHostsManager::rebuildSettingsOverlay(bool repaint) {
    if (!settingsWin_ || settingsPendingDestroy_) return;
    settingsWin_->setOverlayDrawList(
        toOverlayDrawList(settingsCtrl_.buildDrawList(currentTokens())), repaint);
}

} // namespace gn::shell
