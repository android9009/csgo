#pragma once
#include <string_view>
namespace skeet::skins {
inline std::string_view patch_label(std::string_view name) noexcept {
    constexpr std::string_view prefix = "patch_";
    if (name.starts_with(prefix)) name.remove_prefix(prefix.size());
    return name;
}
}
