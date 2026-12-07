#include "skeet/skins/browser_counters.hpp"
#include <cassert>
int main() {
    skeet::skins::BrowserCounters counters{};
    using namespace skeet::skins;
    assert(!find_browser_counter(counters, 7, 600));
    assert(!set_browser_counter(counters,0,600,1));
    assert(set_browser_counter(counters,7,600,-2));
    auto index=find_browser_counter(counters,7,600); assert(index && counters[*index].count==0);
    assert(set_browser_counter(counters,7,600,10000000)); assert(counters[*index].count==9999999);
    assert(set_browser_counter(counters,7,601,123)); assert(find_browser_counter(counters,7,601)!=index);
    assert(set_browser_counter(counters,7,600,42)); assert(counters[*index].count==42);
}
