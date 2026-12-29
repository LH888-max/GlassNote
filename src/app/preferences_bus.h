#pragma once

#include "domain/app_settings.h"
#include "storage/cached_preferences.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace gn::app {

// Fine-grained settings change bus with RAII subscriptions and mask-based signal isolation.
class PreferencesBus final {
public:
    using Callback = std::function<void(
        domain::SettingsChangeMask changedMask, const domain::AppSettings& current)>;

    struct SharedState {
        struct Entry {
            uint64_t id = 0;
            domain::SettingsChangeMask filter = domain::SettingsChangeMask::None;
            Callback callback;
        };
        uint64_t nextId = 1;
        std::vector<Entry> entries;
    };

    class Subscription final {
    public:
        Subscription() noexcept = default;
        Subscription(std::weak_ptr<SharedState> state, uint64_t id) noexcept;
        ~Subscription();

        Subscription(const Subscription&) = delete;
        Subscription& operator=(const Subscription&) = delete;
        Subscription(Subscription&& other) noexcept;
        Subscription& operator=(Subscription&& other) noexcept;

        void reset() noexcept;
        [[nodiscard]] bool isActive() const noexcept { return id_ != 0 && !state_.expired(); }

    private:
        std::weak_ptr<SharedState> state_;
        uint64_t id_ = 0;
    };

    explicit PreferencesBus(storage::CachedPreferences& store);

    [[nodiscard]] const domain::AppSettings& current() const noexcept { return store_.get(); }

    [[nodiscard]] Subscription subscribe(
        domain::SettingsChangeMask filter, Callback callback);

    // Persists and notifies ONLY subscribers whose filter intersects changed fields.
    [[nodiscard]] bool apply(
        domain::AppSettings next,
        std::string& error,
        domain::SettingsChangeMask* outChanged = nullptr);

    template <typename MutatorFn>
    [[nodiscard]] bool mutate(
        MutatorFn&& mutator,
        std::string& error,
        domain::SettingsChangeMask* outChanged = nullptr) {
        domain::AppSettings copy = store_.get();
        mutator(copy);
        return apply(std::move(copy), error, outChanged);
    }

    [[nodiscard]] size_t subscriberCount() const noexcept { return state_->entries.size(); }

private:
    storage::CachedPreferences& store_;
    std::shared_ptr<SharedState> state_;
};

} // namespace gn::app
