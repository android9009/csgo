#ifndef FEMBOYLOSE_BACKTRACK_MATH_H
#define FEMBOYLOSE_BACKTRACK_MATH_H

#include <cmath>
#include <limits>

namespace backtrack_math
{
    // A bounded operation even for extreme but finite values from the target.
    inline float NormalizeYaw(float yaw) noexcept
    {
        if (!std::isfinite(yaw)) return std::numeric_limits<float>::quiet_NaN();
        return std::remainder(yaw, 360.0f);
    }
}

#endif
