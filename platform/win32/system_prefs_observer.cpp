#include "win32/system_prefs_observer.h"

#include "win32/win_handle.h"

#include <windows.h>

#include <utility>

namespace gn::platform {

namespace {

[[nodiscard]] bool readPersonalizeDword(const wchar_t* valueName, DWORD defaultValue) noexcept {
    HKEY rawKey = nullptr;
    const LONG openRc = ::RegOpenKeyExW(
        HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        0,
        KEY_READ,
        &rawKey);
    if (openRc != ERROR_SUCCESS) {
        return defaultValue != 0;
    }
    win32::UniqueRegKey key(rawKey);
    DWORD value = defaultValue;
    DWORD valueSize = sizeof(value);
    DWORD valueType = 0;
    const LONG queryRc = ::RegQueryValueExW(
        key.get(),
        valueName,
        nullptr,
        &valueType,
        reinterpret_cast<LPBYTE>(&value),
        &valueSize);
    if (queryRc != ERROR_SUCCESS || valueType != REG_DWORD) {
        return defaultValue != 0;
    }
    return value != 0;
}

[[nodiscard]] SystemPrefsSnapshot queryWin32SystemPrefs() noexcept {
    SystemPrefsSnapshot snap{};
    // AppsUseLightTheme == 0 means Dark mode; missing key defaults to Light (1).
    snap.systemDarkMode = !readPersonalizeDword(L"AppsUseLightTheme", 1);
    snap.transparencyEnabled = readPersonalizeDword(L"EnableTransparency", 1);

    BOOL clientAreaAnimation = TRUE;
    if (::SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &clientAreaAnimation, 0)) {
        snap.animationsEnabled = (clientAreaAnimation != FALSE);
    }

    HIGHCONTRASTW hc{};
    hc.cbSize = sizeof(hc);
    if (::SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0)) {
        snap.highContrastEnabled = (hc.dwFlags & HCF_HIGHCONTRASTON) != 0;
    }

    return snap;
}

} // namespace

bool resolveEffectiveDarkMode(
    domain::ThemeMode mode, const SystemPrefsSnapshot& sys) noexcept {
    switch (mode) {
        case domain::ThemeMode::Light:
            return false;
        case domain::ThemeMode::Dark:
            return true;
        case domain::ThemeMode::System:
            return sys.systemDarkMode;
    }
    return sys.systemDarkMode;
}

bool resolveEffectiveReduceMotion(
    bool userOverride, const SystemPrefsSnapshot& sys) noexcept {
    return userOverride || !sys.animationsEnabled;
}

bool resolveEffectiveReduceTransparency(
    bool userOverride, const SystemPrefsSnapshot& sys) noexcept {
    return userOverride || !sys.transparencyEnabled || sys.highContrastEnabled;
}

SystemPrefsObserver::SystemPrefsObserver()
    : current_(queryWin32SystemPrefs()) {}

SystemPrefsObserver::SystemPrefsObserver(const ISystemPrefsProvider* customProvider)
    : customProvider_(customProvider),
      current_(customProvider_ != nullptr ? customProvider_->querySnapshot() : queryWin32SystemPrefs()) {}

SystemPrefsSnapshot SystemPrefsObserver::querySnapshot() const noexcept {
    if (customProvider_ != nullptr) {
        return customProvider_->querySnapshot();
    }
    return queryWin32SystemPrefs();
}

void SystemPrefsObserver::setChangeCallback(ChangeCallback callback) {
    callback_ = std::move(callback);
}

bool SystemPrefsObserver::refresh() {
    const SystemPrefsSnapshot next = querySnapshot();
    if (next == current_) {
        return false;
    }
    current_ = next;
    if (callback_) {
        callback_(current_);
    }
    return true;
}

} // namespace gn::platform
