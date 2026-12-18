#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace skeet::engine {
struct OverlayBuildIdentity {
    std::uint32_t nt_offset; // actual e_lfanew of the loaded build
    std::uint32_t timestamp, checksum, image_size;
};
inline OverlayBuildIdentity require_overlay_build_identity(const std::byte* base) {
    const auto read = [&](std::size_t offset) {
        std::uint32_t value;
        std::memcpy(&value, base + offset, sizeof value);
        return value;
    };
    if (!base)
        throw std::runtime_error("Steam overlay module is not loaded");
    if (static_cast<unsigned>(base[0]) != 0x4D || static_cast<unsigned>(base[1]) != 0x5A)
        throw std::runtime_error("Steam overlay image is not a DOS executable");
    // Steam updates move the NT header (the retired builds pinned e_lfanew to
    // 0x130), so locate it through the DOS field and validate the structure
    // instead of pinning one build's layout. Content verification stays with
    // the instruction/RTTI patterns each consumer checks afterwards; the
    // header numbers returned here only describe this very image.
    const auto nt_offset = read(0x3C);
    if (nt_offset < 0x40 || nt_offset > 0x800 || read(nt_offset) != 0x4550) {
        char message[144];
        std::snprintf(message, sizeof message,
                      "Unsupported Steam overlay PE32 header layout: e_lfanew 0x%X",
                      nt_offset);
        throw std::runtime_error(message);
    }
    const auto image_size = read(nt_offset + 0x50);
    if (image_size < 0x10000 || image_size > 0x4000000) {
        char message[144];
        std::snprintf(message, sizeof message,
                      "Steam overlay SizeOfImage is implausible: 0x%X", image_size);
        throw std::runtime_error(message);
    }
    return {nt_offset, read(nt_offset + 8), read(nt_offset + 0x58), image_size};
}
}
