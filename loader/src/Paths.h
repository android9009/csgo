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

// Scratch root: %TEMP%\nl on Windows ($TMPDIR/nl elsewhere). Everything the
// loader writes at runtime lives here — staged builds, the dll that is actually
// injected, the game's cloud folder and the single log file — so no files are
// left next to injector.exe or inside the game directory.
[[nodiscard]] std::filesystem::path TempRoot();

// <temp>\versions — cached builds, one folder per cheat and id: versions/<cheat>/<id>/<dll>.
[[nodiscard]] std::filesystem::path VersionsDir();

// <temp>\stage — copies of the dll handed to the game, deleted once it exits.
[[nodiscard]] std::filesystem::path StageDir();

// <temp>\cloud — NL_CLOUD_PATH handed to the game: state.json, settings.json,
// server.log.
[[nodiscard]] std::filesystem::path CloudDirPath();

// <temp>\loader.log — one file per run, truncated when the loader starts.
[[nodiscard]] std::filesystem::path LogPath();

// <loader root>\versions.json — the neverlose catalog shipped next to the loader.
[[nodiscard]] std::filesystem::path ManifestPath();

// <loader root>\skeet.json — the gamesense (skeet) catalog next to the loader.
[[nodiscard]] std::filesystem::path SkeetManifestPath();

[[nodiscard]] inline std::filesystem::path UserCheatsPath() {
    return UserDataDir() / "cheats.json";
}

} // namespace nl
