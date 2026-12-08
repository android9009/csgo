#pragma once
#include <cmath>
#include <cstdint>

namespace skeet::lagcomp {
// A backwards simulation-time update is a suspicion, not proof of defensive.
struct DefensiveGuard {
    float last_time = 0.0f;
    std::int32_t last_receive = 0;
    unsigned advances = 0;
    bool initialized = false;
    bool suspicious = false;

    void reset() noexcept { *this = {}; }
    void observe(float time, float interval, std::int32_t receive) noexcept {
        if (!std::isfinite(time) || !std::isfinite(interval) || interval <= 0.0f || time < 0.0f) {
            reset();
            return;
        }
        if (!initialized || receive < last_receive) {
            reset();
            initialized = true;
            last_time = time;
            last_receive = receive;
            return;
        }
        const float delta = time - last_time;
        if (delta < -interval * 0.5f) {
            suspicious = true;
            advances = 0;
            last_receive = receive;
        } else if (delta > interval * 0.5f && suspicious) {
            if (++advances >= 2)
                suspicious = false;
        }
        last_time = time;
    }
    bool block(std::int32_t receive) const noexcept {
        const auto elapsed = std::int64_t(receive) - last_receive;
        return suspicious && elapsed >= 0 && elapsed <= 16;
    }
};
}
