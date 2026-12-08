#pragma once
#include <algorithm>
#include <cmath>
namespace skeet {
// Angle between velocity yaw and the side-move basis for Source air acceleration.
// Invalid or unusual physics falls back to the existing steering angle.
inline float optimal_air_strafe_step(float original, float speed, float wish_speed,
                                     float air_accelerate, float interval,
                                     float surface_friction) noexcept {
    if (!std::isfinite(original) || !std::isfinite(speed) || !std::isfinite(wish_speed) ||
        !std::isfinite(air_accelerate) || !std::isfinite(interval) ||
        !std::isfinite(surface_friction) || original <= 0.f || speed <= 80.f ||
        wish_speed <= 0.f || air_accelerate <= 0.f || interval <= 0.f ||
        surface_friction <= 0.f)
        return original;
    const float amount = ((air_accelerate * wish_speed) * interval) * surface_friction;
    if (!std::isfinite(amount) || amount <= 0.f)
        return original;
    const float projected = std::max(0.f, std::min(wish_speed, 30.f) - amount);
    const float ratio = std::clamp(projected / speed, 0.f, 1.f);
    constexpr float degrees = 57.29577951308232f;
    const float optimum = std::asin(ratio) * degrees;
    // Keep a small nonzero angular step for stable side selection, and never
    // steer farther from the requested heading than the previous algorithm.
    return std::min(original, std::max(0.25f, optimum));
}
}
