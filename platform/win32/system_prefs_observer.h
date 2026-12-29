#pragma once

#include "domain/note_types.h"

#include <functional>

namespace gn::platform {

struct SystemPrefsSnapshot {
    bool systemDarkMode = false;
    bool transparencyEnabled = true;
    bool animationsEnabled = true;
    bool highContrastEnabled = false;

    [[nodiscard]] constexpr bool operator==(const SystemPrefsSnapshot&) const noexcept = default;
};

// Pure resolution rules (combining user overrides with OS accessibility state).
[[nodiscard]] bool resolveEffectiveDarkMode(
    domain::ThemeMode mode, const SystemPrefsSnapshot& sys) noexcept;
[[nodiscard]] bool resolveEffectiveReduceMotion(
    bool userOverride, const SystemPrefsSnapshot& sys) noexcept;
[[nodiscard]] bool resolveEffectiveReduceTransparency(
    bool userOverride, const SystemPrefsSnapshot& sys) noexcept;

class ISystemPrefsProvider {
public:
    virtual ~ISystemPrefsProvider() = default;
    [[nodiscard]] virtual SystemPrefsSnapshot querySnapshot() const noexcept = 0;
};

// Event-driven OS preference observer (0 timers; refresh() called on WM_SETTINGCHANGE / WM_THEMECHANGED).
class SystemPrefsObserver final : public ISystemPrefsProvider {
public:
    using ChangeCallback = std::function<void(const SystemPrefsSnapshot&)>;

    SystemPrefsObserver();
    explicit SystemPrefsObserver(const ISystemPrefsProvider* customProvider);

    [[nodiscard]] SystemPrefsSnapshot querySnapshot() const noexcept override;
    [[nodiscard]] const SystemPrefsSnapshot& current() const noexcept { return current_; }

    void setChangeCallback(ChangeCallback callback);

    // Re-queries OS preferences; returns true and invokes callback only if values changed.
    bool refresh();

private:
    const ISystemPrefsProvider* customProvider_ = nullptr;
    SystemPrefsSnapshot current_{};
    ChangeCallback callback_;
};

} // namespace gn::platform
