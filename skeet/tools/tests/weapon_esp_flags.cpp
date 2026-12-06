#include "skeet/menu/weapon_esp_flags.hpp"
#include <initializer_list>
#include <cassert>
int main() {
    using skeet::ui::set_weapon_esp_flag;
    int mask = 0x400;
    for (int bit : {1,2,4,8,16}) mask = set_weapon_esp_flag(mask,bit,true);
    assert(mask == 0x41f);
    mask = set_weapon_esp_flag(mask,4,false);
    assert(mask == 0x41b);
    mask = set_weapon_esp_flag(mask,4,true);
    assert(mask == 0x41f);
    for (int bit : {1,2,4,8,16}) mask = set_weapon_esp_flag(mask,bit,false);
    assert(mask == 0x400);
}
