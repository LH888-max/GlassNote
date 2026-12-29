#pragma once

#include "domain/clock.h"

#include <cstdint>

namespace gn::test {

// Deterministic monotonic & epoch clock for zero-sleep, zero-flake T1/T2 tests.
class FakeClock final : public domain::IClock {
public:
    explicit FakeClock(uint64_t initialMs = 1000, int64_t initialEpochMs = 1700000000000LL) noexcept
        : nowMs_(initialMs), epochMs_(initialEpochMs) {}

    [[nodiscard]] uint64_t nowMs() const noexcept { return nowMs_; }
    [[nodiscard]] uint64_t monotonicMs() const noexcept override { return nowMs_; }
    [[nodiscard]] int64_t epochMs() const noexcept override { return epochMs_; }

    void advanceMs(uint64_t deltaMs) noexcept {
        nowMs_ += deltaMs;
        epochMs_ += static_cast<int64_t>(deltaMs);
    }

    void setMs(uint64_t absoluteMs) noexcept {
        if (absoluteMs >= nowMs_) {
            epochMs_ += static_cast<int64_t>(absoluteMs - nowMs_);
        }
        nowMs_ = absoluteMs;
    }

    void setEpochMs(int64_t absoluteEpochMs) noexcept { epochMs_ = absoluteEpochMs; }

private:
    uint64_t nowMs_;
    int64_t epochMs_;
};

} // namespace gn::test
