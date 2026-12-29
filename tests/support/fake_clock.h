#pragma once

#include <cstdint>

namespace gn::test {

// Deterministic monotonic clock for zero-sleep, zero-flake T1/T2 tests.
class FakeClock final {
public:
    explicit FakeClock(uint64_t initialMs = 1000) noexcept : nowMs_(initialMs) {}

    [[nodiscard]] uint64_t nowMs() const noexcept { return nowMs_; }
    void advanceMs(uint64_t deltaMs) noexcept { nowMs_ += deltaMs; }
    void setMs(uint64_t absoluteMs) noexcept { nowMs_ = absoluteMs; }

private:
    uint64_t nowMs_;
};

} // namespace gn::test
