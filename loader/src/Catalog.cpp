#include "Catalog.h"
#include "Log.h"
#include "Targets.h"
#include <array>
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <nlohmann/json.hpp>
#include <sstream>

namespace nl::catalog {
namespace {

using json = nlohmann::json;

constexpr std::uintmax_t kMaxManifestBytes = 4u * 1024u * 1024u;

bool ParseTime(const json& node, const char* key, std::time_t& out) {
    if (!node.contains(key)) return false;
    const json& value = node[key];
    if (value.is_number_integer()) {
        out = static_cast<std::time_t>(value.get<long long>());
        return true;
    }
    if (value.is_string()) {
        // Accept "YYYY-MM-DD" without pulling in a date library: treat it as
        // UTC midnight. Anything else is reported as unparsable by returning
        // false so the caller can keep 0 (rendered as "—").
        const std::string text = value.get<std::string>();
        if (text.size() != 10 || text[4] != '-' || text[7] != '-') return false;
        std::tm tm{};
        tm.tm_year = std::atoi(text.substr(0, 4).c_str()) - 1900;
        tm.tm_mon = std::atoi(text.substr(5, 2).c_str()) - 1;
        tm.tm_mday = std::atoi(text.substr(8, 2).c_str());
        if (tm.tm_mon < 0 || tm.tm_mon > 11 || tm.tm_mday < 1 || tm.tm_mday > 31) return false;
#ifdef _WIN32
        out = _mkgmtime(&tm);
#else
        out = timegm(&tm);
#endif
        return out != static_cast<std::time_t>(-1);
    }
    return false;
}

std::string SanitizeId(std::string_view id) {
    std::string out;
    out.reserve(id.size());
    for (const char ch : id) {
        const bool ok = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                        (ch >= '0' && ch <= '9') || ch == '.' || ch == '-' || ch == '_';
        out.push_back(ok ? ch : '_');
    }
    return out;
}

} // namespace

bool ParseManifest(std::string_view jsonText, Catalog& out, std::string* error) {
    if (error) error->clear();

    json root;
    try {
        root = json::parse(jsonText.begin(), jsonText.end());
    } catch (const std::exception& e) {
        if (error) *error = std::string("versions.json is not valid JSON: ") + e.what();
        return false;
    }
    if (!root.is_object()) {
        if (error) *error = "versions.json must be a JSON object";
        return false;
    }
    if (!root.contains("versions") || !root["versions"].is_array()) {
        if (error) *error = "versions.json has no \"versions\" array";
        return false;
    }

    Catalog parsed;
    parsed.cheatId = root.value("cheat", std::string{});
    parsed.dllName = root.value("dll", out.dllName);
    if (parsed.dllName.empty()) parsed.dllName = "neverlose.dll";
    parsed.repo = root.value("repo", out.repo);
    parsed.defaultRef = root.value("default_ref", std::string{});
    parsed.manifestUrl = root.value("manifest_url", std::string{});

    for (const auto& node : root["versions"]) {
        if (!node.is_object()) continue;
        VersionEntry entry;
        entry.id = SanitizeId(node.value("id", std::string{}));
        if (entry.id.empty()) {
            Log("versions.json: skipping entry without id");
            continue;
        }
        entry.name = node.value("name", entry.id);
        entry.version = node.value("version", std::string{});
        entry.ref = node.value("ref", parsed.defaultRef);
        entry.path = node.value("path", std::string{});
        entry.sha256 = node.value("sha256", std::string{});
        entry.notes = node.value("notes", std::string{});
        ParseTime(node, "build_date", entry.buildDate);
        if (entry.buildDate == 0) ParseTime(node, "build", entry.buildDate);

        // A version is fetchable only when it names both a ref and a file. An
        // entry without them is still listed if a local build exists, so an
        // operator can see "installed but not published".
        entry.published = !entry.ref.empty() && !entry.path.empty();
        if (entry.sha256.size() != 64) entry.sha256.clear();

        const auto duplicate = std::find_if(parsed.versions.begin(), parsed.versions.end(),
                                            [&](const VersionEntry& v) { return v.id == entry.id; });
        if (duplicate != parsed.versions.end()) {
            Log("versions.json: duplicate id '{}' replaced by later entry", entry.id);
            *duplicate = std::move(entry);
        } else {
            parsed.versions.push_back(std::move(entry));
        }
    }

    if (parsed.versions.empty()) {
        if (error) *error = "versions.json lists no usable versions";
        return false;
    }

    std::sort(parsed.versions.begin(), parsed.versions.end(),
              [](const VersionEntry& a, const VersionEntry& b) {
                  if (a.buildDate != b.buildDate) return a.buildDate > b.buildDate;
                  return a.id < b.id;
              });

    // Keep whatever local-file state the caller already had.
    for (auto& entry : parsed.versions) {
        const auto old = std::find_if(out.versions.begin(), out.versions.end(),
                                      [&](const VersionEntry& v) { return v.id == entry.id; });
        if (old != out.versions.end() && old->Installed()) entry.localDll = old->localDll;
    }

    if (parsed.cheatId.empty()) parsed.cheatId = out.cheatId;
    out = std::move(parsed);
    return true;
}

bool LoadManifestFile(const std::filesystem::path& path, Catalog& out, std::string* error) {
    std::error_code ec;
    const std::uintmax_t size = std::filesystem::file_size(path, ec);
    if (ec) {
        if (error) *error = "cannot stat " + path.string() + ": " + ec.message();
        return false;
    }
    if (size > kMaxManifestBytes) {
        if (error) *error = path.string() + " is larger than the 4 MiB manifest cap";
        return false;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) {
        if (error) *error = "cannot open " + path.string();
        return false;
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return ParseManifest(buffer.str(), out, error);
}

void ScanLocalVersions(const std::filesystem::path& versionsDir, Catalog& out) {
    namespace fs = std::filesystem;

    std::error_code dirEc;
    if (!fs::is_directory(versionsDir, dirEc) || dirEc) {
        if (dirEc) Log("versions scan: {} is not usable: {}", versionsDir.string(), dirEc.message());
        return;
    }

    for (fs::directory_iterator it(versionsDir, dirEc), end; it != end; it.increment(dirEc)) {
        if (dirEc) {
            Log("versions scan of {} stopped: {}", versionsDir.string(), dirEc.message());
            break;
        }
        std::error_code entryEc;
        if (!it->is_directory(entryEc) || entryEc) continue;
        const fs::path dll = it->path() / out.dllName;
        std::error_code fileEc;
        if (!fs::is_regular_file(dll, fileEc) || fileEc) continue;

        const std::string id = it->path().filename().string();
        const auto known = std::find_if(out.versions.begin(), out.versions.end(),
                                        [&](const VersionEntry& v) { return v.id == id; });
        if (known != out.versions.end()) {
            known->localDll = dll;
            continue;
        }

        VersionEntry entry;
        entry.id = SanitizeId(id);
        entry.name = "Local";
        entry.version = id;
        entry.published = false;
        entry.localDll = dll;
        std::error_code timeEc;
        const auto stamp = fs::last_write_time(dll, timeEc);
        if (!timeEc) {
            const auto delta = stamp - fs::file_time_type::clock::now();
            const auto wall = std::chrono::system_clock::now() +
                              duration_cast<std::chrono::system_clock::duration>(delta);
            entry.buildDate = std::chrono::system_clock::to_time_t(wall);
        }
        out.versions.push_back(std::move(entry));
    }

    std::sort(out.versions.begin(), out.versions.end(),
              [](const VersionEntry& a, const VersionEntry& b) {
                  if (a.buildDate != b.buildDate) return a.buildDate > b.buildDate;
                  return a.id < b.id;
              });
}

std::string RawUrl(const Catalog& catalog, const VersionEntry& entry) {
    if (!entry.published) return {};
    std::string url = "https://github.com/" + catalog.repo + "/raw/" + entry.ref + "/" +
                      entry.path;
    return url;
}

std::wstring RawUrlWide(const Catalog& catalog, const VersionEntry& entry) {
    const std::string narrow = RawUrl(catalog, entry);
    std::wstring wide;
    wide.reserve(narrow.size());
    for (const char ch : narrow) wide.push_back(static_cast<wchar_t>(static_cast<unsigned char>(ch)));
    return wide;
}

void PopulateStore(const Catalog& catalog, data::CheatStore& store) {
    // Manifests written before the loader could inject more than one cheat carry
    // no id; they describe the CS:GO build, which the store keeps calling "csgo".
    const std::string productId = catalog.cheatId.empty() ? "csgo" : catalog.cheatId;
    data::CheatInfo* product = store.Find(productId);
    if (!product) {
        data::CheatInfo created;
        created.id = productId;
        created.name = productId == "csgo" ? "Counter-Strike: Global Offensive" : productId;
        store.items.push_back(std::move(created));
        product = &store.items.back();
    }

    if (catalog.versions.empty()) {
        // No catalog (missing, unparsable, unreachable): keep the branch list
        // the store already has instead of turning the card into "Branch: ?".
        Log("Catalog has no versions; keeping the store's own branches");
        return;
    }

    // Persisted selection before the branch list is replaced.
    const std::string previousSelection = product->selectedBranch;
    std::vector<std::pair<std::string, std::time_t>> previousLaunches;
    previousLaunches.reserve(product->branches.size());
    for (const auto& branch : product->branches)
        previousLaunches.emplace_back(branch.id, branch.lastLaunch);

    if (product->name.empty())
        product->name = productId == "csgo" ? "Counter-Strike: Global Offensive" : productId;
    product->lifetime = true;
    product->license = 0;
    product->branches.clear();

    for (const auto& version : catalog.versions) {
        data::BranchInfo branch;
        branch.id = version.id;
        branch.name = version.name;
        branch.version = version.version;
        branch.buildDate = version.buildDate;
        for (const auto& [id, lastLaunch] : previousLaunches) {
            if (id == version.id) {
                branch.lastLaunch = lastLaunch;
                break;
            }
        }
        if (!version.notes.empty()) {
            data::ChangelogEntry note;
            note.date = version.buildDate;
            note.text = version.notes;
            branch.changelogs.push_back(std::move(note));
        }
        product->branches.push_back(std::move(branch));
    }

    const auto matches = [&](const std::string& id) {
        return std::any_of(product->branches.begin(), product->branches.end(),
                           [&](const data::BranchInfo& b) { return b.id == id; });
    };

    if (!previousSelection.empty() && matches(previousSelection)) {
        product->selectedBranch = previousSelection;
    } else {
        const auto installed = std::find_if(catalog.versions.begin(), catalog.versions.end(),
                                            [](const VersionEntry& v) { return v.Installed(); });
        if (installed != catalog.versions.end()) {
            product->selectedBranch = installed->id;
        } else if (!product->branches.empty()) {
            product->selectedBranch = product->branches.front().id;
        } else {
            product->selectedBranch.clear();
        }
    }
}

Catalog& For(std::string_view cheatId) {
    static std::array<Catalog, static_cast<std::size_t>(targets::kTargetCount)> catalogs = [] {
        std::array<Catalog, static_cast<std::size_t>(targets::kTargetCount)> out{};
        for (int i = 0; i < targets::kTargetCount; ++i) {
            const targets::TargetInfo& target = targets::kTargets[i];
            Catalog& catalog = out[static_cast<std::size_t>(i)];
            catalog.cheatId = target.id;
            catalog.dllName = target.dllName;
            catalog.repo = target.repo;
        }
        return out;
    }();
    for (std::size_t i = 0; i < catalogs.size(); ++i) {
        if (cheatId == catalogs[i].cheatId) return catalogs[i];
    }
    return catalogs[0];
}

} // namespace nl::catalog
