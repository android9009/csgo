#include "skeet/esp/other_config.hpp"
#include "skeet/ui_catalog.hpp"
#include <array>
#include <cassert>

int main() {
    skeet::ConfigLink registry{};
    skeet::esp::WorldEspConfig world;
    skeet::esp::initialize_world_esp_config(registry, world);
    constexpr std::array removed{
        0x553D3C3Fu, 0x89653491u, 0x75A591C2u, 0x325AF11Eu, 0x6E6CDAD7u,
        0x5DA3152Cu, 0xF2A389D2u, 0x3B6A149Eu, 0xA3B423BEu, 0x52DAAA5Du,
        0x081D65D4u, 0xD13FFDF6u, 0x6A586832u, 0xF8774353u, 0xFFD5C89Du,
        0x2802A1F6u, 0x2B4CDE08u, 0x4FD3F678u, 0x42694ACEu, 0x2D915386u,
        0xDB9A269Au, 0x174ABFD6u, 0xF407872Bu, 0x082CE178u, 0x928C112Au,
        0xCEE5C756u, 0x55436936u, 0x72894F7Du, 0xCF605580u, 0x8B5C32AEu,
        0x76DA764Au, 0x406A4767u, 0xC11B6FBDu, 0xB424B6AEu, 0xC8555DD4u,
        0x58386184u, 0x06D6A3C6u, 0xE5F28DFEu};
    for (auto hash : removed) {
        assert(!skeet::find_config(registry, hash));
        for (auto entry : skeet::ui::config_names) assert(entry.hash != hash);
    }
    assert(skeet::find_config(registry, 0xD7CD1B0Bu) == &world.radar);
    assert(skeet::find_config(registry, 0xF2937E07u) == &world.bomb.enabled);
    assert(skeet::find_config(registry, 0x6D3D6833u) == &world.dropped_weapons);
}
