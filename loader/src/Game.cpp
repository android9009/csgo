#include "Game.h"
#include "Log.h"
#include "Net.h"
#include "Paths.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <TlHelp32.h>
#endif

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <thread>

namespace nl::game {
namespace {

constexpr const wchar_t* kGameFolder = L"Counter-Strike Global Offensive";
constexpr const wchar_t* kGameExe = L"csgo.exe";
constexpr const char* kAppId = "730";

std::string LowerAscii(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return text;
}

bool HasGameExe(const std::filesystem::path& dir) {
    std::error_code ec;
    return std::filesystem::is_regular_file(dir / kGameExe, ec);
}

Install MakeInstall(std::filesystem::path dir, std::string source) {
    Install install;
    install.dir = std::move(dir);
    install.exe = install.dir / kGameExe;
    install.source = std::move(source);
    return install;
}

#ifdef _WIN32
std::filesystem::path ReadRegistryString(HKEY root, const wchar_t* subkey, const wchar_t* value) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, subkey, 0, KEY_READ | KEY_WOW64_32KEY, &key) != ERROR_SUCCESS)
        return {};
    std::wstring buffer(MAX_PATH * 2, L'\0');
    DWORD type = 0;
    DWORD size = static_cast<DWORD>(buffer.size() * sizeof(wchar_t));
    const LONG status =
        RegQueryValueExW(key, value, nullptr, &type, reinterpret_cast<LPBYTE>(buffer.data()), &size);
    RegCloseKey(key);
    if (status != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ)) return {};
    buffer.resize(size / sizeof(wchar_t));
    while (!buffer.empty() && buffer.back() == L'\0') buffer.pop_back();
    return std::filesystem::path(buffer);
}

// Pulls every "path" value out of libraryfolders.vdf without pretending to be a
// full VDF parser; Steam writes one library per block and the key is stable.
std::vector<std::filesystem::path> ParseLibraryFolders(const std::filesystem::path& steamRoot) {
    std::vector<std::filesystem::path> libraries;
    std::ifstream in(steamRoot / "steamapps" / "libraryfolders.vdf");
    if (!in.is_open()) return libraries;

    std::stringstream buffer;
    buffer << in.rdbuf();
    const std::string text = buffer.str();

    std::size_t pos = 0;
    while ((pos = text.find("\"path\"", pos)) != std::string::npos) {
        pos += 6;
        const std::size_t open = text.find('"', pos);
        if (open == std::string::npos) break;
        const std::size_t close = text.find('"', open + 1);
        if (close == std::string::npos) break;
        std::string raw = text.substr(open + 1, close - open - 1);
        std::string unescaped;
        unescaped.reserve(raw.size());
        for (std::size_t i = 0; i < raw.size(); ++i) {
            if (raw[i] == '\\' && i + 1 < raw.size()) {
                unescaped.push_back(raw[++i]);
            } else {
                unescaped.push_back(raw[i]);
            }
        }
        libraries.emplace_back(net::Widen(unescaped));
        pos = close + 1;
    }
    return libraries;
}

