#pragma once
#include <cstdint>
namespace menu_gate {
constexpr std::uint64_t kProcessAgeMs = 15000, kStableMs = 5000;
struct Sample {
    bool process_alive = false, image_verified = false, required_modules = false;
    bool visible_window = false, signon_read = false;
    int signon = -1;
    std::uint64_t process_age_ms = 0;
    bool main_menu_state = false;
    std::uint32_t panel = 0;
};
// FULL signon means the client has completed the server connection. Intermediate
// connection states are not sufficient to inject into an already running game.
inline bool eligible(const Sample& s) {
    const bool ready = (s.signon == 0 && s.main_menu_state && s.panel != 0) || s.signon == 6;
    return s.process_alive && s.image_verified && s.required_modules && s.visible_window &&
           s.signon_read && s.process_age_ms >= kProcessAgeMs && ready;
}
inline bool same_target(const Sample& a, const Sample& b) {
    return eligible(a) && eligible(b) && a.signon == b.signon &&
           (a.signon == 6 || a.panel == b.panel);
}
struct Gate {
    std::uint64_t since = 0;
    Sample target{};
    bool pending = false;
    bool update(const Sample& s, std::uint64_t now) {
        if (!eligible(s)) { pending = false; return false; }
        if (!pending || now < since || !same_target(s, target)) {
            since = now; target = s; pending = true; return false;
        }
        return now - since >= kStableMs;
    }
};
}
