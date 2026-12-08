#include "skeet/skins/skin_colours.hpp"
#include <cassert>
using namespace skeet::skins;
int main() {
    assert(colour_paintkit_id(1) == 1 && colour_paintkit_id(2999) == 2999);
    assert(colour_paintkit_id(3000) == 13000 && colour_paintkit_id(4000) == 14000);
    const auto colors = palette_bytes({0xff323232u, 0xff1e1e1eu, 0xffffbebeu, 0xffc8c8c8u});
    const std::array<std::uint8_t, 16> expected{50,50,50,255,30,30,30,255,190,190,255,255,200,200,200,255};
    assert(colors == expected);
}