std::vector<std::filesystem::path> SteamRoots() {
    std::vector<std::filesystem::path> roots;
    const auto push = [&](const std::filesystem::path& path) {
        if (path.empty()) return;
        if (std::find(roots.begin(), roots.end(), path) != roots.end()) return;
        roots.push_back(path);
    };

    push(ReadRegistryString(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath"));
    push(ReadRegistryString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\Valve\\Steam",
                            L"InstallPath"));
    push(ReadRegistryString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Valve\\Steam", L"InstallPath"));
    push(L"C:\\Program Files (x86)\\Steam");

    // Every "path" in libraryfolders.vdf is an additional library that can hold
    // steamapps\common; the Steam root itself is one too.
    const std::vector<std::filesystem::path> discovered = roots;
    for (const auto& root : discovered) {
        for (const auto& library : ParseLibraryFolders(root)) push(library);
    }
    return roots;
}

#endif // _WIN32

} // namespace

Install FindCsgo() {
    namespace fs = std::filesystem;

#ifdef _WIN32
    // _dupenv_s instead of getenv: the loader is built with /WX and MSVC treats
    // the deprecated CRT call as an error.
    char* overrideDir = nullptr;
    std::size_t overrideSize = 0;
    if (_dupenv_s(&overrideDir, &overrideSize, "NL_GAME_DIR") == 0 && overrideDir) {
        const fs::path dir = net::Widen(overrideDir);
        free(overrideDir);
        if (HasGameExe(dir)) return MakeInstall(dir, "NL_GAME_DIR");
    }

    for (const auto& library : SteamRoots()) {
        const fs::path common = library / "steamapps" / "common";
        const fs::path direct = common / kGameFolder;
        if (HasGameExe(direct)) return MakeInstall(direct, "steam library " + library.string());

        std::error_code ec;
        if (!fs::is_directory(common, ec) || ec) continue;
        for (const auto& entry : fs::directory_iterator(common, ec)) {
            if (ec) break;
            if (!entry.is_directory()) continue;
            const std::string name = LowerAscii(entry.path().filename().string());
            if (name.find("counter-strike global") == std::string::npos) continue;
            if (HasGameExe(entry.path()))
                return MakeInstall(entry.path(), "steam library " + library.string());
        }
    }
#else
    (void)kGameFolder;
    (void)kGameExe;
#endif

    Log("CS:GO install not found (checked NL_GAME_DIR, Steam libraries and the default path)");
    return {};
}

std::filesystem::path CloudDir(const Install& install) {
    (void)install;
    return nl::CloudDirPath();
}

void RemoveGameCloudDir(const Install& install) {
    if (!install.Valid()) return;
    const std::filesystem::path legacy = install.dir / L"nl";
    std::error_code ec;
    if (!std::filesystem::exists(legacy, ec)) return;
    const std::uintmax_t removed = std::filesystem::remove_all(legacy, ec);
    if (ec)
        Log("Could not fully remove the old game cloud folder {}: {}", legacy.string(),
            ec.message());
    else
        Log("Removed the old game cloud folder {} ({} entries); storage now lives in temp",
            legacy.string(), removed);
}

void RemoveWhenProcessExits(unsigned long pid, std::filesystem::path staged) {
    if (staged.empty()) return;
#ifdef _WIN32
    std::thread([pid, staged] {
        if (pid != 0) {
            const HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, pid);
            if (process) {
                WaitForSingleObject(process, INFINITE);
                CloseHandle(process);
            }
        }
        std::error_code ec;
        for (int attempt = 0; attempt < 20; ++attempt) {
            std::filesystem::remove(staged, ec);
            if (!std::filesystem::exists(staged, ec)) {
                Log("Removed the staged dll after the game exited: {}", staged.string());
                return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
        }
        // Still mapped by a process we do not own: let the next boot clean it.
        if (!MoveFileExW(staged.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT))
            Log("Could not schedule {} for deletion (error {})", staged.string(),
                GetLastError());
    }).detach();
#else
    (void)pid;
    std::error_code ec;
    std::filesystem::remove(staged, ec);
#endif
}

unsigned long FindProcessId(std::wstring_view exeName) {
#ifdef _WIN32
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return 0;

    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    unsigned long pid = 0;
    for (BOOL ok = Process32FirstW(snapshot, &entry); ok; ok = Process32NextW(snapshot, &entry)) {
        if (_wcsicmp(entry.szExeFile, std::wstring(exeName).c_str()) == 0) {
            pid = entry.th32ProcessID;
            break;
        }
    }
    CloseHandle(snapshot);
    return pid;
#else
    (void)exeName;
    return 0;
#endif
}

LaunchResult LaunchCsgo(const Install& install) {
    LaunchResult result;
#ifdef _WIN32
    if (!install.Valid()) {
        result.error = "the CS:GO folder is unknown";
        return result;
    }

    {
        std::ofstream appId(install.dir / L"steam_appid.txt", std::ios::trunc);
        if (appId.is_open()) appId << kAppId << '\n';
    }

    // Inherited by csgo.exe: the DLL reads NL_CLOUD_PATH before looking for the
    // game folder, so its storage never lands inside the install directory.
    const std::filesystem::path cloud = CloudDir(install);
    std::error_code cloudEc;
    std::filesystem::create_directories(cloud, cloudEc);
    if (!cloud.empty())
        SetEnvironmentVariableW(L"NL_CLOUD_PATH", cloud.c_str());

    std::wstring command = L"\"" + install.exe.wstring() + L"\" -steam -insecure";
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};

    if (!CreateProcessW(install.exe.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr,
                        install.dir.c_str(), &startup, &process)) {
        result.error = "CreateProcessW(csgo.exe) failed: " + net::ErrorText(GetLastError());
        return result;
    }

    result.ok = true;
    result.pid = process.dwProcessId;
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return result;
#else
    (void)install;
    result.error = "game launching is only implemented for Windows";
    return result;
#endif
}

void CleanupLaunchFiles(const Install& install) {
    if (!install.Valid()) return;
    std::error_code ec;
    std::filesystem::remove(install.dir / L"steam_appid.txt", ec);
}

} // namespace nl::game
