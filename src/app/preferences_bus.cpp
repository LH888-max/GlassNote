#include "app/preferences_bus.h"

#include <algorithm>
#include <utility>

namespace gn::app {

PreferencesBus::Subscription::Subscription(
    std::weak_ptr<SharedState> state, uint64_t id) noexcept
    : state_(std::move(state)), id_(id) {}

PreferencesBus::Subscription::~Subscription() {
    reset();
}

PreferencesBus::Subscription::Subscription(Subscription&& other) noexcept
    : state_(std::move(other.state_)), id_(other.id_) {
    other.id_ = 0;
}

PreferencesBus::Subscription& PreferencesBus::Subscription::operator=(
    Subscription&& other) noexcept {
    if (this != &other) {
        reset();
        state_ = std::move(other.state_);
        id_ = other.id_;
        other.id_ = 0;
    }
    return *this;
}

void PreferencesBus::Subscription::reset() noexcept {
    if (id_ == 0) {
        return;
    }
    if (auto locked = state_.lock()) {
        auto& entries = locked->entries;
        entries.erase(
            std::remove_if(entries.begin(), entries.end(),
                [id = id_](const SharedState::Entry& e) { return e.id == id; }),
            entries.end());
    }
    id_ = 0;
    state_.reset();
}

PreferencesBus::PreferencesBus(storage::CachedPreferences& store)
    : store_(store), state_(std::make_shared<SharedState>()) {}

PreferencesBus::Subscription PreferencesBus::subscribe(
    domain::SettingsChangeMask filter, Callback callback) {
    if (!callback || filter == domain::SettingsChangeMask::None) {
        return {};
    }
    const uint64_t id = state_->nextId++;
    state_->entries.push_back(SharedState::Entry{id, filter, std::move(callback)});
    return Subscription(state_, id);
}

bool PreferencesBus::apply(
    domain::AppSettings next,
    std::string& error,
    domain::SettingsChangeMask* outChanged) {
    const domain::AppSettings before = store_.get();
    domain::sanitize(next);
    const domain::SettingsChangeMask mask = domain::diffSettings(before, next);

    bool changed = false;
    if (!store_.update(std::move(next), error, &changed)) {
        if (outChanged != nullptr) {
            *outChanged = domain::SettingsChangeMask::None;
        }
        return false;
    }

    if (outChanged != nullptr) {
        *outChanged = changed ? mask : domain::SettingsChangeMask::None;
    }
    if (!changed || mask == domain::SettingsChangeMask::None) {
        return true;
    }

    // Snapshot matching IDs and settings by value, then re-verify liveness before each call
    // so unsubscribing a sibling or re-entrant apply() during dispatch is 100% UAF-safe.
    std::vector<uint64_t> targetIds;
    targetIds.reserve(state_->entries.size());
    for (const auto& entry : state_->entries) {
        if (domain::hasAnyChange(mask, entry.filter)) {
            targetIds.push_back(entry.id);
        }
    }

    const domain::AppSettings updatedSnapshot = store_.get();
    for (uint64_t id : targetIds) {
        Callback fn;
        for (const auto& entry : state_->entries) {
            if (entry.id == id) {
                fn = entry.callback;
                break;
            }
        }
        if (fn) {
            fn(mask, updatedSnapshot);
        }
    }
    return true;
}

} // namespace gn::app
