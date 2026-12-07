#pragma once
#include <cstdint>
#include <cstddef>
#include <span>

namespace skeet::client {
class NativeStartupSources;

// The dispatch recipe retains all 57 native slots, but the knife and Zeus
// slots are no-ops and do not add lifecycle owners to the primary registry.
inline constexpr std::size_t runtime_factory_slot_count = 57;
inline constexpr std::size_t removed_melee_owner_count = 2;
inline constexpr std::size_t expected_runtime_owner_count =
    runtime_factory_slot_count - removed_melee_owner_count;

// Source identifiers in the constructor order observed in the working client.
// These integers are never converted into executable addresses.
std::span<const std::uint32_t, runtime_factory_slot_count> runtime_owner_initializers() noexcept;
void preflight_runtime_owner_initialization(const NativeStartupSources&);
void initialize_runtime_owners(const NativeStartupSources& sources);
}
