#include "main_menu_gate.hpp"
#include <cassert>

int main() {
    menu_gate::Gate gate;
    menu_gate::Sample s{true, true, true, true, true, 0, 15000};
    assert(!gate.update(s, 100));
    assert(!gate.update(s, 5099));
    assert(gate.update(s, 5100));
    s.signon = 6;
    assert(!gate.update(s, 5200));
    s.signon = 0;
    assert(!gate.update(s, 5300));
    s.visible_window = false;
    assert(!gate.update(s, 10400));
    s.visible_window = true;
    assert(!gate.update(s, 10500));
    assert(!gate.update(s, 9000)); // clock rollback restarts interval
    assert(gate.update(s, 14000));
    s.image_verified = false;
    assert(!gate.update(s, 15000));
}
