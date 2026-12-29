#include "storage/note_repository.h"

#include "storage/json_codec.h"

#include <utility>

namespace gn::storage {

JsonNoteRepository::JsonNoteRepository(std::filesystem::path filePath, IFileOps& fileOps)
    : filePath_(std::move(filePath)), writer_(fileOps) {}

LoadOutcome JsonNoteRepository::loadAll(std::vector<domain::NoteModel>& outNotes) const {
    outNotes.clear();
    return writer_.readWithFallback(
        filePath_,
        [&outNotes](std::string_view bytes, std::string& err) -> bool {
            return deserializeNotesJson(bytes, outNotes, err);
        });
}

bool JsonNoteRepository::saveAll(
    const std::vector<domain::NoteModel>& notes, std::string& error) {
    const std::string json = serializeNotesJson(notes, /*pretty=*/false);
    if (json.empty()) {
        error = "Failed to serialize notes to JSON";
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

} // namespace gn::storage
