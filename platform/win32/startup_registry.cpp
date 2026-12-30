#include "win32/startup_registry.h"

#include "win32/win_handle.h"

#include <vector>

namespace gn::platform {

namespace {

inline constexpr wchar_t kRunSubKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

[[nodiscard]] std::wstring utf8ToWide(std::string_view utf8) {
    if (utf8.empty()) return {};
    const int needed = ::MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring wide(static_cast<size_t>(needed), L'\0');
    ::MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), wide.data(), needed);
    return wide;
}

[[nodiscard]] std::string wideToUtf8(std::wstring_view wide) {
    if (wide.empty()) return {};
    const int needed = ::WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string utf8(static_cast<size_t>(needed), '\0');
    ::WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), utf8.data(), needed, nullptr, nullptr);
    return utf8;
}

} // namespace

std::optional<std::string> Win32RegistryRunStore::readEntry(
    std::string_view valueName, std::string& error) const {
    error.clear();
    win32::UniqueRegKey key;
    const LONG openStatus = ::RegOpenKeyExW(
        HKEY_CURRENT_USER, kRunSubKey, 0, KEY_QUERY_VALUE, key.put());
    if (openStatus == ERROR_FILE_NOT_FOUND) {
        return std::nullopt;
    }
    if (openStatus != ERROR_SUCCESS) {
        error = "RegOpenKeyExW failed (" + std::to_string(openStatus) + ")";
        return std::nullopt;
    }

    const std::wstring nameW = utf8ToWide(valueName);
    DWORD type = 0;
    DWORD byteSize = 0;
    const LONG querySizeStatus = ::RegQueryValueExW(
        key.get(), nameW.c_str(), nullptr, &type, nullptr, &byteSize);
    if (querySizeStatus == ERROR_FILE_NOT_FOUND) {
        return std::nullopt;
    }
    if (querySizeStatus != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ)) {
        error = "RegQueryValueExW failed (" + std::to_string(querySizeStatus) + ")";
        return std::nullopt;
    }
    if (byteSize < sizeof(wchar_t)) {
        return std::string{};
    }

    std::vector<wchar_t> buf((byteSize / sizeof(wchar_t)) + 1u, L'\0');
    DWORD actualBytes = byteSize;
    const LONG readStatus = ::RegQueryValueExW(
        key.get(), nameW.c_str(), nullptr, &type,
        reinterpret_cast<LPBYTE>(buf.data()), &actualBytes);
    if (readStatus != ERROR_SUCCESS) {
        error = "RegQueryValueExW read failed (" + std::to_string(readStatus) + ")";
        return std::nullopt;
    }
    const std::wstring_view rawW(buf.data());
    return wideToUtf8(rawW);
}

bool Win32RegistryRunStore::writeEntry(
    std::string_view valueName, std::string_view commandUtf8, std::string& error) {
    error.clear();
    win32::UniqueRegKey key;
    const LONG createStatus = ::RegCreateKeyExW(
        HKEY_CURRENT_USER, kRunSubKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, key.put(), nullptr);
    if (createStatus != ERROR_SUCCESS) {
        error = "RegCreateKeyExW failed (" + std::to_string(createStatus) + ")";
        return false;
    }

    const std::wstring nameW = utf8ToWide(valueName);
    const std::wstring cmdW = utf8ToWide(commandUtf8);
    const DWORD byteCount = static_cast<DWORD>((cmdW.size() + 1u) * sizeof(wchar_t));
    const LONG setStatus = ::RegSetValueExW(
        key.get(),
        nameW.c_str(),
        0,
        REG_SZ,
        reinterpret_cast<const BYTE*>(cmdW.c_str()),
        byteCount);
    if (setStatus != ERROR_SUCCESS) {
        error = "RegSetValueExW failed (" + std::to_string(setStatus) + ")";
        return false;
    }
    return true;
}

bool Win32RegistryRunStore::removeEntry(std::string_view valueName, std::string& error) {
    error.clear();
    win32::UniqueRegKey key;
    const LONG openStatus = ::RegOpenKeyExW(
        HKEY_CURRENT_USER, kRunSubKey, 0, KEY_SET_VALUE, key.put());
    if (openStatus == ERROR_FILE_NOT_FOUND) {
        return true;
    }
    if (openStatus != ERROR_SUCCESS) {
        error = "RegOpenKeyExW failed (" + std::to_string(openStatus) + ")";
        return false;
    }

    const std::wstring nameW = utf8ToWide(valueName);
    const LONG rmStatus = ::RegDeleteValueW(key.get(), nameW.c_str());
    if (rmStatus == ERROR_FILE_NOT_FOUND || rmStatus == ERROR_SUCCESS) {
        return true;
    }
    error = "RegDeleteValueW failed (" + std::to_string(rmStatus) + ")";
    return false;
}

std::string StartupRegistration::formatLaunchCommand(
    std::string_view exePathUtf8, bool silent) {
    if (exePathUtf8.empty()) {
        return {};
    }
    std::string out;
    out.reserve(exePathUtf8.size() + 16u);
    out.push_back('"');
    out.append(exePathUtf8);
    out.push_back('"');
    if (silent) {
        out.append(" --silent");
    }
    return out;
}

std::string StartupRegistration::queryCurrentExecutablePath() {
    std::vector<wchar_t> buf(512u, L'\0');
    for (;;) {
        const DWORD len = ::GetModuleFileNameW(
            nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (len == 0) {
            return {};
        }
        if (len < buf.size() - 1u) {
            return wideToUtf8(std::wstring_view(buf.data(), len));
        }
        if (buf.size() >= 32768u) {
            return {};
        }
        buf.resize(buf.size() * 2u, L'\0');
    }
}

bool StartupRegistration::setEnabled(
    bool enabled, std::string_view exePathUtf8, std::string& error) {
    error.clear();
    if (!enabled) {
        return store_.removeEntry(kDefaultValueName, error);
    }
    const std::string resolvedPath = exePathUtf8.empty()
        ? queryCurrentExecutablePath()
        : std::string(exePathUtf8);
    if (resolvedPath.empty()) {
        error = "无法解析可执行文件路径";
        return false;
    }
    return store_.writeEntry(kDefaultValueName, formatLaunchCommand(resolvedPath, true), error);
}

bool StartupRegistration::isEnabled(bool& outEnabled, std::string& error) const {
    outEnabled = false;
    error.clear();
    const auto val = store_.readEntry(kDefaultValueName, error);
    if (!error.empty()) {
        return false;
    }
    outEnabled = val.has_value() && !val->empty();
    return true;
}

} // namespace gn::platform
