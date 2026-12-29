#include "storage/cached_preferences.h"

#include "storage/json_codec.h"

#include <utility>

namespace gn::storage {

CachedPreferences::CachedPreferences(std::filesystem::path filePath, IFileOps& fileOps)
    : filePath_(std::move(filePath)), writer_(fileOps) {
    domain::sanitize(cached_);
}

LoadOutcome CachedPreferences::load() {
    domain::AppSettings parsed;
    LoadOutcome outcome = writer_.readWithFallback(
        filePath_,
        [&parsed](std::string_view bytes, std::string& err) -> bool {
            return deserializeSettingsJson(bytes, parsed, err);
        });
    if (outcome.isUsable()) {
        domain::sanitize(parsed);
        cached_ = std::move(parsed);
    } else {
        cached_ = domain::AppSettings{};
        domain::sanitize(cached_);
    }
    loaded_ = true;
    return outcome;
}

bool CachedPreferences::update(
    domain::AppSettings next, std::string& error, bool* outChanged) {
    error.clear();
    domain::sanitize(next);
    if (next == cached_) {
        if (outChanged != nullptr) {
            *outChanged = false;
        }
        return true;
    }

    const std::string json = serializeSettingsJson(next, /*pretty=*/true);
    if (json.empty()) {
        error = "Failed to serialize settings to JSON";
        return false;
    }
    if (!writer_.writeAtomic(
            filePath_,
            json,
            error,
            [](std::string_view bytes, std::string& err) -> bool {
                domain::AppSettings probe;
                return deserializeSettingsJson(bytes, probe, err);
            })) {
        return false;
    }

    cached_ = std::move(next);
    loaded_ = true;
    if (outChanged != nullptr) {
        *outChanged = true;
    }
    return true;
}

} // namespace gn::storage
