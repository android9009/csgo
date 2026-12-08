#pragma once
#include "double_tap_readiness.hpp"
namespace skeet::network {
inline bool defensive_scan_trigger(const TickShiftState& state, int pending, int choked,
                                   unsigned buttons, unsigned frame_flags,
                                   int weapon_id, unsigned weapon_kind) noexcept {
    return state.mode == 1 && (state.flags & tick_shift_defensive_flag) &&
           (state.flags & tick_shift_peek_flag) && full_double_tap_shift_available(state, choked) &&
           (state.flags & 1U) && !(state.flags & (2U | 8U | 0x20U | 0x80U)) &&
           std::int64_t(pending) > std::int64_t(choked) + 1 && !(buttons & 0x801U) && !(frame_flags & 0x20000000U) &&
           weapon_id != 64 && weapon_id != 31 && weapon_kind != 9;
}
}
