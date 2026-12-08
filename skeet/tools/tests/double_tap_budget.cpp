#include "skeet/network/double_tap_budget.hpp"
#include <cassert>
#include <climits>
using namespace skeet::network;
int main() {
    const auto def = allocate_double_tap_budget(16, 2);
    assert(def.charge == 14 && def.fake_lag == 1);
    for (int budget = 7; budget <= 62; ++budget)
        for (int lag = 1; lag <= 10; ++lag) {
            const auto a = allocate_double_tap_budget(budget, lag);
            assert(a.charge >= 1 && a.charge <= 15 && a.fake_lag >= 1);
            assert(a.charge + a.fake_lag + 1 <= budget);
            if (budget >= 16) assert(a.charge >= 14);
        }
    assert(allocate_double_tap_budget(7, 2).charge == 4);
    assert(allocate_double_tap_budget(15, 2).charge == 12);
    assert(allocate_double_tap_budget(INT_MAX, INT_MAX).charge == 14);
}
