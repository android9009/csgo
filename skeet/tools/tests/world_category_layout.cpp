#include "skeet/gui_layout.hpp"
#include <array>
#include <cassert>
using namespace skeet::ui;
static void place(CategoryGeometry& c, int col, int row, int height) {
    c.column=col; c.column_span=12; c.row=row; c.row_span=height;
}
static bool fits_baseline(const CategoryGeometry& c, int needed) {
    return c.element.bounds.height >= needed;
}
int main() {
    MenuGeometry menu{{660,560},{7,10},{7,6}};
    CategoryGeometry selector{}; selector.column=0; selector.column_span=24;
    selector.row_span=-1; selector.fixed_height=55;
    CategoryGeometry world{}, effects{}, other{};
    place(world,0,0,9); place(effects,0,9,15); place(other,12,0,24);
    std::array<CategoryGeometry*,4> world_nodes{&selector,&world,&effects,&other};
    layout_category_grid(menu,{75,10,world_nodes});
    assert(fits_baseline(other,20+9*18+5));
    assert(effects.element.bounds.y >= world.element.bounds.y+world.element.bounds.height);
    assert(fits_baseline(effects,20+9*18+5));
    assert(other.element.bounds.x >= world.element.bounds.x+world.element.bounds.width);
    CategoryGeometry weapon{}, grenades{}, c4{}, hostages{};
    place(weapon,0,0,13); place(grenades,0,13,11); place(c4,12,0,12); place(hostages,12,12,12);
    std::array<CategoryGeometry*,5> weapon_nodes{&selector,&weapon,&grenades,&c4,&hostages};
    layout_category_grid(menu,{75,10,weapon_nodes});
    // ESP options now use individual checkboxes (height 13, spacing 5).
    assert(fits_baseline(weapon,20+8*18+5));
    assert(fits_baseline(grenades,20+7*18+5));
    assert(fits_baseline(c4,20+8*18+5));
    assert(fits_baseline(hostages,20+8*18+5));
    assert(grenades.element.bounds.y >= weapon.element.bounds.y+weapon.element.bounds.height);
    assert(hostages.element.bounds.y >= c4.element.bounds.y+c4.element.bounds.height);
}
