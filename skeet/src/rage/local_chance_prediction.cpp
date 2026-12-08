#include "skeet/rage/local_chance_prediction.hpp"
#include "skeet/rage/acquisition_frame.hpp"
#include "skeet/rage/final_target_context.hpp"
#include "skeet/rage/post_firing.hpp"
#include "skeet/lagcomp/record_validity.hpp"
#include "skeet/movement/simulation_capture.hpp"
#include "skeet/movement/rage_stop.hpp"
#include "skeet/movement/simulation_environment.hpp"
#include "skeet/weapon/fire_state.hpp"
#include <bit>
#include <cmath>
#include <limits>

namespace skeet::rage {
LocalChanceForecast predict_next_local_chance(CommandOwner& owner, client::CommandFrame& frame,
        void* player, const client::Command& command, const TargetCandidate& candidate,
        const AcquisitionEvaluation& evaluation, const lagcomp::HistoryTickTiming& original_timing) {
    const float interval = owner.preamble.interval;
    if (!player || !frame.weapon_address || !std::isfinite(interval) || interval <= 0 ||
        interval > 0.1f || frame.tick_base_c8 == (std::numeric_limits<std::int32_t>::max)() ||
        !(frame.flags & 0x40000U) || !(frame.player_flags_7c & 1U) ||
        (command.movement.buttons & (0x801U | 2U | 4U)) || command.weapon_select ||
        !std::isfinite(frame.inaccuracy_c4) || frame.inaccuracy_c4 < 0 ||
        !std::isfinite(frame.spread_d0) || frame.spread_d0 < 0 ||
        !std::isfinite(frame.duck_amount_98)) return {};
    for (float x : frame.origin_dc) if (!std::isfinite(x)) return {};
    for (float x : frame.origin_10c) if (!std::isfinite(x)) return {};
    for (float x : frame.velocity_150) if (!std::isfinite(x)) return {};
    const float speed = frame.velocity_150[0]*frame.velocity_150[0] +
                        frame.velocity_150[1]*frame.velocity_150[1];
    if (!(speed > 25.0f && speed < 160000.0f)) return {};
    auto timing = lagcomp::resolve_history_tick_timing(original_timing);
    if (timing.tick_d4 == (std::numeric_limits<std::int32_t>::max)()) return {};
    timing.current_time += interval;
    ++timing.tick_d4;
    timing.live_globals = nullptr; timing.live_tick_d4 = nullptr; timing.live_tick_18c = nullptr;
    if (!lagcomp::record_time_valid(evaluation.record, timing) ||
        !lagcomp::record_shootable(evaluation.record)) return {};
    auto* weapon = reinterpret_cast<void*>(std::uintptr_t(frame.weapon_address));
    const float next_time = float(frame.tick_base_c8 + 1) * interval;
    if (!std::isfinite(next_time)) return {};
    const weapon::FireStateBindings firing{owner.phase2.game_rules, &next_time,
                                           owner.phase2.offsets.fire_state};
    auto next_command = command;
    next_command.movement.buttons &= ~0x801U;
    const auto fire = weapon::evaluate_fire_state(firing, player, weapon, next_command);
    if (!fire.primary_ready || fire.burst_ready) return {};
    MovementSimulation simulation{};
    initialize_live_movement_simulation(simulation, player,
        {frame.origin_10c[0], frame.origin_10c[1], frame.origin_10c[2]},
        {frame.velocity_150[0], frame.velocity_150[1], frame.velocity_150[2]},
        frame.player_flags_7c, std::uint32_t(frame.tick_base_c8) + 1u,
        owner.post_firing.simulation_capture);
    simulate_live_movement_tick(simulation, owner.post_firing.collision,
                                owner.post_firing.stop.environment, player, next_command);
    const float next_speed = simulation.velocity.x*simulation.velocity.x +
                             simulation.velocity.y*simulation.velocity.y;
    if (!(simulation.player_flags & 1U) || !std::isfinite(next_speed) || next_speed > speed ||
        !std::isfinite(simulation.duck_amount) ||
        std::fabs(simulation.duck_amount - frame.duck_amount_98) > 0.001f ||
        !std::isfinite(simulation.position.x) || !std::isfinite(simulation.position.y) ||
        !std::isfinite(simulation.position.z) || !std::isfinite(simulation.view_offset_z) ||
        !std::isfinite(frame.height_164)) return {};
    auto predicted = frame;
    predicted.tick_base_c8 = frame.tick_base_c8 + 1;
    predicted.origin_dc = {frame.origin_dc[0] + simulation.position.x - frame.origin_10c[0],
                           frame.origin_dc[1] + simulation.position.y - frame.origin_10c[1],
                           frame.origin_dc[2] + simulation.position.z - frame.origin_10c[2] +
                               simulation.view_offset_z - frame.height_164};
    predicted.origin_10c = {simulation.position.x, simulation.position.y, simulation.position.z};
    predicted.velocity_150 = {simulation.velocity.x, simulation.velocity.y, simulation.velocity.z};
    predicted.player_flags_7c = simulation.player_flags;
    // Retain the current spread samples: no unverified weapon-recovery model.
    TargetFrameBindings projected(owner.post_firing.prediction, owner.post_firing.scanner,
                                  predicted, next_time, owner.preamble.scheduler_flags);
    const auto final = owner.final_target.with_scan(projected.scanner);
    auto flags = owner.state.flags;
    float chance = 0.0f;
    const bool accepted = evaluate_final_target(predicted, owner.state, candidate, evaluation,
                                                 flags, final, chance, false);
    return {accepted, chance};
}
}
