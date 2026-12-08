#pragma once
#include <string_view>
namespace skeet::misc {
struct ConsoleFilterPlan {
    bool apply;
    std::string_view include;
    bool exclude_debug;
};
inline ConsoleFilterPlan console_filter_plan(bool gamesense_only, int mode,
                                              std::string_view old_text,
                                              bool empty_writable_exclusion) noexcept {
    if (!gamesense_only && (mode != 0 && mode != 1)) return {};
    if (!gamesense_only && !empty_writable_exclusion) return {};
    return {true, gamesense_only ? std::string_view("[gamesense]") :
                    mode == 0 ? std::string_view() : old_text,
            empty_writable_exclusion};
}
}
