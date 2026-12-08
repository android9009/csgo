#pragma once
#include <cstdint>
#include <string>

namespace skeet::misc {
// Use normal engine setters and keep filtering active during loading.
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
    void* out_var_ = nullptr;
    std::string old_enable_, old_text_, old_out_, applied_text_;
    std::uint64_t next_update_ = 0;
    bool active_ = false, relinquished_ = false, selected_ = false;
    bool changed_enable_ = false, changed_text_ = false, changed_out_ = false;
    void restore();
};
void tick_console_filter();
bool console_filter_active() noexcept;
}
