#pragma once
#include <cstdint>

namespace skeet::rage {
// Адаптивный порог качества выстрела.
//
// Минимальный хитшанс из настроек — это статический пол. Он не знает, что
// цель в крауче подставляет только макушку, что поза резольвера только что
// фликнула, что мы сами ещё не остановились и что спред с инакураси сейчас
// больше обычного. В таких состояниях выстрел с шансом «на волосок выше
// минимума» — это гарантированный промах, а промах в HvH дороже паузы.
//
// Модуль не трогает сам хитшанс: он получает уже посчитанную долю и говорит,
// достаточно ли её для выстрела именно сейчас. Решение — «выстрелить сейчас»
// или «придержать и попробовать следующий тик».
//
// Что даёт надбавку:
//   * цель в крауче (m_flDuckAmount / FL_DUCKING) — голова уходит за укрытие;
//   * стреляем в голую голову без сейф-поинта — но только вместе с другой
//     проблемой: чистая открытая голова надбавки не получает;
//   * запись помечена флик-позой (резольвер нестабилен);
//   * наш спред + инакураси выше нормы;
//   * мы сами двигаемся, а цель — голова.
// Сейф-поинт надбавки за «голую голову» не получает: там шанс ниже, но урон
// гарантирован, и ждать ради него не нужно.
//
// Смертельный выстрел не придерживается никогда: убийство от ожидания не
// становится лучше.
//
// Надбавка затухает за kShotQualityMaximumHoldTicks тиков: чит, который
// молчит бесконечно, — это тоже баг, поэтому через серию удержаний стреляем
// тем, что есть.
enum ShotQualityReason : std::uint32_t {
    shot_quality_none = 0,
    shot_quality_crouched_target = 1u << 0,
    shot_quality_head_only = 1u << 1,
    shot_quality_unstable_pose = 1u << 2,
    shot_quality_inaccuracy = 1u << 3,
    shot_quality_moving = 1u << 4,
    // Резольвер сам опроверг свою оценку позы: ошибка больше её же запаса.
    shot_quality_unreliable_pose = 1u << 5,
    // Резольвер явно не смог определить позу (нет ясной позы / коррекция
    // выключена).
    shot_quality_unknown_pose = 1u << 6,
};
// Сколько тиков подряд по одной цели разрешено придерживать выстрел.
inline constexpr std::uint32_t kShotQualityMaximumHoldTicks = 6;
// Границы надбавок, в долях хитшанса (0.06 = +6 процентных пунктов).
inline constexpr float kShotQualityCrouchPenalty = 0.06f;
inline constexpr float kShotQualityHeadOnlyPenalty = 0.04f;
inline constexpr float kShotQualityUnstablePenalty = 0.06f;
inline constexpr float kShotQualityInaccuracyPenalty = 0.06f;
inline constexpr float kShotQualityMovingPenalty = 0.03f;
// Суммарный разброс (радианы, ~2.9°), выше которого выстрел не летит даже по
// смертельной цели: пуля уйдёт мимо, а урон не нанесётся вовсе.
inline constexpr float kShotQualityHeavyScatter = 0.05f;
// Ниже этого суммарного разброса (радианы, ~0.7°) спред считается нормальным.
inline constexpr float kShotQualityInaccuracyFree = 0.012f;

struct ShotQualityInput {
    float minimum_chance = 0.0f; // статический порог из настроек, доля 0..1
    float chance = 0.0f;         // посчитанный хитшанс, доля 0..1
    std::int32_t damage = 0;     // урон выбранной точки
    std::int32_t health = 1;     // здоровье цели
    std::int32_t hitgroup = 0;   // 1 — голова
    bool safe_point = false;     // выбранная точка — сейф-поинт
    float duck_amount = 0.0f;    // m_flDuckAmount цели из записи
    bool ducking = false;        // FL_DUCKING в записи
    bool unstable_pose = false;  // запись помечена флик-позой
    // Резольвер не знает серверную позу: выстрел в мелкий хитбокс по такой
    // записи промахивается независимо от посчитанного хитшанса.
    bool pose_unreliable = false; // ошибка оценки позы больше её запаса
    bool pose_unknown = false;    // поза не определена / коррекция выключена
    float spread = 0.0f;         // текущий спред, радианы
    float inaccuracy = 0.0f;     // текущая инакураси, радианы
    float speed = 0.0f;          // скорость локального игрока
    std::uint32_t hold_ticks = 0; // сколько тиков уже держим эту цель
};

struct ShotQualityDecision {
    float floor = 0.0f;          // итоговый требуемый хитшанс
    float penalty = 0.0f;        // надбавка к статическому порогу
    std::uint32_t reasons = shot_quality_none;
    bool lethal = false;         // выстрел смертельный
    bool accept = true;          // можно стрелять в этом тике
};

// Решение принимается по уже посчитанному хитшансу; сама доля не меняется.
ShotQualityDecision evaluate_shot_quality(const ShotQualityInput&) noexcept;
// Серия удержаний по конкретной цели (0 — не держим).
std::uint32_t shot_quality_hold_streak(std::uint32_t entity_index) noexcept;
// Отметить исход тика: accepted=false — выстрел придержан.
void note_shot_quality(std::uint32_t entity_index, bool accepted) noexcept;
// Промах/выстрел по цели сбрасывает серию ожидания.
void reset_shot_quality(std::uint32_t entity_index) noexcept;
} // namespace skeet::rage
