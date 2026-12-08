#pragma once
#include "skeet/rage/scanning.hpp"
#include "skeet/client/command_frame.hpp"
#include "skeet/rage/record_candidates.hpp"
#include "skeet/movement/collision.hpp"
namespace skeet::rage {
// Separate, bounded threat probe; it does not submit records or alter Rage's
// record-selection / defensive guard used for actual shots.
void probe_defensive_peek(const client::CommandFrame&, const ScanContext&,
                          const RecordCandidateBindings&, int maximum_clients,
                          MovementCollisionEngine&, std::uint8_t* trace_flag);
}
