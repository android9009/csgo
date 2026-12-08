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
}
