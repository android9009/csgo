#include "skeet/esp/c4.hpp"
#include <cassert>
#include <cstring>
using namespace skeet;
// Distance formatting itself is tested separately; isolate checkbox behavior.
namespace skeet::esp { std::int32_t distance_in_feet(float, float, float) noexcept { return 10; } }
static unsigned commands(const ui::RenderQueue& q) {
    unsigned count=0; std::size_t pos=0;
    while (pos<q.commands.size()) {
        std::uint32_t h; std::memcpy(&h,q.commands.data()+pos,4);
        pos=h & 0x7ffffff; ++count;
    }
    return count;
}
int main() {
    esp::WorldEspConfig c{};
    esp::Projection p{}; p.matrix[15]=1; p.horizontal_scale=100; p.vertical_scale=100;
    esp::DroppedC4State state{}; state.origin={0,0,0}; state.view_origin={100,0,0};
    ui::RenderQueue q;
    c.bomb_text.value=1; c.bomb_distance.value=1;
    esp::draw_dropped_c4(q,c,p,state,u"C4"); assert(commands(q)==0);
    c.bomb.enabled.value=1; c.bomb_distance.value=0;
    esp::draw_dropped_c4(q,c,p,state,u"C4"); assert(commands(q)==1);
    q.commands.clear(); c.bomb_text.value=0; c.bomb_distance.value=1;
    esp::draw_dropped_c4(q,c,p,state,u"C4"); assert(commands(q)==1);
    q.commands.clear(); c.bomb_text.value=1;
    esp::draw_dropped_c4(q,c,p,state,u"C4"); assert(commands(q)==2);
    q.commands.clear(); c.bomb_text.value=0; c.bomb_distance.value=0;
    esp::draw_dropped_c4(q,c,p,state,u"C4"); assert(commands(q)==0);
}
