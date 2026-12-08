#pragma once
#include "flags.hpp"
#include <cstddef>
#include <cstring>

namespace skeet::esp {
// correction_pending only inspects the selected slot. Do not copy the other
// five slots into the temporary flag snapshot.
inline void snapshot_history_correction(RecordHistory& output, const std::byte* native) noexcept {
    std::memcpy(&output.correction_index, native + 0x234, 4);
    std::memcpy(&output.correction_count, native + 0x238, 4);
    if (output.correction_count) {
        const auto i = output.correction_index % 6;
        std::memcpy(&output.corrections[i].counter, native + 0x23c + i * 32, 4);
        std::memcpy(&output.corrections[i].limit, native + 0x254 + i * 32, 4);
    }
}
}
