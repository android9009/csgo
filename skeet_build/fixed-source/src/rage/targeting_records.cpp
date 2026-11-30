#include "skeet/rage/targeting.hpp"
#include "skeet/resolver_runtime/attempts.hpp"
#include <cmath>
#include <cstring>

namespace skeet::rage {
namespace {
float yaw_distance(float first, float second) noexcept {
    auto delta = std::fmodf(first - second, 360.0f);
    if (delta > 180.0f)
        delta -= 360.0f;
    else if (delta < -180.0f)
        delta += 360.0f;
    return delta < 0.0f ? -delta : delta;
}
// Choke-based defensive anti-aim leaves no yaw outlier in the history: the
// enemy holds a window of packets and the killable record is the one that
// jumps forward several ticks when the choke is released. The newest usable
// such record carries the freshest real pose.
TargetRecordChoice pick_choke_release_record(const TargetRecordHistory& history,
                                             const TargetRecordChoice& choice) noexcept {
    const auto count = history.count < 32u ? history.count : 32u;
    if (count < 2u || choice.ordinal >= count)
        return choice;
    const auto at = [&](std::uint32_t age) noexcept {
        return history.records[(history.first + age) & 31U];
    };
    const auto selected = at(choice.ordinal);
    TargetRecordChoice best = choice;
    std::int32_t best_score = -1;
    for (std::uint32_t age = 0u; age != count; ++age) {
        const auto record = at(age);
        if (!record || record->flags & 0x200u)
            continue;
        if (age + 1u >= count)
            continue;
        const auto older = at(age + 1u);
        if (!older)
            continue;
        const auto gap = std::int32_t(record->simulation_tick) -
                         std::int32_t(older->simulation_tick);
        if (gap < 2 || gap > 16)
            continue;
        const auto x = record->origin[0] - selected->origin[0];
        const auto y = record->origin[1] - selected->origin[1];
        const auto z = record->origin[2] - selected->origin[2];
        if ((y * y + x * x) + z * z > 100.0f)
            continue;
        const auto score = std::int32_t(selected->simulation_tick) -
                           std::int32_t(record->simulation_tick);
        if (score < 0 || (best_score != -1 && score >= best_score))
            continue;
        best = {record, age};
        best_score = score;
    }
    return best;
}
// Defensive anti-aim sends a long stretch of fake poses plus a single real
// tick. The real tick shows up in the history as a sharp animation-yaw jump
// on both sides while the fake phase stays smooth, so when the requested tick
// lands inside the fake stretch it is swapped for the closest usable real
// tick. Otherwise the ray ends up on the fake pose and misses into the air.
TargetRecordChoice pick_defensive_aa_record(const TargetRecordHistory& history,
                                            const TargetRecordChoice& choice) noexcept {
    const auto count = history.count < 32u ? history.count : 32u;
    if (count < 4u || choice.ordinal >= count)
        return choice;
    const auto at = [&](std::uint32_t age) noexcept {
        return history.records[(history.first + age) & 31U];
    };
    const auto is_real = [&](std::uint32_t age) noexcept {
        if (age == 0u || age + 1u >= count)
            return false;
        const auto record = at(age);
        if (!record || record->flags & 0x200u)
            return false;
        const auto older = at(age + 1u);
        const auto newer = at(age - 1u);
        if (!older || !newer)
            return false;
        return yaw_distance(record->animation_yaw, older->animation_yaw) >= 60.0f &&
               yaw_distance(record->animation_yaw, newer->animation_yaw) >= 60.0f;
    };
    if (is_real(choice.ordinal))
        return choice;
    std::uint32_t real_count = 0;
    for (std::uint32_t age = 1u; age + 1u < count; ++age)
        if (is_real(age))
            ++real_count;
    if (real_count == 0u)
        return pick_choke_release_record(history, choice);
    // Spinning or chaotic anti-aim produces sharp transitions at almost every
    // tick; the 14+1 pattern cannot be identified, keep the selection.
    if (real_count * 2u > count)
        return choice;
    const auto selected = at(choice.ordinal);
    TargetRecordChoice best = choice;
    std::int32_t best_score = -1;
    for (std::uint32_t age = 1u; age + 1u < count; ++age) {
        if (!is_real(age))
            continue;
        const auto record = at(age);
        const auto x = record->origin[0] - selected->origin[0];
        const auto y = record->origin[1] - selected->origin[1];
        const auto z = record->origin[2] - selected->origin[2];
        if ((y * y + x * x) + z * z > 100.0f)
            continue;
        const auto score = std::int32_t(selected->simulation_tick) -
                           std::int32_t(record->simulation_tick);
        if (score < 0 || (best_score != -1 && score >= best_score))
            continue;
        best = {record, age};
        best_score = score;
    }
    return best;
}
} // namespace
TargetRecordChoice choose_target_record(const TargetRecordHistory& history,
                                        std::int32_t requested_tick, float interval) noexcept {
    if (!history.count)
        return {};
    auto origin = history.origin;
    const auto requested_time = float(requested_tick) * interval;
    TargetRecordChoice result;
    for (std::uint32_t i = 0; i != history.count; ++i) {
        const auto record = history.records[(history.first + i) & 31U];
        const auto x = record->origin[0] - origin[0];
        const auto y = record->origin[1] - origin[1];
        const auto z = record->origin[2] - origin[2];
        if ((y * y + x * x) + z * z > 4096.0f)
            return {};
        origin = record->origin;
        result = {record, i};
        // Native COMISS/JAE continues traversal for unordered values.
        if (requested_time >= float(record->simulation_tick) * interval)
            break;
    }
    if (result.record)
        result = pick_defensive_aa_record(history, result);
    return result;
}

TargetRecordCopy prepare_target_record_copy(TargetLagRecordHistory& history,
                                            std::int32_t requested_tick, float interval,
                                            std::uint32_t options, lagcomp::LagRecord& destination,
                                            std::uint32_t& output_flags) noexcept {
    output_flags = 0;
    destination.header.field_00 = 0;
    TargetRecordHistory traversal{history.origin, history.first, history.count, {}};
    for (std::size_t i = 0; i != history.records.size(); ++i)
        if (history.records[i])
            traversal.records[i] = &history.records[i]->header;
    const auto choice = choose_target_record(traversal, requested_tick, interval);
    if (!choice.record)
        return {};
    const auto source = history.records[(history.first + choice.ordinal) & 31U];
    resolver_runtime::advance_pending_attempt(*source, options);
    std::memcpy(&destination, source, sizeof destination);
    destination.header.field_00 = std::uint32_t(reinterpret_cast<std::uintptr_t>(source));
    return {source, choice.ordinal};
}
} // namespace skeet::rage
