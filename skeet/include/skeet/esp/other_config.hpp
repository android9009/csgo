#pragma once
#include "skeet/config.hpp"
#include <atomic>

namespace skeet::esp {

struct ColoredWorldItem {
    BooleanConfig enabled;
    ColorConfig color;
};
// Renderable identities published by the world-entity scan. Only identities
// are shared: model rendering never dereferences a cached entity pointer.
struct WorldItemModelCache {
    std::array<std::atomic<std::uintptr_t>, 64> hostages{}, bombs{};
    void clear() noexcept {
        for (auto& item : hostages) item.store(0, std::memory_order_relaxed);
        for (auto& item : bombs) item.store(0, std::memory_order_relaxed);
    }
    void add(bool bomb, std::uintptr_t renderable) noexcept {
        if (!renderable) return;
        auto& items = bomb ? bombs : hostages;
        for (auto& item : items) {
            std::uintptr_t empty = 0;
            if (item.compare_exchange_strong(empty, renderable, std::memory_order_relaxed)) return;
            if (empty == renderable) return;
        }
    }
    bool contains(bool bomb, std::uintptr_t renderable) const noexcept {
        if (!renderable) return false;
        for (const auto& item : bomb ? bombs : hostages)
            if (item.load(std::memory_order_relaxed) == renderable) return true;
        return false;
    }
};
struct WorldEspConfig {
    mutable WorldItemModelCache item_models;
    BooleanConfig radar, spectators;
    IntegerConfig dropped_weapons;
    BooleanConfig dropped_weapon_enable;
    HotkeyConfig dropped_weapon_key, grenade_key, bomb_key, hostage_key;
    ColorConfig dropped_weapon_color;
    ColorConfig dropped_weapon_text_color, dropped_weapon_glow_color;
    ColorConfig dropped_weapon_ammo_color, dropped_weapon_distance_color;
    ColoredWorldItem hostages, bomb;
    BooleanConfig bomb_box, bomb_text, bomb_timer, bomb_glow, bomb_distance;
    ColorConfig bomb_box_color, bomb_text_color, bomb_timer_color, bomb_glow_color, bomb_distance_color;
    BooleanConfig grenade_dropped_enable, grenade_dropped_icon, grenade_dropped_text, grenade_dropped_glow, grenade_dropped_distance;
    ColorConfig grenade_dropped_icon_color, grenade_dropped_text_color, grenade_dropped_glow_color, grenade_dropped_distance_color;
    BooleanConfig hostage_box, hostage_text, hostage_distance;
    ColorConfig hostage_box_color, hostage_text_color, hostage_distance_color;
    BooleanConfig watermark; // independent, saved HUD window option
};
constexpr bool is_dropped_grenade(std::uint16_t id) noexcept { return id >= 43 && id <= 48; }
inline std::uint32_t dropped_grenade_options(const WorldEspConfig& c) noexcept {
    return c.grenade_dropped_enable.value ?
        std::uint32_t((c.grenade_dropped_icon.value ? 1 : 0) |
                      (c.grenade_dropped_text.value ? 2 : 0) |
                      (c.grenade_dropped_distance.value ? 16 : 0)) : 0u;
}
// ESP rows use separate colors; index 2 is consumed by the glow runtime.
inline std::uint32_t dropped_weapon_color_for(const WorldEspConfig& c, unsigned option) noexcept {
    switch (option) {
    case 1: return c.dropped_weapon_text_color.value;
    case 2: return c.dropped_weapon_glow_color.value;
    case 3: return c.dropped_weapon_ammo_color.value;
    case 4: return c.dropped_weapon_distance_color.value;
    default: return c.dropped_weapon_color.value;
    }
}
struct ScreenOverlayConfig {
    BooleanConfig recoil, inaccuracy;
    ColorConfig inaccuracy_color;
    BooleanConfig penetration_reticle;
    BooleanConfig crosshair{{{nullptr, nullptr, 0xAD37A2EBu}, 1, ConfigType::boolean, 0}, 0};
};
struct GrenadeEspConfig {
    BooleanConfig entities{{{nullptr, nullptr, 0x25B4B670u}, 1, ConfigType::boolean, 0}, 0};
    ColorConfig entity_color{{{nullptr, nullptr, 0xB8C2C5BCu}, 4, ConfigType::color, 0}, 0};
    BooleanConfig trajectory;
    ColorConfig trajectory_color, trajectory_secondary_color;
    BooleanConfig proximity_warning;
};
struct SharedEspConfig {
    HotkeyConfig activation;
    BooleanConfig other_team;
    BooleanConfig enabled{{{nullptr, nullptr, 0x0E533025u}, 1, ConfigType::boolean, 0},
                          0}; //43467F88
    BooleanConfig restrict_updates{{{nullptr, nullptr, 0xCBE162F8u}, 1, ConfigType::boolean, 0},
                                   0}; //43468588
};
struct OtherEspSettings {
    WorldEspConfig world;
    ScreenOverlayConfig overlays;
    GrenadeEspConfig grenades;
    SharedEspConfig shared;
    IntegerConfig feature_indicators{{{nullptr, nullptr, 0x59A226C2u}, 4, ConfigType::integer, 0},
                                     0};
};

void initialize_world_item_hotkeys(ConfigRegistries& registry, WorldEspConfig& config) noexcept;
void initialize_independent_world_items(ConfigLink& registry, WorldEspConfig& config) noexcept;
void initialize_extra_weapon_colors(ConfigLink& registry, WorldEspConfig& config) noexcept;
void initialize_world_esp_config(ConfigLink& registry, WorldEspConfig& config) noexcept;
void initialize_screen_overlay_config(ConfigLink& registry, ScreenOverlayConfig& config) noexcept;
void initialize_grenade_esp_config(ConfigLink& registry, GrenadeEspConfig& config) noexcept;
void initialize_shared_esp_config(ConfigRegistries& registry, SharedEspConfig& config) noexcept;
// All 62 settings referenced by the Other ESP category. The owner groups are
// registered explicitly; this aggregate is not a native startup reconstruction.
void initialize_other_esp_settings(ConfigRegistries& registry, OtherEspSettings& settings) noexcept;

} // namespace skeet::esp
