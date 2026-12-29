#pragma once

#include "domain/clock.h"
#include "domain/note_types.h"

#include <cstdint>
#include <functional>
#include <optional>

namespace gn::storage {

// Trailing-edge debounced persistence scheduler driven by IClock (zero idle timers, zero sleep).
// Supports optional maxDelayMs ceiling so continuous typing still flushes periodically,
// and flushNow() for synchronous shutdown / WM_QUERYENDSESSION flushing.
class DebouncedSaver final {
public:
    using SaveCallback = std::function<bool()>;

    DebouncedSaver(
        const domain::IClock& clock,
        SaveCallback saveFn,
        uint32_t debounceMs = domain::limits::kDefaultSaveDebounceMs,
        uint32_t maxDelayMs = 0);

    void markDirty() noexcept;
    void clearDirty() noexcept { dirty_ = false; }

    // Checks clock against deadline; returns true if a save was triggered and succeeded.
    bool tick();

    // Forces immediate synchronous persistence if dirty.
    // Retains dirty flag if save callback returns false so unsaved data is never silently dropped.
    bool flushNow();

    void setDebounceMs(uint32_t debounceMs) noexcept;
    void setMaxDelayMs(uint32_t maxDelayMs) noexcept { maxDelayMs_ = maxDelayMs; }

    [[nodiscard]] bool isDirty() const noexcept { return dirty_; }
    [[nodiscard]] uint64_t saveCount() const noexcept { return saveCount_; }
    [[nodiscard]] uint64_t failedSaveCount() const noexcept { return failedSaveCount_; }
    [[nodiscard]] uint32_t debounceMs() const noexcept { return debounceMs_; }

    // Returns ms until next due flush, or nullopt when clean (enables 0 idle timers).
    [[nodiscard]] std::optional<uint64_t> nextDueInMs() const noexcept;

private:
    bool executeSave();
    [[nodiscard]] uint64_t effectiveDeadlineMs() const noexcept;

    const domain::IClock& clock_;
    SaveCallback saveFn_;
    uint32_t debounceMs_;
    uint32_t maxDelayMs_;

    bool dirty_ = false;
    uint64_t dirtyGeneration_ = 0;
    uint64_t dirtySinceMs_ = 0;
    uint64_t deadlineMs_ = 0;
    uint64_t saveCount_ = 0;
    uint64_t failedSaveCount_ = 0;
};

} // namespace gn::storage
