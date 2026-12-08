#pragma once
#include <cmath>
#include <cstdint>
namespace skeet::rage {
// One decision can suppress at most one consecutive command. No target or
// accuracy forecast is retained across commands; the next tick scans afresh.
struct OneTickChanceWait {
    std::uint32_t last_command = 0;
    bool armed = false;
    void reset() noexcept { *this = {}; }
    bool allow_prediction(std::uint32_t command) noexcept {
        const bool next = armed && command == last_command + 1u;
        armed = false;
        return !next;
    }
    bool should_wait(std::uint32_t command, float current, float forecast,
                     bool next_shot_ready) noexcept {
        if (!next_shot_ready || !std::isfinite(current) || !std::isfinite(forecast) ||
            current <= 0.0f || current > 0.90f || forecast > 1.0f ||
            forecast < current + 0.10f) return false;
        last_command = command;
        armed = true;
        return true;
    }
};
}
