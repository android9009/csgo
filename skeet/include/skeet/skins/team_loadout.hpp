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
inline TeamWeaponConfig* find_team_weapon_config(ConfigLink& registry) noexcept {
    auto* link = find_config(registry, team_loadout_hash);
    if (!link) return nullptr;
    auto* header = static_cast<ConfigDescriptor*>(link);
    if (header->type != ConfigType::integer_array || header->serialized_size != sizeof(TeamWeaponLoadout)) return nullptr;
    return static_cast<TeamWeaponConfig*>(header);
}
} // namespace skeet::skins
