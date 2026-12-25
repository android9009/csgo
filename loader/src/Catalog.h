#pragma once
#include <ctime>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "Cheats.h"

namespace nl::catalog {

// One downloadable cheat build. Ids are stable across launches because the
// loader persists selection and last-launch times against them.
struct VersionEntry {
    std::string id;       // folder name under versions/ and stable key
    std::string name;     // display label, e.g. "Release"
    std::string version;  // display version, e.g. "1.3.0"; may be empty
    std::string ref;      // git branch/tag/commit inside the catalog repo
    std::string path;     // file path inside that ref
    std::string sha256;   // lowercase hex; empty means "not published for verification"
    std::string notes;    // free-form, shown in the changelog area
    std::time_t buildDate = 0;
    bool published = true;             // ref+path known -> can be fetched
    std::filesystem::path localDll;    // versions/<id>/neverlose.dll when present

    [[nodiscard]] bool Installed() const { return !localDll.empty(); }
    [[nodiscard]] std::string Label() const {
        if (version.empty()) return name;
        return name + " v" + version;
    }
};

struct Catalog {
    std::string repo = "android9009/csgo";
    std::string defaultRef;
    std::string manifestUrl;
    std::vector<VersionEntry> versions;
    std::string source;  // where the list came from, shown in the UI/log
    std::string warning; // non-fatal problem, e.g. remote refresh failed
};

// Parses the versions.json manifest. Unknown fields are ignored; a malformed
// entry is reported through `error` and skipped.
[[nodiscard]] bool ParseManifest(std::string_view jsonText, Catalog& out, std::string* error);
[[nodiscard]] bool LoadManifestFile(const std::filesystem::path& path, Catalog& out,
                                    std::string* error);

// Marks entries that already have versions/<id>/neverlose.dll on disk and adds
// folder-only versions that the manifest does not list.
void ScanLocalVersions(const std::filesystem::path& versionsDir, Catalog& out);

// https://github.com/<repo>/raw/<ref>/<path> — ASCII only, so the wide form is
// a plain widening and safe to hand to WinHTTP.
[[nodiscard]] std::string RawUrl(const Catalog& catalog, const VersionEntry& entry);
[[nodiscard]] std::wstring RawUrlWide(const Catalog& catalog, const VersionEntry& entry);

// Replaces the branch list of the "csgo" product with the catalog versions,
// preserving persisted selection and last-launch times by version id.
void PopulateStore(const Catalog& catalog, data::CheatStore& store);

// Fetches the manifest over HTTPS on a worker thread and stashes the parsed
// result. Nothing is applied to shared state off the UI thread.
void StartRemoteRefresh(std::wstring url, std::filesystem::path versionsDir);

// Moves a finished refresh into `target` on the UI thread. Returns true once per
// refresh; `message` describes success or the reason it was skipped/failed.
[[nodiscard]] bool ApplyRemoteRefresh(Catalog& target, std::string& message);

// Joins the refresh worker. Call from the app shutdown path.
void WaitForRemoteRefresh();

// Process-wide catalog used by the UI and the launch pipeline.
Catalog& Active();

} // namespace nl::catalog
