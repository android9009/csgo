#include "skeet/skins/browser_inventory.hpp"
#include <cassert>
using namespace skeet::skins;
int main() {
    const auto t = browser_agent_id(2, 15), ct = browser_agent_id(3, 15);
    assert(browser_is_agent(t) && browser_is_agent(ct));
    assert(browser_agent_team(t) == 2 && browser_agent_team(ct) == 3);
    assert(browser_agent_index(t) == 15 && browser_agent_index(ct) == 15);
    assert(!browser_is_agent(512) && browser_is_mask(browser_mask_base));
    assert(browser_is_mask(browser_mask_base + 21) && !browser_is_mask(browser_mask_base + 22));
    BrowserInventory items{};
    assert(browser_add(items, {ct, 0, 100, 0, 0}) == 0);
    assert(browser_add(items, {browser_mask_base, 0, 100, 0, 0}) == 1);
    items = {};
    assert(!browser_find(items, 0, 0));
    assert(browser_add(items, {512, 44, 150, -5, 10}) == 0);
    assert(items[0].quality == 100 && items[0].seed == 0 && items[0].stattrak == 1);
    assert(browser_add(items, {512, 44, 60, 42, 0}) == 0);
    assert(items[0].quality == 60 && items[0].seed == 42);
    assert(browser_import_missing(items, {512, 44, 10, 90, 1}));
    assert(items[0].quality == 60 && items[0].seed == 42 && items[0].stattrak == 0);
    assert(browser_import_missing(items, {512, 45, 1, 2, 0}));
    assert(items[1].quality == 1 && items[1].seed == 2);
    assert(browser_remove(items, 512, 44) && !browser_find(items, 512, 44));
    for (auto& item : items) item.definition = 500;
    assert(!browser_add(items, {512, 33, 100, 0, 0}));
    assert(!browser_import_missing(items, {512, 33, 100, 0, 0}));
}
