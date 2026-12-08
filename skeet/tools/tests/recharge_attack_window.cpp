#include "skeet/network/recharge_attack_window.hpp"
#include <cassert>
#include <climits>
using namespace skeet::network;
int main() {
    for (int i = -200; i < 200; ++i) {
        assert(!recharge_attack_window(false, true, true, i));
        assert(!recharge_attack_window(true, false, true, i));
        assert(recharge_attack_window(true, true, false, i) == ((static_cast<unsigned>(i) & 3u) == 0));
        assert(recharge_attack_window(true, true, true, i) == ((static_cast<unsigned>(i) & 1u) == 0));
    }
    assert(!recharge_attack_window(true, true, true, INT_MAX));
    assert(recharge_attack_window(true, true, true, INT_MIN));
}
