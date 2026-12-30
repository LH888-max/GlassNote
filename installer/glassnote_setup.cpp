#include "installer_ops.h"

#include <commctrl.h>
#include <objbase.h>
#include <shobjidl.h>
#include <wrl/client.h>

#include <cmath>
#include <filesystem>
#include <string>

namespace {

using namespace gn::setup;

constexpr int kCtrlPathEdit = 1001;
constexpr int kCtrlBrowseBtn = 1002;
constexpr int kCtrlDesktopChk = 1003;
constexpr int kCtrlStartMenuChk = 1004;
constexpr int kCtrlStartupChk = 1005;
constexpr int kCtrlLaunchChk = 1006;
constexpr int kCtrlInstallBtn = 1007;
constexpr int kCtrlCancelBtn = 1008;
constexpr int kCtrlStatusLbl = 1009;

struct WizardState {
    HWND hwnd = nullptr;
    HWND pathEdit = nullptr;
    HWND desktopChk = nullptr;
    HWND startMenuChk = nullptr;
    HWND startupChk = nullptr;
    HWND launchChk = nullptr;
    HWND statusLbl = nullptr;
    HFONT uiFont = nullptr;
    HFONT titleFont = nullptr;
    HICON bannerIcon = nullptr;
    float dpi = 1.0f;
    int exitCode = 0;
};

[[nodiscard]] int sc(const WizardState& st, int dip) noexcept {
    return static_cast<int>(std::lround(static_cast<float>(dip) * st.dpi));
}

void pickFolderDialog(WizardState& st) {
    Microsoft::WRL::ComPtr<IFileOpenDialog> dlg;
    if (FAILED(::CoCreateInstance(
            CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(dlg.GetAddressOf())))
        || !dlg) {
        return;
    }
    DWORD flags = 0;
    (void)dlg->GetOptions(&flags);
    (void)dlg->SetOptions(flags | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    (void)dlg->SetTitle(L"选择 GlassNote 安装目录");
    if (SUCCEEDED(dlg->Show(st.hwnd))) {
        Microsoft::WRL::ComPtr<IShellItem> item;
        PWSTR path = nullptr;
        if (SUCCEEDED(dlg->GetResult(item.GetAddressOf())) && item
            && SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path != nullptr) {
            std::filesystem::path chosen(path);
            ::CoTaskMemFree(path);
            if (chosen.filename() != L"GlassNote") {
                chosen /= L"GlassNote";
            }
            ::SetWindowTextW(st.pathEdit, chosen.c_str());
        }
    }
}

LRESULT CALLBACK wizardWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    WizardState* st = reinterpret_cast<WizardState*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lp);
        st = static_cast<WizardState*>(cs->lpCreateParams);
        ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
        st->hwnd = hwnd;
        st->dpi = static_cast<float>(::GetDpiForWindow(hwnd)) / 96.0f;
        return TRUE;
    }
    if (st == nullptr) {
        return ::DefWindowProcW(hwnd, msg, wp, lp);
    }

    switch (msg) {
        case WM_CREATE: {
            st->uiFont = ::CreateFontW(
                -sc(*st, 14), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
            st->titleFont = ::CreateFontW(
                -sc(*st, 20), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
            st->bannerIcon = static_cast<HICON>(::LoadImageW(
                ::GetModuleHandleW(nullptr), MAKEINTRESOURCEW(kAppIconResId),
                IMAGE_ICON, sc(*st, 48), sc(*st, 48), LR_DEFAULTCOLOR));

            auto makeCtrl = [&](const wchar_t* cls, const wchar_t* text, DWORD style,
                                int x, int y, int w, int h, int id, HFONT font = nullptr) -> HWND {
                HWND c = ::CreateWindowExW(
                    0, cls, text, WS_CHILD | WS_VISIBLE | style,
                    sc(*st, x), sc(*st, y), sc(*st, w), sc(*st, h),
                    hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                    ::GetModuleHandleW(nullptr), nullptr);
                ::SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(font ? font : st->uiFont), TRUE);
                return c;
            };

            const std::wstring title = std::wstring(L"GlassNote v") + GN_SETUP_VERSION_W;
            makeCtrl(L"STATIC", title.c_str(), SS_LEFT, 82, 22, 340, 28, 0, st->titleFont);
            makeCtrl(L"STATIC", L"Windows 11 液态玻璃浮动便签 · 纯本地零遥测", SS_LEFT, 82, 52, 360, 20, 0);
            makeCtrl(L"STATIC", L"安装目录：", SS_LEFT, 24, 96, 120, 20, 0);

            st->pathEdit = ::CreateWindowExW(
                WS_EX_CLIENTEDGE, L"EDIT", defaultInstallDir().c_str(),
                WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                sc(*st, 24), sc(*st, 118), sc(*st, 342), sc(*st, 28),
                hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlPathEdit)),
                ::GetModuleHandleW(nullptr), nullptr);
            ::SendMessageW(st->pathEdit, WM_SETFONT, reinterpret_cast<WPARAM>(st->uiFont), TRUE);

            makeCtrl(L"BUTTON", L"浏览...", BS_PUSHBUTTON, 374, 118, 74, 28, kCtrlBrowseBtn);

            st->desktopChk = makeCtrl(L"BUTTON", L"创建桌面快捷方式", BS_AUTOCHECKBOX, 24, 162, 220, 22, kCtrlDesktopChk);
            st->startMenuChk = makeCtrl(L"BUTTON", L"创建开始菜单快捷方式", BS_AUTOCHECKBOX, 24, 190, 220, 22, kCtrlStartMenuChk);
            st->startupChk = makeCtrl(L"BUTTON", L"开机静默启动 GlassNote", BS_AUTOCHECKBOX, 24, 218, 240, 22, kCtrlStartupChk);
            st->launchChk = makeCtrl(L"BUTTON", L"安装完成后立即启动 GlassNote", BS_AUTOCHECKBOX, 24, 246, 260, 22, kCtrlLaunchChk);
            ::SendMessageW(st->desktopChk, BM_SETCHECK, BST_CHECKED, 0);
            ::SendMessageW(st->startMenuChk, BM_SETCHECK, BST_CHECKED, 0);
            ::SendMessageW(st->launchChk, BM_SETCHECK, BST_CHECKED, 0);

            st->statusLbl = makeCtrl(L"STATIC", L"无需管理员权限，安装至当前用户目录，可随时通过系统设置卸载。",
                SS_LEFT, 24, 282, 424, 20, kCtrlStatusLbl);

            makeCtrl(L"BUTTON", L"立即安装", BS_DEFPUSHBUTTON, 272, 316, 92, 32, kCtrlInstallBtn);
            makeCtrl(L"BUTTON", L"取消", BS_PUSHBUTTON, 372, 316, 76, 32, kCtrlCancelBtn);
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = ::BeginPaint(hwnd, &ps);
            RECT rc{};
            ::GetClientRect(hwnd, &rc);
            ::FillRect(hdc, &rc, reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1));
            if (st->bannerIcon != nullptr) {
                ::DrawIconEx(hdc, sc(*st, 24), sc(*st, 22), st->bannerIcon,
                    sc(*st, 48), sc(*st, 48), 0, nullptr, DI_NORMAL);
            }
            ::EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_CTLCOLORSTATIC: {
            HDC hdc = reinterpret_cast<HDC>(wp);
            ::SetBkMode(hdc, TRANSPARENT);
            return reinterpret_cast<LRESULT>(::GetSysColorBrush(COLOR_WINDOW));
        }
        case WM_COMMAND: {
            const int id = LOWORD(wp);
            if (id == kCtrlBrowseBtn) {
                pickFolderDialog(*st);
                return 0;
            }
            if (id == kCtrlCancelBtn) {
                ::DestroyWindow(hwnd);
                return 0;
            }
            if (id == kCtrlInstallBtn) {
                wchar_t dirBuf[1024]{};
                ::GetWindowTextW(st->pathEdit, dirBuf, 1024);
                SetupOptions opts{};
                opts.installDir = dirBuf;
                opts.createDesktopShortcut = (::SendMessageW(st->desktopChk, BM_GETCHECK, 0, 0) == BST_CHECKED);
                opts.createStartMenuShortcut = (::SendMessageW(st->startMenuChk, BM_GETCHECK, 0, 0) == BST_CHECKED);
                opts.registerStartup = (::SendMessageW(st->startupChk, BM_GETCHECK, 0, 0) == BST_CHECKED);
                opts.launchAfterInstall = (::SendMessageW(st->launchChk, BM_GETCHECK, 0, 0) == BST_CHECKED);

                std::wstring err;
                if (performInstall(opts, err)) {
                    ::MessageBoxW(hwnd,
                        L"GlassNote 已安装完成！\r\n可从桌面或开始菜单启动，随时可在系统「已安装的应用」中卸载。",
                        L"GlassNote 安装完成", MB_OK | MB_ICONINFORMATION);
                    ::DestroyWindow(hwnd);
                } else {
                    ::MessageBoxW(hwnd, err.c_str(), L"GlassNote 安装失败", MB_OK | MB_ICONERROR);
                }
                return 0;
            }
            break;
        }
        case WM_DESTROY:
            if (st->uiFont) ::DeleteObject(st->uiFont);
            if (st->titleFont) ::DeleteObject(st->titleFont);
            if (st->bannerIcon) ::DestroyIcon(st->bannerIcon);
            ::PostQuitMessage(st->exitCode);
            return 0;
        default:
            break;
    }
    return ::DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int) {
    (void)::SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    (void)::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_STANDARD_CLASSES};
    ::InitCommonControlsEx(&icc);

    SetupOptions opts = parseCommandLine();
    if (opts.cleanupWaitPid != 0u && !opts.installDir.empty()) {
        if (HANDLE hParent = ::OpenProcess(SYNCHRONIZE, FALSE, opts.cleanupWaitPid)) {
            (void)::WaitForSingleObject(hParent, 4000u);
            ::CloseHandle(hParent);
        }
        const std::filesystem::path dir(opts.installDir);
        if (isValidInstallDir(dir)) {
            for (int attempt = 0; attempt < 10; ++attempt) {
                std::error_code ec;
                std::filesystem::remove(dir / L"Uninstall.exe", ec);
                std::filesystem::remove(dir, ec);
                if (!std::filesystem::exists(dir / L"Uninstall.exe", ec)) {
                    break;
                }
                ::Sleep(150);
            }
        }
        (void)::MoveFileExW(selfExePath().c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
        ::CoUninitialize();
        return 0;
    }

    if (opts.uninstall) {
        if (!opts.silent) {
            const int confirm = ::MessageBoxW(
                nullptr,
                L"确定要卸载 GlassNote 液态玻璃便签吗？",
                L"卸载 GlassNote",
                MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2);
            if (confirm != IDYES) {
                ::CoUninitialize();
                return 0;
            }
            const int keepData = ::MessageBoxW(
                nullptr,
                L"是否保留您的便签与归档数据？（建议选择「是」以便重装后自动恢复）",
                L"卸载 GlassNote",
                MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON1);
            opts.removeUserData = (keepData == IDNO);
        }
        bool needsSelfCleanup = false;
        std::wstring uninstErr;
        const bool ok = performUninstall(opts, needsSelfCleanup, uninstErr);
        if (!ok) {
            if (!opts.silent) {
                ::MessageBoxW(nullptr, uninstErr.c_str(), L"卸载失败", MB_OK | MB_ICONERROR);
            }
            ::CoUninitialize();
            return 1;
        }
        if (!opts.silent) {
            ::MessageBoxW(nullptr, L"GlassNote 已卸载完成。", L"卸载完成", MB_OK | MB_ICONINFORMATION);
        }
        if (needsSelfCleanup) {
            const std::filesystem::path dir = opts.installDir.empty()
                ? std::filesystem::path(selfExePath()).parent_path()
                : std::filesystem::path(opts.installDir);
            launchZeroShellSelfCleanup(dir);
        }
        ::CoUninitialize();
        return 0;
    }

    if (opts.silent) {
        std::wstring err;
        const bool ok = performInstall(opts, err);
        ::CoUninitialize();
        return ok ? 0 : 1;
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &wizardWndProc;
    wc.hInstance = hInst;
    wc.hIcon = static_cast<HICON>(::LoadImageW(
        hInst, MAKEINTRESOURCEW(kAppIconResId), IMAGE_ICON,
        ::GetSystemMetrics(SM_CXICON), ::GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR));
    wc.hIconSm = static_cast<HICON>(::LoadImageW(
        hInst, MAKEINTRESOURCEW(kAppIconResId), IMAGE_ICON,
        ::GetSystemMetrics(SM_CXSMICON), ::GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
    wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = L"GlassNoteSetupWizardV1";
    ::RegisterClassExW(&wc);

    WizardState state{};
    const UINT sysDpi = ::GetDpiForSystem();
    const float initDpi = static_cast<float>(sysDpi) / 96.0f;
    RECT wr{0, 0, static_cast<LONG>(std::lround(472.0f * initDpi)), static_cast<LONG>(std::lround(368.0f * initDpi))};
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    ::AdjustWindowRectExForDpi(&wr, style, FALSE, 0, sysDpi);
    const int winW = wr.right - wr.left;
    const int winH = wr.bottom - wr.top;
    const int sx = (::GetSystemMetrics(SM_CXSCREEN) - winW) / 2;
    const int sy = (::GetSystemMetrics(SM_CYSCREEN) - winH) / 2;

    const std::wstring cap = std::wstring(L"GlassNote v") + GN_SETUP_VERSION_W + L" 安装向导";
    HWND hwnd = ::CreateWindowExW(
        0, wc.lpszClassName, cap.c_str(), style,
        sx, sy, winW, winH, nullptr, nullptr, hInst, &state);
    if (hwnd == nullptr) {
        ::CoUninitialize();
        return 1;
    }
    ::ShowWindow(hwnd, SW_SHOW);
    ::UpdateWindow(hwnd);

    MSG msg{};
    while (::GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!::IsDialogMessageW(hwnd, &msg)) {
            ::TranslateMessage(&msg);
            ::DispatchMessageW(&msg);
        }
    }
    ::CoUninitialize();
    return static_cast<int>(msg.wParam);
}
