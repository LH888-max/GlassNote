#include "app/startup_profiler.h"

#include <sstream>

namespace gn::app {

StartupProfiler::StartupProfiler(const domain::IClock& clock) noexcept
    : clock_(clock), startMs_(clock_.monotonicMs()) {}

void StartupProfiler::reset() noexcept {
    startMs_ = clock_.monotonicMs();
    milestones_.clear();
}

void StartupProfiler::mark(std::string_view milestoneName) {
    const uint64_t now = clock_.monotonicMs();
    const uint64_t elapsed = now >= startMs_ ? (now - startMs_) : 0u;
    milestones_.push_back(StartupMilestone{std::string(milestoneName), elapsed});
}

std::optional<uint64_t> StartupProfiler::elapsedMs(
    std::string_view milestoneName) const noexcept {
    for (const auto& item : milestones_) {
        if (item.name == milestoneName) {
            return item.elapsedMs;
        }
    }
    return std::nullopt;
}

uint64_t StartupProfiler::totalElapsedMs() const noexcept {
    if (!milestones_.empty()) {
        return milestones_.back().elapsedMs;
    }
    const uint64_t now = clock_.monotonicMs();
    return now >= startMs_ ? (now - startMs_) : 0u;
}

std::string StartupProfiler::formatSummary() const {
    std::ostringstream oss;
    oss << "startup_total_ms=" << totalElapsedMs();
    for (const auto& m : milestones_) {
        oss << " " << m.name << "=" << m.elapsedMs << "ms";
    }
    return oss.str();
}

} // namespace gn::app
