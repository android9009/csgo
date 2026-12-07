#include "skeet/misc/console_filter_policy.hpp"
#include <cassert>
using skeet::misc::ConsoleFilterGate;
int main() {
    ConsoleFilterGate gate;
    assert(!gate.allows(false));
    // Injection into an already loaded game works before a transition is seen.
    assert(gate.allows(true));
    gate.before_signon();
    assert(!gate.allows(true));
    gate.after_signon(2, true);
    assert(!gate.allows(true));
    gate.before_signon(); gate.after_signon(3, true);
    assert(!gate.allows(true));
    gate.before_signon(); gate.after_signon(6, false);
    assert(!gate.allows(true));
    gate.before_signon(); gate.after_signon(6, true);
    assert(gate.allows(true) && !gate.allows(false));
    gate.before_signon();
    assert(!gate.allows(true));
}
