#include "skeet/rage/record_candidates.hpp"
#include "skeet/rage/acquisition.hpp"
#include "skeet/client/command_orchestrator.hpp"
#include "skeet/engine/interface_call.hpp"
#include <algorithm>
#include <bit>
#include <cstring>
#include <limits>
#include <xmmintrin.h>

namespace skeet::rage {
namespace {
std::int32_t integer(std::uint32_t value) noexcept {
    return std::bit_cast<std::int32_t>(value);
}
std::int32_t add(std::int32_t a, std::int32_t b) noexcept {
    return integer(std::uint32_t(a) + std::uint32_t(b));
}
std::int32_t sub(std::int32_t a, std::int32_t b) noexcept {
    return integer(std::uint32_t(a) - std::uint32_t(b));
}
std::int32_t absolute(std::int32_t value) noexcept {
    return value < 0 ? sub(0, value) : value;
}
template <class T> T field(const void* object, std::size_t offset) noexcept {
    T out;
    std::memcpy(&out, static_cast<const std::byte*>(object) + offset, sizeof out);
    return out;
}
std::int32_t convar_integer(const void* object) noexcept {
    for (;;) {
        const auto parent = field<const void*>(object, 0x1c);
        if (parent == object)
            break;
        object = parent;
    }
    return integer(field<std::uint32_t>(object, 0x30) ^
                   std::uint32_t(reinterpret_cast<std::uintptr_t>(object)));
}
std::int32_t rounded(float value) noexcept {
    return _mm_cvtss_si32(_mm_set_ss(value));
}
float converted(std::int32_t value) noexcept {
    return _mm_cvtss_f32(_mm_cvtsi32_ss(_mm_setzero_ps(), value));
}
std::int32_t ceiling_tick(float value) noexcept {
    const auto result = rounded(value);
    return add(result, value > converted(result) ? 1 : 0);
}
std::int32_t floor_tick(float value) noexcept {
    const auto result = rounded(value);
    return sub(result, converted(result) > value ? 1 : 0);
}
struct Window {
    float low, high;
    std::int32_t corrected, upper;
};
Window candidate_window(const client::CommandFrame& frame,
                        const RecordCandidateBindings& bindings) noexcept {
    const float maximum = converted(bindings.maximum_unlag_ms) * 0.001F;
    const float delay =
        minimum_number(field<float>(&frame, 0x198) + bindings.interpolation, maximum);
    const float low = ((bindings.current_time - delay) - 0.2F) / bindings.interval;
    const float high = ((bindings.current_time - delay) + 0.2F) / bindings.interval;
    const lagcomp::HistoryTickTiming timing{
        bindings.current_time,   field<float>(&frame, 0x198), bindings.interpolation,
        bindings.interval,       bindings.maximum_unlag_ms,   field<std::int32_t>(&frame, 0xd4),
        integer(frame.field_18c)};
    return {low, high, lagcomp::history_tick_window(timing).corrected,
            add(field<std::int32_t>(&frame, 0x144), integer(frame.field_18c))};
}
void append_masked_ticks(const lagcomp::RecordRing& ring, std::uint32_t mask, std::uint32_t maximum,
                         std::int32_t preferred, std::vector<std::int32_t>& output) {
    const auto emit = [&](std::uint32_t age) {
        output.push_back(ring.at(age).header.simulation_tick);
        mask &= ~(1U << (age & 31U));
    };
    if (maximum > 3) {
        const auto original_count = std::popcount(mask);
        if (std::uint32_t(original_count) <= maximum) {
            for (std::uint32_t i = 0; i < ring.count; ++i)
                if (mask & (1U << (i & 31U)))
                    emit(i);
            return;
        }
        for (std::uint32_t i = 0; i < ring.count; ++i)
            if (mask & (1U << (i & 31U))) {
                emit(i);
                if (output.size() > 1)
                    break;
            }
        if (!mask || output.size() >= maximum)
            return;
        for (std::uint32_t i = ring.count; i > 0; --i)
            if (mask & (1U << ((i - 1U) & 31U))) {
                emit(i - 1U);
                if (output.size() > 3)
                    break;
            }
        if (!mask || output.size() >= maximum)
            return;
        for (std::uint32_t i = 0; i < ring.count; ++i)
            if ((mask & (1U << (i & 31U))) && (ring.at(i).header.flags & 8U)) {
                emit(i);
                break;
            }
        if (!mask || output.size() >= maximum)
            return;
        for (std::uint32_t i = 0; i < ring.count; ++i)
            if ((mask & (1U << (i & 31U))) && (ring.at(i).header.flags & 0x20U)) {
                emit(i);
                break;
            }
        if (!mask || output.size() >= maximum)
            return;
        std::uint32_t ordinal = 0;
        for (std::uint32_t i = 0; i < ring.count; ++i)
            if (mask & (1U << (i & 31U))) {
                if (++ordinal >= std::uint32_t(original_count >> 1)) {
                    emit(i);
                    return;
                }
            }
        return;
    }
    if (preferred != 0 && maximum == 1)
        for (std::uint32_t i = 0; i < ring.count; ++i)
            if ((mask & (1U << (i & 31U))) && ring.at(i).header.simulation_tick == preferred) {
                emit(i);
                return;
            }
    // The first eligible tick is emitted even for maximum==0.
    for (std::uint32_t i = 0; i < ring.count; ++i)
        if (mask & (1U << (i & 31U))) {
            emit(i);
            break;
        }
    if (!mask || output.size() >= maximum)
        return;
    for (std::uint32_t i = ring.count - 1U; i > 0; --i)
        if (mask & (1U << (i & 31U))) {
            emit(i);
            break;
        }
    if (!mask || output.size() >= maximum)
        return;
    for (std::uint32_t i = 0; i < ring.count; ++i)
        if ((mask & (1U << (i & 31U))) && (ring.at(i).header.flags & 0x20U)) {
            emit(i);
            return;
        }
}
}
void append_target_record_ticks(const client::CommandFrame& frame, void* target,
                                client::PlayerState& player, std::uint32_t maximum,
                                const RecordCandidateBindings& bindings,
                                std::vector<std::int32_t>& output) {
    const auto& ring = player.history;
    if (!ring.count)
        return;
    const auto entity_index = engine::invoke<std::int32_t>(static_cast<std::byte*>(target) + 8, 10);
    if (convar_integer(bindings.lag_compensation) == 0 ||
        !target_history_is_usable(player.native, ring, frame, std::uint32_t(entity_index),
                                  bindings.interval)) {
        output.push_back(ring.at(0).header.simulation_tick);
        return;
    }
    const auto window = candidate_window(frame, bindings);
    const auto raw_first = add(ceiling_tick(window.low), 1);
    const auto first = std::max(window.corrected, raw_first);
    const auto last = std::min(window.upper, sub(floor_tick(window.high), 1));
    std::uint32_t mask = 0;
    auto previous = player.native.cached_origin;
    for (std::uint32_t age = 0; age < ring.count; ++age) {
        const auto& record = ring.at(age).header;
        const auto& origin = record.origin;
        const float dx = origin[0] - previous[0], dy = origin[1] - previous[1],
                    dz = origin[2] - previous[2];
        if ((dy * dy + dx * dx) + dz * dz > 4096.0F) {
            if (!mask)
                mask = 1;
            break;
        }
        if (record.simulation_tick <= last) {
            if (record.simulation_tick < first) {
                break;
            }
            mask |= 1U << (age & 31U);
        }
        previous = origin;
    }
    // No synthetic future tick for firearms.
    if (!mask)
        return;
    if (frame.weapon_kind_124 == 0 || frame.weapon_id_d8 == 0x1f) {
        const lagcomp::LagRecordHeader* chosen = &ring.at(0).header;
        float best = std::numeric_limits<float>::max();
        for (std::uint32_t age = 0; age < ring.count; ++age)
            if (mask & (1U << (age & 31U))) {
                const auto& record = ring.at(age).header;
                const float dx = record.origin[0] - frame.origin_dc[0],
                            dy = record.origin[1] - frame.origin_dc[1];
                const float dz =
                    (record.collision_max_z * 0.5F + record.origin[2]) - frame.origin_dc[2];
                const float distance = (dy * dy + dx * dx) + dz * dz;
                if (distance < best) {
                    best = distance;
                    chosen = &record;
                }
            }
        output.push_back(chosen->simulation_tick);
        return;
    }
    append_masked_ticks(ring, mask, maximum, field<std::int32_t>(&player.native, 0x194), output);
}
std::vector<std::int32_t> collect_target_record_ticks(const client::CommandFrame& frame,
                                                      void* target, client::PlayerState& player,
                                                      std::uint32_t maximum,
                                                      const RecordCandidateBindings& bindings) {
    std::vector<std::int32_t> output;
    append_target_record_ticks(frame, target, player, maximum, bindings, output);
    return output;
}
} // namespace skeet::rage
