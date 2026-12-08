#include "skeet/rage/defensive_peek.hpp"
#include "skeet/rage/peek_state.hpp"
#include "skeet/rage/defensive_peek_math.hpp"
#include "skeet/anti_aim/targets.hpp"
#include "skeet/engine/interface_call.hpp"
#include "skeet/lagcomp/record_validity.hpp"
#include "scanning_detail.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

namespace skeet::rage {
namespace {
bool finite(const RageVector& v) noexcept {
    return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
}
RageVector predicted_eye(const client::CommandFrame& f, float interval,
                         MovementCollisionEngine& collision, std::uint8_t* flag) {
    const auto& v = f.velocity_150;
    if (!finite(f.origin_dc) || !finite(f.origin_10c) || !finite(v) ||
        !finite(f.hull_minimum_1b8) || !finite(f.hull_maximum_1c4) ||
        !std::isfinite(interval) || interval <= 0 || interval > 0.1f)
        return f.origin_dc;
    const auto displacement = defensive_peek_displacement(v, interval);
    if (displacement[0] == 0.0f && displacement[1] == 0.0f) return f.origin_dc;
    const MovementVector start{f.origin_10c[0], f.origin_10c[1], f.origin_10c[2]};
    // Horizontal-only constant velocity: no unsupported prediction through a wall.
    const MovementVector end{start.x + displacement[0], start.y + displacement[1], start.z};
    const MovementVector lo{f.hull_minimum_1b8[0],f.hull_minimum_1b8[1],f.hull_minimum_1b8[2]};
    const MovementVector hi{f.hull_maximum_1c4[0],f.hull_maximum_1c4[1],f.hull_maximum_1c4[2]};
    if (lo.x > hi.x || lo.y > hi.y || lo.z > hi.z) return f.origin_dc;
    MovementCollisionTrace hit{};
    hit.fraction = 1.0f;
    trace_movement_world(collision, make_movement_hull_ray(start,end,lo,hi), 0x200400bU, hit, flag);
    if (hit.start_solid || hit.all_solid || !std::isfinite(hit.fraction)) return f.origin_dc;
    const float fraction = std::clamp(hit.fraction, 0.0f, 1.0f);
    return {f.origin_dc[0] + (end.x-start.x)*fraction,
            f.origin_dc[1] + (end.y-start.y)*fraction, f.origin_dc[2]};
}
bool reachable(const ScanContext& s, void* weapon, const RageVector& from,
               const RageVector& target) {
    if (!finite(from) || !finite(target)) return false;
    auto bullet = prepare_target_bullet(weapon, s.weapon_item_offset, s.allow_penetration);
    anti_aim::TargetTraceFilter native(s.trace_filter_vtable, s.trace_entities,
                                       0x600400bU, 0x600400bU, 1.0f);
    const auto filter = native.binding();
    trace_ballistic_bullet(s.ballistics, s.source, from, target, filter, bullet);
    return bullet.damage > 0.0f && bullet.trace.end == target;
}
}
void probe_defensive_peek(const client::CommandFrame& frame, const ScanContext& s,
                          const RecordCandidateBindings& candidates, int maximum_clients,
                          MovementCollisionEngine& collision, std::uint8_t* trace_flag) {
    auto* weapon = reinterpret_cast<void*>(std::uintptr_t(frame.weapon_address));
    if (!weapon || !s.targeting.entity_list || !s.trace_filter_vtable || !finite(frame.origin_dc)) return;
    const auto predicted = predicted_eye(frame, candidates.interval, collision, trace_flag);
    const bool moving = predicted != frame.origin_dc;
    float latency;
    std::memcpy(&latency, reinterpret_cast<const std::byte*>(&frame) + 0x198, sizeof latency);
    const lagcomp::HistoryTickTiming timing{candidates.current_time, latency,
        candidates.interpolation, candidates.interval, candidates.maximum_unlag_ms,
        std::bit_cast<std::int32_t>(frame.field_d4), std::bit_cast<std::int32_t>(frame.field_18c)};
    const int max = std::clamp(maximum_clients, 0, 63);
    if (!max) return;
    int budget = 16;
    // Rotate the first opponent so a full server cannot permanently starve later slots.
    const auto first = std::uint32_t(frame.command_number_ac) % std::uint32_t(max);
    for (int step = 0; step < max && budget > 0; ++step) {
        const int index = int((first + std::uint32_t(step)) % std::uint32_t(max)) + 1;
        auto* enemy = engine::invoke<void*>(s.targeting.entity_list, 3, index);
        if (!target_is_eligible(s.targeting, enemy)) continue;
        auto check = [&](const RageVector& target) {
            if (budget <= 0) return false;
            --budget;
            if (reachable(s, weapon, frame.origin_dc, target)) return true;
            if (moving && budget > 0) {
                --budget;
                if (reachable(s, weapon, predicted, target)) return true;
            }
            return false;
        };
        if (check(target_eye_position(s.targeting, enemy))) { publish_rage_peek(true); return; }
        auto* cached = s.players.get(std::uint32_t(index));
        if (!cached || cached->history.count == 0 || cached->history.count > 32) continue;
        const auto& ring = cached->history;
        bool valid_ring = true;
        for (std::uint32_t n=0; n<ring.count; ++n)
            if (!ring.records[(ring.first+n)&31u]) { valid_ring=false; break; }
        if (!valid_ring) continue;
        const auto model = scan_detail::model(enemy, s.model_offsets);
        if (model.hitboxes.empty()) continue;
        int examined = 0;
        // At most two valid recorded heads per opponent, including the newest
        // record: the live model and newest server record can differ during a
        // defensive update. This never submits a shot or bypasses its guard.
        for (std::uint32_t age=0; age<ring.count && examined<2 && budget>0; ++age) {
            const auto& record = ring.at(age);
            if ((record.header.flags & 0x200U) || !lagcomp::record_time_valid(record, timing) ||
                !lagcomp::record_geometry_valid(record) ||
                lagcomp::record_precedes_discontinuity(ring, record.header.simulation_tick)) continue;
            const auto hitboxes = prepare_rage_scan_hitboxes({model.hitboxes.data(), 1},
                                                              record.matrices, s.trigonometry);
            if (hitboxes.empty()) continue;
            const auto& c = hitboxes[0].capsule;
            const RageVector point{(c.first[0]+c.second[0])*0.5f,
                                   (c.first[1]+c.second[1])*0.5f,
                                   (c.first[2]+c.second[2])*0.5f};
            ++examined;
            if (check(point)) { publish_rage_peek(true); return; }
        }
    }
}
} // namespace skeet::rage
