#include "storage/file_ops.h"

#include "domain/note_types.h"

#include <array>
#include <cstdio>
#include <memory>

#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

namespace gn::storage {

namespace {

struct FileCloser {
    void operator()(std::FILE* fp) const noexcept {
        if (fp != nullptr) {
            std::fclose(fp);
        }
    }
};

using ScopedFile = std::unique_ptr<std::FILE, FileCloser>;

[[nodiscard]] ScopedFile openFile(const std::filesystem::path& path, bool writeMode) {
    std::FILE* fp = nullptr;
#ifdef _WIN32
    const wchar_t* mode = writeMode ? L"wb" : L"rb";
    if (_wfopen_s(&fp, path.c_str(), mode) != 0) {
        fp = nullptr;
    }
#else
    const char* mode = writeMode ? "wb" : "rb";
    fp = std::fopen(path.c_str(), mode);
#endif
    return ScopedFile(fp);
}

[[nodiscard]] bool syncFileToDisk(std::FILE* fp) noexcept {
    if (fp == nullptr) {
        return false;
    }
    if (std::fflush(fp) != 0) {
        return false;
    }
#ifdef _WIN32
    const int fd = _fileno(fp);
    return fd >= 0 && _commit(fd) == 0;
#else
    const int fd = fileno(fp);
    return fd >= 0 && fsync(fd) == 0;
#endif
}

} // namespace

bool LocalFileOps::ensureDirectory(
    const std::filesystem::path& dir, std::string& error) {
    if (dir.empty()) {
        return true;
    }
    std::error_code ec;
    if (std::filesystem::exists(dir, ec)) {
        if (std::filesystem::is_directory(dir, ec)) {
            return true;
        }
        error = "Path exists but is not a directory";
        return false;
    }
    std::filesystem::create_directories(dir, ec);
    if (ec) {
        error = "Failed to create directory: " + ec.message();
        return false;
    }
    return true;
}

bool LocalFileOps::writeAndFlush(
    const std::filesystem::path& path, std::string_view bytes, std::string& error) {
    ScopedFile fp = openFile(path, true);
    if (!fp) {
        error = "Failed to open temporary file for writing";
        return false;
    }
    if (!bytes.empty()) {
        const size_t written = std::fwrite(bytes.data(), 1, bytes.size(), fp.get());
        if (written != bytes.size()) {
            error = "Incomplete write to file";
            return false;
        }
    }
    if (!syncFileToDisk(fp.get())) {
        error = "Failed to flush file buffers to disk";
        return false;
    }
    if (std::fclose(fp.release()) != 0) {
        error = "Failed to close written file";
        return false;
    }
    return true;
}

bool LocalFileOps::atomicReplace(
    const std::filesystem::path& src, const std::filesystem::path& dst, std::string& error) {
    std::error_code ec;
    std::filesystem::rename(src, dst, ec);
    if (ec) {
        error = "Atomic replace failed: " + ec.message();
        return false;
    }
    return true;
}

bool LocalFileOps::readAll(
    const std::filesystem::path& path, std::string& outBytes, std::string& error) const {
    outBytes.clear();
    std::error_code ec;
    const auto fileSize = std::filesystem::file_size(path, ec);
    if (ec) {
        error = "Failed to stat file: " + ec.message();
        return false;
    }
    if (fileSize > domain::limits::kMaxJsonFileBytes) {
        error = "File exceeds maximum allowed JSON size limit";
        return false;
    }

    ScopedFile fp = openFile(path, false);
    if (!fp) {
        error = "Failed to open file for reading";
        return false;
    }

    outBytes.reserve(static_cast<size_t>(fileSize));
    std::array<char, 64 * 1024> buffer{};
    while (true) {
        const size_t n = std::fread(buffer.data(), 1, buffer.size(), fp.get());
        if (n > 0) {
            if (outBytes.size() + n > domain::limits::kMaxJsonFileBytes) {
                outBytes.clear();
                error = "File grew beyond maximum allowed JSON size limit while reading";
                return false;
            }
            outBytes.append(buffer.data(), n);
        }
        if (n < buffer.size()) {
            if (std::ferror(fp.get()) != 0) {
                outBytes.clear();
                error = "I/O error while reading file";
                return false;
            }
            break;
        }
    }
    return true;
}

bool LocalFileOps::exists(const std::filesystem::path& path) const noexcept {
    std::error_code ec;
    return std::filesystem::exists(path, ec) && std::filesystem::is_regular_file(path, ec);
}

bool LocalFileOps::removeFile(const std::filesystem::path& path) noexcept {
    std::error_code ec;
    return std::filesystem::remove(path, ec);
}

} // namespace gn::storage
