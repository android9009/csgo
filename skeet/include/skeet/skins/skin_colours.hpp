#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace skeet::skins {
inline constexpr std::array<std::uint32_t, 4> default_skin_colours{0xff323232u, 0xff1e1e1eu, 0xffffbebeu, 0xffc8c8c8u};
struct SkinColourSetting {
    std::int32_t definition = 0, paint = 0, team = 0, enabled = 0;
    std::array<std::uint32_t, 4> colors{};
};
using SkinColourSettings = std::array<SkinColourSetting, 256>;
inline std::optional<std::size_t> find_skin_colours(const SkinColourSettings& list, int definition, int paint, int team) noexcept {
    if (definition <= 0 || paint <= 0 || (team != 2 && team != 3)) return {};
    for (std::size_t i = 0; i < list.size(); ++i)
        if (list[i].definition == definition && list[i].paint == paint && list[i].team == team) return i;
    return {};
}
inline bool set_skin_colours(SkinColourSettings& list, int definition, int paint, int team, bool enabled,
                             const std::array<std::uint32_t, 4>& colors) noexcept {
    if (definition <= 0 || paint <= 0 || (team != 2 && team != 3)) return false;
    auto slot = find_skin_colours(list, definition, paint, team);
    if (!slot) for (std::size_t i = 0; i < list.size(); ++i) if (!list[i].definition) { slot = i; break; }
    if (!slot) return false;
    list[*slot] = {definition, paint, team, enabled ? 1 : 0, colors};
    return true;
}
inline bool set_skin_colours_sides(SkinColourSettings& list, int definition, int paint, int team,
                                   bool enabled, const std::array<std::uint32_t, 4>& colors, bool both) noexcept {
    auto next = list;
    if (!set_skin_colours(next, definition, paint, team, enabled, colors)) return false;
    if (both && !set_skin_colours(next, definition, paint, team == 2 ? 3 : 2, enabled, colors)) return false;
    list = next;
    return true;
}
constexpr std::array<std::uint8_t, 16> palette_bytes(const std::array<std::uint32_t, 4>& rgba) noexcept {
    std::array<std::uint8_t, 16> bytes{};
    for (int c = 0; c < 4; ++c)
        for (int component = 0; component < 4; ++component)
            bytes[c * 4 + component] = std::uint8_t(rgba[c] >> (8 * component));
    return bytes;
}
struct DesiredSkinPalette {
    int paint;
    std::array<std::uint32_t, 4> colors;
    bool operator==(const DesiredSkinPalette&) const = default;
};
template <class Equipped>
std::vector<DesiredSkinPalette> selected_skin_palettes(const SkinColourSettings& settings, int team, Equipped equipped) {
    std::vector<DesiredSkinPalette> desired;
    if (team != 2 && team != 3) return desired;
    for (const auto& setting : settings) {
        if (!setting.enabled || setting.team != team || setting.definition <= 0 || setting.paint <= 0 || !equipped(setting)) continue;
        // Shared paint IDs cannot encode conflicting colors; keep the first one.
        if (std::any_of(desired.begin(), desired.end(), [&](const auto& item) { return item.paint == setting.paint; })) continue;
        desired.push_back({setting.paint, setting.colors});
    }
    return desired;
}
// Paint kits remain shared globally; same paint ID cannot have two palettes at once.
class SkinColours {
public:
    bool sync(std::span<const DesiredSkinPalette> desired) noexcept;
    void restore() noexcept;
private:
    struct Entry { void* kit; std::int32_t id; std::array<std::uint8_t, 16> original; };
    void* schema_ = nullptr;
    std::vector<Entry> entries_;
    std::vector<DesiredSkinPalette> applied_;
};
using SkinColoursTick = void (*)(void*, bool);
void bind_skin_colours_tick(void* owner, SkinColoursTick callback) noexcept;
void unbind_skin_colours_tick(void* owner) noexcept;
void tick_skin_colours(bool in_game) noexcept;
}
