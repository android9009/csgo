#pragma once

#include <cstddef>
#include <cstdint>

namespace skeet::engine {

// Patch the two overlay-object virtual calls in the retained x86 VM image.
// Validate every instruction before changing either slot so a failed validation
// leaves the image untouched. Already-patched images are accepted as well.
inline bool patch_overlay_call_slots(std::byte* image, std::size_t image_size) noexcept {
    struct CallSlot {
        std::size_t offset;
        std::uint8_t old_slot;
        std::uint8_t new_slot;
    };
    static constexpr CallSlot calls[] = {
        {0x741A7, 0x24, 0x28},
        {0x741BC, 0x28, 0x2C},
    };
    if (!image)
        return false;
    for (const auto& call : calls) {
        if (call.offset > image_size || image_size - call.offset < 3 ||
            image[call.offset] != std::byte{0xFF} ||
            image[call.offset + 1] != std::byte{0x50} ||
            (image[call.offset + 2] != std::byte{call.old_slot} &&
             image[call.offset + 2] != std::byte{call.new_slot}))
            return false;
    }
    for (const auto& call : calls)
        image[call.offset + 2] = std::byte{call.new_slot};
    return true;
}

} // namespace skeet::engine
