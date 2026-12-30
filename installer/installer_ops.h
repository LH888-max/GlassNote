#pragma once

#include <windows.h>

#include <filesystem>
#include <string>

#ifndef GN_SETUP_VERSION_W
#define GN_SETUP_VERSION_W L"1.1.0"
#endif

namespace gn::setup {

inline constexpr int kAppIconResId = 101;
inline constexpr int kPayloadResId = 201;

struct SetupOptions {
    bool silent = false;
    bool uninstall = false;
    bool createDesktopShortcut = true;
    bool createStartMenuShortcut = true;
    bool registerStartup = false;
    bool launchAfterInstall = true;
    bool writeRegistry = true;
    bool removeUserData = false;
    DWORD cleanupWaitPid = 0;
    std::wstring installDir;
};

[[nodiscard]] std::wstring defaultInstallDir();
[[nodiscard]] std::wstring selfExePath();
[[nodiscard]] bool isValidInstallDir(const std::filesystem::path& dir) noexcept;
[[nodiscard]] SetupOptions parseCommandLine();
[[nodiscard]] bool performInstall(const SetupOptions& opts, std::wstring& error);
[[nodiscard]] bool performUninstall(const SetupOptions& opts, bool& outNeedsSelfCleanup, std::wstring& error);
void launchZeroShellSelfCleanup(const std::filesystem::path& dir) noexcept;

} // namespace gn::setup
