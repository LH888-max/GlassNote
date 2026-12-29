#pragma once

#include "storage/file_ops.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

namespace gn::storage {

enum class LoadStatus : uint8_t {
    Ok = 0,
    NotFound = 1,
    RecoveredFromBackup = 2,
    Corrupted = 3,
};

struct LoadOutcome {
    LoadStatus status = LoadStatus::NotFound;
    std::string diagnostic;

    [[nodiscard]] bool isUsable() const noexcept {
        return status == LoadStatus::Ok || status == LoadStatus::RecoveredFromBackup;
    }
};

// Enforces all 4 write invariants:
// 1. .tmp -> flush -> atomic replace + atomic .bak rotation (never poisons valid .bak)
// 2. Zero orphan .tmp files on error
// 3. Automatic .bak fallback on truncated/0-byte/invalid JSON
// 4. Zero crash even when both primary and .bak are corrupted
class AtomicJsonWriter final {
public:
    explicit AtomicJsonWriter(IFileOps& fileOps) noexcept : fileOps_(fileOps) {}

    [[nodiscard]] static std::filesystem::path tempPathFor(const std::filesystem::path& target);
    [[nodiscard]] static std::filesystem::path backupPathFor(const std::filesystem::path& target);

    using ParseCallback = std::function<bool(std::string_view jsonBytes, std::string& error)>;

    [[nodiscard]] bool writeAtomic(
        const std::filesystem::path& target,
        std::string_view jsonBytes,
        std::string& error,
        const ParseCallback& validateExisting = {});

    [[nodiscard]] LoadOutcome readWithFallback(
        const std::filesystem::path& target,
        const ParseCallback& parseFn) const;

private:
    IFileOps& fileOps_;
};

} // namespace gn::storage
