#include "app/note_manager.h"

#include <algorithm>
#include <utility>

namespace gn::app {

NoteManager::NoteManager(
    storage::INoteRepository& noteRepo,
    storage::IArchiveStore& archiveStore,
    const storage::CachedPreferences& preferences,
    const domain::IClock& clock)
    : noteRepo_(noteRepo),
      archiveStore_(archiveStore),
      preferences_(preferences),
      clock_(clock),
      saver_(
          clock_,
          [this]() -> bool {
              lastError_.clear();
              return noteRepo_.saveAll(activeNotes_, lastError_);
          },
          preferences_.get().saveDebounceMs) {}

void NoteManager::setEventCallback(EventCallback callback) {
    eventCallback_ = std::move(callback);
}

LoadReport NoteManager::load(const domain::DisplayLayout* displays) {
    LoadReport report;
    saver_.clearDirty();
    activeNotes_.clear();

    report.notesOutcome = noteRepo_.loadAll(activeNotes_);
    for (auto& note : activeNotes_) {
        note.archived = false;
        domain::sanitize(note);
    }

    report.archiveOutcome = archiveStore_.load();

    // Advance ID sequence past total loaded count to avoid collisions on fresh sessions.
    idSequence_ = std::max<uint64_t>(
        idSequence_,
        static_cast<uint64_t>(activeNotes_.size() + archiveStore_.items().size() + 1));

    if (displays != nullptr && !displays->empty()) {
        report.clampedNotesCount = clampAllNotesToDisplay(*displays);
    }

    emit(NoteEventKind::Loaded, {});
    return report;
}

domain::NoteModel NoteManager::createNote(
    std::string title,
    std::string content,
    const domain::DisplayLayout* displays) {
    const auto& settings = preferences_.get();
    const int64_t now = clock_.epochMs();

    domain::NoteModel note;
    note.id = generateUniqueId();
    note.title = std::move(title);
    note.content = std::move(content);
    note.tint = settings.defaultTint;

    const int32_t cascadeIndex = static_cast<int32_t>(activeNotes_.size() % 8);
    const int32_t offset = cascadeIndex * domain::limits::kNoteCascadeStepDip;
    note.bounds = domain::RectI{
        domain::limits::kDefaultNoteOriginDip + offset,
        domain::limits::kDefaultNoteOriginDip + offset,
        domain::limits::kDefaultNoteWidthDip,
        domain::limits::kDefaultNoteHeightDip,
    };

    if (displays != nullptr && !displays->empty()) {
        if (const auto* primary = displays->primaryMonitor(); primary != nullptr) {
            const float dpi = domain::sanitizeDpiScale(primary->dpiScale);
            const int32_t offsetPx = domain::dipToPx(
                static_cast<float>(domain::limits::kDefaultNoteOriginDip + offset), dpi);
            note.bounds.x = primary->workArea.left() + offsetPx;
            note.bounds.y = primary->workArea.top() + offsetPx;
        }
        note.bounds = displays->clampNoteBounds(
            note.bounds,
            {domain::limits::kMinNoteWidthDip, domain::limits::kMinNoteHeightDip},
            {domain::limits::kMaxNoteWidthDip, domain::limits::kMaxNoteHeightDip});
    }

    note.createdAtMs = now;
    note.updatedAtMs = now;
    note.revision = 1;
    domain::sanitize(note);

    domain::NoteModel createdCopy = note;
    activeNotes_.push_back(std::move(note));
    saver_.markDirty();

    emit(NoteEventKind::Created, createdCopy.id);
    return createdCopy;
}

bool NoteManager::updateContent(std::string_view id, std::string content) {
    auto* note = findActiveMutable(id);
    if (note == nullptr) {
        return false;
    }
    if (note->content == content) {
        return true;
    }
    const std::string idCopy = note->id;
    note->content = std::move(content);
    note->updatedAtMs = clock_.epochMs();
    ++note->revision;
    saver_.markDirty();
    emit(NoteEventKind::Updated, idCopy);
    return true;
}

bool NoteManager::updateTitle(std::string_view id, std::string title) {
    auto* note = findActiveMutable(id);
    if (note == nullptr) {
        return false;
    }
    if (note->title == title) {
        return true;
    }
    const std::string idCopy = note->id;
    note->title = std::move(title);
    note->updatedAtMs = clock_.epochMs();
    ++note->revision;
    saver_.markDirty();
    emit(NoteEventKind::Updated, idCopy);
    return true;
}

bool NoteManager::updateTint(std::string_view id, domain::NoteTint tint) {
    auto* note = findActiveMutable(id);
    if (note == nullptr) {
        return false;
    }
    domain::NoteModel probe = *note;
    probe.tint = tint;
    domain::sanitize(probe);
    if (probe.tint == note->tint) {
        return true;
    }
    const std::string idCopy = note->id;
    note->tint = probe.tint;
    note->updatedAtMs = clock_.epochMs();
    ++note->revision;
    saver_.markDirty();
    emit(NoteEventKind::Updated, idCopy);
    return true;
}

bool NoteManager::updateBounds(std::string_view id, domain::RectI bounds) {
    auto* note = findActiveMutable(id);
    if (note == nullptr) {
        return false;
    }
    domain::NoteModel probe = *note;
    probe.bounds = bounds;
    domain::sanitize(probe);
    if (probe.bounds == note->bounds) {
        return true;
    }
    const std::string idCopy = note->id;
    note->bounds = probe.bounds;
    note->updatedAtMs = clock_.epochMs();
    ++note->revision;
    saver_.markDirty();
    emit(NoteEventKind::Updated, idCopy);
    return true;
}

bool NoteManager::updateAlwaysOnTop(std::string_view id, bool alwaysOnTop) {
    auto* note = findActiveMutable(id);
    if (note == nullptr) {
        return false;
    }
    if (note->alwaysOnTop == alwaysOnTop) {
        return true;
    }
    const std::string idCopy = note->id;
    note->alwaysOnTop = alwaysOnTop;
    note->updatedAtMs = clock_.epochMs();
    ++note->revision;
    saver_.markDirty();
    emit(NoteEventKind::Updated, idCopy);
    return true;
}

bool NoteManager::updateDockState(
    std::string_view id, domain::DockEdge edge, bool collapsed, int32_t offsetDip) {
    auto* note = findActiveMutable(id);
    if (note == nullptr) {
        return false;
    }
    domain::NoteModel probe = *note;
    probe.dockEdge = edge;
    probe.dockCollapsed = collapsed;
    probe.dockOffsetDip = offsetDip;
    domain::sanitize(probe);
    if (probe.dockEdge == note->dockEdge
        && probe.dockCollapsed == note->dockCollapsed
        && probe.dockOffsetDip == note->dockOffsetDip) {
        return true;
    }
    const std::string idCopy = note->id;
    note->dockEdge = probe.dockEdge;
    note->dockCollapsed = probe.dockCollapsed;
    note->dockOffsetDip = probe.dockOffsetDip;
    note->updatedAtMs = clock_.epochMs();
    ++note->revision;
    saver_.markDirty();
    emit(NoteEventKind::Updated, idCopy);
    return true;
}

bool NoteManager::updateCustomFont(
    std::string_view id, std::optional<domain::FontSpec> font) {
    auto* note = findActiveMutable(id);
    if (note == nullptr) {
        return false;
    }
    domain::NoteModel probe = *note;
    probe.customFont = std::move(font);
    domain::sanitize(probe);
    if (probe.customFont == note->customFont) {
        return true;
    }
    const std::string idCopy = note->id;
    note->customFont = std::move(probe.customFont);
    note->updatedAtMs = clock_.epochMs();
    ++note->revision;
    saver_.markDirty();
    emit(NoteEventKind::Updated, idCopy);
    return true;
}

bool NoteManager::updateOpacityOverrides(
    std::string_view id,
    std::optional<float> activeOpacity,
    std::optional<float> inactiveOpacity) {
    auto* note = findActiveMutable(id);
    if (note == nullptr) {
        return false;
    }
    domain::NoteModel probe = *note;
    probe.activeOpacityOverride = activeOpacity;
    probe.inactiveOpacityOverride = inactiveOpacity;
    domain::sanitize(probe);
    if (probe == *note) {
        return true;
    }
    const std::string idCopy = note->id;
    note->activeOpacityOverride = probe.activeOpacityOverride;
    note->inactiveOpacityOverride = probe.inactiveOpacityOverride;
    note->updatedAtMs = clock_.epochMs();
    ++note->revision;
    saver_.markDirty();
    emit(NoteEventKind::Updated, idCopy);
    return true;
}

bool NoteManager::archiveNote(std::string_view id, std::string& error) {
    error.clear();
    auto it = std::find_if(activeNotes_.begin(), activeNotes_.end(),
        [id](const domain::NoteModel& n) { return n.id == id; });
    if (it == activeNotes_.end()) {
        error = "Active note not found";
        return false;
    }

    const size_t originalIdx = static_cast<size_t>(std::distance(activeNotes_.begin(), it));
    domain::NoteModel original = *it;

    domain::NoteModel archived = original;
    archived.archived = true;
    archived.archivedAtMs = clock_.epochMs();
    archived.dockEdge = domain::DockEdge::None;
    archived.dockCollapsed = false;
    ++archived.revision;
    domain::sanitize(archived);

    archiveStore_.upsert(archived);
    if (!archiveStore_.save(error)) {
        (void)archiveStore_.removeById(original.id);
        return false;
    }

    activeNotes_.erase(activeNotes_.begin() + static_cast<std::ptrdiff_t>(originalIdx));
    saver_.markDirty();
    if (!saver_.flushNow()) {
        // Roll back active list and archive store if active persistence fails.
        error = lastError_;
        activeNotes_.insert(
            activeNotes_.begin() + static_cast<std::ptrdiff_t>(originalIdx), std::move(original));
        (void)archiveStore_.removeById(archived.id);
        std::string ignoreErr;
        (void)archiveStore_.save(ignoreErr);
        return false;
    }

    emit(NoteEventKind::Archived, archived.id);
    return true;
}

bool NoteManager::restoreNote(
    std::string_view id,
    std::string& error,
    const domain::DisplayLayout* displays) {
    error.clear();
    if (findActive(id) != nullptr) {
        error = "Active note with the same id already exists";
        return false;
    }
    auto taken = archiveStore_.takeById(id);
    if (!taken.has_value()) {
        error = "Archived note not found";
        return false;
    }

    domain::NoteModel restored = *taken;
    restored.archived = false;
    restored.archivedAtMs = 0;
    restored.updatedAtMs = clock_.epochMs();
    ++restored.revision;
    domain::sanitize(restored);

    if (displays != nullptr && !displays->empty()) {
        restored.bounds = displays->clampNoteBounds(
            restored.bounds,
            {domain::limits::kMinNoteWidthDip, domain::limits::kMinNoteHeightDip},
            {domain::limits::kMaxNoteWidthDip, domain::limits::kMaxNoteHeightDip});
    }

    const std::string restoredId = restored.id;
    activeNotes_.push_back(std::move(restored));
    saver_.markDirty();
    if (!saver_.flushNow()) {
        error = lastError_;
        activeNotes_.pop_back();
        archiveStore_.upsert(std::move(*taken));
        return false;
    }

    if (!archiveStore_.save(error)) {
        // Attempt symmetric rollback of active list and archive entry;
        // if rollback flush fails, keep restored note in active memory to match persisted disk state.
        domain::NoteModel savedRestored = std::move(activeNotes_.back());
        activeNotes_.pop_back();
        archiveStore_.upsert(std::move(*taken));
        saver_.markDirty();
        if (!saver_.flushNow()) {
            activeNotes_.push_back(std::move(savedRestored));
        }
        return false;
    }

    emit(NoteEventKind::Restored, restoredId);
    return true;
}

bool NoteManager::permanentlyDeleteArchived(
    std::string_view id, bool confirmed, std::string& error) {
    error.clear();
    if (!confirmed) {
        error = "Permanent deletion requires explicit confirmation";
        return false;
    }
    auto taken = archiveStore_.takeById(id);
    if (!taken.has_value()) {
        error = "Archived note not found";
        return false;
    }
    if (!archiveStore_.save(error)) {
        archiveStore_.upsert(std::move(*taken));
        return false;
    }
    emit(NoteEventKind::PermanentlyDeleted, id);
    return true;
}

std::vector<const domain::NoteModel*> NoteManager::searchArchive(
    std::string_view query) const {
    return archiveStore_.search(query);
}

size_t NoteManager::clampAllNotesToDisplay(const domain::DisplayLayout& displays) {
    if (displays.empty()) {
        return 0;
    }
    const int64_t now = clock_.epochMs();
    size_t clampedCount = 0;
    for (auto& note : activeNotes_) {
        const domain::RectI clamped = displays.clampNoteBounds(
            note.bounds,
            {domain::limits::kMinNoteWidthDip, domain::limits::kMinNoteHeightDip},
            {domain::limits::kMaxNoteWidthDip, domain::limits::kMaxNoteHeightDip});
        if (!(clamped == note.bounds)) {
            note.bounds = clamped;
            note.updatedAtMs = now;
            ++note.revision;
            ++clampedCount;
        }
    }
    if (clampedCount > 0) {
        saver_.markDirty();
        emit(NoteEventKind::BoundsClamped, {});
    }
    return clampedCount;
}

bool NoteManager::tick() {
    return saver_.tick();
}

bool NoteManager::flushNow() {
    return saver_.flushNow();
}

const domain::NoteModel* NoteManager::findActive(std::string_view id) const noexcept {
    for (const auto& note : activeNotes_) {
        if (note.id == id) {
            return &note;
        }
    }
    return nullptr;
}

std::optional<domain::NoteModel> NoteManager::findArchived(std::string_view id) const {
    return archiveStore_.findById(id);
}

domain::NoteModel* NoteManager::findActiveMutable(std::string_view id) noexcept {
    for (auto& note : activeNotes_) {
        if (note.id == id) {
            return &note;
        }
    }
    return nullptr;
}

std::string NoteManager::generateUniqueId() {
    while (true) {
        const uint64_t seq = idSequence_++;
        std::string candidate = "note-" + std::to_string(clock_.epochMs())
            + "-" + std::to_string(seq);
        if (findActive(candidate) == nullptr && !archiveStore_.findById(candidate).has_value()) {
            return candidate;
        }
    }
}

void NoteManager::emit(NoteEventKind kind, std::string_view noteId) const {
    if (eventCallback_) {
        eventCallback_(kind, noteId);
    }
}

} // namespace gn::app
