#include "win32/single_instance_ipc.h"

#include "win32/win_handle.h"

#include <cstdint>
#include <cstdio>

namespace gn::platform {

namespace {

inline constexpr wchar_t kIpcClassName[] = L"GlassNoteSingleInstanceIpcV1";
inline constexpr ULONG_PTR kIpcCopyDataMagic = 0x474E4950u; // "GNIP"
inline constexpr size_t kMaxIpcPayloadBytes = 4096u;

[[nodiscard]] std::wstring asciiToWide(std::string_view s) {
    std::wstring out;
    out.reserve(s.size());
    for (char c : s) {
        out.push_back(static_cast<wchar_t>(static_cast<unsigned char>(c)));
    }
    return out;
}

} // namespace

std::string computeInstanceChannelKey(std::string_view seedUtf8) {
    // 64-bit FNV-1a over normalized seed (case-folded ASCII for Windows path equivalence).
    uint64_t hash = 14695981039346656037ull;
    for (unsigned char ch : seedUtf8) {
        if (ch >= 'A' && ch <= 'Z') {
            ch = static_cast<unsigned char>(ch - 'A' + 'a');
        } else if (ch == '\\') {
            ch = '/';
        }
        hash ^= static_cast<uint64_t>(ch);
        hash *= 1099511628211ull;
    }
    char buf[24]{};
    std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(hash));
    return std::string(buf);
}

struct SingleInstanceIpc::Impl {
    win32::UniqueHandle mutexHandle;
    win32::UniqueHwnd receiverHwnd;
    std::shared_ptr<bool> aliveToken = std::make_shared<bool>(true);
    MessageCallback onMessage;
    bool primary = false;

    static bool ensureClassRegistered() noexcept {
        static const bool ok = []() noexcept -> bool {
            WNDCLASSEXW wc{};
            wc.cbSize = sizeof(wc);
            wc.lpfnWndProc = &Impl::wndProc;
            wc.hInstance = ::GetModuleHandleW(nullptr);
            wc.lpszClassName = kIpcClassName;
            return ::RegisterClassExW(&wc) != 0 || ::GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
        }();
        return ok;
    }

    static LRESULT CALLBACK wndProc(HWND h, UINT msg, WPARAM wparam, LPARAM lparam) {
        Impl* self = nullptr;
        if (msg == WM_NCCREATE) {
            const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lparam);
            self = static_cast<Impl*>(cs->lpCreateParams);
            ::SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        } else {
            self = reinterpret_cast<Impl*>(::GetWindowLongPtrW(h, GWLP_USERDATA));
        }

        if (self != nullptr && msg == WM_COPYDATA) {
            const auto* cds = reinterpret_cast<const COPYDATASTRUCT*>(lparam);
            if (cds != nullptr && cds->dwData == kIpcCopyDataMagic
                && cds->cbData <= kMaxIpcPayloadBytes) {
                std::string payload;
                if (cds->cbData > 0 && cds->lpData != nullptr) {
                    payload.assign(static_cast<const char*>(cds->lpData), cds->cbData);
                }
                const auto guard = self->aliveToken;
                if (self->onMessage) {
                    auto cb = self->onMessage;
                    cb(payload);
                }
                if (!*guard) {
                    return TRUE;
                }
                return TRUE;
            }
            return FALSE;
        }
        return ::DefWindowProcW(h, msg, wparam, lparam);
    }
};

SingleInstanceIpc::SingleInstanceIpc() : impl_(std::make_unique<Impl>()) {}

SingleInstanceIpc::~SingleInstanceIpc() {
    release();
}

