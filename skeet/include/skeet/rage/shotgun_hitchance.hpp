#pragma once
#include <algorithm>
#include <array>
#include <cstdint>

namespace skeet::rage {
// One vote per complete blast. Safe shots require enough damage in each pose.
struct ShotgunBlastDamage {
    std::array<std::int64_t, 3> damage{};
    void add(std::size_t pose, std::int32_t value) noexcept {
        if (pose < damage.size() && value > 0)
            damage[pose] += value;
    }
    bool passes(std::int32_t minimum, bool safe) const noexcept {
        if (damage[0] < minimum)
            return false;
        return !safe || (damage[1] >= minimum && damage[2] >= minimum);
    }
};
}
