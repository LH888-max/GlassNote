#pragma once

#include <chrono>
#include <cstdint>

namespace gn::domain {

// Pure time seam: allows deterministic zero-sleep T1/T2 testing via FakeClock.
class IClock {
public:
    virtual ~IClock() = default;

    [[nodiscard]] virtual uint64_t monotonicMs() const noexcept = 0;
    [[nodiscard]] virtual int64_t epochMs() const noexcept = 0;
};

class SystemClock final : public IClock {
public:
    [[nodiscard]] uint64_t monotonicMs() const noexcept override {
        const auto now = std::chrono::steady_clock::now().time_since_epoch();
        return static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(now).count());
    }

    [[nodiscard]] int64_t epochMs() const noexcept override {
        const auto now = std::chrono::system_clock::now().time_since_epoch();
        return static_cast<int64_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(now).count());
    }
};

} // namespace gn::domain
