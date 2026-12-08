#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace skeet::rage {
struct OneTickChanceWait {
    std::uint32_t last_command = 0;
    bool armed = false;
    void reset() noexcept { *this = {}; }
    bool should_wait(std::uint32_t command, float inaccuracy, float baseline, float chance) noexcept {
        if (armed && command == last_command + 1u) {
            armed = false;
            return false;
        }
        armed = false;
        if (!std::isfinite(inaccuracy) || !std::isfinite(baseline) || !std::isfinite(chance) ||
            inaccuracy < 0.0f || baseline < 0.0f || chance <= 0.0f || chance >= 1.0f ||
            inaccuracy - baseline <= std::max(0.001f, baseline * 0.05f))
            return false;
        last_command = command;
        armed = true;
        return true;
    }
};
}
