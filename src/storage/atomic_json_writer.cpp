#include "storage/atomic_json_writer.h"

#include "third_party/yyjson/yyjson.h"

namespace gn::storage {

namespace {

[[nodiscard]] bool isWellFormedJson(std::string_view bytes) noexcept {
    if (bytes.empty()) {
        return false;
    }
    yyjson_doc* doc = yyjson_read(bytes.data(), bytes.size(), YYJSON_READ_NOFLAG);
    if (doc == nullptr) {
        return false;
    }
    yyjson_doc_free(doc);
    return true;
}

} // namespace

std::filesystem::path AtomicJsonWriter::tempPathFor(const std::filesystem::path& target) {
    auto p = target;
    p += ".tmp";
    return p;
}

std::filesystem::path AtomicJsonWriter::backupPathFor(const std::filesystem::path& target) {
    auto p = target;
    p += ".bak";
    return p;
}

bool AtomicJsonWriter::writeAtomic(
    const std::filesystem::path& target,
    std::string_view jsonBytes,
    std::string& error,
    const ParseCallback& validateExisting) {
    error.clear();
    if (target.empty()) {
        error = "Target path is empty";
        return false;
    }

    if (!fileOps_.ensureDirectory(target.parent_path(), error)) {
        return false;
    }

    const auto tmpPath = tempPathFor(target);
    const auto bakPath = backupPathFor(target);
    auto bakTmpPath = bakPath;
    bakTmpPath += ".tmp";

    if (!fileOps_.writeAndFlush(tmpPath, jsonBytes, error)) {
        fileOps_.removeFile(tmpPath);
        return false;
    }

    // Rotate current target into .bak ONLY if current target is valid JSON AND passes
    // schema validation, so a corrupted or wrong-schema primary never poisons a good .bak.
    if (fileOps_.exists(target)) {
        std::string existingBytes;
        std::string readErr;
        if (fileOps_.readAll(target, existingBytes, readErr)
            && isWellFormedJson(existingBytes)) {
            std::string schemaErr;
            const bool schemaOk = !validateExisting || validateExisting(existingBytes, schemaErr);
            if (schemaOk) {
                std::string bakErr;
                if (fileOps_.writeAndFlush(bakTmpPath, existingBytes, bakErr)) {
                    if (!fileOps_.atomicReplace(bakTmpPath, bakPath, bakErr)) {
                        fileOps_.removeFile(bakTmpPath);
                    }
                } else {
                    fileOps_.removeFile(bakTmpPath);
                }
            }
        }
    }

    if (!fileOps_.atomicReplace(tmpPath, target, error)) {
        fileOps_.removeFile(tmpPath);
        return false;
    }
    return true;
}

LoadOutcome AtomicJsonWriter::readWithFallback(
    const std::filesystem::path& target,
    const ParseCallback& parseFn) const {
    const auto bakPath = backupPathFor(target);
    const bool hasPrimary = fileOps_.exists(target);
    const bool hasBackup = fileOps_.exists(bakPath);

    if (!hasPrimary && !hasBackup) {
        return {LoadStatus::NotFound, {}};
    }

    std::string primaryErr;
    if (hasPrimary) {
        std::string bytes;
        if (fileOps_.readAll(target, bytes, primaryErr)) {
            if (!bytes.empty() && parseFn(bytes, primaryErr)) {
                return {LoadStatus::Ok, {}};
            }
            if (bytes.empty()) {
                primaryErr = "Primary file is empty (0 bytes)";
            }
        }
    } else {
        primaryErr = "Primary file missing";
    }

    if (hasBackup) {
        std::string bakBytes;
        std::string bakErr;
        if (fileOps_.readAll(bakPath, bakBytes, bakErr)
            && !bakBytes.empty()
            && parseFn(bakBytes, bakErr)) {
            return {
                LoadStatus::RecoveredFromBackup,
                "Recovered from backup after primary load failed: " + primaryErr,
            };
        }
        return {
            LoadStatus::Corrupted,
            "Primary (" + primaryErr + ") and backup ("
                + (bakErr.empty() ? std::string("empty or invalid") : bakErr) + ") both failed",
        };
    }

    return {LoadStatus::Corrupted, "Primary load failed with no backup: " + primaryErr};
}

} // namespace gn::storage
