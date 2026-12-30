#pragma once

#include "domain/app_settings.h"
#include "kit/theme_tokens.h"
#include "kit/ui_draw_list.h"
#include "kit/ui_geometry.h"
#include "kit/ui_primitives.h"

#include <cstdint>
#include <optional>
#include <string>

namespace gn::ui::panels {

enum class SettingsTab : uint8_t {
    Appearance = 0,
    Dock = 1,
    General = 2,
};

struct HotkeyDisplayStatus {
    bool newNoteRegistered = true;
    std::string newNoteError;
    bool toggleShowRegistered = true;
    std::string toggleShowError;
};

struct SettingsPanelEvent {
    bool visualDirty = false;
    bool closeRequested = false;
    bool persistImmediately = true;
    std::optional<domain::AppSettings> updatedSettings;
};

// Pure C++20 macOS Unified Panel minimalist settings controller (zero hardcoded colors/versions).
class SettingsPanelController final {
public:
    static constexpr float kDefaultWidthDip = 500.0f;
    static constexpr float kDefaultHeightDip = 520.0f;
    static constexpr float kMinWidthDip = 460.0f;
    static constexpr float kMinHeightDip = 460.0f;

    void setViewportDip(kit::SizeF sizeDip);
    void setSettings(const domain::AppSettings& settings);
    void setHotkeyStatus(HotkeyDisplayStatus status);
    void setActiveTab(SettingsTab tab);
    void resetTransientState();

    [[nodiscard]] SettingsTab activeTab() const noexcept { return activeTab_; }
    [[nodiscard]] const domain::AppSettings& settings() const noexcept { return settings_; }
    [[nodiscard]] bool isDragging() const noexcept { return activeSlider_ != ActiveSlider::None; }
    [[nodiscard]] bool isRecordingHotkey() const noexcept { return recordingHotkey_ != HotkeyEditTarget::None; }

    [[nodiscard]] bool hitTestInteractive(kit::PointF ptDip) const noexcept;
    SettingsPanelEvent onPointerMove(kit::PointF ptDip);
    SettingsPanelEvent onPointerLeave();
    SettingsPanelEvent onPointerDown(kit::PointF ptDip);
    SettingsPanelEvent onPointerUp(kit::PointF ptDip);
    SettingsPanelEvent onPointerCancel();
    SettingsPanelEvent onKeyDown(uint32_t vkCode, bool ctrlDown = false, bool shiftDown = false, bool altDown = false);

    [[nodiscard]] kit::UiDrawList buildDrawList(
        const kit::ThemeTokens& tokens,
        kit::LayoutAuditList* audit = nullptr) const;

private:
    enum class ActiveSlider : uint8_t {
        None = 0,
        ActiveOpacity,
        InactiveOpacity,
        DockThreshold,
        DockHoverDelay,
        DockCollapseDelay,
        ToolbarRevealDelay,
    };

    enum class HotkeyEditTarget : uint8_t {
        None = 0,
        NewNote = 1,
        ToggleShow = 2,
    };

    struct Layout {
        kit::RectF closeBtn{};
        kit::RectF tabBar{};
        // Appearance controls
        kit::RectF themeSeg{};
        kit::RectF swatches[6]{};
        kit::RectF fontSeg{};
        kit::RectF fontMinusBtn{};
        kit::RectF fontSizeLabel{};
        kit::RectF fontPlusBtn{};
        kit::RectF activeSlider{};
        kit::RectF inactiveSlider{};
        kit::RectF fadeToggle{};
        // Dock controls
        kit::RectF dockToggle{};
        kit::RectF thresholdSlider{};
        kit::RectF hoverDelaySlider{};
        kit::RectF collapseDelaySlider{};
        kit::RectF toolbarDelaySlider{};
        // General controls
        kit::RectF startupToggle{};
        kit::RectF reduceMotionToggle{};
        kit::RectF reduceTransToggle{};
        kit::RectF hotkeyCard{};
        kit::RectF hotkeyNewNoteBtn{};
        kit::RectF hotkeyToggleShowBtn{};
    };

    [[nodiscard]] Layout computeLayout() const noexcept;
    bool updateSliderValue(ActiveSlider slider, float xDip, const Layout& lo);
    [[nodiscard]] std::string hitTestControlId(kit::PointF ptDip, const Layout& lo) const;

    kit::SizeF viewportDip_{kDefaultWidthDip, kDefaultHeightDip};
    domain::AppSettings settings_{};
    HotkeyDisplayStatus hotkeyStatus_{};
    SettingsTab activeTab_ = SettingsTab::Appearance;

    std::string hoveredId_;
    std::string pressedId_;
    std::optional<size_t> hoveredTabIdx_;
    std::optional<size_t> hoveredThemeIdx_;
    std::optional<size_t> hoveredFontIdx_;
    ActiveSlider activeSlider_ = ActiveSlider::None;
    HotkeyEditTarget recordingHotkey_ = HotkeyEditTarget::None;
};

} // namespace gn::ui::panels
