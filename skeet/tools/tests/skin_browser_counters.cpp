#include "skeet/skins/browser_counters.hpp"
#include <cassert>
int main() {
    skeet::skins::BrowserCounters counters{};
    using namespace skeet::skins;
    assert(!find_browser_counter(counters, 7, 600));
    assert(!set_browser_counter(counters,0,600,1));
    assert(set_browser_counter(counters,7,600,-2));
    auto index=find_browser_counter(counters,7,600); assert(index && counters[*index].count==0);
    assert(set_browser_counter(counters,7,600,1000000)); assert(counters[*index].count==999999);
    assert(increment_stattrak(999998)==999999);
    assert(increment_stattrak(999999)==999999);
    assert(increment_stattrak(1000000)==999999);
    assert(increment_stattrak(UINT32_MAX)==0);
    assert(set_browser_counter(counters,7,601,123)); assert(find_browser_counter(counters,7,601)!=index);
    assert(set_browser_counter(counters,7,600,42)); assert(counters[*index].count==42);
}
