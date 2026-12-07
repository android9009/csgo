#include "skeet/skins/sticker_values.hpp"
#include <cassert>
using namespace skeet::skins;
int main() {
    std::array<std::uint32_t,5> kits{123,0,3,4,5};
    assert(sticker_index_value(kits,0,0) == 123);
    assert(sticker_index_value(kits,1,0) == 0);
    assert(!sticker_index_value(kits,5,0) && !sticker_index_value(kits,-1,0));
    assert(!sticker_index_value(kits,0,1));
    assert(sticker_float_value(0,1) == 0.f && sticker_float_value(0,2) == 1.f);
    assert(sticker_float_value(4,3) == 0.f && !sticker_float_value(5,2));
    assert(!sticker_float_value(0,0) && !sticker_float_value(0,4));
}
