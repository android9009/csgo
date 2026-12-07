#include "skeet/core.hpp"
#include <array>
#include <cassert>
using namespace skeet;
int main() {
    std::array<std::uint32_t, 8> keys{};
    InputBitmap input{keys, 256};
    HotkeyBinding key{65u << 2, HotkeyMode::hold};
    assert(!hotkey_active(key, input));
    keys[65 / 32] |= 1u << (65 % 32);
    assert(hotkey_active(key, input));
    key.mode = HotkeyMode::inverse_hold;
    assert(!hotkey_active(key, input));
    keys[65 / 32] = 0;
    assert(hotkey_active(key, input));
    key.mode = HotkeyMode::toggle;
    assert(!hotkey_active(key, input));
    key.packed |= 2;
    assert(hotkey_active(key, input));
    key.mode = HotkeyMode::always;
    key.packed &= ~2u;
    assert(hotkey_active(key, input));
}
