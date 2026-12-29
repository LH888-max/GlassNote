#include "storage/debounced_saver.h"

#include <algorithm>
#include <utility>

namespace gn::storage {

DebouncedSaver::DebouncedSaver(
    const domain::IClock& clock,
    SaveCallback saveFn,
    uint32_t debounceMs,
    uint32_t maxDelayMs)
    : clock_(clock),
      saveFn_(std::move(saveFn)),
      debounceMs_(std::clamp(
          debounceMs, domain::limits::kMinSaveDebounceMs, domain::limits::kMaxSaveDebounceMs)),
      maxDelayMs_(maxDelayMs) {}

void DebouncedSaver::markDirty() noexcept {
    const uint64_t now = clock_.monotonicMs();
    if (!dirty_) {
        dirty_ = true;
        dirtySinceMs_ = now;
    }
    ++dirtyGeneration_;
    deadlineMs_ = now + debounceMs_;
}

uint64_t DebouncedSaver::effectiveDeadlineMs() const noexcept {
    if (maxDelayMs_ > 0) {
        return std::min(deadlineMs_, dirtySinceMs_ + maxDelayMs_);
    }
    return deadlineMs_;
}

std::optional<uint64_t> DebouncedSaver::nextDueInMs() const noexcept {
    if (!dirty_) {
        return std::nullopt;
    }
    const uint64_t now = clock_.monotonicMs();
    const uint64_t target = effectiveDeadlineMs();
    return target > now ? (target - now) : 0u;
}

bool DebouncedSaver::tick() {
    if (!dirty_) {
        return false;
    }
    if (clock_.monotonicMs() < effectiveDeadlineMs()) {
        return false;
    }
    return executeSave();
}

bool DebouncedSaver::flushNow() {
    if (!dirty_) {
        return true;
    }
    return executeSave();
}

void DebouncedSaver::setDebounceMs(uint32_t debounceMs) noexcept {
    debounceMs_ = std::clamp(
        debounceMs, domain::limits::kMinSaveDebounceMs, domain::limits::kMaxSaveDebounceMs);
    if (dirty_) {
        const uint64_t now = clock_.monotonicMs();
        deadlineMs_ = std::min(deadlineMs_, now + debounceMs_);
    }
}

bool DebouncedSaver::executeSave() {
    if (!saveFn_) {
        dirty_ = false;
        return true;
    }
    const uint64_t genBefore = dirtyGeneration_;
    const bool ok = saveFn_();
    if (ok) {
        // Preserve dirty state if saveFn_() re-entrantly called markDirty().
        if (dirtyGeneration_ == genBefore) {
            dirty_ = false;
        }
        ++saveCount_;
        return true;
    }
    ++failedSaveCount_;
    // Retry after next debounce window rather than spinning on every tick.
    const uint64_t now = clock_.monotonicMs();
    dirtySinceMs_ = now;
    deadlineMs_ = now + debounceMs_;
    return false;
}

} // namespace gn::storage
