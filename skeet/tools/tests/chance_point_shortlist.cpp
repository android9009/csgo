#include "skeet/rage/chance_point_preference.hpp"
#include <array>
#include <cassert>
#include <limits>
using namespace skeet::rage;
int main() {
    std::array<TargetPoint, 6> points{};
    for (int i=0; i<6; ++i) { points[i].damage=100; points[i].hitgroup=1; points[i].position[0]=float(i); }
    std::array<float,6> chances{.12f, .45f, .25f, .40f, .65f, .3f};
    points[4].damage=40;
    auto best=chance_point_shortlist(points,chances,0,100,false,false);
    assert(best[0]==1 && best[1]==3);
    points[1].hitgroup=2;
    best=chance_point_shortlist(points,chances,0,100,true,false);
    assert(best[0]==3 && best[1]==5);
    points[3].flags=1; points[0].flags=1;
    best=chance_point_shortlist(points,chances,0,100,false,true);
    assert(best[0]==3 && best[1]==std::numeric_limits<std::size_t>::max());
    points[1].hitgroup=1; points[1].flags=1; points[2].flags=1;
    points[2].position=points[1].position; chances[2]=0.55f;
    best=chance_point_shortlist(points,chances,0,100,false,true);
    assert(best[0]==2 && best[1]==3);
    points[1].flags=0; points[2].flags=0;
    chances[3]=std::numeric_limits<float>::quiet_NaN();
    best=chance_point_shortlist(points,chances,0,100,false,true);
    assert(best[0]==std::numeric_limits<std::size_t>::max());
}
