#pragma once

namespace skeet::rage {
// Reset at the start of a Rage command, then set by a successful scan or
// bounded defensive threat probe, including valid recorded positions.
// Independent of point admission, final hitchance and firing readiness.
void publish_rage_peek(bool can_peek) noexcept;
bool rage_peek() noexcept;
// Current command is eligible for a DT defensive-only probe.
void set_defensive_probe_enabled(bool enabled) noexcept;
bool defensive_probe_enabled() noexcept;
void set_prediction_wait_safe(bool safe) noexcept;
bool prediction_wait_safe() noexcept;
} // namespace skeet::rage
