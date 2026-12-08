#include "skeet/animation/bones.hpp"
#include "skeet/engine/opaque_native_word.hpp"
#include <array>
#include <cassert>
#include <cstring>
#include <random>
using namespace skeet;
using namespace skeet::animation;
static void reference(const BoneModel& model, const Matrix3x4& root,
                      std::span<const RageVector> positions, std::span<const BoneQuaternion> rotations,
                      int start, unsigned mask, std::span<Matrix3x4> out) {
    const auto count = int(model.parents.size());
    std::array<int, maximum_bones> traversal;
    unsigned length = 0;
    if (start < -1 || start >= count) start = 0;
    if (start == -1) {
        length = unsigned(count);
        for (int i = 0; i < count; ++i) traversal[unsigned(count - i - 1)] = i;
    } else {
        do { traversal[length++] = start; start = model.parents[unsigned(start)]; } while (start != -1);
    }
    while (length) {
        const auto bone = unsigned(traversal[--length]);
        if (!(model.flags[bone] & mask)) continue;
        const auto local = bone_local_matrix(positions[bone], rotations[bone]);
        const auto parent_index = model.parents[bone];
        const auto& parent = parent_index == -1 ? root : out[unsigned(parent_index)];
        Matrix3x4 result;
        for (unsigned row = 0; row < 3; ++row)
            for (unsigned column = 0; column < 4; ++column)
                result.rows[row][column] =
                    ((engine::read_opaque_native_float(&parent.rows[row][2]) * local.rows[2][column] +
                      engine::read_opaque_native_float(&parent.rows[row][1]) * local.rows[1][column]) +
                     engine::read_opaque_native_float(&parent.rows[row][0]) * local.rows[0][column]) +
                    (column == 3 ? engine::read_opaque_native_float(&parent.rows[row][3]) : 0.0f);
        out[bone] = result;
    }
}
int main() {
    std::mt19937 rng(891);
    std::uniform_real_distribution<float> val(-1.f, 1.f);
    std::array<unsigned, maximum_bones> flags;
    std::array<int, maximum_bones> parents;
    std::array<RageVector, maximum_bones> positions;
    std::array<BoneQuaternion, maximum_bones> rotations;
    std::array<Matrix3x4, maximum_bones> a, b;
    for (int n = 0; n < 5000; ++n) {
        const unsigned count = 1 + rng() % maximum_bones;
        for (unsigned i = 0; i < count; ++i) {
            flags[i] = rng();
            parents[i] = i && rng() % 5 ? int(rng() % i) : -1;
            for (auto& x : positions[i]) x = val(rng);
            for (auto& x : rotations[i]) x = val(rng);
            for (auto& row : a[i].rows) for (auto& x : row) x = val(rng);
        }
        b = a;
        Matrix3x4 root{};
        for (auto& row : root.rows) for (auto& x : row) x = val(rng);
        const BoneModel model{true, 0, true, false, false,
                              {flags.data(), count}, {parents.data(), count}, {}};
        const int start = n % 4 == 0 ? -2 : n % 4 == 1 ? int(count) :
                          n % 4 == 2 ? int(rng() % count) : -1;
        const auto mask = unsigned(rng());
        reference(model, root, positions, rotations, start, mask, a);
        compose_bone_hierarchy(model, root, positions, rotations, start, mask, b);
        assert(std::memcmp(a.data(), b.data(), count * sizeof(Matrix3x4)) == 0);
    }
}
