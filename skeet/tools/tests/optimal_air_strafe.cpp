#include "skeet/movement/optimal_air_strafe.hpp"
#include "skeet/movement/air_steering.hpp"
#include "skeet/movement/acceleration.hpp"
#include <cassert>
#include <cmath>
#include <limits>
using namespace skeet;
static float gain(float speed, float step, float wish, float accel, float interval, float friction) {
    constexpr float rad = 0.01745329251994329577f;
    const MovementVector direction{std::sin(step * rad), std::cos(step * rad), 0.f};
    // The simulator multiplies acceleration by surface friction.
    const auto amount = air_acceleration_delta({speed, 0, 0}, direction, wish, accel * friction, interval);
    return std::hypot(speed + amount * direction.x, amount * direction.y);
}
int main() {
    int improved = 0;
    for (float tick : {1.f / 64.f, 1.f / 128.f})
        for (float acceleration : {5.f, 10.f, 12.f, 20.f, 100.f})
            for (float friction : {0.5f, 1.f})
                for (float wish : {150.f, 250.f, 320.f})
                    for (float speed : {100.f, 250.f, 400.f, 800.f}) {
                        const float old = 845.5f / speed;
                        const float step = optimal_air_strafe_step(old, speed, wish, acceleration, tick, friction);
                        assert(std::isfinite(step) && step >= 0.f && step <= old);
                        const float before = gain(speed, old, wish, acceleration, tick, friction);
                        const float after = gain(speed, step, wish, acceleration, tick, friction);
                        assert(after + .002f >= before);
                        if (after > before + .005f) ++improved;
                        MovementAngles angles{0,0,0}; UserCommand command{};
                        AirSteeringState state{false, 0};
                        write_air_strafe_step({0.f, step, speed, 450.f, 70, false}, state, command, angles);
                        assert(std::fabs(angles.yaw - step) < .0001f && command.side_move == 450.f);
                    }
    assert(improved > 100);
    const auto nan = std::numeric_limits<float>::quiet_NaN();
    assert(optimal_air_strafe_step(3.f, 200.f, nan, 12.f, 1.f/64.f, 1.f) == 3.f);
    assert(optimal_air_strafe_step(3.f, 80.f, 250.f, 12.f, 1.f/64.f, 1.f) == 3.f);
    assert(optimal_air_strafe_step(3.f, 200.f, 250.f, 0.f, 1.f/64.f, 1.f) == 3.f);
}
