#pragma once

#include "domain/app_settings.h"
#include "storage/atomic_json_writer.h"

#include <filesystem>
#include <string>

namespace gn::storage {

// In-memory cached preferences with atomic JSON persistence and .bak recovery.
// Reads are O(1) with zero disk I/O; no-op updates skip redundant disk writes.
class CachedPreferences final {
public:
    CachedPreferences(std::filesystem::path filePath, IFileOps& fileOps);

    [[nodiscard]] LoadOutcome load();
    [[nodiscard]] const domain::AppSettings& get() const noexcept { return cached_; }
    [[nodiscard]] bool isLoaded() const noexcept { return loaded_; }

    // Sanitizes and persists if changed. Returns true on success (including no-op).
    [[nodiscard]] bool update(domain::AppSettings next, std::string& error, bool* outChanged = nullptr);

    [[nodiscard]] const std::filesystem::path& filePath() const noexcept { return filePath_; }

private:
    std::filesystem::path filePath_;
    AtomicJsonWriter writer_;
    domain::AppSettings cached_{};
    bool loaded_ = false;
};

} // namespace gn::storage
