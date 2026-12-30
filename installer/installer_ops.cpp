#include "installer_ops.h"

#include <knownfolders.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <vector>

namespace gn::setup {

namespace {

constexpr wchar_t kUninstallRegKey[] =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\GlassNote";
constexpr wchar_t kRunRegKey[] =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

[[nodiscard]] std::wstring queryKnownFolder(REFKNOWNFOLDERID id) {
    PWSTR raw = nullptr;
    if (FAILED(::SHGetKnownFolderPath(id, 0, nullptr, &raw)) || raw == nullptr) {
        return {};
    }
    std::wstring out(raw);
    ::CoTaskMemFree(raw);
    return out;
}

void tryCloseRunningAppInDir(const std::filesystem::path& targetExe) noexcept {
    struct CloseCtx {
        std::filesystem::path exePath;
        std::vector<DWORD> pids;
    } ctx{targetExe, {}};

    ::EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
        auto* c = reinterpret_cast<CloseCtx*>(lp);
        DWORD pid = 0;
        ::GetWindowThreadProcessId(hwnd, &pid);
        if (pid == 0 || pid == ::GetCurrentProcessId()) return TRUE;
        HANDLE hProc = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (hProc == nullptr) return TRUE;
        wchar_t pathBuf[1024]{};
        DWORD sz = 1024u;
        const BOOL ok = ::QueryFullProcessImageNameW(hProc, 0, pathBuf, &sz);
        ::CloseHandle(hProc);
        if (ok) {
            std::error_code ec;
            if (std::filesystem::equivalent(std::filesystem::path(pathBuf), c->exePath, ec)) {
                ::PostMessageW(hwnd, WM_CLOSE, 0, 0);
                if (std::find(c->pids.begin(), c->pids.end(), pid) == c->pids.end()) {
                    c->pids.push_back(pid);
                }
            }
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));

    for (DWORD pid : ctx.pids) {
        if (HANDLE hProc = ::OpenProcess(SYNCHRONIZE, FALSE, pid)) {
            (void)::WaitForSingleObject(hProc, 2500u);
            ::CloseHandle(hProc);
        }
    }
}

[[nodiscard]] bool createShortcutLnk(
    const std::filesystem::path& lnkPath,
    const std::filesystem::path& targetExe,
    const std::wstring& description) {
    std::error_code ec;
    std::filesystem::create_directories(lnkPath.parent_path(), ec);
    Microsoft::WRL::ComPtr<IShellLinkW> link;
    if (FAILED(::CoCreateInstance(
            CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(link.GetAddressOf())))
        || !link) {
        return false;
    }
    link->SetPath(targetExe.c_str());
    link->SetWorkingDirectory(targetExe.parent_path().c_str());
    link->SetDescription(description.c_str());
    link->SetIconLocation(targetExe.c_str(), 0);

    Microsoft::WRL::ComPtr<IPersistFile> pf;
    if (FAILED(link.As(&pf)) || !pf) {
        return false;
    }
    return SUCCEEDED(pf->Save(lnkPath.c_str(), TRUE));
}

[[nodiscard]] bool extractPayloadExe(const std::filesystem::path& dstPath, std::wstring& error) {
    HRSRC res = ::FindResourceW(nullptr, MAKEINTRESOURCEW(kPayloadResId), RT_RCDATA);
    if (res == nullptr) {
        error = L"安装包内嵌主程序资源缺失。";
        return false;
    }
    const DWORD size = ::SizeofResource(nullptr, res);
    HGLOBAL loaded = ::LoadResource(nullptr, res);
    const void* data = (loaded != nullptr) ? ::LockResource(loaded) : nullptr;
    if (data == nullptr || size < 16384u) {
        error = L"无法读取安装包内嵌主程序资源。";
        return false;
    }

    std::error_code ec;
    std::filesystem::create_directories(dstPath.parent_path(), ec);
    const std::filesystem::path tmpPath = dstPath.wstring() + L".tmp";

    HANDLE hFile = ::CreateFileW(
        tmpPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        error = L"无法写入目标目录，请检查写入权限或关闭正在运行的 GlassNote。";
        return false;
    }
    DWORD written = 0;
    const BOOL okWrite = ::WriteFile(hFile, data, size, &written, nullptr);
    ::FlushFileBuffers(hFile);
    ::CloseHandle(hFile);
    if (!okWrite || written != size) {
        ::DeleteFileW(tmpPath.c_str());
        error = L"写入 GlassNote.exe 失败，请检查磁盘空间。";
        return false;
    }
    if (!::MoveFileExW(tmpPath.c_str(), dstPath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        ::DeleteFileW(tmpPath.c_str());
        error = L"无法覆盖 GlassNote.exe，请先退出正在运行的 GlassNote 后重试。";
        return false;
    }
    return true;
}

void writeRegSz(HKEY root, const wchar_t* subKey, const wchar_t* name, const std::wstring& value) {
    HKEY key = nullptr;
    if (::RegCreateKeyExW(root, subKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) == ERROR_SUCCESS) {
        const DWORD bytes = static_cast<DWORD>((value.size() + 1u) * sizeof(wchar_t));
        ::RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()), bytes);
        ::RegCloseKey(key);
    }
}

