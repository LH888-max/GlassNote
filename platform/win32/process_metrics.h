#pragma once

#include <cstdint>

namespace gn::platform {

struct ProcessMetricsSnapshot {
    uint64_t privateBytes = 0;
    uint64_t workingSetBytes = 0;
    uint32_t gdiObjects = 0;
    uint32_t userObjects = 0;
    uint32_t handleCount = 0;

    [[nodiscard]] double privateMiB() const noexcept {
        return static_cast<double>(privateBytes) / (1024.0 * 1024.0);
    }
    [[nodiscard]] double workingSetMiB() const noexcept {
        return static_cast<double>(workingSetBytes) / (1024.0 * 1024.0);
    }
};

[[nodiscard]] ProcessMetricsSnapshot queryCurrentProcessMetrics() noexcept;

} // namespace gn::platform
