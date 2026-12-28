#pragma once

// Short commit the injector was built from. Set by CMake (NL_BUILD_ID); "dev"
// only shows up in a local build that was not configured from a checkout.
#ifndef NL_BUILD_ID
#define NL_BUILD_ID "dev"
#endif

namespace nl {

inline constexpr const char* kBuildId = NL_BUILD_ID;

} // namespace nl
