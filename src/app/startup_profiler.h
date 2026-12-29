#pragma once

#include "domain/clock.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gn::app {

struct StartupMilestone {
    std::string name;
    uint64_t elapsedMs = 0;
};

// Lightweight cold-start milestone profiler for --profile-startup and T3 cold-start gates.
class StartupProfiler final {
public:
    explicit StartupProfiler(const domain::IClock& clock) noexcept;

    void reset() noexcept;
    void mark(std::string_view milestoneName);

    [[nodiscard]] const std::vector<StartupMilestone>& milestones() const noexcept {
        return milestones_;
    }
    [[nodiscard]] std::optional<uint64_t> elapsedMs(std::string_view milestoneName) const noexcept;
    [[nodiscard]] uint64_t totalElapsedMs() const noexcept;
    [[nodiscard]] std::string formatSummary() const;

private:
    const domain::IClock& clock_;
    uint64_t startMs_ = 0;
    std::vector<StartupMilestone> milestones_;
};

} // namespace gn::app
