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
}
