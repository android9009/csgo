#include "skeet/esp/other_config.hpp"

namespace skeet::esp {
namespace {
void colored(ConfigLink& registry, ColoredWorldItem& item, std::uint32_t enabled_hash,
             std::uint32_t color_hash, std::uint32_t color) noexcept {
    initialize_boolean_config(registry, item.enabled, enabled_hash);
    initialize_color_config(registry, item.color, color_hash, color);
}
}

void initialize_world_item_hotkeys(ConfigRegistries& r, WorldEspConfig& c) noexcept {
    initialize_hotkey_config(r, c.dropped_weapon_key, 0x72F77801u, 0x1B, HotkeyMode::always);
    initialize_hotkey_config(r, c.grenade_key, 0x72F77802u, 0x1B, HotkeyMode::always);
    initialize_hotkey_config(r, c.bomb_key, 0x72F77803u, 0x1B, HotkeyMode::always);
    initialize_hotkey_config(r, c.hostage_key, 0x72F77804u, 0x1B, HotkeyMode::always);
}
void initialize_independent_world_items(ConfigLink& r, WorldEspConfig& c) noexcept {
    initialize_boolean_config(r, c.dropped_weapon_enable, 0x72F77805u);
    c.dropped_weapon_enable.value = 1; // preserve legacy weapon ESP for old configurations
    initialize_boolean_config(r, c.grenade_dropped_enable, 0x72F77701u);
    initialize_boolean_config(r, c.grenade_dropped_icon, 0x72F77702u);
    initialize_color_config(r, c.grenade_dropped_icon_color, 0x72F77703u, 0xC8FFFFFFu);
    initialize_boolean_config(r, c.grenade_dropped_text, 0x72F77704u);
    initialize_color_config(r, c.grenade_dropped_text_color, 0x72F77705u, 0xC8FFFFFFu);
    initialize_boolean_config(r, c.grenade_dropped_glow, 0x72F77708u);
    initialize_color_config(r, c.grenade_dropped_glow_color, 0x72F77709u, 0xC8FFFFFFu);
    initialize_boolean_config(r, c.grenade_dropped_distance, 0x72F77706u);
    initialize_color_config(r, c.grenade_dropped_distance_color, 0x72F77707u, 0xC8FFFFFFu);
    initialize_boolean_config(r, c.bomb_box, 0x72F77A01u);
    initialize_color_config(r, c.bomb_box_color, 0x72F77A02u, 0xC8FFFFFFu);
    initialize_boolean_config(r, c.bomb_text, 0x72F77601u);
    initialize_color_config(r, c.bomb_text_color, 0x72F77602u, 0xFF3CC896u);
    initialize_boolean_config(r, c.bomb_timer, 0x72F77603u);
    initialize_color_config(r, c.bomb_timer_color, 0x72F77604u, 0xC8FFFFFFu);
    initialize_boolean_config(r, c.bomb_glow, 0x72F77605u);
    initialize_color_config(r, c.bomb_glow_color, 0x72F77606u, 0xFF3CC896u);
    initialize_boolean_config(r, c.bomb_distance, 0x72F77607u);
    initialize_color_config(r, c.bomb_distance_color, 0x72F77608u, 0xC8FFFFFFu);
    initialize_boolean_config(r, c.hostage_box, 0x72F77609u);
    initialize_color_config(r, c.hostage_box_color, 0x72F7760Au, 0xC8FC9F38u);
    initialize_boolean_config(r, c.hostage_text, 0x72F7760Bu);
    initialize_color_config(r, c.hostage_text_color, 0x72F7760Cu, 0xC8FC9F38u);
    initialize_boolean_config(r, c.hostage_distance, 0x72F7760Du);
    initialize_color_config(r, c.hostage_distance_color, 0x72F7760Eu, 0xC8FFFFFFu);
}

void initialize_extra_weapon_colors(ConfigLink& registry, WorldEspConfig& c) noexcept {
    initialize_color_config(registry, c.dropped_weapon_text_color, 0x72F77501u, 0xC8FFFFFFu);
    initialize_color_config(registry, c.dropped_weapon_glow_color, 0x72F77502u, 0xC8FFFFFFu);
    initialize_color_config(registry, c.dropped_weapon_ammo_color, 0x72F77503u, 0xC8FFFFFFu);
    initialize_color_config(registry, c.dropped_weapon_distance_color, 0x72F77504u, 0xC8FFFFFFu);
}

// Selected descriptors of the native 0x43482632 owner, in constructor order.
void initialize_world_esp_config(ConfigLink& registry, WorldEspConfig& c) noexcept {
    initialize_boolean_config(registry, c.radar, 0xD7CD1B0Bu);
    initialize_boolean_config(registry, c.spectators, 0x38623779u);
    initialize_boolean_config(registry, c.watermark, 0x72F77F01u);
    initialize_integer_config(registry, c.dropped_weapons, 0x6D3D6833u, 0);
    initialize_color_config(registry, c.dropped_weapon_color, 0xA10DC407u, 0xC8FFFFFFu);
    initialize_extra_weapon_colors(registry, c);
    initialize_independent_world_items(registry, c);
    colored(registry, c.hostages, 0x559F78DCu, 0xA6B878A8u, 0xC8FC9F38u);
    colored(registry, c.bomb, 0xF2937E07u, 0x2ADA481Bu, 0xFF3CC896u);
}
void initialize_screen_overlay_config(ConfigLink& registry, ScreenOverlayConfig& c) noexcept {
    // 0x4348DC0B..49, 0x43482503..16, and static descriptor 0x4346A754.
    initialize_boolean_config(registry, c.recoil, 0x78A1B150u);
    initialize_boolean_config(registry, c.inaccuracy, 0xEDF6C582u);
    initialize_color_config(registry, c.inaccuracy_color, 0x2B61D25Au, 0x3C1E1E1Eu);
    initialize_boolean_config(registry, c.penetration_reticle, 0x1E7432A5u);
    initialize_boolean_config(registry, c.crosshair, 0xAD37A2EBu);
}
void initialize_grenade_esp_config(ConfigLink& registry, GrenadeEspConfig& c) noexcept {
    // Static descriptors 0x43467CC4/0x43468F50 and 0x4348682C..8B.
    initialize_boolean_config(registry, c.entities, 0x25B4B670u);
    initialize_color_config(registry, c.entity_color, 0xB8C2C5BCu, 0);
    initialize_boolean_config(registry, c.trajectory, 0xDC4C1BB9u);
    initialize_color_config(registry, c.trajectory_color, 0x8428F8F9u, 0xB33232FFu);
    initialize_color_config(registry, c.trajectory_secondary_color, 0xC2611C1Fu, 0xFF3BC896u);
    initialize_boolean_config(registry, c.proximity_warning, 0x85BDA341u);
}
void initialize_shared_esp_config(ConfigRegistries& registry, SharedEspConfig& c) noexcept {
    // 0x43485E26..65; static descriptors 0x43467F88/0x43468588.
    initialize_hotkey_config(registry, c.activation, 0x7174D684u, 0x1B, HotkeyMode::always);
    initialize_boolean_config(registry.descriptors, c.other_team, 0x6834D5DAu);
    initialize_boolean_config(registry.descriptors, c.enabled, 0x0E533025u);
    initialize_boolean_config(registry.descriptors, c.restrict_updates, 0xCBE162F8u);
}
void initialize_other_esp_settings(ConfigRegistries& registry,
                                   OtherEspSettings& settings) noexcept {
    initialize_world_esp_config(registry.descriptors, settings.world);
    initialize_world_item_hotkeys(registry, settings.world);
    initialize_screen_overlay_config(registry.descriptors, settings.overlays);
    initialize_grenade_esp_config(registry.descriptors, settings.grenades);
    initialize_shared_esp_config(registry, settings.shared);
    initialize_integer_config(registry.descriptors, settings.feature_indicators, 0x59A226C2u, 0);
}

} // namespace skeet::esp