void writeRegDword(HKEY root, const wchar_t* subKey, const wchar_t* name, DWORD value) {
    HKEY key = nullptr;
    if (::RegCreateKeyExW(root, subKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) == ERROR_SUCCESS) {
        ::RegSetValueExW(key, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value), sizeof(value));
        ::RegCloseKey(key);
    }
}

} // namespace

std::wstring defaultInstallDir() {
    const std::wstring localAppData = queryKnownFolder(FOLDERID_LocalAppData);
    if (!localAppData.empty()) {
        return (std::filesystem::path(localAppData) / L"Programs" / L"GlassNote").wstring();
    }
    return L"GlassNote";
}

std::wstring selfExePath() {
    std::wstring buf(512u, L'\0');
    for (;;) {
        const DWORD len = ::GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (len == 0u) return {};
        if (len < buf.size() - 1u) {
            buf.resize(len);
            return buf;
        }
        if (buf.size() >= 32768u) {
            buf.resize(len);
            return buf;
        }
        buf.resize(buf.size() * 2u);
    }
}

bool isValidInstallDir(const std::filesystem::path& dir) noexcept {
    if (dir.empty()) return false;
    const auto norm = dir.lexically_normal();
    if (!norm.is_absolute()) return false;
    if (norm == norm.root_path()) return false;
    return true;
}

