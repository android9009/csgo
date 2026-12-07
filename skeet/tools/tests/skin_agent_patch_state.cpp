#include "skeet/skins/agent_patch_state.hpp"
#include <cassert>
using namespace skeet::skins;
int main() {
    AgentPatchState state;
    std::array<std::uint32_t,3> current{10,20,30}, first{1,2,3}, second{4,5,6};
    state.apply(101,current,&first); assert(current == first);
    state.apply(101,current,&second); assert(current == second);
    current[1] = 77;
    state.apply(101,current,nullptr);
    assert((current == std::array<std::uint32_t,3>{10,77,30}));
    state.apply(101,current,&first);
    current = {90,91,92};
    state.apply(102,current,&second);
    state.apply(102,current,nullptr);
    assert((current == std::array<std::uint32_t,3>{90,91,92}));
}
