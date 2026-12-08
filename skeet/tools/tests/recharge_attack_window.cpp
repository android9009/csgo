#include "skeet/network/recharge_attack_window.hpp"
#include <cassert>
using namespace skeet::network;
int main() {
    bool charge_next = false;
    for (int i = 0; i < 100; ++i) {
        assert(recharge_attack_window(true, charge_next));
        assert(!recharge_attack_window(true, charge_next));
    }
    assert(recharge_attack_window(true, charge_next));
    assert(!recharge_attack_window(false, charge_next));
    assert(!charge_next);
    assert(recharge_attack_window(true, charge_next));
    // A real packet cycle may contain any number of choked commands; the
    // boundary-based state still guarantees the next eligible cycle charges.
    for (int choke = 0; choke < 16; ++choke) {
        bool next = false;
        int charged = 0, real = 0;
        for (int boundary = 0; boundary < 28; ++boundary) {
            if (recharge_attack_window(true, next)) real += choke + 1;
            else ++charged;
        }
        assert(charged == 14 && real == 14 * (choke + 1));
    }
}
