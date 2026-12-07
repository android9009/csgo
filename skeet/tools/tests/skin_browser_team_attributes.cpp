#include "skeet/skins/browser_team_attributes.hpp"
#include <cassert>
using namespace skeet::skins;
int main() {
    BrowserTeamAttributeList values{};
    BrowserItem item{7, 44, 50, 123, 1};
    assert(set_team_attributes(values, item, 2, 9999999));
    item.stattrak=0;
    assert(set_team_attributes(values, item, 3, 42));
    auto t=find_team_attributes(values,7,44,2), ct=find_team_attributes(values,7,44,3);
    assert(t && ct && *t!=*ct);
    assert(values[*t].stattrak==1 && values[*t].counter==999999);
    assert(values[*ct].stattrak==0 && values[*ct].counter==42);
    assert(!set_team_attributes(values,item,1,0));
    remove_team_attributes(values,7,44);
    assert(!find_team_attributes(values,7,44,2) && !find_team_attributes(values,7,44,3));
}
