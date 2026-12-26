#include "skeet/engine/overlay_build.hpp"

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>

namespace {
using Image = std::array<std::byte, 0x2000>;

template <class T>
void put(Image& image, std::size_t offset, T value) {
    std::memcpy(image.data() + offset, &value, sizeof value);
}

Image make_image(std::uint32_t nt_offset = 0x80, std::uint32_t timestamp = 0x6AF24B4E,
                 std::uint32_t checksum = 0x16A236, std::uint16_t optional_size = 0xE0,
                 std::uint32_t image_size = 0x2000, std::uint16_t section_count = 3) {
    Image image{};
    put<std::uint16_t>(image, 0, 0x5A4D);
    put<std::uint32_t>(image, 0x3C, nt_offset);
    put<std::uint32_t>(image, nt_offset, 0x4550);
    put<std::uint16_t>(image, nt_offset + 4, 0x14C);
    put<std::uint16_t>(image, nt_offset + 6, section_count);
    put<std::uint16_t>(image, nt_offset + 0x14, optional_size);
    put<std::uint16_t>(image, nt_offset + 0x18, 0x10B);
    put<std::uint32_t>(image, nt_offset + 8, timestamp);
    put<std::uint32_t>(image, nt_offset + 0x50, image_size);
    put<std::uint32_t>(image, nt_offset + 0x58, checksum);
    return image;
}

void check_identity(std::uint32_t nt_offset, std::uint32_t timestamp, std::uint32_t checksum,
                    std::uint16_t optional_size = 0xE0) {
    auto image = make_image(nt_offset, timestamp, checksum, optional_size);
    const auto identity = skeet::engine::require_overlay_build_identity(image.data());
    assert(identity.nt_offset == nt_offset);
    assert(identity.timestamp == timestamp);
    assert(identity.checksum == checksum);
    assert(identity.image_size == 0x2000);
    assert(identity.section_count == 3);
    assert(identity.section_table_offset == nt_offset + 0x18 + optional_size);
}

void expect_layout_error(Image& image) {
    try {
        (void)skeet::engine::require_overlay_build_identity(image.data());
    } catch (const std::runtime_error& error) {
        assert(std::string(error.what()).find("PE32 header layout") != std::string::npos);
        return;
    }
    assert(false && "invalid PE32 layout was accepted");
}
}

int main() {
    // NT location and build identity are independent properties.
    check_identity(0x80, 0x6AF24B4E, 0x16A236);
    check_identity(0x130, 0x6AF66EF3, 0x169F3A);
    check_identity(0x1F0, 0x6AF24B4E, 0x16A236);
    check_identity(0x80, 0x6AF24B4E, 0x16A236, 0xF0);

    // A new Steam build is admitted to pattern validation, not rejected just
    // because its timestamp is absent from the old two-entry whitelist.
    check_identity(0x80, 0x12345678, 0xAABBCCDD);

    auto bad_offset = make_image();
    put<std::uint32_t>(bad_offset, 0x3C, 0x20);
    expect_layout_error(bad_offset);

    auto bad_machine = make_image();
    put<std::uint16_t>(bad_machine, 0x80 + 4, 0x8664);
    expect_layout_error(bad_machine);

    auto bad_magic = make_image();
    put<std::uint16_t>(bad_magic, 0x80 + 0x18, 0x20B);
    expect_layout_error(bad_magic);

    auto bad_optional_size = make_image();
    put<std::uint16_t>(bad_optional_size, 0x80 + 0x14, 0x40);
    expect_layout_error(bad_optional_size);

    auto bad_sections = make_image();
    put<std::uint16_t>(bad_sections, 0x80 + 6, 17);
    expect_layout_error(bad_sections);

    auto bad_image_size = make_image();
    put<std::uint32_t>(bad_image_size, 0x80 + 0x50, 0x100);
    expect_layout_error(bad_image_size);

    try {
        (void)skeet::engine::require_overlay_build_identity(nullptr);
        assert(false && "null image was accepted");
    } catch (const std::runtime_error& error) {
        assert(std::string(error.what()).find("PE32 header layout") != std::string::npos);
    }
}
