#pragma once
#include <algorithm>
#include <array>
#include <cmath>
namespace skeet::rage {
// Constant horizontal velocity is only a short look-ahead, not movement simulation.
inline std::array<float, 2> defensive_peek_displacement(const std::array<float, 3>& velocity,
                                                         float interval) noexcept {
    if (!std::isfinite(velocity[0]) || !std::isfinite(velocity[1]) ||
        !std::isfinite(velocity[2]) || !std::isfinite(interval) ||
        interval <= 0 || interval > 0.1f) return {};
    const float speed2 = velocity[0]*velocity[0] + velocity[1]*velocity[1];
    if (!(speed2 > 25.0f && speed2 < 160000.0f)) return {};
    const float duration = std::min(8.0f * interval, 0.125f);
    return {velocity[0]*duration, velocity[1]*duration};
}
}
