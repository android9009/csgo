#include "skeet/gui_layout.hpp"
#include <array>
#include <cassert>
using namespace skeet::ui;
int main() {
    MenuGeometry menu{{660,560}, {7,10}, {7,6}};
    std::array<CategoryGeometry,7> c{};
    c[0].column=0; c[0].column_span=24; c[0].row_span=-1; c[0].fixed_height=55;
    c[1].column=0; c[1].column_span=8; c[1].row=0; c[1].row_span=6;
    c[2].column=0; c[2].column_span=8; c[2].row=6; c[2].row_span=4;
    c[3].column=0; c[3].column_span=8; c[3].row=10; c[3].row_span=14;
    c[4].column=8; c[4].column_span=8; c[4].row=0; c[4].row_span=24;
    c[5].column=16; c[5].column_span=8; c[5].row=0; c[5].row_span=8;
    c[6].column=16; c[6].column_span=8; c[6].row=8; c[6].row_span=8;
    CategoryGeometry other{}; other.column=16; other.column_span=8; other.row=16; other.row_span=8;
    std::array<CategoryGeometry*,8> p{&c[0],&c[1],&c[2],&c[3],&c[4],&c[5],&c[6],&other};
    layout_category_grid(menu, {75,10,p});
    // At 100% DPI: checkboxes occupy 13px plus 5px spacing; labelled multiboxes 35px plus 5.
    // Other ESP defaults to nine checkboxes; item groups each at most three checkboxes and one multibox.
    assert(c[4].element.bounds.height >= 20 + 9*18 + 5);
    for (auto* item : {&c[5],&c[6],&other}) assert(item->element.bounds.height >= 20 + 3*18 + 40 + 5);
    assert(c[4].element.bounds.x >= c[1].element.bounds.x+c[1].element.bounds.width);
    assert(c[5].element.bounds.x >= c[4].element.bounds.x+c[4].element.bounds.width);
    assert(c[6].element.bounds.y >= c[5].element.bounds.y+c[5].element.bounds.height);
    assert(other.element.bounds.y >= c[6].element.bounds.y+c[6].element.bounds.height);
}
