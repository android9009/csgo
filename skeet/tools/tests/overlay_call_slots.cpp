#include "skeet/engine/overlay_call_slots.hpp"

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>

int main() {
    constexpr std::size_t size = 0x74200;
    std::array<std::byte, size> image{};
    const auto set_call = [&](std::size_t offset, std::uint8_t slot) {
        image[offset] = std::byte{0xFF};
        image[offset + 1] = std::byte{0x50};
        image[offset + 2] = std::byte{slot};
    };
    set_call(0x741A7, 0x24);
    set_call(0x741BC, 0x28);
    assert(skeet::engine::patch_overlay_call_slots(image.data(), image.size()));
    assert(image[0x741A7 + 2] == std::byte{0x28});
    assert(image[0x741BC + 2] == std::byte{0x2C});

    // A second pass is idempotent.
    assert(skeet::engine::patch_overlay_call_slots(image.data(), image.size()));

    // Both instructions are validated before either one is changed.
    image[0x741A7 + 2] = std::byte{0x24};
    image[0x741BC] = std::byte{0x90};
    assert(!skeet::engine::patch_overlay_call_slots(image.data(), image.size()));
    assert(image[0x741A7 + 2] == std::byte{0x24});
    assert(image[0x741BC + 2] == std::byte{0x2C});
    assert(!skeet::engine::patch_overlay_call_slots(nullptr, 0));
    assert(!skeet::engine::patch_overlay_call_slots(image.data(), 3));
}
