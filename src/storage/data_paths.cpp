#include "storage/data_paths.h"

#include <cstdlib>
#include <memory>
#include <string>

namespace gn::storage {

namespace {

struct FreeDeleter {
    void operator()(void* ptr) const noexcept { std::free(ptr); }
};

[[nodiscard]] std::filesystem::path readEnvPath(const char* name, const wchar_t* wideName) {
#ifdef _WIN32
    (void)name;
    wchar_t* raw = nullptr;
    size_t len = 0;
    if (_wdupenv_s(&raw, &len, wideName) != 0 || raw == nullptr) {
        return {};
    }
    std::unique_ptr<wchar_t, FreeDeleter> guard(raw);
    return std::filesystem::path(guard.get());
#else
    (void)wideName;
    const char* val = std::getenv(name);
    return val != nullptr ? std::filesystem::path(val) : std::filesystem::path();
#endif
}

} // namespace

DataPaths makeDataPaths(const std::filesystem::path& rootDir) {
    DataPaths paths;
    paths.rootDir = rootDir;
    paths.notesFile = rootDir / "notes.json";
    paths.archiveFile = rootDir / "archive.json";
    paths.settingsFile = rootDir / "settings.json";
    return paths;
}

DataPaths resolveDataPaths() {
    if (auto overrideDir = readEnvPath("GLASSNOTE_DATA_DIR", L"GLASSNOTE_DATA_DIR");
        !overrideDir.empty()) {
        return makeDataPaths(std::move(overrideDir));
    }
    if (auto localAppData = readEnvPath("LOCALAPPDATA", L"LOCALAPPDATA");
        !localAppData.empty()) {
        return makeDataPaths(localAppData / "GlassNote");
    }
    std::error_code ec;
    auto fallback = std::filesystem::current_path(ec);
    if (ec || fallback.empty()) {
        fallback = std::filesystem::path(".");
    }
    return makeDataPaths(fallback / "GlassNoteData");
}

} // namespace gn::storage
