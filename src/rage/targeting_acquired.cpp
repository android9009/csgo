#include "skeet/rage/targeting_acquired.hpp"
#include "skeet/rage/acquisition.hpp"
#include "skeet/rage/final_target_context.hpp"
#include "skeet/rage/preamble.hpp"
#include "skeet/rage/shot_quality.hpp"
#include <bit>
#include <cmath>

namespace skeet::rage {
namespace {
// FL_DUCKING в player_flags записи.
constexpr std::uint32_t kPlayerDucking = 2u;

float local_horizontal_speed(const client::CommandFrame& frame) noexcept {
    const float x = frame.velocity_150[0];
    const float y = frame.velocity_150[1];
    return std::sqrt(x * x + y * y);
}
// Собирает вход адаптивного порога из уже готового решения по цели: сама
// доля хитшанса остаётся той, что насчитал полнодоменный расчёт.
ShotQualityInput shot_quality_input(const client::CommandFrame& frame,
                                    const TargetCandidate& candidate,
                                    const AcquisitionEvaluation& evaluation,
                                    float chance) noexcept {
    const auto& record = evaluation.record.header;
    ShotQualityInput input;
    // words[6] — тот же минимум хитшанса, с которым работает расчёт.
    input.minimum_chance = std::bit_cast<float>(evaluation.settings.words[6]);
    input.chance = chance;
    input.damage = candidate.primary.damage;
    input.health = candidate.health;
    input.hitgroup = candidate.primary.hitgroup;
    // flag bit 0 — сейф-поинт.
    input.safe_point = (candidate.primary.flags & 1u) != 0;
    input.duck_amount = record.duck_amount;
    input.ducking = (record.player_flags & kPlayerDucking) != 0;
    input.unstable_pose = record.flick != 0;
    input.spread = frame.spread_d0;
    input.inaccuracy = frame.inaccuracy_c4;
    input.speed = local_horizontal_speed(frame);
    input.hold_ticks = shot_quality_hold_streak(candidate.entity_index);
    return input;
}
} // namespace
const AcquisitionEvaluation& acquisition_evaluation_for(const AcquisitionStorage& storage,
                                                        const TargetCandidate& candidate) noexcept {
    const auto slot = &candidate - storage.candidates.data();
    return storage.evaluations[std::size_t(slot)];
}
TargetShotChoice select_acquired_target_for_shot(TargetBatch& batch, AcquisitionStorage& storage,
                                                 client::CommandFrame& frame, PreambleState& state,
                                                 const FinalTargetContextBindings& bindings) {
    auto& context_flags = state.flags;
    if (!batch.count)
        return {};
    const bool experimental = bindings.precise_damage() || bindings.full_seed_hitchance();
    if (!experimental && (context_flags & 0x10U) && frame.weapon_id_d8 == 64 && (frame.flags & 0x40U)) {
        batch.candidates[0]->primary.chance = 1.0f;
        return {batch.candidates[0], 0};
    }
    for (std::size_t ordinal = 0; ordinal != batch.count; ++ordinal) {
        auto& candidate = *batch.candidates[ordinal];
        const auto& evaluation = acquisition_evaluation_for(storage, candidate);
        float chance = 1.0f;
        if (experimental || (context_flags & 0x10U)) {
            const auto evaluate = [&] {
                return evaluate_final_target(frame, state, candidate, evaluation, context_flags,
                                             bindings, chance);
            };
            if (!evaluate()) {
                if (!(frame.flags & 0x400U) || !(candidate.flags & 8U))
                    continue;
                candidate.flags &= ~8U;
                candidate.primary = candidate.alternate_first;
                if (!evaluate()) {
                    if (!(candidate.flags & 0x10U))
                        continue;
                    candidate.flags &= ~0x10U;
                    candidate.primary = candidate.alternate_second;
                    if (!evaluate())
                        continue;
                }
            }
        }
        // Stack2C starts at +0.0 and stack90 at0.5; neither is rewritten
        // between the complete main entry and the selection loop.
        const float effective = (candidate.primary.flags & 0x20U) ? chance * 0.5f : chance;
        if (!(0.0f >= effective)) {
            // Адаптивный порог качества: в крауче, на фликнувшей позе, при
            // раздутом спреде или на голой голове в движении шанс «на волосок
            // выше минимума» — это промах. Такой тик придерживаем и пробуем
            // следующий; серия удержаний затухает, поэтому чит не замирает.
            const auto decision =
                evaluate_shot_quality(shot_quality_input(frame, candidate, evaluation, chance));
            if (!decision.accept) {
                note_shot_quality(candidate.entity_index, false);
                continue;
            }
            note_shot_quality(candidate.entity_index, true);
            candidate.primary.chance = chance;
            return {&candidate, ordinal};
        }
    }
    return {};
}
} // namespace skeet::rage
