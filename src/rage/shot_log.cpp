#include "skeet/rage/shot_log.hpp"
#include "skeet/rage/acquisition.hpp"
#include "skeet/rage/settings.hpp"
#include "skeet/rage/shot_feedback.hpp"
#include "skeet/misc/logs.hpp"
#include <bit>

namespace skeet::rage {
// Консольные логи выстрелов убраны: строки вида
// "[gamesense] no anim | no extrap #37" и "#37 HIT 110 dmg" больше не пишутся.
// Сигнатуры сохранены, чтобы не трогать точки вызова и раскладку владельцев.
void log_shot_fire(const ShotLogSettings&, misc::NormalLog&, const client::CommandFrame&,
                   const client::Command&, const TargetCandidate&, const AcquisitionEvaluation&,
                   std::int32_t, bool) {}
void log_shot_result(const ShotLogSettings&, misc::NormalLog&, const ShotRecordView&, bool,
                     std::uint32_t, std::int32_t, std::int32_t, std::int32_t) {}
}
