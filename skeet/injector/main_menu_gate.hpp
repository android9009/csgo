#pragma once
#include <cstdint>

// Signon 0 means disconnected, not a proven Panorama main-menu panel. The
// stability interval reduces early-initialization races but is not proof that
// the visible screen is the main menu.
namespace menu_gate {
constexpr std::uint64_t kProcessAgeMs = 15000;
constexpr std::uint64_t kStableMs = 5000;
struct Sample {
    bool process_alive = false;
    bool image_verified = false;
    bool required_modules = false;
    bool visible_window = false;
    bool signon_read = false;
    int signon = -1;
    std::uint64_t process_age_ms = 0;
};
struct Gate {
    std::uint64_t since = 0;
    bool pending = false;
    bool update(const Sample& s, std::uint64_t now) {
        if (!s.process_alive || !s.image_verified || !s.required_modules ||
            !s.visible_window || !s.signon_read || s.signon != 0 ||
            s.process_age_ms < kProcessAgeMs) {
            pending = false;
            return false;
        }
        if (!pending || now < since) {
            since = now;
            pending = true;
            return false;
        }
        return now - since >= kStableMs;
    }
};
}
