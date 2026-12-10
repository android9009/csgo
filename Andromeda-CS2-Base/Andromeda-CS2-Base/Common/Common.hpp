#pragma once

#include <Windows.h>
#include <cstdint>
#include <atomic>

#include "DevLog.hpp"

// Init gate: hooks must pass calls through to the originals until the cheat
// finished initialization (see CDllLauncher::StartCheatTheard). Protects
// early injection from touching half-resolved SDK state.
auto IsCheatReady() -> bool;
auto SetCheatReady() -> void;
