#pragma once
#include <cstdint>
namespace skeet::network {
// Charge commands bypass the normal Rage pipeline entirely. Give it periodic
// real commands so it can acquire and fire while the remaining commands still
// build charge. Manual attacks already bypass charge in the caller.
inline bool recharge_attack_window(bool double_tap, bool rage_active, bool possible_target,
                                   std::int32_t command_number) noexcept {
    if (!double_tap || !rage_active) return false;
    const auto command = static_cast<std::uint32_t>(command_number);
    return possible_target ? (command & 1u) == 0u : (command & 3u) == 0u;
}
}
