#include "skeet/misc/thirdperson_distance.hpp"
#include <cassert>
int main() {
    using namespace skeet::misc;
    std::uint8_t enabled=0; std::int32_t distance=42;
    ThirdpersonDistance cfg{&enabled,&distance};
    assert(camera_distance(cfg,99.f)==99.f);
    enabled=1; assert(camera_distance(cfg,99.f)==42.f);
    distance=-1; assert(camera_distance(cfg,99.f)==0.f);
    distance=200; assert(camera_distance(cfg,99.f)==150.f);
    assert(camera_distance({},99.f)==99.f);
}
