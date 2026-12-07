#include "main_menu_gate.hpp"
#include <cassert>
int main() {
    menu_gate::Gate gate;
    menu_gate::Sample s{true, true, true, true, true, 0, 15000, true, 0x1000};
    assert(!gate.update(s, 100));
    assert(!gate.update(s, 5099));
    assert(gate.update(s, 5100));
    s.main_menu_state = false;
    assert(!gate.update(s, 5200));
    s.main_menu_state = true;
    assert(!gate.update(s, 5300));
    s.signon = 6;
    assert(!gate.update(s, 10400));
    s.signon = 0;
    assert(!gate.update(s, 10500));
    s.panel = 0x2000;
    assert(!gate.update(s, 15500));
    assert(gate.update(s, 20500));
    s.panel = 0;
    assert(!gate.update(s, 20600));
    s.panel = 0x2000;
    assert(!gate.update(s, 21000));
    assert(!gate.update(s, 20000));
    assert(gate.update(s, 25000));
    s.image_verified = false;
    assert(!gate.update(s, 25100));
    menu_gate::Gate in_game;
    menu_gate::Sample game{true, true, true, true, true, 6, 15000, false, 0};
    assert(!in_game.update(game, 30000));
    assert(!in_game.update(game, 34999));
    assert(in_game.update(game, 35000));
    assert(menu_gate::same_target(game, game));
    auto connecting = game; connecting.signon = 5;
    assert(!menu_gate::eligible(connecting));
    assert(!menu_gate::same_target(game, connecting));
    assert(!in_game.update(connecting, 35100));
    assert(!in_game.update(game, 35200));
    assert(in_game.update(game, 40200));
    auto menu = game; menu.signon = 0; menu.main_menu_state = true; menu.panel = 0x1000;
    assert(!menu_gate::same_target(game, menu));
    assert(!in_game.update(menu, 40300));
    assert(in_game.update(menu, 45300));
    game.image_verified = false;
    assert(!menu_gate::eligible(game));
    game.image_verified = true; game.visible_window = false;
    assert(!menu_gate::eligible(game));
}
