#pragma once

// Win32-only RAII handle wrappers. Confined strictly to platform/ implementation files.
#include <windows.h>

#include <ole2.h>

#include <utility>

namespace gn::platform::win32 {

template <typename HandleT, typename CloserFn, HandleT InvalidValue = nullptr>
class UniqueWinHandle final {
public:
    UniqueWinHandle() noexcept = default;
    explicit UniqueWinHandle(HandleT handle) noexcept : handle_(handle) {}

    ~UniqueWinHandle() noexcept { reset(); }

    UniqueWinHandle(const UniqueWinHandle&) = delete;
    UniqueWinHandle& operator=(const UniqueWinHandle&) = delete;

    UniqueWinHandle(UniqueWinHandle&& other) noexcept
        : handle_(std::exchange(other.handle_, InvalidValue)) {}

    UniqueWinHandle& operator=(UniqueWinHandle&& other) noexcept {
        if (this != &other) {
            reset();
            handle_ = std::exchange(other.handle_, InvalidValue);
        }
        return *this;
    }

    [[nodiscard]] HandleT get() const noexcept { return handle_; }
    [[nodiscard]] explicit operator bool() const noexcept { return handle_ != InvalidValue; }

    HandleT release() noexcept { return std::exchange(handle_, InvalidValue); }

    void reset(HandleT next = InvalidValue) noexcept {
        HandleT old = std::exchange(handle_, next);
        if (old != InvalidValue) {
            CloserFn{}(old);
        }
    }

    HandleT* put() noexcept {
        reset();
        return &handle_;
    }

private:
    HandleT handle_ = InvalidValue;
};

struct HwndCloser {
    void operator()(HWND h) const noexcept { ::DestroyWindow(h); }
};
struct HmoduleCloser {
    void operator()(HMODULE h) const noexcept { ::FreeLibrary(h); }
};
struct HiconCloser {
    void operator()(HICON h) const noexcept { ::DestroyIcon(h); }
};
struct RegKeyCloser {
    void operator()(HKEY h) const noexcept { ::RegCloseKey(h); }
};
struct GdiObjCloser {
    void operator()(HGDIOBJ h) const noexcept { ::DeleteObject(h); }
};
struct KernelHandleCloser {
    void operator()(HANDLE h) const noexcept { ::CloseHandle(h); }
};

using UniqueHwnd = UniqueWinHandle<HWND, HwndCloser, nullptr>;
using UniqueHmodule = UniqueWinHandle<HMODULE, HmoduleCloser, nullptr>;
using UniqueHicon = UniqueWinHandle<HICON, HiconCloser, nullptr>;
using UniqueRegKey = UniqueWinHandle<HKEY, RegKeyCloser, nullptr>;
using UniqueGdiObj = UniqueWinHandle<HGDIOBJ, GdiObjCloser, nullptr>;
using UniqueHandle = UniqueWinHandle<HANDLE, KernelHandleCloser, nullptr>;

// Scoped OLE STA initialization guard (required by MSFTEDIT clipboard & TSF Chinese Pinyin IME).
class ScopedOleInit final {
public:
    ScopedOleInit() noexcept {
        const HRESULT hr = ::OleInitialize(nullptr);
        if (SUCCEEDED(hr)) {
            shouldUninit_ = true;
            ok_ = true;
        } else if (hr == RPC_E_CHANGED_MODE) {
            ok_ = true;
        }
    }

    ~ScopedOleInit() noexcept {
        if (shouldUninit_) {
            ::OleUninitialize();
        }
    }

    ScopedOleInit(const ScopedOleInit&) = delete;
    ScopedOleInit& operator=(const ScopedOleInit&) = delete;

    [[nodiscard]] bool ok() const noexcept { return ok_; }

private:
    bool shouldUninit_ = false;
    bool ok_ = false;
};

} // namespace gn::platform::win32
