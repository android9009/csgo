#pragma once
#include "types.hpp"
#include <cstdint>
#include <algorithm>
#include <cmath>

namespace skeet {
// Stored in the existing direction bitmask so old presets default to off.
inline constexpr std::uint32_t legit_air_strafe_bit = 4u;
inline constexpr std::uint32_t stop_air_strafe_bit = 8u;
inline constexpr std::uint32_t air_strafe_direction_bits = 3u;
inline constexpr std::uint32_t wasd_buttons =
    forward_button | back_button | move_left_button | move_right_button;

// Remember a jump that began at rest until landing or deliberate movement.
// This is separate from the stop-on-release option and does not fake input.
struct StationaryJumpGuard {
    bool suppress_strafe = false;
    bool update(bool grounded, MovementVector velocity, const UserCommand& command) noexcept {
        const bool moving_input = (command.buttons & wasd_buttons) ||
                                  command.forward_move != 0.0f || command.side_move != 0.0f;
        if (grounded) {
            const float speed_squared = velocity.x * velocity.x + velocity.y * velocity.y;
            suppress_strafe = (command.buttons & jump_button) && !moving_input &&
                              std::isfinite(speed_squared) && speed_squared <= 25.0f;
        } else if (moving_input) {
            suppress_strafe = false;
        }
        return suppress_strafe;
    }
};

// Stop supersedes view angles, while movement-key steering remains available.
inline bool use_legit_air_strafe(std::uint32_t direction) noexcept {
    const auto active_rage = direction & ((direction & stop_air_strafe_bit) ? 2u : 3u);
    return (direction & legit_air_strafe_bit) && !active_rage;
}
inline bool should_stop_in_air(std::uint32_t direction, std::uint32_t buttons) noexcept {
    return (direction & stop_air_strafe_bit) && !(buttons & wasd_buttons);
}

inline void apply_air_stop(UserCommand& command, MovementVector velocity, float yaw,
                           float maximum_move) noexcept {
    if (!std::isfinite(velocity.x) || !std::isfinite(velocity.y) || !std::isfinite(yaw) ||
        !std::isfinite(maximum_move) || maximum_move <= 0.0f)
        return;
    const float speed = std::hypot(velocity.x, velocity.y);
    if (speed < 0.05f) {
        command.forward_move = command.side_move = 0.0f;
        return;
    }
    constexpr float radians = 0.01745329251994329577f;
    const float c = std::cos(yaw * radians), s = std::sin(yaw * radians);
    const float amount = std::min(maximum_move, speed * 2.0f) / speed;
    command.forward_move = -(velocity.x * c + velocity.y * s) * amount;
    command.side_move = (-velocity.x * s + velocity.y * c) * amount;
}

// Use the original mouse count, not view-angle differences: anti-aim and other
// angle writers must not look like a mouse turn. Zero leaves manual input alone.
inline void apply_legit_air_strafe(UserCommand& command, std::int16_t mouse_x,
                                   float maximum_move) noexcept {
    if (!mouse_x)
        return;
    // With W/S held the engine normalizes diagonal input, weakening the
    // requested A/D strafe. Keep forward movement when not turning, but use
    // a pure lateral command for the tick in which the mouse actually moves.
    command.forward_move = 0.0f;
    command.buttons &= ~(forward_button | back_button | move_left_button | move_right_button);
    if (mouse_x < 0) {
        command.buttons |= move_left_button;
        command.side_move = -maximum_move;
    } else {
        command.buttons |= move_right_button;
        command.side_move = maximum_move;
    }
}
} // namespace skeet
