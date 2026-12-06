#include "skeet/esp/other_config.hpp"
#include <array>
#include <cassert>
using namespace skeet;
int main() {
    StandaloneConfigRegistries r;
    esp::WorldEspConfig w{};
    esp::initialize_world_esp_config(r.descriptors, w);
    esp::initialize_world_item_hotkeys(r, w);
    HotkeyConfig* keys[] = {&w.dropped_weapon_key, &w.grenade_key, &w.bomb_key, &w.hostage_key};
    std::array<std::uint32_t, 8> words{};
    InputBitmap bitmap{words, 256};
    for (auto* k : keys) assert(hotkey_active(k->value.binding, bitmap));
    keys[0]->value.binding = {8u << 2, HotkeyMode::hold};
    keys[1]->value.binding = {9u << 2, HotkeyMode::hold};
    keys[2]->value.binding = {2u, HotkeyMode::toggle};
    keys[3]->value.binding = {10u << 2, HotkeyMode::inverse_hold};
    words[0] = 1u << 8;
    assert(hotkey_active(keys[0]->value.binding, bitmap));
    assert(!hotkey_active(keys[1]->value.binding, bitmap));
    assert(hotkey_active(keys[2]->value.binding, bitmap));
    assert(hotkey_active(keys[3]->value.binding, bitmap));
    words[0] = (1u << 9) | (1u << 10);
    assert(!hotkey_active(keys[0]->value.binding, bitmap));
    assert(hotkey_active(keys[1]->value.binding, bitmap));
    assert(!hotkey_active(keys[3]->value.binding, bitmap));
}
