#include "skeet/movement/legit_air_strafe.hpp"
#include <cassert>
using namespace skeet;
int main() {
    UserCommand cmd{450.0f, 0.0f, 0.0f, forward_button};
    apply_legit_air_strafe(cmd, 0, 450.0f);
    assert(cmd.forward_move == 450.0f && cmd.side_move == 0.0f && cmd.buttons == forward_button);
    apply_legit_air_strafe(cmd, -1, 450.0f);
    assert(cmd.side_move == -450.0f && cmd.buttons == (forward_button | move_left_button));
    apply_legit_air_strafe(cmd, 1, 450.0f);
    assert(cmd.side_move == 450.0f && cmd.buttons == (forward_button | move_right_button));
    cmd.side_move = -200.0f; cmd.buttons = forward_button | move_left_button;
    apply_legit_air_strafe(cmd, 0, 450.0f);
    assert(cmd.side_move == -200.0f && cmd.buttons == (forward_button | move_left_button));
}
