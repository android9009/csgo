#pragma once
#include "skeet/esp/config.hpp"

namespace skeet::esp {
// Dedicated serialized descriptors; original enemy descriptors stay unchanged.
inline constexpr std::uint32_t team_box = 0x72F77001, team_box_color = 0x72F77002;
inline constexpr std::uint32_t team_health = 0x72F77003, team_health_color = 0x72F77004;
inline constexpr std::uint32_t team_name = 0x72F77005, team_name_color = 0x72F77006;
inline constexpr std::uint32_t team_flags = 0x72F77007, team_weapon_text = 0x72F77008;
inline constexpr std::uint32_t team_weapon_icon = 0x72F77009, team_weapon_color = 0x72F7700A;
inline constexpr std::uint32_t team_ammo = 0x72F7700B, team_ammo_color = 0x72F7700C;
inline constexpr std::uint32_t team_distance = 0x72F7700D, team_skeleton = 0x72F7700E;
inline constexpr std::uint32_t team_skeleton_color = 0x72F7700F, team_dormant = 0x72F77010;

inline constexpr std::uint32_t enemy_enable = 0x72F77201, team_enable = 0x72F77202,
                               team_activation = 0x72F77203;
inline void initialize_team_esp_config(ConfigRegistries& registries, PlayerEspConfig& c) noexcept {
    auto& registry = registries.descriptors;
    initialize_boolean_config(registry, c.enabled, team_enable);
    initialize_hotkey_config(registries, c.activation, team_activation, 0x10, HotkeyMode::always);
    initialize_boolean_config(registry, c.bounding_box, team_box);
    initialize_color_config(registry, c.box_color, team_box_color, 0x82FFFFFFu);
    initialize_boolean_config(registry, c.health_bar, team_health);
    initialize_color_config(registry, c.health_color, team_health_color, 0xFF50E178u);
    initialize_boolean_config(registry, c.name, team_name);
    initialize_color_config(registry, c.name_color, team_name_color, 0xC8FFFFFFu);
    initialize_boolean_config(registry, c.flags, team_flags);
    initialize_boolean_config(registry, c.weapon_text, team_weapon_text);
    initialize_boolean_config(registry, c.weapon_icon, team_weapon_icon);
    initialize_color_config(registry, c.weapon_icon_color, team_weapon_color, 0xC8FFFFFFu);
    initialize_boolean_config(registry, c.ammo, team_ammo);
    initialize_color_config(registry, c.ammo_color, team_ammo_color, 0xE6C88C50u);
    initialize_boolean_config(registry, c.distance, team_distance);
    initialize_boolean_config(registry, c.skeleton, team_skeleton);
    initialize_color_config(registry, c.skeleton_color, team_skeleton_color, 0xFFAAFFFFu);
    initialize_boolean_config(registry, c.dormant, team_dormant);
    c.teammates.value = 1; // admission is per-profile, not a user-facing setting
}
}
