#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace gn::storage {

// File I/O seam enabling fault injection (truncated writes, flush/rename failures) in T1 tests.
class IFileOps {
public:
    virtual ~IFileOps() = default;

    [[nodiscard]] virtual bool ensureDirectory(
        const std::filesystem::path& dir, std::string& error) = 0;
    [[nodiscard]] virtual bool writeAndFlush(
        const std::filesystem::path& path, std::string_view bytes, std::string& error) = 0;
    [[nodiscard]] virtual bool atomicReplace(
        const std::filesystem::path& src, const std::filesystem::path& dst, std::string& error) = 0;
    [[nodiscard]] virtual bool readAll(
        const std::filesystem::path& path, std::string& outBytes, std::string& error) const = 0;
    [[nodiscard]] virtual bool exists(const std::filesystem::path& path) const noexcept = 0;
    virtual bool removeFile(const std::filesystem::path& path) noexcept = 0;
};

// Standard C++20 / CRT local filesystem implementation (zero <windows.h> dependency).
// Uses _commit(_fileno(fp)) -> FlushFileBuffers on Windows and std::filesystem::rename -> MoveFileExW.
class LocalFileOps final : public IFileOps {
public:
    [[nodiscard]] bool ensureDirectory(
        const std::filesystem::path& dir, std::string& error) override;
    [[nodiscard]] bool writeAndFlush(
        const std::filesystem::path& path, std::string_view bytes, std::string& error) override;
    [[nodiscard]] bool atomicReplace(
        const std::filesystem::path& src, const std::filesystem::path& dst, std::string& error) override;
    [[nodiscard]] bool readAll(
        const std::filesystem::path& path, std::string& outBytes, std::string& error) const override;
    [[nodiscard]] bool exists(const std::filesystem::path& path) const noexcept override;
    bool removeFile(const std::filesystem::path& path) noexcept override;
};

} // namespace gn::storage
