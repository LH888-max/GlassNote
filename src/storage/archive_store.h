#pragma once

#include "domain/note_model.h"
#include "storage/atomic_json_writer.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gn::storage {

class IArchiveStore {
public:
    virtual ~IArchiveStore() = default;

    [[nodiscard]] virtual LoadOutcome load() = 0;
    [[nodiscard]] virtual bool save(std::string& error) = 0;

    [[nodiscard]] virtual const std::vector<domain::NoteModel>& items() const noexcept = 0;
    [[nodiscard]] virtual std::optional<domain::NoteModel> findById(
        std::string_view id) const = 0;

    virtual void upsert(domain::NoteModel note) = 0;
    [[nodiscard]] virtual std::optional<domain::NoteModel> takeById(
        std::string_view id) = 0;
    [[nodiscard]] virtual bool removeById(std::string_view id) = 0;
    virtual void clear() noexcept = 0;

    [[nodiscard]] virtual std::vector<const domain::NoteModel*> search(
        std::string_view query) const = 0;
};

class JsonArchiveStore final : public IArchiveStore {
public:
    JsonArchiveStore(std::filesystem::path filePath, IFileOps& fileOps);

    [[nodiscard]] LoadOutcome load() override;
    [[nodiscard]] bool save(std::string& error) override;

    [[nodiscard]] const std::vector<domain::NoteModel>& items() const noexcept override {
        return items_;
    }
    [[nodiscard]] std::optional<domain::NoteModel> findById(
        std::string_view id) const override;

    void upsert(domain::NoteModel note) override;
    [[nodiscard]] std::optional<domain::NoteModel> takeById(
        std::string_view id) override;
    [[nodiscard]] bool removeById(std::string_view id) override;
    void clear() noexcept override { items_.clear(); }

    [[nodiscard]] std::vector<const domain::NoteModel*> search(
        std::string_view query) const override;

    [[nodiscard]] const std::filesystem::path& filePath() const noexcept { return filePath_; }

private:
    std::filesystem::path filePath_;
    AtomicJsonWriter writer_;
    std::vector<domain::NoteModel> items_;
};

} // namespace gn::storage
