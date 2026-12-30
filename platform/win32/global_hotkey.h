#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace gn::platform {

enum class HotkeyModifiers : uint32_t {
    None    = 0,
    Alt     = 1u << 0,
    Control = 1u << 1,
    Shift   = 1u << 2,
    Win     = 1u << 3,
};

[[nodiscard]] constexpr HotkeyModifiers operator|(
    HotkeyModifiers a, HotkeyModifiers b) noexcept {
    return static_cast<HotkeyModifiers>(
        static_cast<uint32_t>(a) | static_cast<uint32_t>(b));
}

[[nodiscard]] constexpr HotkeyModifiers operator&(
    HotkeyModifiers a, HotkeyModifiers b) noexcept {
    return static_cast<HotkeyModifiers>(
        static_cast<uint32_t>(a) & static_cast<uint32_t>(b));
}

[[nodiscard]] constexpr bool hasModifier(
    HotkeyModifiers mask, HotkeyModifiers bit) noexcept {
    return (static_cast<uint32_t>(mask) & static_cast<uint32_t>(bit)) != 0u;
}

struct HotkeyChord {
    HotkeyModifiers modifiers = HotkeyModifiers::None;
    uint32_t virtualKey = 0;

    [[nodiscard]] constexpr bool isValid() const noexcept {
        return modifiers != HotkeyModifiers::None && virtualKey != 0;
    }
    [[nodiscard]] constexpr bool operator==(const HotkeyChord&) const noexcept = default;
};

// Pure C++20 parser & formatter for user hotkey specs (e.g. "Alt+N", "Ctrl+Shift+S", "Alt+F2").
[[nodiscard]] bool parseHotkeyChord(
    std::string_view spec, HotkeyChord& outChord, std::string& error);

[[nodiscard]] std::string formatHotkeyChord(const HotkeyChord& chord);

struct HotkeyBindingStatus {
    uint32_t id = 0;
    std::string spec;
    bool registered = false;
    std::string errorMessage;
};

// Pure C++20 facade for global Win32 RegisterHotKey bindings (hides HWND_MESSAGE via PImpl).
class GlobalHotkeyHost final {
public:
    struct Impl;

    GlobalHotkeyHost();
    ~GlobalHotkeyHost();

    GlobalHotkeyHost(const GlobalHotkeyHost&) = delete;
    GlobalHotkeyHost& operator=(const GlobalHotkeyHost&) = delete;

    [[nodiscard]] bool initialize(std::string& error);
    void shutdown() noexcept;
    [[nodiscard]] bool isInitialized() const noexcept;

    [[nodiscard]] bool registerHotkey(
        uint32_t id,
        std::string_view spec,
        std::function<void()> callback,
        std::string& error);

    void unregisterHotkey(uint32_t id) noexcept;
    void unregisterAll() noexcept;

    [[nodiscard]] bool isRegistered(uint32_t id) const noexcept;
    [[nodiscard]] size_t registeredCount() const noexcept;

private:
    std::unique_ptr<Impl> impl_;
};

} // namespace gn::platform
