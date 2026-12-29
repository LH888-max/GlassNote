#pragma once

#include "domain/note_model.h"
#include "storage/atomic_json_writer.h"

#include <filesystem>
#include <string>
#include <vector>

namespace gn::storage {

// Narrow repository seam: allows V2 .md dual-write without touching gn_app or ui/.
class INoteRepository {
public:
    virtual ~INoteRepository() = default;

    [[nodiscard]] virtual LoadOutcome loadAll(
        std::vector<domain::NoteModel>& outNotes) const = 0;

    [[nodiscard]] virtual bool saveAll(
        const std::vector<domain::NoteModel>& notes,
        std::string& error) = 0;
};

class JsonNoteRepository final : public INoteRepository {
public:
    JsonNoteRepository(std::filesystem::path filePath, IFileOps& fileOps);

    [[nodiscard]] LoadOutcome loadAll(
        std::vector<domain::NoteModel>& outNotes) const override;

    [[nodiscard]] bool saveAll(
        const std::vector<domain::NoteModel>& notes,
        std::string& error) override;

    [[nodiscard]] const std::filesystem::path& filePath() const noexcept { return filePath_; }

private:
    std::filesystem::path filePath_;
    AtomicJsonWriter writer_;
};

} // namespace gn::storage
