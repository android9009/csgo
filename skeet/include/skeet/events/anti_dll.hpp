#pragma once
namespace skeet::events {
// Best-effort port of the supplied listener filter, not an anti-cheat guarantee.
void update_anti_dll(void* engine_client) noexcept;
void anti_dll_check_disconnect(void* engine_client) noexcept;
void shutdown_anti_dll() noexcept;
}
