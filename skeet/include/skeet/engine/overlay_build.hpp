#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <stdexcept>

namespace skeet::engine {
struct OverlayBuildIdentity {
    std::uint32_t timestamp, checksum, nt_offset, image_size, section_table_offset;
    std::uint16_t section_count;
};

// Parse the loaded image instead of assuming a linker-specific NT offset.
// Timestamp and checksum are descriptive here, not a build whitelist: each
// consumer must still find its unique code patterns and validate the operands
// against the sections of this particular image.
inline OverlayBuildIdentity require_overlay_build_identity(const std::byte* base) {
    if (!base || static_cast<unsigned>(base[0]) != 0x4D ||
        static_cast<unsigned>(base[1]) != 0x5A)
        throw std::runtime_error("Unsupported Steam overlay PE32 header layout");

    const auto read16 = [&](std::size_t offset) {
        std::uint16_t value;
        std::memcpy(&value, base + offset, sizeof value);
        return value;
    };
    const auto read32 = [&](std::size_t offset) {
        std::uint32_t value;
        std::memcpy(&value, base + offset, sizeof value);
        return value;
    };

    const auto nt_offset = read32(0x3C);
    // e_lfanew belongs to the DOS header. Keep a sanity bound before using it
    // as an offset; it is not a property of one particular Steam build.
    if (nt_offset < 0x40 || nt_offset > 0x10000)
        throw std::runtime_error("Unsupported Steam overlay PE32 header layout");
    const auto nt = static_cast<std::size_t>(nt_offset);
    const auto optional_size = read16(nt + 0x14);
    if (read32(nt) != 0x4550 || read16(nt + 4) != 0x14C ||
        read16(nt + 0x18) != 0x10B || optional_size < 0x44 || optional_size > 0x1000)
        throw std::runtime_error("Unsupported Steam overlay PE32 header layout");

    const auto section_count = read16(nt + 6);
    const auto image_size = read32(nt + 0x50);
    const auto section_table_offset = nt + 0x18 + optional_size;
    if (!section_count || section_count > 16 || image_size < 0x1000 ||
        image_size > 0x40000000 || section_table_offset > image_size ||
        section_count * 40 > image_size - section_table_offset)
        throw std::runtime_error("Unsupported Steam overlay PE32 header layout");

    return {read32(nt + 8), read32(nt + 0x58), nt_offset, image_size,
            static_cast<std::uint32_t>(section_table_offset), section_count};
}
} // namespace skeet::engine
