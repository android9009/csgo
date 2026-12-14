#pragma once
#include <cstdint>
#include <limits>

namespace skeet::network {
// Network subobject fields shared by phase1 and phase7. Constructor4347DEEC
// writes both words through the complete owner's +124/+134 offsets.
struct TickShiftPhaseState {
    bool recharge_charge_next = false; // local scheduling; not an engine memory overlay
    std::int32_t observed_ack_10c = -1;
    std::int32_t recharge_ready_command_11c = (std::numeric_limits<std::int32_t>::max)();
    // Pacing of the double-tap charge. The interval is measured on the shot
    // itself (seconds of prediction time); 0 means "not measured yet", in which
    // case the packet alternation above is the only limiter. next_time is the
    // earliest prediction time at which the next charge command may be added.
    float charge_interval = 0.0f;
    float charge_next_time = 0.0f;
};
} // namespace skeet::network
