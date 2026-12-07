#pragma once
#include "skeet/misc/console_filter_policy.hpp"
#include <cstdint>
#include <string>

namespace skeet::misc {
// Console variables are changed only after sign-on and restored before the
// engine processes every connection transition.
class ConsoleFilter {
public:
    explicit ConsoleFilter(const std::uint8_t& enabled) noexcept;
    ~ConsoleFilter();
    ConsoleFilter(const ConsoleFilter&) = delete;
    ConsoleFilter& operator=(const ConsoleFilter&) = delete;
    void update(bool force = false);
    void tick(void* engine);
    void before_signon();
    void after_signon(int state, bool succeeded) noexcept;
    bool active() const noexcept { return active_ && enabled_ != 0; }
private:
    const std::uint8_t& enabled_;
    void* enable_var_ = nullptr;
    void* text_var_ = nullptr;
    std::string old_enable_, old_text_;
    std::uint64_t next_update_ = 0;
    ConsoleFilterGate gate_;
    bool active_ = false, in_game_ = false, relinquished_ = false;
    void restore();
};
void tick_console_filter(void* engine);
void console_filter_before_signon();
void console_filter_after_signon(int state, bool succeeded) noexcept;
bool console_filter_active() noexcept;
}
