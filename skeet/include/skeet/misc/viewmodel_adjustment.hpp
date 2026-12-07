#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace skeet::misc {
// The menu owns descriptors. Null pointers mean it has not been constructed or
// has already been destroyed; no game object is retained here.
struct ViewmodelAdjustment {
    const std::uint8_t* position_enabled = nullptr;
    const std::uint8_t* rotation_enabled = nullptr;
    const std::int32_t* position[3]{}; // tenths of a Source unit
    const std::int32_t* rotation[3]{}; // roll, pitch, yaw in degrees
};
inline ViewmodelAdjustment viewmodel_adjustment;
struct ViewmodelVector { float x, y, z; };
inline void adjust_viewmodel(const ViewmodelAdjustment& config, ViewmodelVector& position,
                             ViewmodelVector& angles) noexcept {
    if (config.position_enabled && *config.position_enabled && config.position[0] &&
        config.position[1] && config.position[2]) {
        constexpr float rad = 0.01745329251994329577f;
        const float sp = std::sin(angles.x*rad), cp = std::cos(angles.x*rad);
        const float sy = std::sin(angles.y*rad), cy = std::cos(angles.y*rad);
        const float sr = std::sin(angles.z*rad), cr = std::cos(angles.z*rad);
        const float x = std::clamp(*config.position[0], -100, 100)*0.1f;
        const float y = std::clamp(*config.position[1], -100, 100)*0.1f;
        const float z = std::clamp(*config.position[2], -100, 100)*0.1f;
        // Source AngleVectors: X right, Y forward, Z up.
        position.x += x*(-sr*sp*cy+cr*sy) + y*(cp*cy) + z*(cr*sp*cy+sr*sy);
        position.y += x*(-sr*sp*sy-cr*cy) + y*(cp*sy) + z*(cr*sp*sy-sr*cy);
        position.z += x*(-sr*cp) + y*(-sp) + z*(cr*cp);
    }
    if (config.rotation_enabled && *config.rotation_enabled && config.rotation[0] &&
        config.rotation[1] && config.rotation[2]) {
        angles.x += float(std::clamp(*config.rotation[1], -180, 180));
        angles.y += float(std::clamp(*config.rotation[2], -180, 180));
        angles.z += float(std::clamp(*config.rotation[0], -180, 180));
    }
}
} // namespace skeet::misc
