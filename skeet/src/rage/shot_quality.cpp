#include "skeet/rage/shot_quality.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace skeet::rage {
namespace {
// Один слот на цель (индекс по entity_index & 63, как target_mask нативно).
struct HoldSlot {
    std::uint32_t entity = std::numeric_limits<std::uint32_t>::max();
    std::uint32_t ticks = 0;
};
constexpr std::size_t kHoldSlots = 64;
// Решение принимает поток обработки команд; отдельное состояние на поток
// избавляет от гонок с acquisition-воркерами.
thread_local std::array<HoldSlot, kHoldSlots> g_holds{};

HoldSlot& hold_slot(std::uint32_t entity_index) noexcept {
    return g_holds[entity_index & (kHoldSlots - 1)];
}

// Стоит ли придерживать выстрел из-за того, что резольвер не знает позу:
// важно только для мелкого хитбокса (голова), и только пока серия удержаний
// не затухла.
bool pose_untrusted(const ShotQualityInput& in) noexcept {
    return in.hitgroup == 1 && (in.pose_unreliable || in.pose_unknown) &&
           in.hold_ticks < kShotQualityMaximumHoldTicks;
}
bool finite(float value) noexcept {
    return std::isfinite(value);
}
float clamp01(float value) noexcept {
    return std::clamp(value, 0.0f, 1.0f);
}
} // namespace

ShotQualityDecision evaluate_shot_quality(const ShotQualityInput& in) noexcept {
    ShotQualityDecision out;
    out.floor = in.minimum_chance;
    const bool usable = finite(in.minimum_chance) && finite(in.chance) && finite(in.duck_amount) &&
                        finite(in.spread) && finite(in.inaccuracy) && finite(in.speed);
    if (!usable) {
        // Мусор на входе — не наше дело блокировать выстрел.
        out.accept = true;
        return out;
    }
    const float scatter = std::max(0.0f, in.spread) + std::max(0.0f, in.inaccuracy);
    const bool heavy_scatter = scatter > kShotQualityHeavyScatter;
    // Хитшанс меряет только разброс: он считает, сколько сидов спреда проходит
    // через хитбокс модели, на которую смотрим. Про ошибку резольвера он не
    // знает ничего, поэтому по голове (самый мелкий хитбокс) промах бывает и
    // на 100%. Если резольвер сам опроверг свою позу — придерживаем: за серию
    // удержаний поза либо подтвердится, либо надбавка затухнет и чит выстрелит
    // тем, что есть.
    const bool pose_hold = pose_untrusted(in);
    std::uint32_t pose_reasons = shot_quality_none;
    if (pose_hold)
        pose_reasons = shot_quality_unreliable_pose |
                       (in.pose_unknown ? shot_quality_unknown_pose : 0u);
    // Смертельный выстрел не откладываем: ждать нечего, урон уже достаточный.
    // Кроме одного случая — спред раздуло настолько, что пуля не долетит до
    // точки: такой тик придерживаем, иначе выстрел уходит в молоко целиком.
    out.lethal = in.damage >= in.health && in.health > 0;
    if (out.lethal) {
        // Смертельный выстрел в голову по неясной позе — та же лотерея:
        // в логах такие выстрелы промахиваются даже при 100%, потому что
        // хитшанс считался по модели, которую резольвер не подтвердил.
        out.floor = in.minimum_chance;
        const bool hold =
            (heavy_scatter || pose_hold) && in.hold_ticks < kShotQualityMaximumHoldTicks;
        out.accept = in.chance >= out.floor && !hold;
        if (heavy_scatter)
            out.reasons |= shot_quality_inaccuracy;
        if (pose_hold) {
            out.reasons |= pose_reasons;
            out.accept = false;
        }
        return out;
    }
    if (pose_hold) {
        // Не смертельный выстрел по неясной позе не ждём и не «дотягиваем»
        // надбавкой — такой тик просто придерживаем.
        out.floor = clamp01(in.minimum_chance);
        out.reasons = pose_reasons;
        out.accept = false;
        return out;
    }
    float penalty = 0.0f;
    std::uint32_t reasons = shot_quality_none;
    if (in.ducking || in.duck_amount >= 0.5f) {
        penalty += kShotQualityCrouchPenalty;
        reasons |= shot_quality_crouched_target;
    }
    if (in.unstable_pose) {
        // Флик: сторона десинка только что переставилась, поза может не совпасть.
        penalty += kShotQualityUnstablePenalty;
        reasons |= shot_quality_unstable_pose;
    }
    if (scatter > kShotQualityInaccuracyFree) {
        // Дробим надбавку: 0.9° рассеивания уже заметно на голове.
        const float extra = std::min(kShotQualityInaccuracyPenalty,
                                     (scatter - kShotQualityInaccuracyFree) * 1.5f);
        penalty += extra;
        reasons |= shot_quality_inaccuracy;
    }
    if (in.hitgroup == 1 && in.speed > 60.0f) {
        // Свой мувмент в голову — самый частый «почти попал».
        penalty += kShotQualityMovingPenalty;
        reasons |= shot_quality_moving;
    }
    if (in.hitgroup == 1 && !in.safe_point && reasons != shot_quality_none) {
        // Голая голова без сейф-поинта усиливает любую другую проблему: самая
        // мелкая точка не прощает ни крауча, ни флика, ни разброса. Чистый
        // выстрел в открытую голову надбавки не получает — там решает хитшанс.
        penalty += kShotQualityHeadOnlyPenalty;
        reasons |= shot_quality_head_only;
    }
    // Затухание серии: первое удержание — полная надбавка, дальше она падает
    // до нуля, и на kShotQualityMaximumHoldTicks тике чит стреляет как раньше.
    const float decay =
        in.hold_ticks >= kShotQualityMaximumHoldTicks
            ? 0.0f
            : 1.0f - float(in.hold_ticks) / float(kShotQualityMaximumHoldTicks);
    penalty *= decay;
    out.penalty = penalty;
    out.reasons = decay > 0.0f ? reasons : shot_quality_none;
    out.floor = clamp01(in.minimum_chance + penalty);
    out.accept = in.chance >= out.floor;
    return out;
}

std::uint32_t shot_quality_hold_streak(std::uint32_t entity_index) noexcept {
    const auto& slot = hold_slot(entity_index);
    return slot.entity == entity_index ? slot.ticks : 0;
}

void note_shot_quality(std::uint32_t entity_index, bool accepted) noexcept {
    auto& slot = hold_slot(entity_index);
    if (accepted || slot.entity != entity_index) {
        slot.entity = entity_index;
        slot.ticks = accepted ? 0 : 1;
        return;
    }
    if (slot.ticks < kShotQualityMaximumHoldTicks)
        ++slot.ticks;
}

void reset_shot_quality(std::uint32_t entity_index) noexcept {
    auto& slot = hold_slot(entity_index);
    if (slot.entity == entity_index)
        slot.ticks = 0;
}
} // namespace skeet::rage
