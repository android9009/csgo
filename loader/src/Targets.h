#pragma once
#include <cstddef>
#include <string_view>

namespace nl::targets {

// One injectable cheat. Both of them go into csgo.exe, so the game side is
// shared; what differs is the dll name, the catalog the build comes from, and
// whether the cheat keeps its own folder inside the game (only neverlose writes
// <game>\nl), which decides if the loader leaves a provenance breadcrumb there.
struct TargetInfo {
    const char* id;        // store product id and catalog key, stable on disk
    const char* name;      // card title and modal heading
    const char* tagline;   // short subtitle under the title
    const char* dllName;   // file name in the cache, in the repo and next to the loader
    const char* repo;      // github repo that publishes this build
    bool gameFolder;       // writes <game>\nl\loader.txt before injecting
    bool movingRef;        // catalog ref is a branch, so the compiled hashes can go stale
    bool waitForMenu;      // blocks until the game sits in its main menu (gamesense gate)
};

inline constexpr TargetInfo kTargets[] = {
    {"neverlose", "Neverlose", "CS:GO", "neverlose.dll", "android9009/csgo", true, true, false},
    // gamesense refuses to be injected into a game that is still loading, so the
    // loader waits for the main menu exactly like skeet-loader.exe does.
    {"skeet", "Skeet", "CS:GO", "skeet.dll", "android9009/csgo", false, false, true},
};

inline constexpr int kTargetCount = static_cast<int>(sizeof(kTargets) / sizeof(kTargets[0]));

inline const TargetInfo& Default() { return kTargets[0]; }

inline const TargetInfo* Find(std::string_view id) {
    for (const TargetInfo& target : kTargets) {
        if (id == target.id) return &target;
    }
    return nullptr;
}

inline const TargetInfo& At(int index) {
    return index >= 0 && index < kTargetCount ? kTargets[index] : Default();
}

} // namespace nl::targets