void launchZeroShellSelfCleanup(const std::filesystem::path& dir) noexcept {
    const std::filesystem::path selfPath(selfExePath());
    if (selfPath.empty()) return;
    wchar_t tmpDir[MAX_PATH]{};
    const DWORD tmpLen = ::GetTempPathW(MAX_PATH, tmpDir);
    if (tmpLen == 0u || tmpLen >= MAX_PATH) {
        (void)::MoveFileExW(selfPath.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
        (void)::MoveFileExW(dir.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
        return;
    }
    const std::filesystem::path helperExe = std::filesystem::path(tmpDir)
        / (L"GlassNoteUninstHelper_" + std::to_wstring(::GetCurrentProcessId()) + L".exe");
    if (!::CopyFileW(selfPath.c_str(), helperExe.c_str(), FALSE)) {
        (void)::MoveFileExW(selfPath.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
        (void)::MoveFileExW(dir.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
        return;
    }
    std::wstring cleanDir = dir.lexically_normal().wstring();
    while (cleanDir.size() > 3u && (cleanDir.back() == L'\\' || cleanDir.back() == L'/')) {
        cleanDir.pop_back();
    }
    std::wstring cmd = L"\"" + helperExe.wstring() + L"\" --cleanup-pid="
        + std::to_wstring(::GetCurrentProcessId())
        + L" --install-dir=\"" + cleanDir + L"\"";
    std::vector<wchar_t> cmdBuf(cmd.begin(), cmd.end());
    cmdBuf.push_back(L'\0');
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (::CreateProcessW(
            helperExe.c_str(), cmdBuf.data(), nullptr, nullptr, FALSE,
            CREATE_NO_WINDOW, nullptr, tmpDir, &si, &pi)) {
        ::CloseHandle(pi.hThread);
        ::CloseHandle(pi.hProcess);
    } else {
        ::DeleteFileW(helperExe.c_str());
        (void)::MoveFileExW(selfPath.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
        (void)::MoveFileExW(dir.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
    }
}

bool performInstall(const SetupOptions& opts, std::wstring& error) {
    const std::filesystem::path dir(opts.installDir.empty() ? defaultInstallDir() : opts.installDir);
    if (!isValidInstallDir(dir)) {
        error = L"请选择有效的安装目录（不可为空或磁盘根目录）。";
        return false;
    }
    const std::filesystem::path dstExe = dir / L"GlassNote.exe";
    const std::filesystem::path dstUninst = dir / L"Uninstall.exe";

    tryCloseRunningAppInDir(dstExe);
    if (!extractPayloadExe(dstExe, error)) {
        return false;
    }

    const std::filesystem::path selfPath(selfExePath());
    std::error_code ec;
    if (!selfPath.empty() && !std::filesystem::equivalent(selfPath, dstUninst, ec)) {
        if (!::CopyFileW(selfPath.c_str(), dstUninst.c_str(), FALSE)) {
            error = L"无法复制卸载程序 Uninstall.exe 到安装目录。";
            return false;
        }
    }

    if (opts.createStartMenuShortcut) {
        const std::wstring programs = queryKnownFolder(FOLDERID_Programs);
        if (!programs.empty()) {
            const auto smDir = std::filesystem::path(programs) / L"GlassNote";
            (void)createShortcutLnk(smDir / L"GlassNote.lnk", dstExe, L"GlassNote 液态玻璃桌面便签");
        }
    }
    if (opts.createDesktopShortcut) {
        const std::wstring desktop = queryKnownFolder(FOLDERID_Desktop);
        if (!desktop.empty()) {
            (void)createShortcutLnk(
                std::filesystem::path(desktop) / L"GlassNote.lnk", dstExe, L"GlassNote 液态玻璃桌面便签");
        }
    }

    if (opts.writeRegistry) {
        const uint64_t szBytes = std::filesystem::file_size(dstExe, ec);
        const DWORD estKiB = static_cast<DWORD>(std::max<uint64_t>(1024u, (szBytes * 2u) / 1024u));
        writeRegSz(HKEY_CURRENT_USER, kUninstallRegKey, L"DisplayName", L"GlassNote 液态玻璃便签");
        writeRegSz(HKEY_CURRENT_USER, kUninstallRegKey, L"DisplayVersion", GN_SETUP_VERSION_W);
        writeRegSz(HKEY_CURRENT_USER, kUninstallRegKey, L"Publisher", L"GlassNote");
        writeRegSz(HKEY_CURRENT_USER, kUninstallRegKey, L"InstallLocation", dir.wstring());
        writeRegSz(HKEY_CURRENT_USER, kUninstallRegKey, L"DisplayIcon", dstExe.wstring() + L",0");
        writeRegSz(HKEY_CURRENT_USER, kUninstallRegKey, L"UninstallString",
            L"\"" + dstUninst.wstring() + L"\" --uninstall");
        writeRegDword(HKEY_CURRENT_USER, kUninstallRegKey, L"NoModify", 1u);
        writeRegDword(HKEY_CURRENT_USER, kUninstallRegKey, L"NoRepair", 1u);
        writeRegDword(HKEY_CURRENT_USER, kUninstallRegKey, L"EstimatedSize", estKiB);

        if (opts.registerStartup) {
            writeRegSz(HKEY_CURRENT_USER, kRunRegKey, L"GlassNote",
                L"\"" + dstExe.wstring() + L"\" --silent");
        }
    }

    if (opts.launchAfterInstall) {
        ::ShellExecuteW(nullptr, L"open", dstExe.c_str(), nullptr, dir.c_str(), SW_SHOWNORMAL);
    }
    return true;
}

bool performUninstall(const SetupOptions& opts, bool& outNeedsSelfCleanup, std::wstring& error) {
    outNeedsSelfCleanup = false;
    const std::filesystem::path selfPath(selfExePath());
    const std::filesystem::path dir = opts.installDir.empty()
        ? selfPath.parent_path()
        : std::filesystem::path(opts.installDir);
    if (!isValidInstallDir(dir)) {
        error = L"卸载路径无效。";
        return false;
    }

    const std::filesystem::path appExe = dir / L"GlassNote.exe";
    const std::filesystem::path uninstExe = dir / L"Uninstall.exe";
    std::error_code ec;
    if (std::filesystem::exists(appExe, ec)) {
        tryCloseRunningAppInDir(appExe);
        if (!std::filesystem::remove(appExe, ec) && std::filesystem::exists(appExe, ec)) {
            error = L"无法删除正在运行的 GlassNote.exe，请先从系统托盘退出 GlassNote 后重试卸载。";
            return false;
        }
    }

    if (opts.writeRegistry) {
        const std::wstring desktop = queryKnownFolder(FOLDERID_Desktop);
        if (!desktop.empty()) {
            std::filesystem::remove(std::filesystem::path(desktop) / L"GlassNote.lnk", ec);
        }
        const std::wstring programs = queryKnownFolder(FOLDERID_Programs);
        if (!programs.empty()) {
            std::filesystem::remove_all(std::filesystem::path(programs) / L"GlassNote", ec);
        }
        ::RegDeleteTreeW(HKEY_CURRENT_USER, kUninstallRegKey);
        HKEY runKey = nullptr;
        if (::RegOpenKeyExW(HKEY_CURRENT_USER, kRunRegKey, 0, KEY_SET_VALUE, &runKey) == ERROR_SUCCESS) {
            ::RegDeleteValueW(runKey, L"GlassNote");
            ::RegCloseKey(runKey);
        }
    }

    if (opts.removeUserData) {
        const std::wstring localAppData = queryKnownFolder(FOLDERID_LocalAppData);
        if (!localAppData.empty()) {
            std::filesystem::remove_all(std::filesystem::path(localAppData) / L"GlassNote", ec);
        }
    }

    if (!selfPath.empty() && std::filesystem::equivalent(selfPath, uninstExe, ec)) {
        outNeedsSelfCleanup = true;
    } else {
        std::filesystem::remove(uninstExe, ec);
        std::filesystem::remove(dir, ec);
    }
    return true;
}

SetupOptions parseCommandLine() {
    SetupOptions opts{};
    int argc = 0;
    LPWSTR* argv = ::CommandLineToArgvW(::GetCommandLineW(), &argc);
    if (argv == nullptr) {
        return opts;
    }
    for (int i = 1; i < argc; ++i) {
        const std::wstring_view arg(argv[i]);
        if (arg == L"--silent" || arg == L"/S") {
            opts.silent = true;
            opts.launchAfterInstall = false;
        } else if (arg == L"--uninstall") {
            opts.uninstall = true;
        } else if (arg == L"--no-shortcuts") {
            opts.createDesktopShortcut = false;
            opts.createStartMenuShortcut = false;
        } else if (arg == L"--no-registry") {
            opts.writeRegistry = false;
        } else if (arg == L"--no-launch") {
            opts.launchAfterInstall = false;
        } else if (arg.rfind(L"--install-dir=", 0) == 0) {
            opts.installDir = std::wstring(arg.substr(14));
        } else if (arg.rfind(L"--cleanup-pid=", 0) == 0) {
            opts.cleanupWaitPid = static_cast<DWORD>(std::wcstoul(arg.substr(14).data(), nullptr, 10));
        }
    }
    ::LocalFree(argv);
    return opts;
}

} // namespace gn::setup
