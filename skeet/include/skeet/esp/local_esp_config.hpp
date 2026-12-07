#pragma once
#include "skeet/esp/config.hpp"
namespace skeet::esp {
inline constexpr std::uint32_t local_enable = 0x72F77E01u, local_activation = 0x72F77E02u;
inline constexpr std::uint32_t local_box = 0x72F77E03u, local_health = 0x72F77E04u,
    local_name = 0x72F77E05u, local_flags = 0x72F77E06u, local_weapon_text = 0x72F77E07u,
    local_weapon_icon = 0x72F77E08u, local_ammo = 0x72F77E09u, local_skeleton = 0x72F77E0Au;
inline void initialize_local_esp_config(ConfigRegistries& r, PlayerEspConfig& c) noexcept {
    auto& d = r.descriptors;
    initialize_boolean_config(d, c.enabled, local_enable); c.enabled.value = 0;
    initialize_hotkey_config(r, c.activation, local_activation, 0x10, HotkeyMode::always);
    initialize_boolean_config(d, c.bounding_box, local_box);
    initialize_boolean_config(d, c.health_bar, local_health);
    initialize_boolean_config(d, c.name, local_name);
    initialize_boolean_config(d, c.flags, local_flags);
    initialize_boolean_config(d, c.weapon_text, local_weapon_text);
    initialize_boolean_config(d, c.weapon_icon, local_weapon_icon);
    initialize_boolean_config(d, c.ammo, local_ammo);
    initialize_boolean_config(d, c.skeleton, local_skeleton);
    c.box_color.value=0x82ffffffu; c.health_color.value=0xff50e178u;
    c.name_color.value=0xc8ffffffu; c.weapon_icon_color.value=0xc8ffffffu;
    c.ammo_color.value=0xe6c88c50u; c.skeleton_color.value=0xffaaffffu;
}
}
