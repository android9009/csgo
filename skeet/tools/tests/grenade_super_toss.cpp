#include "skeet/esp/grenade_prediction.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
using namespace skeet::esp;
static GrenadeTrace trace(void*, const GrenadeRay& ray, unsigned, const GrenadeTraceFilter&) {
    GrenadeTrace hit{};
    hit.end = {ray.start.x + ray.delta.x, ray.start.y + ray.delta.y, ray.start.z + ray.delta.z};
    return hit;
}
int main() {
    GrenadeTraceProvider provider{nullptr, trace, nullptr};
    for (float pitch : {-60.f, -20.f, 0.f, 25.f, 60.f})
        for (float strength : {0.5f, 1.f})
            for (Vector3 velocity : {Vector3{120, 160, 0}, Vector3{-75, 50, 100}, Vector3{1, 1, 0}}) {
                GrenadeThrowInput input{{}, velocity, {pitch, 35, 0}, {}, strength, 750, 1, true, 0, false};
                auto moving = prepare_grenade_throw(input, provider);
                input.player_velocity = {};
                auto stationary = prepare_grenade_throw(input, provider);
                auto a = moving.velocity, b = stationary.velocity;
                float cross = std::sqrt(std::pow(a.y*b.z-a.z*b.y,2) + std::pow(a.z*b.x-a.x*b.z,2) + std::pow(a.x*b.y-a.y*b.x,2));
                float lengths = std::sqrt((a.x*a.x+a.y*a.y+a.z*a.z)*(b.x*b.x+b.y*b.y+b.z*b.z));
                assert(cross / lengths < 0.0001f);
            }
    Vector3 angles{0, 0, 0};
    compensate_grenade_movement({0, 1000, 0}, 100, angles);
    assert(std::isfinite(angles.x) && std::isfinite(angles.y));
    std::puts("grenade compensation passed");
}
