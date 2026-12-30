#include "win32/global_hotkey.h"

#include "win32/win_handle.h"

#include <algorithm>
#include <cctype>
#include <unordered_map>
#include <vector>

namespace gn::platform {

namespace {

inline constexpr wchar_t kHotkeyClassName[] = L"GlassNoteGlobalHotkeyHostV1";

[[nodiscard]] std::string trimAndUpper(std::string_view sv) {
    size_t start = 0;
    while (start < sv.size() && std::isspace(static_cast<unsigned char>(sv[start]))) {
        ++start;
    }
    size_t end = sv.size();
    while (end > start && std::isspace(static_cast<unsigned char>(sv[end - 1]))) {
        --end;
    }
    std::string out;
    out.reserve(end - start);
    for (size_t i = start; i < end; ++i) {
        out.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(sv[i]))));
    }
    return out;
}

[[nodiscard]] uint32_t parseVirtualKeyToken(std::string_view upperToken) noexcept {
    if (upperToken.size() == 1) {
        const char c = upperToken[0];
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
            return static_cast<uint32_t>(static_cast<unsigned char>(c));
        }
        return 0;
    }
    if (upperToken.size() >= 2 && upperToken[0] == 'F') {
        int num = 0;
        bool allDigits = true;
        for (size_t i = 1; i < upperToken.size(); ++i) {
            if (upperToken[i] < '0' || upperToken[i] > '9') {
                allDigits = false;
                break;
            }
            num = num * 10 + (upperToken[i] - '0');
        }
        if (allDigits && num >= 1 && num <= 24) {
            return static_cast<uint32_t>(VK_F1 + (num - 1));
        }
    }
    if (upperToken == "SPACE") return VK_SPACE;
    if (upperToken == "TAB") return VK_TAB;
    if (upperToken == "ENTER" || upperToken == "RETURN") return VK_RETURN;
    if (upperToken == "ESC" || upperToken == "ESCAPE") return VK_ESCAPE;
    if (upperToken == "INSERT" || upperToken == "INS") return VK_INSERT;
    if (upperToken == "HOME") return VK_HOME;
    if (upperToken == "END") return VK_END;
    if (upperToken == "UP") return VK_UP;
    if (upperToken == "DOWN") return VK_DOWN;
    if (upperToken == "LEFT") return VK_LEFT;
    if (upperToken == "RIGHT") return VK_RIGHT;
    return 0;
}

[[nodiscard]] UINT toWin32Modifiers(HotkeyModifiers mods) noexcept {
    UINT out = MOD_NOREPEAT;
    if (hasModifier(mods, HotkeyModifiers::Alt)) out |= MOD_ALT;
    if (hasModifier(mods, HotkeyModifiers::Control)) out |= MOD_CONTROL;
    if (hasModifier(mods, HotkeyModifiers::Shift)) out |= MOD_SHIFT;
    if (hasModifier(mods, HotkeyModifiers::Win)) out |= MOD_WIN;
    return out;
}

} // namespace

bool parseHotkeyChord(std::string_view spec, HotkeyChord& outChord, std::string& error) {
    outChord = {};
    error.clear();

    if (spec.empty()) {
        error = "快捷键不能为空";
        return false;
    }

    size_t pos = 0;
    uint32_t keyCount = 0;
    while (pos <= spec.size()) {
        const size_t plus = spec.find('+', pos);
        const std::string_view raw = (plus == std::string_view::npos)
            ? spec.substr(pos)
            : spec.substr(pos, plus - pos);
        const std::string token = trimAndUpper(raw);
        if (token.empty()) {
            error = "快捷键格式无效（包含空键位）";
            outChord = {};
            return false;
        }

        if (token == "ALT") {
            outChord.modifiers = outChord.modifiers | HotkeyModifiers::Alt;
        } else if (token == "CTRL" || token == "CONTROL") {
            outChord.modifiers = outChord.modifiers | HotkeyModifiers::Control;
        } else if (token == "SHIFT") {
            outChord.modifiers = outChord.modifiers | HotkeyModifiers::Shift;
        } else if (token == "WIN" || token == "SUPER" || token == "META") {
            outChord.modifiers = outChord.modifiers | HotkeyModifiers::Win;
        } else {
            const uint32_t vk = parseVirtualKeyToken(token);
            if (vk == 0) {
                error = "不支持的按键: " + token;
                outChord = {};
                return false;
            }
            if (keyCount > 0) {
                error = "快捷键只能包含一个主键";
                outChord = {};
                return false;
            }
            outChord.virtualKey = vk;
            ++keyCount;
        }

        if (plus == std::string_view::npos) {
            break;
        }
        pos = plus + 1;
    }

    if (outChord.modifiers == HotkeyModifiers::None) {
        error = "全局快捷键至少需要一个修饰键（Alt / Ctrl / Shift / Win）";
        outChord = {};
        return false;
    }
    if (outChord.virtualKey == 0) {
        error = "快捷键缺少主键";
        outChord = {};
        return false;
    }
    return true;
}

