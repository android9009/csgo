#pragma once
#include <filesystem>
#include <utility>

namespace nl {

inline std::filesystem::path& UserDataDirOverride() {
    static std::filesystem::path testOverride;
    return testOverride;
}

inline void SetUserDataDirOverride(std::filesystem::path path) {
    UserDataDirOverride() = std::move(path);
}

[[nodiscard]] std::filesystem::path UserDataDir();

// Folder that holds injector.exe. Empty on platforms without an executable path.
[[nodiscard]] std::filesystem::path LoaderRoot();

// <loader root>\versions — one folder per build, each with neverlose.dll.
[[nodiscard]] std::filesystem::path VersionsDir();

// <loader root>\versions.json — the catalog shipped next to the loader.
[[nodiscard]] std::filesystem::path ManifestPath();

[[nodiscard]] inline std::filesystem::path UserCheatsPath() {
    return UserDataDir() / "cheats.json";
}

} // namespace nl
