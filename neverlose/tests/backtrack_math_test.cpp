#include "../neverlose/backtrack_math.h"
#include <cassert>
#include <cmath>
#include <limits>

int main()
{
    using backtrack_math::NormalizeYaw;
    assert(NormalizeYaw(0.0f) == 0.0f);
    assert(NormalizeYaw(181.0f) == -179.0f);
    assert(NormalizeYaw(-181.0f) == 179.0f);
    assert(std::fabs(NormalizeYaw(540.0f)) == 180.0f);
    const float large = NormalizeYaw(std::numeric_limits<float>::max());
    assert(std::isfinite(large) && std::fabs(large) <= 180.0f);
    assert(std::isnan(NormalizeYaw(std::numeric_limits<float>::infinity())));
    assert(std::isnan(NormalizeYaw(std::numeric_limits<float>::quiet_NaN())));
}
