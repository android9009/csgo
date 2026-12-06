#pragma once
#include <array>
#include <cstdint>

namespace skeet::lagcomp {
struct LagRecordHeader;
struct RecordRing;
}

namespace skeet::resolver_runtime {
struct JitterPoseEstimate {
    float anchor = 0, error = 0, margin = 0;
    std::uint8_t attempt = 0xff;
    bool valid() const noexcept { return attempt < 3; }
};
JitterPoseEstimate estimate_jitter_pose(float eye_yaw, float animation_yaw,
                                        float maximum_yaw) noexcept;
enum class JitterDecision : std::uint8_t {
    not_applied,
    animation_yaw,
    shot_feedback,
    environment,
    movement,
    shared,
    forced_yaw,
    shot_record,
    correction_disabled,
    ambiguous_pose,
    unchanged_pose,
    history_pose
};
const char* jitter_decision_name(JitterDecision) noexcept;
struct JitterRecordEvidence {
    std::int32_t tick = -1;
    float observed_yaw = 0;
    JitterPoseEstimate estimate;
    JitterDecision decision = JitterDecision::not_applied;
    std::int32_t receive_tick = -1;
    bool history_checked = false;
    bool applied() const noexcept {
        return estimate.valid() &&
               (decision == JitterDecision::animation_yaw || decision == JitterDecision::history_pose);
    }
    bool applied_to(const lagcomp::LagRecordHeader&) const noexcept;
};
struct JitterLoggedShot {
    std::int32_t id = -1, command = -1, tick = -1;
    bool pending = false;
    bool resolved = false;
};
// Окно, в котором неподтверждённый промах в голову ещё считается свежим
// (~1 секунда при 64 тиках).
inline constexpr std::int32_t kJitterUnconfirmedMissTicks = 64;
// Source-owned metadata; the recovered native player and record layouts stay
// unchanged. A duplicate capture gets its own evidence until it enters the ring.
struct JitterTracking {
    JitterRecordEvidence current;
    JitterRecordEvidence fallback;
    std::array<JitterRecordEvidence, 32> records{};
    std::array<JitterLoggedShot, 32> shots{};
    std::uint32_t next_record = 0, next_shot = 0;
    // Тик последнего промаха, списанного на неподтверждённую позу. Пока он
    // свежий, резольвер не имеет права снова ставить на эту позу мелкий
    // хитбокс: в логах именно так терялись серии выстрелов по одному игроку.
    std::int32_t last_unconfirmed_miss_tick = -1;
    void remember(const JitterRecordEvidence&) noexcept;
    const JitterRecordEvidence* find(const lagcomp::LagRecordHeader&) const noexcept;
    void note_unconfirmed_miss(std::int32_t tick) noexcept {
        if (tick >= 0)
            last_unconfirmed_miss_tick = tick;
    }
    void note_hit() noexcept { last_unconfirmed_miss_tick = -1; }
    bool pose_discredited(std::int32_t reference_tick) const noexcept {
        if (last_unconfirmed_miss_tick < 0 || reference_tick < 0)
            return false;
        const auto delta = reference_tick - last_unconfirmed_miss_tick;
        return delta <= kJitterUnconfirmedMissTicks && delta >= -kJitterUnconfirmedMissTicks;
    }
};
void correct_jitter_history(lagcomp::RecordRing&, JitterTracking&) noexcept;
} // namespace skeet::resolver_runtime
