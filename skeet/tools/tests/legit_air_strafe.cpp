#include "skeet/movement/legit_air_strafe.hpp"
#include <cassert>
using namespace skeet;
int main() {
    StationaryJumpGuard guard;
    UserCommand jump{0, 0, 0, jump_button};
    assert(guard.update(true, {0, 0, 0}, jump));
    jump.buttons = 0;
    assert(guard.update(false, {0, 0, 200}, jump));
    jump.buttons = forward_button;
    assert(!guard.update(false, {0, 0, 200}, jump));
    jump.buttons = 0;
    assert(!guard.update(false, {30, 0, 100}, jump));
    jump.buttons = jump_button;
    assert(!guard.update(true, {20, 0, 0}, jump));
    assert(!guard.update(false, {20, 0, 200}, jump));
    assert(guard.update(true, {1, 0, 0}, jump));
    jump.buttons = 0;
    assert(!guard.update(true, {0, 0, 0}, jump));
    jump.buttons = jump_button | move_left_button;
    assert(!guard.update(true, {0, 0, 0}, jump));
    assert(use_legit_air_strafe(legit_air_strafe_bit));
    assert(!use_legit_air_strafe(legit_air_strafe_bit | 1));
    assert(!use_legit_air_strafe(legit_air_strafe_bit | 2));
    assert(use_legit_air_strafe(legit_air_strafe_bit | 1 | stop_air_strafe_bit));
    assert(should_stop_in_air(stop_air_strafe_bit, 0));
    assert(!should_stop_in_air(stop_air_strafe_bit, forward_button));
    assert(!should_stop_in_air(stop_air_strafe_bit, move_left_button));
    UserCommand stopped{};
    apply_air_stop(stopped, {100.0f, 0.0f, 0.0f}, 0.0f, 450.0f);
    assert(stopped.forward_move == -200.0f && stopped.side_move == 0.0f);
    apply_air_stop(stopped, {0.0f, 100.0f, 0.0f}, 0.0f, 450.0f);
    assert(stopped.forward_move == 0.0f && stopped.side_move == 200.0f);
    apply_air_stop(stopped, {0.0f, 0.0f, 0.0f}, 0.0f, 450.0f);
    assert(stopped.forward_move == 0.0f && stopped.side_move == 0.0f);
    UserCommand cmd{450.0f, 0.0f, 0.0f, forward_button};
    apply_legit_air_strafe(cmd, 0, 450.0f);
    assert(cmd.forward_move == 450.0f && cmd.side_move == 0.0f && cmd.buttons == forward_button);
    apply_legit_air_strafe(cmd, -1, 450.0f);
    assert(cmd.forward_move == 0.0f && cmd.side_move == -450.0f && cmd.buttons == move_left_button);
    apply_legit_air_strafe(cmd, 1, 450.0f);
    assert(cmd.forward_move == 0.0f && cmd.side_move == 450.0f && cmd.buttons == move_right_button);
    cmd.side_move = -200.0f; cmd.buttons = forward_button | move_left_button;
    apply_legit_air_strafe(cmd, 0, 450.0f);
    assert(cmd.side_move == -200.0f && cmd.buttons == (forward_button | move_left_button));
}
