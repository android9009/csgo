#pragma once
#include "skeet/rage/command_owner.hpp"
namespace skeet::rage {
struct LocalChanceForecast { bool ready = false; float chance = 0.0f; };
// One movement tick, using the existing accuracy samples and the same record.
// No future target position or speculative weapon accuracy is invented.
LocalChanceForecast predict_next_local_chance(CommandOwner&, client::CommandFrame&, void* player,
                                               const client::Command&, const TargetCandidate&,
                                               const AcquisitionEvaluation&,
                                               const lagcomp::HistoryTickTiming&);
}
