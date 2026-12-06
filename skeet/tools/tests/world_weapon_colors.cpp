#include "skeet/esp/other_config.hpp"
#include <cassert>
#include <set>
int main() {
    skeet::StandaloneConfigRegistries registry;
    skeet::esp::WorldEspConfig w{};
    skeet::esp::initialize_world_esp_config(registry.descriptors, w);
    assert(skeet::find_config(registry.descriptors, 0xA10DC407u) == &w.dropped_weapon_color);
    assert(skeet::find_config(registry.descriptors, 0x72F77501u) == &w.dropped_weapon_text_color);
    assert(skeet::find_config(registry.descriptors, 0x72F77502u) == &w.dropped_weapon_glow_color);
    assert(skeet::find_config(registry.descriptors, 0x72F77503u) == &w.dropped_weapon_ammo_color);
    assert(skeet::find_config(registry.descriptors, 0x72F77504u) == &w.dropped_weapon_distance_color);
    w.dropped_weapon_color.value=11; w.dropped_weapon_text_color.value=22;
    w.dropped_weapon_glow_color.value=33; w.dropped_weapon_ammo_color.value=44;
    w.dropped_weapon_distance_color.value=55;
    for (unsigned i=0; i<5; ++i) assert(skeet::esp::dropped_weapon_color_for(w,i) == (i+1)*11);
    std::set<std::uint32_t> hashes;
    for (auto* p=registry.descriptors.next; p && p!=&registry.descriptors; p=p->next)
        assert(hashes.insert(static_cast<skeet::ConfigDescriptor*>(p)->hash).second);
}
