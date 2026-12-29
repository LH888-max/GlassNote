#include "storage/archive_store.h"

#include "storage/json_codec.h"

#include <algorithm>
#include <cctype>
#include <utility>

namespace gn::storage {

namespace {

[[nodiscard]] std::string toAsciiLower(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (unsigned char ch : text) {
        if (ch >= 'A' && ch <= 'Z') {
            out.push_back(static_cast<char>(ch - 'A' + 'a'));
        } else {
            out.push_back(static_cast<char>(ch));
        }
    }
    return out;
}

[[nodiscard]] bool containsCaseInsensitive(std::string_view haystack, std::string_view needleLower) {
    if (needleLower.empty()) {
        return true;
    }
    const std::string hayLower = toAsciiLower(haystack);
    return hayLower.find(needleLower) != std::string::npos;
}

} // namespace

JsonArchiveStore::JsonArchiveStore(std::filesystem::path filePath, IFileOps& fileOps)
    : filePath_(std::move(filePath)), writer_(fileOps) {}

LoadOutcome JsonArchiveStore::load() {
    items_.clear();
    std::vector<domain::NoteModel> loaded;
    LoadOutcome outcome = writer_.readWithFallback(
        filePath_,
        [&loaded](std::string_view bytes, std::string& err) -> bool {
            return deserializeNotesJson(bytes, loaded, err);
        });
    if (outcome.isUsable()) {
        for (auto& note : loaded) {
            note.archived = true;
            domain::sanitize(note);
        }
        items_ = std::move(loaded);
    }
    return outcome;
}

bool JsonArchiveStore::save(std::string& error) {
    const std::string json = serializeNotesJson(items_, /*pretty=*/false);
    if (json.empty()) {
        error = "Failed to serialize archived notes to JSON";
        return false;
    }
    return writer_.writeAtomic(
        filePath_,
        json,
        error,
        [](std::string_view bytes, std::string& err) -> bool {
            std::vector<domain::NoteModel> probe;
            return deserializeNotesJson(bytes, probe, err);
        });
}

std::optional<domain::NoteModel> JsonArchiveStore::findById(std::string_view id) const {
    for (const auto& item : items_) {
        if (item.id == id) {
            return item;
        }
    }
    return std::nullopt;
}

void JsonArchiveStore::upsert(domain::NoteModel note) {
    note.archived = true;
    domain::sanitize(note);
    for (auto& existing : items_) {
        if (existing.id == note.id) {
            existing = std::move(note);
            return;
        }
    }
    // Newest archived note first for immediate visibility in archive panel.
    items_.insert(items_.begin(), std::move(note));
}

std::optional<domain::NoteModel> JsonArchiveStore::takeById(std::string_view id) {
    for (auto it = items_.begin(); it != items_.end(); ++it) {
        if (it->id == id) {
            domain::NoteModel taken = std::move(*it);
            items_.erase(it);
            return taken;
        }
    }
    return std::nullopt;
}

bool JsonArchiveStore::removeById(std::string_view id) {
    const auto oldSize = items_.size();
    items_.erase(
        std::remove_if(items_.begin(), items_.end(),
            [id](const domain::NoteModel& n) { return n.id == id; }),
        items_.end());
    return items_.size() != oldSize;
}

std::vector<const domain::NoteModel*> JsonArchiveStore::search(std::string_view query) const {
    std::vector<const domain::NoteModel*> matches;
    const std::string needleLower = toAsciiLower(query);
    matches.reserve(items_.size());
    for (const auto& item : items_) {
        if (needleLower.empty()
            || containsCaseInsensitive(item.title, needleLower)
            || containsCaseInsensitive(item.content, needleLower)) {
            matches.push_back(&item);
        }
    }
    return matches;
}

} // namespace gn::storage
