#include "skeet/lagcomp/history_selection.hpp"
#include "skeet/lagcomp/live_record_attachments.hpp"
#include "skeet/lagcomp/record_validity.hpp"
#include "skeet/rage/targeting.hpp"
#include "skeet/movement/extrapolation.hpp"
#include "skeet/client/command_orchestrator.hpp"
#include <bit>
#include <cmath>
#include <cstring>

namespace skeet::lagcomp {
namespace {
template <class T> T read(const void* object, std::size_t offset) noexcept {
    T value;
    std::memcpy(&value, static_cast<const std::byte*>(object) + offset, sizeof value);
    return value;
}

}
bool select_target_history_record(
    client::CommandFrame& frame, void* player, std::int32_t requested_tick, std::uint32_t options,
    LagRecord& destination, std::uint32_t& output_flags, const HistorySelectionBindings& bindings,
    const animation::BoneRuntime& bones, const MovementExtrapolationLiveBindings& movement,
    const client::CommandBudgetBindings& budget, const LagRecord** selected_source,
    std::int32_t* predicted_ticks, RebuildUsage* usage) {
    (void)movement;
    (void)budget;
    if (usage)
        *usage = {};
    if (predicted_ticks)
        *predicted_ticks = 0;
    const auto& extrapolation = bindings.extrapolation;
    const auto& entity = extrapolation.preparation.entity;
    const auto index = engine::invoke<std::uint32_t>(static_cast<std::byte*>(player) + 8, 10);
    auto& owner = *extrapolation.players.get(index);
    if (selected_source)
        *selected_source = nullptr;
    rage::TargetLagRecordHistory traversal{owner.native.cached_origin, owner.history.first,
                                           owner.history.count, owner.history.records};
    const auto choice = rage::prepare_target_record_copy(traversal, requested_tick, entity.interval,
                                                         options, destination, output_flags);
    if (!choice.source)
        return false;
    const HistoryTickTiming timing{bindings.current_time,
                                   read<float>(&frame, 0x198),
                                   bindings.interpolation,
                                   entity.interval,
                                   bindings.maximum_unlag_ms,
                                   read<std::int32_t>(&frame, 0xD4),
                                   std::bit_cast<std::int32_t>(frame.field_18c)};
    const auto window = history_tick_window(timing);
    auto animation_rebuilt = owner.animation_rebuilt(choice.ordinal);
    if (const auto* older = history_interpolation_source(
            owner.history, choice.ordinal, *choice.source, requested_tick, 0, window)) {
        interpolate_history_record(
            destination, *choice.source, *older,
            float(requested_tick) * entity.interval,
            entity.interval, bindings.matrix_scratch, output_flags, bindings.rotation);
        if (older->header.flags & 4u)
            animation_rebuilt = owner.animation_rebuilt(choice.ordinal + 1u);
    }
    auto preparation = extrapolation.preparation;
    preparation.current_timing = &timing;
    refresh_record_attachments(extrapolation.players, player, destination, preparation,
                               extrapolation.attachments, bones);
    if (selected_source && destination.header.field_00)
        *selected_source = choice.source;
    if (usage)
        *usage = {animation_rebuilt};
    return true;
}
} //namespace skeet::lagcomp
