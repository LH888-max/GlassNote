#pragma once

namespace gn::ui::kit {

// 2nd-order damped harmonic oscillator matching DESIGN_SYSTEM.md §4 (stiffness=380, damping=30).
struct SpringConfig {
    float stiffness = 380.0f;
    float damping = 30.0f;
    float mass = 1.0f;
    float positionEpsilon = 0.001f;
    float velocityEpsilon = 0.001f;
};

class SpringPhysics final {
public:
    explicit SpringPhysics(float initialValue = 0.0f, SpringConfig config = {}) noexcept;

    void setConfig(SpringConfig config) noexcept;
    void snapTo(float value) noexcept;
    void setTarget(float target, bool reduceMotion = false) noexcept;

    // Advances simulation by dtSec (clamped & substepped for stability).
    // Returns true if value changed; snaps cleanly to exact target when settled (0 idle timers).
    bool step(float dtSec, bool reduceMotion = false) noexcept;

    [[nodiscard]] float value() const noexcept { return value_; }
    [[nodiscard]] float target() const noexcept { return target_; }
    [[nodiscard]] float velocity() const noexcept { return velocity_; }
    [[nodiscard]] bool isSettled() const noexcept { return settled_; }
    [[nodiscard]] bool isAnimating() const noexcept { return !settled_; }

private:
    SpringConfig config_{};
    float value_ = 0.0f;
    float target_ = 0.0f;
    float velocity_ = 0.0f;
    bool settled_ = true;
};

} // namespace gn::ui::kit
