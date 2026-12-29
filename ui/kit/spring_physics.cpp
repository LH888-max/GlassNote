#include "kit/spring_physics.h"

#include <algorithm>
#include <cmath>

namespace gn::ui::kit {

namespace {

constexpr float kMaxStepDtSec = 0.10f;
constexpr float kMaxSubstepSec = 1.0f / 240.0f;

[[nodiscard]] SpringConfig sanitizeConfig(SpringConfig cfg) noexcept {
    cfg.stiffness = std::clamp(std::isfinite(cfg.stiffness) ? cfg.stiffness : 380.0f, 1.0f, 5000.0f);
    cfg.damping = std::clamp(std::isfinite(cfg.damping) ? cfg.damping : 30.0f, 0.5f, 500.0f);
    cfg.mass = std::clamp(std::isfinite(cfg.mass) ? cfg.mass : 1.0f, 0.1f, 50.0f);
    cfg.positionEpsilon = std::clamp(
        std::isfinite(cfg.positionEpsilon) ? cfg.positionEpsilon : 0.001f, 1e-5f, 0.1f);
    cfg.velocityEpsilon = std::clamp(
        std::isfinite(cfg.velocityEpsilon) ? cfg.velocityEpsilon : 0.001f, 1e-5f, 0.1f);
    return cfg;
}

} // namespace

SpringPhysics::SpringPhysics(float initialValue, SpringConfig config) noexcept
    : config_(sanitizeConfig(config)),
      value_(std::isfinite(initialValue) ? initialValue : 0.0f),
      target_(value_),
      velocity_(0.0f),
      settled_(true) {}

void SpringPhysics::setConfig(SpringConfig config) noexcept {
    config_ = sanitizeConfig(config);
}

void SpringPhysics::snapTo(float value) noexcept {
    const float safe = std::isfinite(value) ? value : 0.0f;
    value_ = safe;
    target_ = safe;
    velocity_ = 0.0f;
    settled_ = true;
}

void SpringPhysics::setTarget(float target, bool reduceMotion) noexcept {
    const float safe = std::isfinite(target) ? target : target_;
    target_ = safe;
    if (reduceMotion) {
        snapTo(safe);
        return;
    }
    if (std::fabs(target_ - value_) <= config_.positionEpsilon
        && std::fabs(velocity_) <= config_.velocityEpsilon) {
        snapTo(safe);
        return;
    }
    settled_ = false;
}

bool SpringPhysics::step(float dtSec, bool reduceMotion) noexcept {
    if (settled_) {
        return false;
    }
    if (reduceMotion) {
        const bool changed = (value_ != target_);
        snapTo(target_);
        return changed;
    }
    if (!std::isfinite(dtSec) || dtSec <= 0.0f) {
        return false;
    }

    const float prev = value_;
    float remaining = std::min(dtSec, kMaxStepDtSec);
    const float invMass = 1.0f / config_.mass;

    while (remaining > 1e-6f) {
        const float h = std::min(remaining, kMaxSubstepSec);
        const float displacement = value_ - target_;
        const float accel = (-config_.stiffness * displacement - config_.damping * velocity_) * invMass;
        velocity_ += accel * h;
        value_ += velocity_ * h;
        remaining -= h;
    }

    if (std::fabs(target_ - value_) <= config_.positionEpsilon
        && std::fabs(velocity_) <= config_.velocityEpsilon) {
        value_ = target_;
        velocity_ = 0.0f;
        settled_ = true;
    }
    return value_ != prev || settled_;
}

} // namespace gn::ui::kit
