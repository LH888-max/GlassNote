#pragma once

#include "app/note_manager.h"
#include "domain/app_settings.h"
#include "domain/geometry.h"
#include "glass_gfx/d2d_device_hub.h"
#include "glass_gfx/glass_window.h"
#include "panels/archive_panel_controller.h"
#include "panels/settings_panel_controller.h"
#include "storage/cached_preferences.h"
#include "tray/tray_menu_controller.h"
#include "win32/screen_bounds.h"
#include "win32/system_prefs_observer.h"

#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace gn::shell {

struct PanelHostCallbacks {
    std::function<void(ui::tray::TrayAction action)> onTrayAction;
    std::function<void(std::string_view noteId)> onRestoreArchivedNote;
    std::function<void(std::string_view noteId)> onPermanentlyRemoveArchivedNote;
    // Returns false if persistence/registry failed so Settings UI rolls back to prefs_.get().
    std::function<bool(domain::AppSettings nextSettings)> onApplySettings;
    std::function<void()> onSessionEnding;
    std::function<void()> onSystemPrefsChanged;
};

// Manages lazy-created, deterministically-destroyed Liquid Glass hosts for Tray Menu, Archive Box, and Settings.
class PanelHostsManager final {
public:
    PanelHostsManager(
        app::NoteManager& noteManager,
        storage::CachedPreferences& prefs,
        platform::SystemPrefsObserver& sysPrefs,
        platform::ScreenBounds& screenBounds,
        gfx::D2DDeviceHub& deviceHub,
        bool forceSolidTier3,
        PanelHostCallbacks callbacks);
    ~PanelHostsManager();

    PanelHostsManager(const PanelHostsManager&) = delete;
    PanelHostsManager& operator=(const PanelHostsManager&) = delete;

    void openTrayMenu(domain::PointI anchorScreenPx, const ui::tray::TrayMenuState& state);
    void scheduleDismissTrayMenu();

    void openOrFocusArchive();
    void openOrFocusSettings(const ui::panels::HotkeyDisplayStatus& hkStatus);

    void refreshArchiveData();
    void refreshAllStyles(const ui::panels::HotkeyDisplayStatus& hkStatus);

    // Must run in GlassEventLoop::run(onAfterDispatch) to reclaim HWNDs/DComp surfaces cleanly outside WndProc.
    void drainPendingDestroys();
    void destroyAllNow() noexcept;

    [[nodiscard]] bool isArchiveOpen() const noexcept { return archiveWin_ && !archivePendingDestroy_; }
    [[nodiscard]] bool isSettingsOpen() const noexcept { return settingsWin_ && !settingsPendingDestroy_; }
    [[nodiscard]] bool isTrayMenuOpen() const noexcept { return trayMenuWin_ && !trayMenuPendingDestroy_; }

private:
    [[nodiscard]] ui::kit::ThemeTokens currentTokens() const noexcept;
    [[nodiscard]] gfx::GlassSurfaceStyle makePanelStyle(
        float cornerRadiusDip,
        std::optional<gfx::BackdropTier> tierOverride = std::nullopt) const noexcept;
    [[nodiscard]] domain::RectI computeCenteredPhysicalRect(float widthDip, float heightDip) const noexcept;

    void rebuildTrayMenuOverlay(bool repaint = true);
    void rebuildArchiveOverlay(bool repaint = true);
    void rebuildSettingsOverlay(bool repaint = true);
    void flushPendingSettingsCommit();

    app::NoteManager& noteManager_;
    storage::CachedPreferences& prefs_;
    platform::SystemPrefsObserver& sysPrefs_;
    platform::ScreenBounds& screenBounds_;
    gfx::D2DDeviceHub& deviceHub_;
    bool forceSolidTier3_ = false;
    PanelHostCallbacks callbacks_{};

    std::unique_ptr<gfx::GlassNoteWindow> trayMenuWin_;
    ui::tray::TrayMenuController trayMenuCtrl_;
    bool trayMenuPendingDestroy_ = false;

    std::unique_ptr<gfx::GlassNoteWindow> archiveWin_;
    ui::panels::ArchivePanelController archiveCtrl_;
    bool archivePendingDestroy_ = false;

    std::unique_ptr<gfx::GlassNoteWindow> settingsWin_;
    ui::panels::SettingsPanelController settingsCtrl_;
    bool settingsPendingDestroy_ = false;
    std::optional<domain::AppSettings> pendingSettingsCommit_;
    bool inApplySettings_ = false;
};

} // namespace gn::shell