std::string formatHotkeyChord(const HotkeyChord& chord) {
    if (!chord.isValid()) {
        return {};
    }
    std::string out;
    auto append = [&out](std::string_view part) {
        if (!out.empty()) {
            out.push_back('+');
        }
        out.append(part);
    };
    if (hasModifier(chord.modifiers, HotkeyModifiers::Control)) append("Ctrl");
    if (hasModifier(chord.modifiers, HotkeyModifiers::Alt)) append("Alt");
    if (hasModifier(chord.modifiers, HotkeyModifiers::Shift)) append("Shift");
    if (hasModifier(chord.modifiers, HotkeyModifiers::Win)) append("Win");

    const uint32_t vk = chord.virtualKey;
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) {
        char buf[2] = {static_cast<char>(vk), '\0'};
        append(buf);
    } else if (vk >= VK_F1 && vk <= VK_F24) {
        append("F" + std::to_string(vk - VK_F1 + 1));
    } else if (vk == VK_SPACE) {
        append("Space");
    } else if (vk == VK_TAB) {
        append("Tab");
    } else if (vk == VK_RETURN) {
        append("Enter");
    } else if (vk == VK_ESCAPE) {
        append("Esc");
    } else if (vk == VK_INSERT) {
        append("Insert");
    } else if (vk == VK_HOME) {
        append("Home");
    } else if (vk == VK_END) {
        append("End");
    } else if (vk == VK_UP) {
        append("Up");
    } else if (vk == VK_DOWN) {
        append("Down");
    } else if (vk == VK_LEFT) {
        append("Left");
    } else if (vk == VK_RIGHT) {
        append("Right");
    } else {
        append("VK" + std::to_string(vk));
    }
    return out;
}

struct GlobalHotkeyHost::Impl {
    win32::UniqueHwnd hwnd;
    std::shared_ptr<bool> aliveToken = std::make_shared<bool>(true);
    std::unordered_map<uint32_t, std::function<void()>> bindings;

    static bool ensureClassRegistered() noexcept {
        static const bool ok = []() noexcept -> bool {
            WNDCLASSEXW wc{};
            wc.cbSize = sizeof(wc);
            wc.lpfnWndProc = &Impl::wndProc;
            wc.hInstance = ::GetModuleHandleW(nullptr);
            wc.lpszClassName = kHotkeyClassName;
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

        if (self != nullptr && msg == WM_HOTKEY) {
            const auto guard = self->aliveToken;
            const auto id = static_cast<uint32_t>(wparam);
            auto it = self->bindings.find(id);
            if (it != self->bindings.end() && it->second) {
                auto cb = it->second;
                cb();
            }
            if (!*guard) {
                return 0;
            }
            return 0;
        }
        return ::DefWindowProcW(h, msg, wparam, lparam);
    }
};

GlobalHotkeyHost::GlobalHotkeyHost() : impl_(std::make_unique<Impl>()) {}

GlobalHotkeyHost::~GlobalHotkeyHost() {
    shutdown();
}

bool GlobalHotkeyHost::initialize(std::string& error) {
    error.clear();
    if (impl_->hwnd) {
        return true;
    }
    impl_->aliveToken = std::make_shared<bool>(true);
    if (!Impl::ensureClassRegistered()) {
        error = "RegisterClassExW failed for GlobalHotkeyHost";
        return false;
    }
    HWND h = ::CreateWindowExW(
        0,
        kHotkeyClassName,
        L"GlassNoteHotkeys",
        0,
        0, 0, 0, 0,
        HWND_MESSAGE,
        nullptr,
        ::GetModuleHandleW(nullptr),
        impl_.get());
    if (h == nullptr) {
        error = "CreateWindowExW(HWND_MESSAGE) failed for GlobalHotkeyHost";
        return false;
    }
    impl_->hwnd.reset(h);
    return true;
}

void GlobalHotkeyHost::shutdown() noexcept {
    if (!impl_) {
        return;
    }
    if (impl_->aliveToken) {
        *impl_->aliveToken = false;
    }
    unregisterAll();
    impl_->hwnd.reset();
}

bool GlobalHotkeyHost::isInitialized() const noexcept {
    return impl_ && static_cast<bool>(impl_->hwnd);
}

bool GlobalHotkeyHost::registerHotkey(
    uint32_t id,
    std::string_view spec,
    std::function<void()> callback,
    std::string& error) {
    error.clear();
    if (!isInitialized() && !initialize(error)) {
        return false;
    }

    HotkeyChord chord{};
    if (!parseHotkeyChord(spec, chord, error)) {
        return false;
    }

    unregisterHotkey(id);
    if (!::RegisterHotKey(
            impl_->hwnd.get(),
            static_cast<int>(id),
            toWin32Modifiers(chord.modifiers),
            chord.virtualKey)) {
        const DWORD lastErr = ::GetLastError();
        if (lastErr == ERROR_HOTKEY_ALREADY_REGISTERED) {
            error = "快捷键 " + formatHotkeyChord(chord) + " 已被其他程序占用";
        } else {
            error = "注册全局快捷键失败 (Win32 error " + std::to_string(lastErr) + ")";
        }
        return false;
    }
    impl_->bindings[id] = std::move(callback);
    return true;
}

void GlobalHotkeyHost::unregisterHotkey(uint32_t id) noexcept {
    if (!impl_ || !impl_->hwnd) {
        return;
    }
    auto it = impl_->bindings.find(id);
    if (it != impl_->bindings.end()) {
        (void)::UnregisterHotKey(impl_->hwnd.get(), static_cast<int>(id));
        impl_->bindings.erase(it);
    }
}

void GlobalHotkeyHost::unregisterAll() noexcept {
    if (!impl_) {
        return;
    }
    if (impl_->hwnd) {
        for (const auto& [id, _] : impl_->bindings) {
            (void)::UnregisterHotKey(impl_->hwnd.get(), static_cast<int>(id));
        }
    }
    impl_->bindings.clear();
}

bool GlobalHotkeyHost::isRegistered(uint32_t id) const noexcept {
    return impl_ && impl_->bindings.find(id) != impl_->bindings.end();
}

size_t GlobalHotkeyHost::registeredCount() const noexcept {
    return impl_ ? impl_->bindings.size() : 0u;
}

} // namespace gn::platform
