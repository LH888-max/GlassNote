#pragma once

#include "domain/app_settings.h"
#include "domain/clock.h"
#include "domain/geometry.h"
#include "domain/note_model.h"
#include "storage/archive_store.h"
#include "storage/cached_preferences.h"
#include "storage/debounced_saver.h"
#include "storage/note_repository.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gn::app {

enum class NoteEventKind : uint8_t {
    Loaded = 0,
    Created = 1,
    Updated = 2,
    Archived = 3,
    Restored = 4,
    PermanentlyDeleted = 5,
    BoundsClamped = 6,
};

struct LoadReport {
    storage::LoadOutcome notesOutcome{};
    storage::LoadOutcome archiveOutcome{};
    size_t clampedNotesCount = 0;
};

// Headless coordinator for active notes, archive box, debounced persistence, and multi-monitor clamping.
class NoteManager final {
public:
    using EventCallback = std::function<void(NoteEventKind kind, std::string_view noteId)>;

    NoteManager(
        storage::INoteRepository& noteRepo,
        storage::IArchiveStore& archiveStore,
        const storage::CachedPreferences& preferences,
        const domain::IClock& clock);

    void setEventCallback(EventCallback callback);

    [[nodiscard]] LoadReport load(const domain::DisplayLayout* displays = nullptr);

    [[nodiscard]] domain::NoteModel createNote(
        std::string title = {},
        std::string content = {},
        const domain::DisplayLayout* displays = nullptr);

    bool updateContent(std::string_view id, std::string content);
    bool updateTitle(std::string_view id, std::string title);
    bool updateTint(std::string_view id, domain::NoteTint tint);
    bool updateBounds(std::string_view id, domain::RectI bounds);
    bool updateAlwaysOnTop(std::string_view id, bool alwaysOnTop);
    bool updateDockState(
        std::string_view id, domain::DockEdge edge, bool collapsed, int32_t offsetDip);
    bool updateCustomFont(std::string_view id, std::optional<domain::FontSpec> font);
    bool updateOpacityOverrides(
        std::string_view id,
        std::optional<float> activeOpacity,
        std::optional<float> inactiveOpacity);

    // Transactional archival move into ArchiveStore (rolls back on persistence failure).
    [[nodiscard]] bool archiveNote(std::string_view id, std::string& error);

    // Transactional restore from ArchiveStore back to active notes.
    [[nodiscard]] bool restoreNote(
        std::string_view id,
        std::string& error,
        const domain::DisplayLayout* displays = nullptr);

    // Hard safety invariant: requires confirmed == true to permanently erase from archive.
    [[nodiscard]] bool permanentlyDeleteArchived(
        std::string_view id, bool confirmed, std::string& error);

    [[nodiscard]] std::vector<const domain::NoteModel*> searchArchive(
        std::string_view query) const;

    size_t clampAllNotesToDisplay(const domain::DisplayLayout& displays);

    bool tick();
    bool flushNow();
    void setDebounceMs(uint32_t debounceMs) noexcept { saver_.setDebounceMs(debounceMs); }

    [[nodiscard]] const std::vector<domain::NoteModel>& activeNotes() const noexcept {
        return activeNotes_;
    }
    [[nodiscard]] const std::vector<domain::NoteModel>& archivedNotes() const noexcept {
        return archiveStore_.items();
    }
    [[nodiscard]] const domain::NoteModel* findActive(std::string_view id) const noexcept;
    [[nodiscard]] std::optional<domain::NoteModel> findArchived(std::string_view id) const;

    [[nodiscard]] bool hasUnsavedChanges() const noexcept { return saver_.isDirty(); }
    [[nodiscard]] uint64_t persistedSaveCount() const noexcept { return saver_.saveCount(); }
    [[nodiscard]] std::optional<uint64_t> nextSaveDueInMs() const noexcept {
        return saver_.nextDueInMs();
    }
    [[nodiscard]] const std::string& lastError() const noexcept { return lastError_; }

private:
    [[nodiscard]] domain::NoteModel* findActiveMutable(std::string_view id) noexcept;
    [[nodiscard]] std::string generateUniqueId();
    void emit(NoteEventKind kind, std::string_view noteId) const;

    storage::INoteRepository& noteRepo_;
    storage::IArchiveStore& archiveStore_;
    const storage::CachedPreferences& preferences_;
    const domain::IClock& clock_;

    storage::DebouncedSaver saver_;
    std::vector<domain::NoteModel> activeNotes_;
    uint64_t idSequence_ = 1;
    std::string lastError_;
    EventCallback eventCallback_;
};

} // namespace gn::app
