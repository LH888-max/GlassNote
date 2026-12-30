#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace gn::platform {

enum class SingleInstanceRole : uint8_t {
    Failed = 0,
    Primary = 1,
    SecondaryNotified = 2,
};

// Pure deterministic hash key so each GLASSNOTE_DATA_DIR sandbox isolates its own IPC channel.
[[nodiscard]] std::string computeInstanceChannelKey(std::string_view seedUtf8);

// Named-mutex + WM_COPYDATA single-instance IPC facade (pure C++20 header; Win32 hidden in .cpp).
class SingleInstanceIpc final {
public:
    struct Impl;
    using MessageCallback = std::function<void(std::string_view payloadUtf8)>;

    SingleInstanceIpc();
    ~SingleInstanceIpc();

    SingleInstanceIpc(const SingleInstanceIpc&) = delete;
    SingleInstanceIpc& operator=(const SingleInstanceIpc&) = delete;

    // Acquires primary ownership for channelKey, or sends wakePayloadUtf8 to the existing primary.
    [[nodiscard]] SingleInstanceRole acquireOrNotifyPrimary(
        std::string_view channelKey,
        std::string_view wakePayloadUtf8,
        MessageCallback onSecondaryMessage,
        std::string& error);

    // Non-blocking pump for deterministic T1 unit testing (normal app uses GlassEventLoop).
    void pumpPendingMessages() noexcept;

    void release() noexcept;
    [[nodiscard]] bool isPrimary() const noexcept;

private:
    std::unique_ptr<Impl> impl_;
};

} // namespace gn::platform
