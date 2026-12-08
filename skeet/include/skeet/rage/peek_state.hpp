#pragma once

namespace skeet::rage {
// Reset at the start of a Rage command, then set by a successful existing
// penetration trace to a point on the selected current or historical record.
// Independent of point admission, final hitchance and firing readiness.
void publish_rage_peek(bool can_peek) noexcept;
bool rage_peek() noexcept;
} // namespace skeet::rage
