#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace gn::platform {

// Injectable pure C++20 seam for HKCU Run key (keeps T1 tests hermetic without touching real registry).
class IRegistryRunStore {
public:
    virtual ~IRegistryRunStore() = default;

    [[nodiscard]] virtual std::optional<std::string> readEntry(
        std::string_view valueName, std::string& error) const = 0;

    [[nodiscard]] virtual bool writeEntry(
        std::string_view valueName, std::string_view commandUtf8, std::string& error) = 0;

    [[nodiscard]] virtual bool removeEntry(
        std::string_view valueName, std::string& error) = 0;
};

class Win32RegistryRunStore final : public IRegistryRunStore {
public:
    [[nodiscard]] std::optional<std::string> readEntry(
        std::string_view valueName, std::string& error) const override;

    [[nodiscard]] bool writeEntry(
        std::string_view valueName, std::string_view commandUtf8, std::string& error) override;

    [[nodiscard]] bool removeEntry(
        std::string_view valueName, std::string& error) override;
};

// Manages silent launch-at-startup registration under HKCU\Software\Microsoft\Windows\CurrentVersion\Run.
class StartupRegistration final {
public:
    static constexpr std::string_view kDefaultValueName = "GlassNote";

    explicit StartupRegistration(IRegistryRunStore& store) noexcept : store_(store) {}

    [[nodiscard]] static std::string formatLaunchCommand(
        std::string_view exePathUtf8, bool silent = true);

    [[nodiscard]] static std::string queryCurrentExecutablePath();

    [[nodiscard]] bool setEnabled(
        bool enabled, std::string_view exePathUtf8, std::string& error);

    [[nodiscard]] bool isEnabled(bool& outEnabled, std::string& error) const;

private:
    IRegistryRunStore& store_;
};

} // namespace gn::platform
