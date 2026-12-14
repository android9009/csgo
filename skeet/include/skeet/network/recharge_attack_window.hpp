#pragma once
namespace skeet::network {
// Alternate a normal packet cycle with one charge command. Count eligible
// packet boundaries, not command numbers: fake lag can otherwise sample the
// same residue forever and starve recharge. A normal cycle can contain many
// real commands when fake lag is active.
inline bool recharge_attack_window(bool double_tap, bool& charge_next) noexcept {
    if (!double_tap) {
        charge_next = false;
        return false;
    }
    if (!charge_next) {
        charge_next = true;
        return true;
    }
    charge_next = false;
    return false;
}

// One charge command per fire interval. The interval (seconds) is measured on
// the double-tap shot itself: a real weapon cannot shoot more often, so the
// charge must not refill faster than the weapon could fire. Until the interval
// is known (0) the previous packet alternation stays in place.
// Returns true when the boundary is not eligible for a charge command.
inline bool recharge_pacing_window(bool double_tap, bool& charge_next, float current_time,
                                   float interval, float& next_time) noexcept {
    if (!double_tap) {
        charge_next = false;
        next_time = 0.0f;
        return false;
    }
    if (interval <= 0.0f)
        return recharge_attack_window(double_tap, charge_next);
    if (current_time < next_time)
        return true;
    next_time = current_time + interval;
    return false;
}
}
