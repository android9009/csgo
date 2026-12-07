#include "skeet/skins/image_catalog.hpp"
#include <cassert>
using namespace skeet::skins;
int main() {
    const auto data = parse_image_catalog(R"schema(
        "items_game" {
          // do not confuse nested names for entries
          "items" { "7" { "nested" { "name" "incorrect" } "name" "weapon_ak47" }
                    "500" { "name" "weapon_bayonet" "model_player" "models/player/holiday/facemasks/facemask_hoxton.mdl" "image_inventory" "econ/masks/hoxton" } "9" { "name" "../bad" } }
          "paint_kits" { "180" { "name" "cu_fire_serpent" "nested" { "name" "wrong" } }
                         "181" { "name" "cu_next" } }
        }
    )schema");
    assert(data.items.at(7) == "weapon_ak47" && data.items.at(500) == "weapon_bayonet");
    assert(data.items.count(9) == 0 && data.paints.at(180) == "cu_fire_serpent");
    assert(data.model_images.at("models/player/holiday/facemasks/facemask_hoxton.mdl") == "resource/flash/econ/masks/hoxton.png");
    assert(inventory_image_path("econ/../evil").empty());
    assert(inventory_image_path("http://evil").empty());
    assert(inventory_image_path("econ/characters/example.png") == "resource/flash/econ/characters/example.png");
    assert(base_image_path(data.items.at(7)) == "resource/flash/econ/weapons/base_weapons/weapon_ak47.png");
    assert(finish_image_path(data.items.at(7), data.paints.at(180)) == "resource/flash/econ/default_generated/weapon_ak47_cu_fire_serpent_light_large.png");
    assert(base_image_path("../escape").empty());
    assert(finish_image_path("weapon_ak47", "paint", "../evil").empty());
    assert(parse_image_catalog("\"paint_kits\" { \"7\" { \"name\" \"unfinished\"").paints.empty());
}
