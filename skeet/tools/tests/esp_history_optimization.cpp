#include "skeet/esp/history_corrections.hpp"
#include <array>
#include <cassert>
#include <cstring>
#include <random>
int main() {
    std::mt19937 rng(417);
    for (int n = 0; n < 100000; ++n) {
        std::array<std::byte, 0x300> native{};
        for (auto& b : native) b = std::byte(rng() & 255);
        if (n % 4 == 0) std::memset(native.data() + 0x238, 0, 4);
        skeet::esp::RecordHistory original{}, optimized{};
        std::memcpy(&original.correction_index, native.data() + 0x234, 4);
        std::memcpy(&original.correction_count, native.data() + 0x238, 4);
        for (unsigned i = 0; i < 6; ++i) {
            std::memcpy(&original.corrections[i].counter, native.data() + 0x23c + i * 32, 4);
            std::memcpy(&original.corrections[i].limit, native.data() + 0x254 + i * 32, 4);
        }
        skeet::esp::snapshot_history_correction(optimized, native.data());
        assert(skeet::esp::correction_pending(original) == skeet::esp::correction_pending(optimized));
    }
}
