#include "skeet/rage/multiple_targets.hpp"
#include "skeet/engine/interface_call.hpp"
#include <algorithm>
#include <cmath>
#include <bit>
#include <cstring>

namespace skeet::rage {
namespace {
template <class T> T field(const void* object, std::ptrdiff_t offset) noexcept {
    T value;
    std::memcpy(&value, static_cast<const std::byte*>(object) + offset, sizeof(value));
    return value;
}
void clear_target_bit(std::array<std::uint32_t, 2>& words, std::uint32_t entity) noexcept {
    const auto index = entity & 63U;
    words[index >> 5] &= ~(1U << (index & 31U));
}
// ЭТАП 9: полный скан игрока (история, резолвер-позы, точки, пробитие) — самая
// дорогая часть кадра. Раньше он запускался для каждого живого врага в
// радиусе, теперь — только для kMaximumScannedPlayers лучших по углу к
// прицелу. Текущая цель держится бонусом, поэтому в бою она не «мигает», а
// новый фулл-опен соперник вытесняет второго по углу в том же тике, как только
// ты доводишь на него прицел.
constexpr std::int32_t kMaximumScannedPlayers = 2;
constexpr float kCurrentTargetBonus = 2.0f;
struct RankedTarget {
    std::int32_t entity;
    void* target;
    float score;
};
}
void acquire_multiple_targets(PreambleState& state, PreambleResult& preamble,
                              AcquisitionStorage& storage, const MultipleTargetBindings& bindings) {
    auto& frame = *preamble.frame;
    const auto& preparation = bindings.preparation;
    auto& players = bindings.records.players;
    const TargetView view{frame.origin_dc, field<RageVector>(&frame, 0x1A8),
                          180, // FOV is pinned; the menu row is gone
                          std::bit_cast<float>(preamble.scan_template[7])};
    std::array<RankedTarget, 64> ranked{};
    std::int32_t ranked_count = 0;
    for (std::int32_t entity = std::int32_t(preamble.first_entity);
         entity <= bindings.maximum_clients; ++entity) {
        auto* target = engine::invoke<void*>(preparation.targeting.entity_list, 3, entity);
        if (!(state.flags & 9U))
            clear_target_bit(state.target_mask, std::uint32_t(entity));
        if (!target_is_eligible(preparation.targeting, target))
            continue;
        if (!target_passes_scan_filter(preparation.targeting, target, view))
            continue;
        // Ранжирование по косинусу к направлению прицела: одна выборка
        // позиции и три умножения, без трасс и моделей.
        const auto origin = field<RageVector>(target, preparation.targeting.offsets.origin);
        const float dx = origin[0] - view.origin[0];
        const float dy = origin[1] - view.origin[1];
        const float dz = origin[2] - view.origin[2];
        const float length = std::sqrt((dx * dx + dy * dy) + dz * dz);
        float score = ((view.forward[0] * dx + view.forward[1] * dy) + view.forward[2] * dz) /
                      (length + 0.00000011920928955078125f);
        const auto index = std::uint32_t(entity) & 63U;
        if (state.previous_targets[index >> 5] & (1U << (index & 31U)))
            score += kCurrentTargetBonus;
        if (ranked_count < std::int32_t(ranked.size()))
            ranked[std::size_t(ranked_count++)] = {entity, target, score};
    }
    std::sort(ranked.begin(), ranked.begin() + ranked_count,
              [](const RankedTarget& first, const RankedTarget& second) {
                  return first.score > second.score;
              });
    const auto scanned = (std::min)(ranked_count, kMaximumScannedPlayers);
    for (std::int32_t slot = 0; slot < scanned; ++slot) {
        const auto entity = ranked[std::size_t(slot)].entity;
        auto* target = ranked[std::size_t(slot)].target;
        auto* cached = players.get(std::uint32_t(entity));
        AcquisitionTargetSettings settings{preamble.scan_template};
        const auto index = engine::invoke<std::uint32_t>(static_cast<std::byte*>(target) + 8, 10);
        prepare_acquisition_target_settings(frame, target, *cached, index,
                                            bindings.adjustments.records[index].adjustments,
                                            settings, preparation);
        if (!(state.flags & 9U))
            clear_target_bit(state.previous_targets, std::uint32_t(entity));
        auto body = bindings.body_probe;
        body.context_flags = state.flags;
        body.weapon_flags = state.weapon_flags;
        body.weapon = reinterpret_cast<void*>(std::uintptr_t(frame.weapon_address));
        body.body_disablers = bindings.body_disablers;
        probe_body_aim(frame, settings, target, body);
        const TargetPredictionBindings prediction{body,
                                                  bindings.prediction.record_selection,
                                                  bindings.prediction.engine_trace,
                                                  bindings.prediction.local_maximum_speed,
                                                  bindings.prediction.scheduler_flags,
                                                  bindings.prediction.command};
        refine_acquisition_minimum_damage(frame, target, *cached, settings, prediction,
                                          bindings.records.bone_runtime);
        auto ticks = acquisition_target_ticks(frame, target, *cached, settings, preparation,
                                              bindings.record_candidates);
        prepare_and_submit_target_records(state, preamble, storage, target, *cached, ticks.values,
                                          settings, ticks.descriptor_flags, bindings.records);
    }
    finish_target_acquisition(state, storage, bindings.jobs, players, bindings.maximum_clients,
                              bindings.records.settings_menu);
}
} // namespace skeet::rage
