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
inline bool eligible(const Sample& s) {
    return s.process_alive && s.image_verified && s.required_modules && s.visible_window &&
           s.signon_read && s.signon == 0 && s.process_age_ms >= kProcessAgeMs &&
           s.main_menu_state && s.panel != 0;
}
struct Gate {
    std::uint64_t since = 0;
    std::uint32_t panel = 0;
    bool pending = false;
    bool update(const Sample& s, std::uint64_t now) {
        if (!eligible(s)) { pending = false; return false; }
        if (!pending || now < since || panel != s.panel) {
            since = now; panel = s.panel; pending = true; return false;
        }
        return now - since >= kStableMs;
    }
};
}
