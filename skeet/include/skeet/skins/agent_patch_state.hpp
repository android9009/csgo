#pragma once
#include <array>
#include <cstdint>
namespace skeet::skins {
// Value-only ownership, keyed by the player's serialised handle. Never retain
// a pointer to an entity across updates or map changes.
struct AgentPatchState {
    std::uint32_t handle = 0xffffffffu;
    bool owned = false;
    std::array<std::uint32_t, 3> original{}, written{};
    void apply(std::uint32_t current_handle, std::array<std::uint32_t, 3>& current,
               const std::array<std::uint32_t, 3>* desired) noexcept {
        if (handle != current_handle) { handle = current_handle; owned = false; }
        if (!desired) {
            if (owned) for (std::size_t i = 0; i < current.size(); ++i)
                if (current[i] == written[i]) current[i] = original[i];
            owned = false;
            return;
        }
        for (std::size_t i = 0; i < current.size(); ++i) {
            if (!owned || current[i] != written[i]) original[i] = current[i];
            current[i] = (*desired)[i];
        }
        written = *desired;
        owned = true;
    }
};
}
