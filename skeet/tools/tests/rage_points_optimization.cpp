#include "skeet/rage_points.hpp"
#include <array>
#include <bit>
#include <cassert>
#include <cstdint>
#include <vector>
namespace skeet {
std::vector<RageAimPoint> reference_generate_rage_regular_points(const RagePointGeneration&,
    std::span<const RageLocalHitbox, 19>, std::span<const RageScanHitbox, 19>);
std::vector<RageAimPoint> reference_generate_rage_regular_hitbox_points(const RagePointGeneration&,
    std::uint32_t, std::span<const RageLocalHitbox>, std::span<const RageScanHitbox>);
}
using namespace skeet;
static void equal(const std::vector<RageAimPoint>& a, const std::vector<RageAimPoint>& b) {
    assert(a.size() == b.size());
    for (std::size_t i = 0; i < a.size(); ++i) {
        for (int j = 0; j < 3; ++j)
            assert(std::bit_cast<std::uint32_t>(a[i].position[j]) == std::bit_cast<std::uint32_t>(b[i].position[j]));
        assert(std::bit_cast<std::uint32_t>(a[i].scale) == std::bit_cast<std::uint32_t>(b[i].scale));
        assert(a[i].hitgroup == b[i].hitgroup && a[i].flags == b[i].flags);
    }
}
int main() {
    std::array<RageLocalHitbox, 19> local{};
    std::array<RageScanHitbox, 19> boxes{};
    for (unsigned i = 0; i < 19; ++i) {
        local[i].hitgroup = boxes[i].hitgroup = int(i % 7 + 1);
        local[i].minimum = {-2.f, -3.f, -4.f}; local[i].maximum = {2.f, 3.f, 4.f};
        boxes[i].capsule = {{float(i * 3 + 30), 2.f, 5.f}, {float(i * 3 + 32), 4.f, 9.f}, i % 3 ? 3.f : -1.f};
        for (int j = 0; j < 3; ++j) boxes[i].transform.rows[j][j] = 1.f;
        boxes[i].transform.rows[0][3] = float(i * 3 + 30);
    }
    for (unsigned i = 0; i < 5000; ++i) {
        RagePointGeneration settings{{float(i % 9), float(i % 7), float(i % 11)},
            (i * 2654435761u) & 0x3ffu, (i * 2246822519u) & 0x3ffu,
            float(i % 90 + 1) / 100.f, float(i % 15) / 100.f, int(i % 100), (i & 1u) != 0};
        const auto old = reference_generate_rage_regular_points(settings, local, boxes);
        equal(old, generate_rage_regular_points(settings, local, boxes));
        for (unsigned index : {0u, 3u, 6u, 11u, 18u, 19u}) {
            auto expected = reference_generate_rage_regular_hitbox_points(settings, index, local, boxes);
            equal(expected, generate_rage_regular_hitbox_points(settings, index, local, boxes));
            std::vector<RageAimPoint> appended{{{1.f, 2.f, 3.f}, 4.f, 5, 6}};
            auto prefix = appended;
            prefix.insert(prefix.end(), expected.begin(), expected.end());
            append_rage_regular_hitbox_points(appended, settings, index, local, boxes);
            equal(prefix, appended);
        }
    }
}
