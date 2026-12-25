#pragma once
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace nl::game {

struct Install {
    std::filesystem::path dir;   // ...\steamapps\common\Counter-Strike Global Offensive
    std::filesystem::path exe;   // ...\csgo.exe
    std::string source;          // how it was found, shown in the loader log

    [[nodiscard]] bool Valid() const { return !dir.empty(); }
};

// Resolution order: NL_GAME_DIR, Steam library folders from the registry
// (HKCU SteamPath + HKLM InstallPath, then every library in libraryfolders.vdf),
// then a scan of <library>\steamapps\common, then the usual default install path.
[[nodiscard]] Install FindCsgo();

// %TEMP%\nl\cloud — handed to the game as NL_CLOUD_PATH, so the DLL keeps
// state.json/settings.json/server.log in temp instead of the game folder.
[[nodiscard]] std::filesystem::path CloudDir(const Install& install);

// Deletes a leftover <install>\nl from older builds. Only call it while the
// game is not running; failures are ignored.
void RemoveGameCloudDir(const Install& install);

// Waits for pid to exit on a background thread, then deletes the staged copy of
// the dll. Falls back to a delete-at-reboot when the file is still mapped.
void RemoveWhenProcessExits(unsigned long pid, std::filesystem::path staged);

// 0 when the process is not running.
[[nodiscard]] unsigned long FindProcessId(std::wstring_view exeName);

struct LaunchResult {
    bool ok = false;
    unsigned long pid = 0;
    std::string error;
};

// Writes steam_appid.txt (730) and starts csgo.exe with -steam -insecure.
// The game needs Steam running; that is checked by the caller.
[[nodiscard]] LaunchResult LaunchCsgo(const Install& install);

// Removes the steam_appid.txt helper written by LaunchCsgo.
void CleanupLaunchFiles(const Install& install);

} // namespace nl::game
