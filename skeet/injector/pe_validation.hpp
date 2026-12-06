#pragma once
#include <cstddef>
#include <cstdint>
#include <span>

namespace loader {
inline std::uint16_t u16(std::span<const std::uint8_t> data, std::size_t i) {
    return std::uint16_t(data[i]) | (std::uint16_t(data[i + 1]) << 8);
}
inline std::uint32_t u32(std::span<const std::uint8_t> data, std::size_t i) {
    return std::uint32_t(u16(data, i)) | (std::uint32_t(u16(data, i + 2)) << 16);
}
inline bool valid_x86_dll(std::span<const std::uint8_t> data) {
    if (data.size() < 64 || data[0] != 'M' || data[1] != 'Z') return false;
    const std::uint32_t pe = u32(data, 0x3c);
    if (pe > data.size() - 64) return false;
    if (u32(data, pe) != 0x00004550 || u16(data, pe + 4) != 0x014c ||
        !(u16(data, pe + 22) & 0x2000)) return false;
    const auto sections = u16(data, pe + 6);
    const auto optional_size = u16(data, pe + 20);
    if (!sections || sections > 96 || optional_size < 96 ||
        optional_size > data.size() - (pe + 24)) return false;
    const std::size_t opt = pe + 24;
    if (u16(data, opt) != 0x10b || !u32(data, opt + 56)) return false;
    const std::size_t table = opt + optional_size;
    if (table > data.size() || sections > (data.size() - table) / 40) return false;
    for (std::size_t i = 0; i < sections; ++i) {
        const std::size_t section = table + i * 40;
        const auto size = u32(data, section + 16), offset = u32(data, section + 20);
        if (size && (offset > data.size() || size > data.size() - offset)) return false;
    }
    return true;
}
}
