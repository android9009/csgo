#include "skeet/esp/other_config.hpp"
#include <cassert>
int main() {
    skeet::esp::WorldItemModelCache cache{};
    assert(!cache.contains(false, 0));
    cache.add(false, 42); cache.add(false, 42); cache.add(true, 99);
    assert(cache.contains(false, 42) && !cache.contains(true, 42));
    assert(cache.contains(true, 99) && !cache.contains(false, 99));
    cache.clear();
    assert(!cache.contains(false, 42) && !cache.contains(true, 99));
}
