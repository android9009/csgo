#include "Paths.h"
#include <cstdlib>
#include <iterator>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <KnownFolders.h>
#include <ShlObj.h>
#include <objbase.h>
#endif

namespace nl {
namespace {

std::filesystem::path PlatformDataRoot() {
#ifdef _WIN32
    PWSTR raw = nullptr;
    const HRESULT hr = SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &raw);
    std::filesystem::path base;
    if (SUCCEEDED(hr) && raw) base = raw;
    if (raw) CoTaskMemFree(raw);
    return base;
#else
    if (const char* xdg = std::getenv("XDG_DATA_HOME"); xdg && *xdg)
        return std::filesystem::path(xdg);
    if (const char* home = std::getenv("HOME"); home && *home)
        return std::filesystem::path(home) / ".local" / "share";
    return {};
#endif
}

} // namespace

std::filesystem::path LoaderRoot() {
#ifdef _WIN32
    wchar_t buffer[MAX_PATH * 2]{};
    const DWORD length = GetModuleFileNameW(nullptr, buffer, static_cast<DWORD>(std::size(buffer)));
    if (length == 0 || length >= std::size(buffer)) return {};
    std::filesystem::path exe(buffer, buffer + length);
    return exe.parent_path();
#else
    return std::filesystem::current_path();
#endif
}

std::filesystem::path TempRoot() {
#ifdef _WIN32
    wchar_t buffer[MAX_PATH * 2]{};
    const DWORD length = GetTempPathW(static_cast<DWORD>(std::size(buffer)), buffer);
    std::filesystem::path base;
    if (length > 0 && length < std::size(buffer)) base = std::filesystem::path(buffer, buffer + length);
    if (base.empty()) base = std::filesystem::temp_directory_path();
    base /= L"nl";
#else
    std::filesystem::path base;
    if (const char* tmp = std::getenv("TMPDIR"); tmp && *tmp)
        base = std::filesystem::path(tmp);
    else if (const char* tmp = std::getenv("TMP"); tmp && *tmp)
        base = std::filesystem::path(tmp);
    else
        base = "/tmp";
    base /= "nl";
#endif
    return base;
}

std::filesystem::path VersionsDir() {
    return TempRoot() / "versions";
}

std::filesystem::path StageDir() {
    return TempRoot() / "stage";
}

std::filesystem::path CloudDirPath() {
    return TempRoot() / "cloud";
}

std::filesystem::path LogPath() {
    return TempRoot() / "loader.log";
}

std::filesystem::path ManifestPath() {
    const std::filesystem::path root = LoaderRoot();
    if (root.empty()) return {};
    return root / "versions.json";
}

std::filesystem::path SkeetManifestPath() {
    const std::filesystem::path root = LoaderRoot();
    if (root.empty()) return {};
    return root / "skeet.json";
}

std::filesystem::path UserDataDir() {
    if (!UserDataDirOverride().empty()) return UserDataDirOverride();

    const std::filesystem::path base = PlatformDataRoot();
    const std::filesystem::path dir =
        base.empty() ? std::filesystem::path("NLLoader") : base / "NLLoader";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

} // namespace nl
