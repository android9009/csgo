#include "skeet/skins/skin_colours.hpp"
#include <cassert>
using namespace skeet::skins;
int main() {
    const auto defaults = default_skin_colours;
    const auto colors = palette_bytes(defaults);
    const std::array<std::uint8_t, 16> expected{50,50,50,255,30,30,30,255,190,190,255,255,200,200,200,255};
    assert(colors == expected);
    SkinColourSettings list{};
    auto red = defaults; red[0] = 0xff0000ff;
    auto blue = defaults; blue[0] = 0xffff0000;
    assert(set_skin_colours(list, 40, 100, 2, true, red));
    assert(set_skin_colours(list, 40, 100, 3, true, blue));
    assert(set_skin_colours(list, 9, 200, 2, false, blue));
    auto t = find_skin_colours(list,40,100,2), ct = find_skin_colours(list,40,100,3);
    assert(t && ct && *t != *ct && list[*t].colors == red && list[*ct].colors == blue);
    auto equipped = [](const SkinColourSetting& s) { return s.definition == 40 || s.definition == 9; };
    auto picks = selected_skin_palettes(list, 2, equipped);
    assert(picks.size() == 1 && picks[0].paint == 100 && picks[0].colors == red);
    assert(set_skin_colours(list, 9, 200, 2, true, blue));
    picks = selected_skin_palettes(list, 2, equipped);
    assert(picks.size() == 2 && picks[1].colors == blue);
    assert(selected_skin_palettes(list, 3, equipped)[0].colors == blue);
    assert(selected_skin_palettes(list, 0, equipped).empty());
    assert(selected_skin_palettes(list, 2, [](const auto&) { return false; }).empty());
    assert(set_skin_colours(list, 9, 100, 2, true, blue));
    picks = selected_skin_palettes(list, 2, equipped);
    assert(picks.size() == 2 && picks[0].colors == red); // same paint: first wins
    assert(set_skin_colours_sides(list,40,100,2,true,blue,true));
    assert(list[*t].colors == blue && list[*ct].colors == blue);
    assert(set_skin_colours_sides(list,40,100,2,false,red,false));
    assert(!list[*t].enabled && list[*ct].enabled && list[*ct].colors == blue);
    SkinColourSettings full{};
    for (std::size_t i=0;i<full.size()-1;++i) full[i].definition=int(i)+100;
    assert(!set_skin_colours_sides(full,40,101,2,true,red,true));
    assert(!find_skin_colours(full,40,101,2) && !find_skin_colours(full,40,101,3));
    assert(!set_skin_colours(list, 0, 100, 2, true, blue));
}
