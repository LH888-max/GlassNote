#pragma once

#include <filesystem>

namespace gn::storage {

struct DataPaths {
    std::filesystem::path rootDir;
    std::filesystem::path notesFile;
    std::filesystem::path archiveFile;
    std::filesystem::path settingsFile;
};

// Resolves the storage directory via GLASSNOTE_DATA_DIR -> LOCALAPPDATA/GlassNote -> cwd fallback.
[[nodiscard]] DataPaths resolveDataPaths();
[[nodiscard]] DataPaths makeDataPaths(const std::filesystem::path& rootDir);

} // namespace gn::storage
