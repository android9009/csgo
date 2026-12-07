#pragma once
#include <cstdint>
#include <string>

namespace skeet::misc {
// Kamidere-style console filtering. Owned by the menu; refreshed on HUD frames.
class ConsoleFilter {
public:
    explicit ConsoleFilter(const std::uint8_t& enabled) noexcept;
    ~ConsoleFilter();
    ConsoleFilter(const ConsoleFilter&) = delete;
    ConsoleFilter& operator=(const ConsoleFilter&) = delete;
    void update(bool force = false);
    bool active() const noexcept { return active_ && enabled_ != 0; }
private:
    const std::uint8_t& enabled_;
    void* enable_var_ = nullptr;
    void* text_var_ = nullptr;
    std::int32_t old_enable_ = 0;
    std::string old_text_;
    std::uint64_t next_update_ = 0;
    bool active_ = false;
    void restore();
};
void tick_console_filter();
bool console_filter_active() noexcept;
}
