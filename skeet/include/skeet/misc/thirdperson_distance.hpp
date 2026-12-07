#pragma once
#include <algorithm>
#include <cstdint>
namespace skeet::misc {
// Owned by the menu; null means the camera keeps its engine default.
struct ThirdpersonDistance {
    const std::uint8_t* enabled = nullptr;
    const std::int32_t* distance = nullptr;
};
inline ThirdpersonDistance thirdperson_distance;
inline float camera_distance(const ThirdpersonDistance& config, float fallback) noexcept {
    return config.enabled && *config.enabled && config.distance
        ? static_cast<float>(std::clamp(*config.distance, 0, 150)) : fallback;
}
}
