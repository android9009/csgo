#pragma once
#include "skeet/skins/config.hpp"

namespace skeet::skins {
// Independent overrides for ordinary weapons. A zero reserved field means an
// old config has no override and continues to use its native shared record.
inline constexpr std::uint32_t team_loadout_hash = 0x72F78022u;
using TeamWeaponLoadout = std::array<WeaponSkin, 130>;
using TeamWeaponConfig = ConfigValue<TeamWeaponLoadout>;
inline std::size_t team_weapon_index(int definition, int team) noexcept {
    return std::size_t((team == 3 ? 65 : 0) + definition);
}
inline bool team_weapon_supported(int definition, int team) noexcept {
    return (team == 2 || team == 3) && definition > 0 && definition < 65 && definition != 42 && definition != 59;
}
inline const WeaponSkin& effective_weapon_skin(const WeaponSkinsConfig& legacy,
                                               const TeamWeaponLoadout* overrides,
                                               int definition, int team, int legacy_slot) noexcept {
    if (overrides && team_weapon_supported(definition, team)) {
        const auto& entry = (*overrides)[team_weapon_index(definition, team)];
        if (entry.reserved == 1) return entry;
    }
    return legacy.value[std::size_t(legacy_slot)];
}
// Keep a disabled override rather than clearing it: otherwise legacy fallback
// would silently equip the removed item again on this side.
inline bool disable_team_weapon(WeaponSkinsConfig& legacy, TeamWeaponLoadout* overrides,
                                int definition, int team, int slot, int paint) noexcept {
    if (slot < 0 || std::size_t(slot) >= legacy.value.size() || (team != 2 && team != 3)) return false;
    const auto& effective = effective_weapon_skin(legacy, overrides, definition, team, slot);
    if (!effective.enabled || effective.paintkit != paint) return false;
    if (team_weapon_supported(definition, team)) {
        if (!overrides) return false;
        auto& target = (*overrides)[team_weapon_index(definition, team)];
        if (target.reserved != 1) target = effective;
        target.reserved = 1;
        target.enabled = 0;
    } else {
        legacy.value[std::size_t(slot)].enabled = 0;
    }
    return true;
}
inline TeamWeaponConfig* find_team_weapon_config(ConfigLink& registry) noexcept {
    auto* link = find_config(registry, team_loadout_hash);
    if (!link) return nullptr;
    auto* header = static_cast<ConfigDescriptor*>(link);
    if (header->type != ConfigType::integer_array || header->serialized_size != sizeof(TeamWeaponLoadout)) return nullptr;
    return static_cast<TeamWeaponConfig*>(header);
}
} // namespace skeet::skins
