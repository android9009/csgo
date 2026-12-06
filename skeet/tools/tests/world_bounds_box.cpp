#include "skeet/esp/projection.hpp"
#include <cassert>
using namespace skeet; using namespace skeet::esp;
int main() {
    Projection p{}; p.matrix[0]=1; p.matrix[5]=1; p.matrix[15]=1;
    p.horizontal_scale=100; p.vertical_scale=100;
    Rectangle box{};
    assert(world_bounds_box(p,{0,0,0},{-0.5f,-0.5f,-1},{0.5f,0.5f,1},box));
    assert(box.x==50 && box.y==50 && box.width==100 && box.height==100);
    auto original=box;
    p.matrix[15]=0;
    assert(!world_bounds_box(p,{0,0,0},{-1,-1,-1},{1,1,1},box));
    assert(box.x==original.x && box.y==original.y && box.width==original.width && box.height==original.height);
}
