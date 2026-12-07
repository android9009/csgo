#include "skeet/skins/browser_decals.hpp"
#include <cassert>
using namespace skeet::skins;
int main() {
    BrowserDecals data{};
    assert(set_browser_decal(data, 7, 180, 0, 100));
    assert(set_browser_decal(data, 7, 180, 1, 101));
    assert(set_browser_decal(data, 7, 181, 0, 102));
    assert(data[*find_browser_decals(data, 7, 180)].kits[1] == 101);
    assert(!set_browser_decal(data, 7, 180, 5, 1));
    assert(set_browser_decal(data, 7, 180, 0, 0));
    assert(set_browser_decal(data, 7, 180, 1, 0));
    assert(!find_browser_decals(data, 7, 180));
    remove_browser_decals(data, 7, 181);
    assert(!find_browser_decals(data, 7, 181));
}
