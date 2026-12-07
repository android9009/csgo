#include "skeet/skins/image_catalog.hpp"
#include <cassert>
using namespace skeet::skins;
int main() {
    const auto data = parse_image_catalog(R"schema(
        "items_game" {
          // do not confuse nested names for entries
          "items" { "7" { "nested" { "name" "incorrect" } "name" "weapon_ak47" }
                    "500" { "name" "weapon_bayonet" "model_player" "models/player/holiday/facemasks/facemask_hoxton.mdl" "image_inventory" "econ/masks/hoxton" } "9" { "name" "../bad" } }
          "attributes" { "113" { "name" "sticker slot 0 id" "attribute_class" "sticker_slot_id" "stored_as_integer" "1" }
                         "114" { "name" "sticker slot 0 wear" "attribute_class" "sticker_slot_wear" "stored_as_integer" "0" }
                         "115" { "name" "sticker slot 0 scale" "attribute_class" "sticker_slot_scale" "stored_as_integer" "1" }
                         "116" { "name" "sticker slot 6 rotation" "attribute_class" "sticker_slot_rotation" "stored_as_integer" "0" } }
          "sticker_kits" { "1" { "name" "team_sticker" "item_name" "#Sticker_Name" "sticker_material" "team/logo" }
                           "2" { "name" "agent_patch" "patch_material" "patches/agent" }
                           "3" { "name" "bad" "sticker_material" "../evil" }
                           "4" { "name" "nested" "extra" { "patch_material" "patches/no" } }
                           "0" { "name" "default" "sticker_material" "default/default" } }
          "sticker_kits" { "5" { "name" "spray_test" "sticker_material" "sprays/test" } }
          "paint_kits" { "180" { "name" "cu_fire_serpent" "style" "5" "color0" "7 5 6" "color1" "65 7 99 128" "color2" "256 10 2" "nested" { "name" "wrong" "color3" "1 2 3" } }
                         "181" { "name" "cu_next" } }
        }
    )schema");
    assert(data.items.at(7) == "weapon_ak47" && data.items.at(500) == "weapon_bayonet");
    assert(data.items.count(9) == 0 && data.paints.at(180) == "cu_fire_serpent");
    assert(data.sticker_attributes.slots[0][0] == 113 && data.sticker_attributes.slots[0][1] == 114);
    assert(data.sticker_attributes.slots[0][2] == 0 && data.sticker_attributes.slots[5][3] == 0);
    assert(data.decals.size() == 3 && data.decals.at(1).material == "team/logo");
    assert(!data.decals.at(1).patch && data.decals.at(1).item_name == "#Sticker_Name");
    assert(data.decals.at(2).patch && data.decals.at(2).material == "patches/agent");
    assert(data.decals.at(5).name == "spray_test" && !data.paints.contains(1));
    assert(parse_image_catalog("\"sticker_kits\" { \"7\" { \"name\" \"unfinished\" \"sticker_material\" \"test/test\"").decals.empty());
    const auto& palette = data.palettes.at(180);
    assert(palette.style == 5 && palette.colors[0] && palette.colors[1]);
    assert((*palette.colors[0] == std::array<std::uint8_t, 4>{7,5,6,255}));
    assert((*palette.colors[1] == std::array<std::uint8_t, 4>{65,7,99,128}));
    assert(!palette.colors[2] && !palette.colors[3]);
    assert(!data.palettes.contains(181));
    assert(!parse_paint_color("1 2") && !parse_paint_color("-1 2 3") && !parse_paint_color("1 2 3 4 5"));
    assert(!parse_paint_color("1 2 3oops") && !parse_paint_color("1 2 999999999999999999999"));
    assert((parse_paint_color("  1\t2 3  ") == std::array<std::uint8_t,4>{1,2,3,255}));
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
