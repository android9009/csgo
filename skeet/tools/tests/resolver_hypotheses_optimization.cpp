#include "skeet/resolver_runtime/hypotheses.hpp"
#include <bit>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <random>
namespace skeet::resolver_runtime { std::array<Hypothesis, 3> reference_solve_hypotheses(const HypothesisInput&) noexcept; }
int main() {
    using namespace skeet::resolver_runtime;
    std::mt19937 rng(777);
    std::uniform_real_distribution<float> angle(-360.f, 360.f), speed(-300.f, 300.f), unit(0.f, 1.f);
    for (int i = 0; i < 100000; ++i) {
        HypothesisInput in{unit(rng), angle(rng), angle(rng), angle(rng), unit(rng), unit(rng), unit(rng),
            -60.f, 60.f, angle(rng), unit(rng) * 1.5f, speed(rng), speed(rng), speed(rng),
            angle(rng), 1.f / 64.f, (i & 1) ? 0x400u : 0u, std::uint32_t(i & 1)};
        const auto a = solve_hypotheses(in), b = reference_solve_hypotheses(in);
        for (std::size_t j = 0; j < 3; ++j) {
            const float x[]{a[j].yaw, a[j].pose_yaw, a[j].body_pose_parameter, a[j].move_pose_parameter};
            const float y[]{b[j].yaw, b[j].pose_yaw, b[j].body_pose_parameter, b[j].move_pose_parameter};
            for (int k = 0; k < 4; ++k)
                assert((std::isnan(x[k]) && std::isnan(y[k])) ||
                       std::bit_cast<std::uint32_t>(x[k]) == std::bit_cast<std::uint32_t>(y[k]));
        }
    }
}
