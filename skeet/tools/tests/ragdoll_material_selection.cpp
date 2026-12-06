#include "skeet/effects/model_render.hpp"
#include <cassert>
using namespace skeet;
int main() {
    esp::ColoredModelsSettings s{};
    effects::ModelMaterialInterfaces interfaces{};
    effects::ModelRenderRuntime runtime(interfaces, s);
    s.player.enabled.value = 0;
    s.ragdoll_color.value = 0x12345678;
    s.teammate_ragdoll_color.value = 0x87654321;
    auto enemy = runtime.player_pass(false, false, false, true);
    auto team = runtime.player_pass(false, true, false, true);
    assert((enemy.flags & 4) && (team.flags & 4));
    assert(enemy.visible_color == s.ragdoll_color.value);
    assert(team.visible_color == s.teammate_ragdoll_color.value);
    assert(enemy.material->kind == &s.ragdoll_material);
    assert(team.material->kind == &s.teammate_ragdoll_material);
    assert(runtime.materials[11].kind == &s.weapon_behind_wall.material);
    assert(runtime.materials[8].kind == &s.shadow_material);
    assert(runtime.materials[8].secondary == &s.shadow_secondary);
    auto normal = runtime.player_pass(false, false, false, false);
    assert(!(normal.flags & 4));
    assert(normal.material->kind == &s.player.material);
}
