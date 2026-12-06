#include "skeet/rage/spread_miss_log.hpp"
#include "skeet/rage/settings.hpp"
#include "skeet/misc/logs.hpp"

namespace skeet::rage {
void log_spread_miss(const ShotLogSettings& settings, misc::NormalLog& output) {
    // Консольный лог промахов из-за спреда тоже убран.
    (void)settings;
    (void)output;
}
}
