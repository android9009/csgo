#include "skeet/rage/jitter_log.hpp"
#include "skeet/rage/acquisition.hpp"
#include "skeet/rage/shot_feedback.hpp"
#include "skeet/misc/logs.hpp"
#include <bit>

namespace skeet::rage {
void log_jitter_fire(client::PlayerState& player, misc::NormalLog& output,
                     const TargetCandidate& candidate, const AcquisitionEvaluation& evaluation,
                     std::int32_t id, std::int32_t command, bool pending) {
    const auto& record = evaluation.record.header;
    (void)output; (void)candidate;
    const auto* evidence = player.jitter.find(record);
    const bool applied = evidence && evidence->applied_to(record);
    if (pending)
        player.jitter.shots[player.jitter.next_shot++ % player.jitter.shots.size()] = {
            id, command, evaluation.requested_tick, true, applied};
}
namespace {
resolver_runtime::JitterLoggedShot* find_shot(client::PlayerStateCache& players,
                                              const ShotRecordView& shot,
                                              client::PlayerState** owner = nullptr) noexcept {
    const auto event = shot.script_shot();
    if (event.target < 1 || event.target > 64)
        return nullptr;
    auto* player = players.find(std::uint32_t(event.target));
    if (!player)
        return nullptr;
    if (owner)
        *owner = player;
    for (auto& entry : player->jitter.shots)
        // words[3] is moved to the send command by choke reconciliation.
        // words[1] retains the original firing command used by FIRE.
        if (entry.id == event.id &&
            entry.command == std::bit_cast<std::int32_t>(shot.record.words[1]) &&
            entry.tick == event.tick)
            return &entry;
    return nullptr;
}
}
bool jitter_shot_used(client::PlayerStateCache& players, const ShotRecordView& shot) noexcept {
    const auto* entry = find_shot(players, shot);
    return entry && entry->resolved;
}
void log_jitter_result(client::PlayerStateCache& players, misc::NormalLog& output,
                       const ShotRecordView& shot, bool hit, std::uint32_t reason,
                       std::int32_t target, std::int32_t group, std::int32_t damage) {
    client::PlayerState* owner = nullptr;
    auto* tracked = find_shot(players, shot, &owner);
    if (!tracked || !tracked->pending)
        return;
    tracked->pending = false;
    // Обучение на исходе: попадание подтверждает позу и снимает дискредитацию,
    // промах с неподтверждённой позой её ставит. Иначе резольвер стреляет по
    // одной и той же неверной позе до конца раунда (в логах — 7 промахов по
    // одному игроку).
    if (owner) {
        if (hit)
            owner->jitter.note_hit();
        else if (reason == 0)
            owner->jitter.note_unconfirmed_miss(tracked->tick);
    }
    // Keep resolver feedback and shot tracking, but do not emit diagnostic logs.
    (void)output; (void)target; (void)group; (void)damage;
}
}
