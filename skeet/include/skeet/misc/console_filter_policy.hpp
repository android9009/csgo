#pragma once
namespace skeet::misc {
// Only filter after the engine has completed sign-on. A transition always
// closes the gate before the engine processes it, including map changes.
class ConsoleFilterGate {
public:
    void before_signon() noexcept { seen_signon_ = true; ready_ = false; }
    void after_signon(int state, bool succeeded) noexcept { ready_ = succeeded && state == 6; }
    bool allows(bool in_game) const noexcept { return in_game && (!seen_signon_ || ready_); }
private:
    bool seen_signon_ = false, ready_ = false;
};
}
