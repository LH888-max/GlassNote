#pragma once

#include "app/note_manager.h"
#include "app/preferences_bus.h"
#include "dock/dock_capsule_controller.h"
#include "domain/clock.h"
#include "glass_gfx/d2d_device_hub.h"
#include "glass_gfx/glass_window.h"
#include "note/note_chrome_controller.h"
#include "storage/cached_preferences.h"
#include "win32/screen_bounds.h"
#include "win32/system_prefs_observer.h"

#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace gn::shell {

struct ShellHostServices {
    const domain::IClock* clock = nullptr;
    app::NoteManager* noteManager = nullptr;
    storage::CachedPreferences* prefs = nullptr;
    app::PreferencesBus* prefsBus = nullptr;
    platform::SystemPrefsObserver* sysPrefs = nullptr;
    platform::ScreenBounds* screenBounds = nullptr;
    gfx::D2DDeviceHub* deviceHub = nullptr;

    bool forceSolidTier3 = false;
    bool exitAfterFirstFrame = false;

    std::function<void()> onCreateNewNoteRequested;
    std::function<void(std::string_view noteId)> onArchiveRequested;
    std::function<void(std::string_view noteId)> onCloseRequested;
    std::function<void()> onGlobalSettingsChanged;
    std::function<void(gfx::GlassNoteWindow&)> onFirstFramePresented;
};

// Orchestrates one floating Liquid Glass note window with NoteChromeController + DockCapsuleController.
class NoteWindowHost final {
public:
    NoteWindowHost(std::string noteId, ShellHostServices& services);
    ~NoteWindowHost();

    NoteWindowHost(const NoteWindowHost&) = delete;
    NoteWindowHost& operator=(const NoteWindowHost&) = delete;

    [[nodiscard]] bool createAndShow(
        const domain::DisplayLayout& displays,
        bool showInTaskbar,
        bool showNow,
        bool activate,
        std::string& error);

    void destroy() noexcept;
    void refreshStyleAndOverlay();
    void handleSystemPrefsChanged();
    void handleDisplayChanged(const domain::DisplayLayout& displays);
    void showToast(std::string message);

    [[nodiscard]] const std::string& noteId() const noexcept { return noteId_; }
    [[nodiscard]] bool isCapsuleVisualMode() const noexcept { return dock_.isCapsuleVisualMode(); }
    [[nodiscard]] gfx::GlassNoteWindow& window() noexcept { return window_; }
    [[nodiscard]] const gfx::GlassNoteWindow& window() const noexcept { return window_; }

private:
    [[nodiscard]] ui::kit::ThemeTokens currentTokens() const noexcept;
    [[nodiscard]] gfx::GlassSurfaceStyle computeStyle(
        std::optional<gfx::BackdropTier> tierOverride = std::nullopt) const noexcept;
    void applyChromeEvent(const ui::note::NoteChromeEvent& ev);
    void applyCapsuleModeIfChanged(bool force = false);
    void rebuildOverlay(bool repaint = true);
    void scheduleTimersIfNeeded();
    void ensureAnimationLoopIfNeeded();

    std::string noteId_;
    ShellHostServices& services_;
    gfx::GlassNoteWindow window_;
    ui::note::NoteChromeController chrome_;
    ui::dock::DockCapsuleController dock_;
    bool lastCapsuleMode_ = false;
    bool lastCompactMinSize_ = false;
    bool syncingFromCode_ = false;
};

} // namespace gn::shell
