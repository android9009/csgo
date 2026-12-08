#include "skeet/rage/peek_state.hpp"
#include <atomic>

namespace skeet::rage {
namespace {
// Один писатель (обработка команды) и один читатель (пакеты) — достаточно
// relaxed: важен только сам факт на текущем тике.
std::atomic<bool> g_can_peek{false};
std::atomic<bool> g_probe_enabled{false};
std::atomic<bool> g_wait_safe{false};
} // namespace
void publish_rage_peek(bool can_peek) noexcept {
    g_can_peek.store(can_peek, std::memory_order_relaxed);
}
void set_defensive_probe_enabled(bool enabled) noexcept {
    g_probe_enabled.store(enabled, std::memory_order_relaxed);
}
bool defensive_probe_enabled() noexcept {
    return g_probe_enabled.load(std::memory_order_relaxed);
}
void set_prediction_wait_safe(bool safe) noexcept { g_wait_safe.store(safe, std::memory_order_relaxed); }
bool prediction_wait_safe() noexcept { return g_wait_safe.load(std::memory_order_relaxed); }
bool rage_peek() noexcept {
    return g_can_peek.load(std::memory_order_relaxed);
}
} // namespace skeet::rage
