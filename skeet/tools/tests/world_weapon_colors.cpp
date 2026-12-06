#include "skeet/esp/other_config.hpp"
#include <cassert>
#include <set>
int main() {
    skeet::StandaloneConfigRegistries registry;
    skeet::esp::WorldEspConfig w{};
    skeet::esp::initialize_world_esp_config(registry.descriptors, w);
    skeet::esp::initialize_world_item_hotkeys(registry, w);
    assert(skeet::find_config(registry.descriptors, 0x72F77801u) == &w.dropped_weapon_key);
    assert(skeet::find_config(registry.descriptors, 0x72F77802u) == &w.grenade_key);
    assert(skeet::find_config(registry.descriptors, 0x72F77803u) == &w.bomb_key);
    assert(skeet::find_config(registry.descriptors, 0x72F77804u) == &w.hostage_key);
    assert(w.dropped_weapon_enable.value);
    assert(skeet::find_config(registry.descriptors, 0xA10DC407u) == &w.dropped_weapon_color);
    assert(skeet::find_config(registry.descriptors, 0x72F77501u) == &w.dropped_weapon_text_color);
    assert(skeet::find_config(registry.descriptors, 0x72F77502u) == &w.dropped_weapon_glow_color);
    assert(skeet::find_config(registry.descriptors, 0x72F77503u) == &w.dropped_weapon_ammo_color);
    assert(skeet::find_config(registry.descriptors, 0x72F77504u) == &w.dropped_weapon_distance_color);
    assert(skeet::find_config(registry.descriptors, 0x72F77601u) == &w.bomb_text);
    assert(skeet::find_config(registry.descriptors, 0x72F77603u) == &w.bomb_timer);
    assert(skeet::find_config(registry.descriptors, 0x72F77605u) == &w.bomb_glow);
    assert(skeet::find_config(registry.descriptors, 0x72F77607u) == &w.bomb_distance);
    assert(skeet::find_config(registry.descriptors, 0x72F77609u) == &w.hostage_box);
    assert(skeet::find_config(registry.descriptors, 0x72F7760Bu) == &w.hostage_text);
    assert(skeet::find_config(registry.descriptors, 0x72F7760Du) == &w.hostage_distance);
    assert(skeet::find_config(registry.descriptors, 0x72F77701u) == &w.grenade_dropped_enable);
    assert(skeet::find_config(registry.descriptors, 0x72F77708u) == &w.grenade_dropped_glow);
    for (unsigned id = 43; id <= 48; ++id) assert(skeet::esp::is_dropped_grenade(id));
    assert(!skeet::esp::is_dropped_grenade(42) && !skeet::esp::is_dropped_grenade(49));
    assert(!skeet::esp::dropped_grenade_options(w));
    w.grenade_dropped_icon.value = 1; w.grenade_dropped_distance.value = 1;
    assert(!skeet::esp::dropped_grenade_options(w));
    w.grenade_dropped_enable.value = 1;
    assert(skeet::esp::dropped_grenade_options(w) == 17);
    w.grenade_dropped_text.value = 1;
    assert(skeet::esp::dropped_grenade_options(w) == 19);
    w.bomb_text.value = 1;
    assert(!w.bomb_timer.value && !w.bomb_glow.value && !w.bomb_distance.value);
    w.hostage_box.value = 1;
    assert(!w.hostage_text.value && !w.hostage_distance.value);
    w.dropped_weapon_color.value=11; w.dropped_weapon_text_color.value=22;
    w.dropped_weapon_glow_color.value=33; w.dropped_weapon_ammo_color.value=44;
    w.dropped_weapon_distance_color.value=55;
    for (unsigned i=0; i<5; ++i) assert(skeet::esp::dropped_weapon_color_for(w,i) == (i+1)*11);
    std::set<std::uint32_t> hashes;
    for (auto* p=registry.descriptors.next; p && p!=&registry.descriptors; p=p->next)
        assert(hashes.insert(static_cast<skeet::ConfigDescriptor*>(p)->hash).second);
}
