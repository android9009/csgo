#pragma once
#include "types.hpp"
#include <cstdint>

namespace skeet {
// Stored in the existing direction bitmask so old presets default to off.
inline constexpr std::uint32_t legit_air_strafe_bit = 4u;

// Use the original mouse count, not view-angle differences: anti-aim and other
// angle writers must not look like a mouse turn. Zero leaves manual input alone.
inline void apply_legit_air_strafe(UserCommand& command, std::int16_t mouse_x,
                                   float maximum_move) noexcept {
    if (!mouse_x)
        return;
    command.buttons &= ~(move_left_button | move_right_button);
    if (mouse_x < 0) {
        command.buttons |= move_left_button;
        command.side_move = -maximum_move;
    } else {
        command.buttons |= move_right_button;
        command.side_move = maximum_move;
    }
}
} // namespace skeet
