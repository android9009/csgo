#include "skeet/esp/team_esp_config.hpp"
#include <array>
#include <cassert>
#include <set>
int main() {
    skeet::StandaloneConfigRegistries registry;
    skeet::esp::PlayerEspSettings settings;
    skeet::esp::initialize_player_esp_settings(registry, settings);
    auto& enemy = settings.player;
    auto& team = settings.teammate;
    assert(skeet::find_config(registry.descriptors, skeet::esp::enemy_enable) == &enemy.enabled);
    assert(skeet::find_config(registry.descriptors, skeet::esp::team_enable) == &team.enabled);
    assert(skeet::find_config(registry.descriptors, 0x4700A298u) == &enemy.activation);
    assert(skeet::find_config(registry.descriptors, skeet::esp::team_activation) == &team.activation);
    assert(enemy.enabled.value && team.enabled.value);
    enemy.enabled.value = 0;
    assert(team.enabled.value);
    enemy.activation.value.binding = {8u << 2, skeet::HotkeyMode::hold};
    team.activation.value.binding = {9u << 2, skeet::HotkeyMode::hold};
    std::array<std::uint32_t, 8> keys{};
    keys[0] = 1u << 9;
    const skeet::InputBitmap bitmap{keys, 256};
    assert(!skeet::hotkey_active(enemy.activation.value.binding, bitmap));
    assert(skeet::hotkey_active(team.activation.value.binding, bitmap));
    std::set<std::uint32_t> hashes;
    for (auto* link = registry.descriptors.next; link && link != &registry.descriptors; link = link->next)
        assert(hashes.insert(static_cast<skeet::ConfigDescriptor*>(link)->hash).second);
}
