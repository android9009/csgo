#pragma once
#include "skeet/config.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
namespace skeet::skins {
struct BrowserCounter { std::int32_t definition = 0, paint = 0, count = 0; };
using BrowserCounters = std::array<BrowserCounter, 128>;
inline constexpr std::int32_t browser_stattrak_max = 999999;
// Preserve the native -1 sentinel, which wraps to zero on the next kill.
inline constexpr std::uint32_t increment_stattrak(std::uint32_t value) noexcept {
    if (value == UINT32_MAX) return 0;
    return value >= std::uint32_t(browser_stattrak_max) ? std::uint32_t(browser_stattrak_max) : value + 1;
}
inline constexpr std::uint32_t browser_counters_hash = 0x72F78024u;
inline std::optional<std::size_t> find_browser_counter(const BrowserCounters& data, int definition, int paint) noexcept {
    if (definition <= 0 || paint < 0) return {};
    for (std::size_t i=0;i<data.size();++i)
        if (data[i].definition==definition && data[i].paint==paint) return i;
    return {};
}
inline bool set_browser_counter(BrowserCounters& data, int definition, int paint, int value) noexcept {
    if (definition <= 0 || paint < 0) return false;
    auto found=find_browser_counter(data,definition,paint);
    if (!found) for (std::size_t i=0;i<data.size();++i) if (!data[i].definition) { found=i; break; }
    if (!found) return false;
    data[*found]={definition,paint,std::clamp(value,0,browser_stattrak_max)};
    return true;
}
inline const BrowserCounters* find_browser_counters_config(ConfigLink* registry) noexcept {
    if (!registry) return nullptr;
    auto* link=find_config(*registry,browser_counters_hash);
    if (!link) return nullptr;
    auto* d=static_cast<ConfigDescriptor*>(link);
    if (d->type!=ConfigType::integer_array || d->serialized_size!=sizeof(BrowserCounters)) return nullptr;
    return &static_cast<ConfigValue<BrowserCounters>*>(d)->value;
}
}