SingleInstanceRole SingleInstanceIpc::acquireOrNotifyPrimary(
    std::string_view channelKey,
    std::string_view wakePayloadUtf8,
    MessageCallback onSecondaryMessage,
    std::string& error) {
    error.clear();
    release();
    impl_->aliveToken = std::make_shared<bool>(true);

    const std::string safeKey = channelKey.empty()
        ? computeInstanceChannelKey("default")
        : std::string(channelKey);
    const std::wstring mutexName = L"Local\\GlassNote_Inst_" + asciiToWide(safeKey);
    const std::wstring windowTitle = L"GlassNote_IPC_" + asciiToWide(safeKey);

    ::SetLastError(0);
    HANDLE rawMutex = ::CreateMutexW(nullptr, FALSE, mutexName.c_str());
    if (rawMutex == nullptr) {
        error = "CreateMutexW failed for single-instance lock";
        return SingleInstanceRole::Failed;
    }
    const DWORD createErr = ::GetLastError();
    win32::UniqueHandle mutexGuard(rawMutex);

    if (createErr == ERROR_ALREADY_EXISTS) {
        // Another primary owns this channel. Wait up to 500ms if primary is still creating its IPC HWND.
        HWND target = nullptr;
        for (int attempt = 0; attempt < 20 && target == nullptr; ++attempt) {
            target = ::FindWindowExW(HWND_MESSAGE, nullptr, kIpcClassName, windowTitle.c_str());
            if (target == nullptr) {
                ::Sleep(25);
            }
        }
        if (target != nullptr) {
            DWORD targetPid = 0;
            (void)::GetWindowThreadProcessId(target, &targetPid);
            if (targetPid != 0) {
                (void)::AllowSetForegroundWindow(targetPid);
            }
            const std::string bounded = wakePayloadUtf8.size() > kMaxIpcPayloadBytes
                ? std::string(wakePayloadUtf8.substr(0, kMaxIpcPayloadBytes))
                : std::string(wakePayloadUtf8);
            COPYDATASTRUCT cds{};
            cds.dwData = kIpcCopyDataMagic;
            cds.cbData = static_cast<DWORD>(bounded.size());
            cds.lpData = bounded.empty() ? nullptr : const_cast<char*>(bounded.data());
            DWORD_PTR result = 0;
            (void)::SendMessageTimeoutW(
                target,
                WM_COPYDATA,
                0,
                reinterpret_cast<LPARAM>(&cds),
                SMTO_ABORTIFHUNG | SMTO_BLOCK,
                1500,
                &result);
        }
        return SingleInstanceRole::SecondaryNotified;
    }

    if (!Impl::ensureClassRegistered()) {
        error = "RegisterClassExW failed for SingleInstanceIpc";
        return SingleInstanceRole::Failed;
    }

    HWND h = ::CreateWindowExW(
        0,
        kIpcClassName,
        windowTitle.c_str(),
        0,
        0, 0, 0, 0,
        HWND_MESSAGE,
        nullptr,
        ::GetModuleHandleW(nullptr),
        impl_.get());
    if (h == nullptr) {
        error = "CreateWindowExW(HWND_MESSAGE) failed for SingleInstanceIpc";
        return SingleInstanceRole::Failed;
    }

    impl_->mutexHandle = std::move(mutexGuard);
    impl_->receiverHwnd.reset(h);
    impl_->onMessage = std::move(onSecondaryMessage);
    impl_->primary = true;
    return SingleInstanceRole::Primary;
}

void SingleInstanceIpc::pumpPendingMessages() noexcept {
    if (!impl_ || !impl_->receiverHwnd) {
        return;
    }
    MSG msg{};
    while (::PeekMessageW(&msg, impl_->receiverHwnd.get(), 0, 0, PM_REMOVE)) {
        ::TranslateMessage(&msg);
        ::DispatchMessageW(&msg);
    }
}

void SingleInstanceIpc::release() noexcept {
    if (!impl_) {
        return;
    }
    if (impl_->aliveToken) {
        *impl_->aliveToken = false;
    }
    impl_->receiverHwnd.reset();
    impl_->mutexHandle.reset();
    impl_->onMessage = nullptr;
    impl_->primary = false;
}

bool SingleInstanceIpc::isPrimary() const noexcept {
    return impl_ && impl_->primary;
}

} // namespace gn::platform
