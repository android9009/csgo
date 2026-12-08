#include "skeet/misc/console_filter_policy.hpp"
#include <cassert>
using namespace skeet::misc;
int main() {
    auto p = console_filter_plan(false, 0, "old include", true);
    assert(p.apply && p.include.empty() && p.exclude_debug);
    p = console_filter_plan(false, 1, "player filter", true);
    assert(p.apply && p.include == "player filter" && p.exclude_debug);
    assert(!console_filter_plan(false, 2, "", true).apply);
    assert(!console_filter_plan(false, 0, "", false).apply);
    p = console_filter_plan(true, 0, "whatever", true);
    assert(p.apply && p.include == "[gamesense]" && p.exclude_debug);
    p = console_filter_plan(true, 1, "whatever", false);
    assert(p.apply && p.include == "[gamesense]" && !p.exclude_debug);
}
