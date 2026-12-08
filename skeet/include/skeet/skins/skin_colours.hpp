#pragma once
#include <array>
#include <cstdint>
#include <vector>

namespace skeet::skins {
constexpr int colour_paintkit_id(int index) noexcept { return index >= 3000 ? index + 10000 : index; }
constexpr std::array<std::uint8_t, 16> palette_bytes(const std::array<std::uint32_t, 4>& rgba) noexcept {
    std::array<std::uint8_t, 16> bytes{};
    for (int c = 0; c < 4; ++c)
        for (int component = 0; component < 4; ++component)
            bytes[c * 4 + component] = std::uint8_t(rgba[c] >> (8 * component));
    return bytes;
}
// This follows the supplied script: paint kits are shared, not local to the player.
class SkinColours {
public:
    bool apply(const std::array<std::uint32_t, 4>& rgba) noexcept;
    bool active() const noexcept { return !entries_.empty(); }
    void restore() noexcept;
private:
    struct Entry { void* kit; std::int32_t id; std::array<std::uint8_t, 16> original; };
    void* schema_ = nullptr;
    std::vector<Entry> entries_;
};
}
