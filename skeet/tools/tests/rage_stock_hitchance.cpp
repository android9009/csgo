#include "skeet/rage/targeting_commit.hpp"
#include <array>
#include <cassert>
using namespace skeet::rage;
int main() {
    std::array<std::uint32_t, 2> targets{};
    auto plan = plan_final_hitchance(false, 0.5f, 0, 5, targets);
    assert(plan.samples == 64 && plan.sample_stride == 2 && plan.failure_budget == 34);
    plan = plan_final_hitchance(true, 0.5f, 0, 5, targets);
    assert(plan.samples == 64 && plan.sample_stride == 2 && plan.failure_budget == 98);
    plan = plan_final_hitchance(false, 0.5f, 8, 5, targets);
    assert(plan.samples == 32 && plan.sample_stride == 4 && plan.failure_budget == 18);
    targets[0] = 1u << 5;
    plan = plan_final_hitchance(false, 0.5f, 0, 5, targets);
    assert(plan.samples == 32 && plan.sample_stride == 4 && plan.failure_budget == 18);
}
