#include "skeet/esp/model_color_config.hpp"
#include "skeet/esp/effects_config.hpp"
#include "skeet/effects/owner_settings.hpp"
#include <cassert>
#include <set>

static void verify(skeet::ConfigRegistries& registry, skeet::esp::ColoredModelsSettings& s) {
    auto& root = registry.descriptors;
    assert(skeet::find_config(root, 0x8CCAF8DCu) == &s.ragdolls);
    assert(skeet::find_config(root, 0x8E0781AEu) == &s.disable_model_occlusion);
    assert(skeet::find_config(root, 0x72F77101u) == &s.teammate_ragdolls);
    assert(skeet::find_config(root, 0x72F77102u) == &s.teammate_disable_model_occlusion);
    assert(skeet::find_config(root, 0x72F77401u) == &s.shadow_material);
    assert(skeet::find_config(root, 0x72F77404u) == &s.ragdoll_color);
    assert(skeet::find_config(root, 0x72F77406u) == &s.teammate_ragdoll_material);
    assert(s.shadow_material.value == 1 && s.ragdoll_material.value == 0);
    assert(skeet::find_config(root, 0x72F77901u) == &s.weapon_behind_wall.enabled);
    assert(skeet::find_config(root, 0x72F77903u) == &s.weapon_behind_wall.material);
    assert(skeet::find_config(root, 0x72F77B01u) == &s.grenade_visible.enabled);
    assert(skeet::find_config(root, 0x72F77B05u) == &s.grenade_behind_wall.enabled);
    assert(skeet::find_config(root, 0x72F77B09u) == &s.bomb_visible.enabled);
    assert(skeet::find_config(root, 0x72F77B0Du) == &s.bomb_behind_wall.enabled);
    s.ragdolls.value = 1;
    s.teammate_disable_model_occlusion.value = 1;
    assert(!s.teammate_ragdolls.value && !s.disable_model_occlusion.value);
    std::set<std::uint32_t> hashes;
    for (auto* p = root.next; p && p != &root; p = p->next)
        assert(hashes.insert(static_cast<skeet::ConfigDescriptor*>(p)->hash).second);
}
int main() {
    {
        skeet::StandaloneConfigRegistries registry;
        skeet::esp::ColoredModelsSettings settings;
        skeet::esp::initialize_colored_models_settings(registry, settings);
        verify(registry, settings);
    }
    {
        skeet::StandaloneConfigRegistries registry;
        skeet::esp::ColoredModelsSettings settings;
        skeet::esp::EffectsSettings effects;
        skeet::effects::initialize_model_effects_owner_settings(registry, effects, settings);
        // Static legacy descriptors are registered separately in the runtime startup.
        skeet::append_config_link(registry.descriptors, settings.ragdolls);
        skeet::append_config_link(registry.descriptors, settings.disable_model_occlusion);
        verify(registry, settings);
    }
}
