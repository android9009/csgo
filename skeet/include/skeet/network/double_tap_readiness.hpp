#pragma once
#include "packet_control.hpp"
#include <algorithm>
#include <cstdint>

namespace skeet::network {
// The local charge can be full while the command budget or the acknowledged
// history still limits phase 7 to fewer commands. Such a burst is not a full
// double tap, so it is not armed here; whenever a shift does run, phase 7 spends
// the whole charge and the leftover is never carried into the next one.
inline bool full_double_tap_shift_available(const TickShiftState& state,
                                            std::int32_t choked) noexcept {
    if (state.limit <= 0 || state.available < state.limit || choked < 0 ||
        state.history_count < 0 || state.history_count > 8)
        return false;
    const auto room = std::int64_t(state.budget) - choked - 1;
    if (room < state.limit)
        return false;
    for (std::int32_t i = 0; i < state.history_count; ++i)
        if (state.history[(state.history_first + std::uint32_t(i)) & 7U] < state.limit)
            return false;
    return true;
}
}
