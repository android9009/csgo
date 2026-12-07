#include "skeet/misc/viewmodel_adjustment.hpp"
#include <cassert>
#include <cmath>
using namespace skeet::misc;
static bool near(float x,float y) { return std::fabs(x-y)<0.0001f; }
int main() {
    std::uint8_t position_enabled=1, rotation_enabled=1;
    std::int32_t x=10, y=20, z=30, roll=11, pitch=22, yaw=33;
    ViewmodelAdjustment config{&position_enabled,&rotation_enabled,{&x,&y,&z},{&roll,&pitch,&yaw}};
    ViewmodelVector pos{0,0,0}, ang{0,0,0};
    adjust_viewmodel(config,pos,ang);
    assert(near(pos.x,2) && near(pos.y,-1) && near(pos.z,3));
    assert(near(ang.x,22) && near(ang.y,33) && near(ang.z,11));
    pos={0,0,0}; ang={0,90,0}; rotation_enabled=0;
    adjust_viewmodel(config,pos,ang);
    assert(near(pos.x,1) && near(pos.y,2) && near(pos.z,3));
    assert(near(ang.y,90));
    pos={1,2,3}; ang={4,5,6}; position_enabled=0;
    adjust_viewmodel(config,pos,ang);
    assert(near(pos.x,1) && near(pos.y,2) && near(pos.z,3) && near(ang.x,4));
    x=500; y=z=0; pos={}; ang={}; position_enabled=1;
    adjust_viewmodel(config,pos,ang);
    assert(near(pos.y,-10));
}
