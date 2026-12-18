#pragma once
#include <cstdint>
#include <cstring>

namespace resources
{
    enum kind : int
    {
        none = 0,
        ore_sulfur = 1,
        ore_metal = 2,
        ore_stone = 3,
        ore_hqm = 4,
        collect_hemp = 5,
        collect_wood = 6,
        collect_stone = 7,
        collect_metal = 8,
        collect_sulfur = 9,
        collect_berry = 10,
        collect_mushroom = 11,
        collect_crop = 12,
        collect_rose = 13,
        collect_orchid = 14,
        collect_sunflower = 15,
        collect_oil = 16,
        collect_diesel = 17,
        unknown_node = 18,
        kind_count = 19
    };

    inline kind classify_item(const char* shortname)
    {
        if (!shortname || !shortname[0]) return unknown_node;
        if (!std::strcmp(shortname, "cloth")) return collect_hemp;
        if (!std::strcmp(shortname, "wood")) return collect_wood;
        if (!std::strcmp(shortname, "stones")) return collect_stone;
        if (!std::strcmp(shortname, "metal.fragments")) return collect_metal;
        if (!std::strcmp(shortname, "sulfur.ore")) return collect_sulfur;
        if (!std::strcmp(shortname, "mushroom")) return collect_mushroom;
        if (!std::strcmp(shortname, "corn") || !std::strcmp(shortname, "pumpkin")
            || !std::strcmp(shortname, "potato"))
            return collect_crop;
        if (!std::strcmp(shortname, "metal.ore") || !std::strcmp(shortname, "hq.metal.ore"))
            return collect_metal;
        if (!std::strcmp(shortname, "seed.rose")) return collect_rose;
        if (!std::strcmp(shortname, "seed.orchid")) return collect_orchid;
        if (!std::strcmp(shortname, "seed.sunflower")) return collect_sunflower;
        if (!std::strcmp(shortname, "crude.oil")) return collect_oil;
        if (!std::strcmp(shortname, "diesel_barrel")) return collect_diesel;
        if (!std::strcmp(shortname, "coconut")) return collect_crop;
        if (std::strstr(shortname, "berry")) return collect_berry;
        return unknown_node;
    }

    inline kind classify_ore_hash(std::uint32_t hash)
    {
        switch (hash)
        {

        case 4067412504u: case 3984616677u: case 4178051069u: return ore_metal;
        case 3883928615u: case 2709055589u: case 2620966314u: return ore_stone;
        case 607646408u:  case 2052967504u: case 1426506616u: return ore_sulfur;
        case 556837951u: return ore_hqm;
        case 439868981u: return collect_wood;   
        default: return unknown_node;
        }
    }

    // myrust240: shortPrefabID отсутствует — руды/пилы классифицируем по префабу
    inline kind classify_ore_prefab(const char* prefab)
    {
        if (!prefab || !prefab[0]) return unknown_node;
        if (std::strstr(prefab, "ore_metal"))  return ore_metal;
        if (std::strstr(prefab, "ore_stone"))  return ore_stone;
        if (std::strstr(prefab, "ore_sulfur")) return ore_sulfur;
        if (std::strstr(prefab, "ore_hqm"))    return ore_hqm;
        if (std::strstr(prefab, "wood-pile") || std::strstr(prefab, "tree")) return collect_wood;
        if (std::strstr(prefab, "stone-pile")) return collect_stone;
        return unknown_node;
    }

    inline bool is_ore(kind k)
    {
        return k >= ore_sulfur && k <= ore_hqm;
    }

    inline const char* name(kind k)
    {
        switch (k)
        {
        case ore_sulfur: return "Sulfur";
        case ore_metal: return "Metal";
        case ore_stone: return "Stone";
        case ore_hqm: return "HQM";
        case collect_hemp: return "Hemp";
        case collect_wood: return "Wood";
        case collect_stone: return "Stone (col)";
        case collect_metal: return "Metal (col)";
        case collect_sulfur: return "Sulfur (col)";
        case collect_berry: return "Berries";
        case collect_mushroom: return "Mushroom";
        case collect_crop: return "Crop";
        case collect_rose: return "Rose";
        case collect_orchid: return "Orchid";
        case collect_sunflower: return "Sunflower";
        case collect_oil: return "Crude Oil";
        case collect_diesel: return "Diesel";
        default: return "Node";
        }
    }
}
