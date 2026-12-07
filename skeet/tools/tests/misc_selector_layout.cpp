#include "skeet/gui_layout.hpp"
#include <array>
#include <cassert>
using namespace skeet::ui;
int main() {
    MenuGeometry menu{{660,560},{7,10},{7,6}};
    CategoryGeometry selector{};
    selector.column=0; selector.column_span=24; selector.row_span=-1; selector.fixed_height=55;
    CategoryGeometry misc{}, movement{}, settings{}, advanced{}, menu_other{}, matchmaking{};
    for(auto* c : {&misc,&movement,&settings,&advanced,&menu_other,&matchmaking}) {
        c->column=0; c->column_span=12; c->row=0; c->row_span=24;
    }
    movement.column = advanced.column = menu_other.column = matchmaking.column = 12;
    menu_other.row_span = 9; advanced.row = 9; advanced.row_span = 15;
    std::array<CategoryGeometry*,7> categories{&selector,&misc,&movement,&settings,&matchmaking,&menu_other,&advanced};
    layout_category_grid(menu,{75,10,categories});
    for(auto* c : {&misc,&movement,&settings,&advanced,&menu_other,&matchmaking}) {
        assert(c->element.bounds.y >= selector.element.bounds.y + selector.element.bounds.height);
        assert(c->element.bounds.height > 80 && c->element.bounds.width > 180);
        assert(c->element.bounds.width < selector.element.bounds.width);
    }
    assert(movement.element.bounds.x >= misc.element.bounds.x + misc.element.bounds.width);
    assert(misc.element.bounds.y == movement.element.bounds.y);
    assert(misc.element.bounds.y == settings.element.bounds.y);
    assert(matchmaking.element.bounds.x >= misc.element.bounds.x + misc.element.bounds.width);
    assert(matchmaking.element.bounds.y == misc.element.bounds.y);
    assert(advanced.element.bounds.x >= settings.element.bounds.x + settings.element.bounds.width);
    assert(menu_other.element.bounds.y == settings.element.bounds.y);
    assert(advanced.element.bounds.y >= menu_other.element.bounds.y + menu_other.element.bounds.height);
    assert(menu_other.element.bounds.height >= 100);
    // General: View above remaining Miscellaneous, Matchmaking on the right.
    CategoryGeometry view{}; view.column=0; view.column_span=12; view.row=0; view.row_span=10;
    misc.row=10; misc.row_span=14;
    std::array<CategoryGeometry*,4> general{&selector,&view,&misc,&matchmaking};
    layout_category_grid(menu,{75,10,general});
    assert(misc.element.bounds.y >= view.element.bounds.y + view.element.bounds.height);
    assert(view.element.bounds.height >= 120);
    assert(matchmaking.element.bounds.x >= misc.element.bounds.x + misc.element.bounds.width);
    assert(matchmaking.element.bounds.y == view.element.bounds.y);
}
