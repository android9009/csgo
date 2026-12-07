#include "skeet/skins/team_loadout.hpp"
#include <cassert>
using namespace skeet::skins;
int main() {
    WeaponSkinsConfig legacy;
    TeamWeaponLoadout teams{};
    legacy.value[1] = {1, 0, 0, 70, 10, 100};
    assert(effective_weapon_skin(legacy, &teams, 1, 2, 1).paintkit == 100);
    assert(effective_weapon_skin(legacy, &teams, 1, 3, 1).paintkit == 100);
    teams[team_weapon_index(1, 2)] = {1, 1, 1, 90, 2, 200};
    teams[team_weapon_index(1, 3)] = {1, 0, 1, 50, 4, 300};
    assert(effective_weapon_skin(legacy, &teams, 1, 2, 1).paintkit == 200);
    assert(effective_weapon_skin(legacy, &teams, 1, 3, 1).paintkit == 300);
    assert(effective_weapon_skin(legacy, nullptr, 1, 2, 1).paintkit == 100);
    teams[team_weapon_index(1, 2)].enabled = 0;
    assert(!effective_weapon_skin(legacy, &teams, 1, 2, 1).enabled);
    assert(effective_weapon_skin(legacy, &teams, 1, 3, 1).enabled);
    assert(!team_weapon_supported(42, 3) && !team_weapon_supported(59, 2));
    assert(!team_weapon_supported(500, 2) && !team_weapon_supported(1, 0));
    legacy.value[59].paintkit = 500;
    assert(effective_weapon_skin(legacy, &teams, 500, 2, 59).paintkit == 500);
}
