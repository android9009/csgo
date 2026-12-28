#include <Windows.h>

#include "Launch.h"
#include "Game.h"
#include "Inject.h"
#include "Log.h"
#include "MenuGate.h"
#include "Net.h"
#include "Paths.h"
#include "Sha256.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <memory>
#include <mutex>
#include <thread>

namespace nl::launch {
namespace {

std::mutex g_mutex;
Snapshot g_snapshot;
std::thread g_worker;
std::shared_ptr<net::Progress> g_progress;
std::atomic<bool> g_running{false};

struct Job {
    catalog::VersionEntry entry;
    const targets::TargetInfo* target = &targets::Default();
    std::wstring url;
    std::filesystem::path versionsDir;  // <temp>\nl\versions\<cheat>
};

// GitHub serves raw/<branch>/<path> through a cache keyed by the URL, so the
// same link can hand back the previous build for minutes after a publish. Both
// the manifest and the dll therefore get a nonce that changes with every run.
std::wstring CacheBusted(const std::wstring& url, std::wstring_view tag) {
    if (url.empty()) return url;
    std::wstring out = url;
    out += out.find(L'?') == std::wstring::npos ? L'?' : L'&';
    out.append(tag);
    return out;
}

std::wstring ShortSha(const std::string& sha) {
    return net::Widen(sha.size() > 12 ? sha.substr(0, 12) : sha);
}

// Re-reads the published manifest on the worker thread so a build published
// while the loader was open is picked up instead of the one cached at startup.
// Only the job's own copy is touched, never the shared catalog.
void RefreshJobEntry(Job& job) {
    const catalog::Catalog& active = catalog::For(job.target->id);
    if (active.manifestUrl.empty()) return;

    const std::wstring manifestUrl =
        CacheBusted(net::Widen(active.manifestUrl), L"t=" + std::to_wstring(GetTickCount64()));
    const net::TextResult text = net::GetText(manifestUrl, 4u * 1024u * 1024u);
    if (!text.ok) {
        Log("Manifest refresh failed ({}); using the catalog loaded at startup", text.error);
        return;
    }

    catalog::Catalog fresh;
    std::string parseError;
    if (!catalog::ParseManifest(text.body, fresh, &parseError)) {
        Log("Manifest refresh rejected ({}); using the catalog loaded at startup", parseError);
        return;
    }
    if (fresh.repo.empty()) fresh.repo = active.repo;

    for (const auto& candidate : fresh.versions) {
        if (candidate.id != job.entry.id) continue;
        if (!job.entry.sha256.empty() && candidate.sha256 != job.entry.sha256) {
            Log("Catalog moved for '{}': {} -> {}", candidate.id, net::Narrow(ShortSha(job.entry.sha256)),
                net::Narrow(ShortSha(candidate.sha256)));
        }
        job.entry = candidate;
        if (job.entry.published)
            job.url = catalog::RawUrlWide(fresh, job.entry);
        else
            job.url.clear();
        return;
    }
    Log("Refreshed catalog has no entry for '{}'", job.entry.id);
}

void SetStatus(Stage stage, float progress, std::string status, std::string detail = {}) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_snapshot.stage = stage;
    g_snapshot.progress = progress;
    g_snapshot.status = std::move(status);
    if (!detail.empty()) g_snapshot.detail = std::move(detail);
}

void Fail(std::string status, std::string detail) {
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_snapshot.stage = Stage::Failed;
        g_snapshot.progress = 1.f;
        g_snapshot.status = status;
        g_snapshot.detail = std::move(detail);
        g_snapshot.finished = true;
        g_snapshot.running = false;
        g_snapshot.ok = false;
    }
    Log("Launch failed: {}", status);
}

void Succeed(std::string status, std::string detail, std::filesystem::path dll) {
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_snapshot.stage = Stage::Done;
        g_snapshot.progress = 1.f;
        g_snapshot.status = std::move(status);
        g_snapshot.detail = std::move(detail);
        g_snapshot.dll = std::move(dll);
        g_snapshot.finished = true;
        g_snapshot.running = false;
        g_snapshot.ok = true;
    }
    Log("Launch finished");
}

std::string FormatMegabytes(std::uint64_t bytes) {
    const double mb = static_cast<double>(bytes) / (1024.0 * 1024.0);
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.1f MB", mb);
    return buffer;
}

bool HashFile(const std::filesystem::path& path, std::array<std::uint8_t, 32>& digest,
              std::string& error) {
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) {
        error = "cannot open " + path.string() + " for hashing";
        return false;
    }
    crypto::Sha256 sha;
    std::array<char, 64 * 1024> buffer{};
    while (in.good()) {
        in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const std::streamsize read = in.gcount();
        if (read > 0) sha.Update(buffer.data(), static_cast<std::size_t>(read));
    }
    if (!in.eof() && in.fail()) {
        error = "failed while reading " + path.string();
        return false;
    }
    digest = sha.Final();
    return true;
}

// Leaves a breadcrumb inside the game's nl folder: which build ran, from where,
// and when. Also proves the loader can write there before the DLL tries to.
bool WriteProvenance(const std::filesystem::path& cloudDir, const std::string& text) {
    std::error_code ec;
    std::filesystem::create_directories(cloudDir, ec);
    if (ec) return false;
    std::ofstream out(cloudDir / "loader.txt", std::ios::trunc);
    if (!out.is_open()) return false;
    out << text;
    return out.good();
}

// The game maps the dll from %TEMP%\nl\stage\<pid>, never from the cache and
// never from the loader folder; the copy is deleted once csgo.exe exits, so
// nothing stays on disk holding a usable cheat image.
//
// The file keeps its published name (skeet.dll, neverlose.dll): gamesense locates
// its own module by name and refuses to initialise ("common-controls exports")
// when it is mapped from a renamed copy. The pid folder keeps two runs apart.
std::filesystem::path StageDll(const std::filesystem::path& dll, const std::string& dllName,
                               unsigned long pid) {
    if (!std::filesystem::is_regular_file(dll)) return {};
    const std::filesystem::path dir = nl::StageDir() / std::to_string(pid);
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec) {
        Log("Could not create the staging folder {}: {}", dir.string(), ec.message());
        return {};
    }
    std::filesystem::path target = dir / dllName;
    std::filesystem::remove(target, ec);
    ec.clear();
    std::filesystem::copy_file(dll, target, std::filesystem::copy_options::overwrite_existing, ec);
    if (ec) {
        Log("Could not stage the dll in temp: {}", ec.message());
        return {};
    }
    return target;
}

std::string Timestamp() {
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &now);
#else
    localtime_r(&now, &tm);
#endif
    char buffer[32];
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M:%S", &tm);
    return buffer;
}

void Run(Job job) {
    // Fresh manifest first: the shared catalog may predate the last publish.
    RefreshJobEntry(job);

    const catalog::VersionEntry& entry = job.entry;

    // A previous session may have died before its watcher removed the copy.
    {
        std::error_code stageEc;
        std::filesystem::remove_all(nl::StageDir(), stageEc);
    }

    SetStatus(Stage::Prepare, 0.04f, "Preparing " + entry.Label());

    // Resolution order, best first: the path the catalog scanned, the temp
    // cache, then builds shipped with the loader. A candidate is only used when
    // its hash matches the published one, so a leftover file can never reach the
    // game; files that do not match are left where they are.
    const char* const dllName = job.target->dllName;
    const std::filesystem::path cacheDll = job.versionsDir / entry.id / dllName;
    const std::filesystem::path root = LoaderRoot();
    const std::array<std::filesystem::path, 5> candidates{
        entry.localDll,
        cacheDll,
        root / dllName,
        root / "versions" / entry.id / dllName,
        root / "versions" / job.target->id / dllName,
    };

    std::filesystem::path localDll;
    for (const std::filesystem::path& candidate : candidates) {
        if (candidate.empty()) continue;
        std::error_code candidateEc;
        if (!std::filesystem::is_regular_file(candidate, candidateEc) || candidateEc) continue;
        if (entry.sha256.empty()) {
            localDll = candidate;
            Log("Using the unverified dll at {}", localDll.string());
            break;
        }
        std::array<std::uint8_t, 32> digest{};
        std::string hashError;
        if (!HashFile(candidate, digest, hashError)) continue;
        if (!crypto::MatchesHex(digest, entry.sha256)) {
            Log("Ignoring {}: it is not the published build, the file stays untouched",
                candidate.string());
            continue;
        }
        localDll = candidate;
        Log("Using the dll at {}", localDll.string());
        break;
    }

    std::error_code ec;
    bool downloadedNow = false;

    if (localDll.empty()) {
        if (job.url.empty()) {
            Fail("no published build for " + entry.Label(),
                 std::string("the ") + job.target->id + " catalog gives no ref/path for '" +
                     entry.id + "', and " + cacheDll.string() +
                     " does not exist. Publish it or drop the DLL there.");
            return;
        }

        // An outdated build in the temp cache is replaced by the published one;
        // copies the user placed himself are never deleted, only ignored above.
        std::error_code staleEc;
        if (!entry.sha256.empty() && std::filesystem::exists(cacheDll, staleEc)) {
            Log("Replacing the cached build at {}", cacheDll.string());
            std::filesystem::remove(cacheDll, staleEc);
        }
        localDll = cacheDll;

        g_progress->received.store(0, std::memory_order_relaxed);
        g_progress->total.store(0, std::memory_order_relaxed);
        // The source URL lives in the log; the panel shows progress only, so a
        // slow line does not look like a stuck loader.
        Log("Downloading {} from {}", entry.id, net::Narrow(job.url));
        SetStatus(Stage::Download, 0.10f, "Downloading " + entry.Label());

        // The nonce keeps a cached copy of the previous build out of the way.
        std::wstring downloadUrl = CacheBusted(job.url, L"sha=" + ShortSha(entry.sha256));
        net::DownloadResult download =
            net::DownloadFile(downloadUrl, localDll, g_progress, 512u * 1024u * 1024u);
        if (!download.ok) {
            Fail("download failed for " + entry.id, download.error);
            return;
        }
        downloadedNow = true;

        // A stale proxy or CDN entry can still slip through; one clean retry.
        if (!entry.sha256.empty()) {
            std::array<std::uint8_t, 32> digest{};
            std::string hashError;
            if (HashFile(localDll, digest, hashError) && !crypto::MatchesHex(digest, entry.sha256)) {
                Log("Downloaded build did not match {}; downloading it once more",
                    entry.sha256);
                std::error_code retryEc;
                std::filesystem::remove(localDll, retryEc);
                downloadUrl = CacheBusted(job.url,
                    L"sha=" + ShortSha(entry.sha256) + L"&retry=" +
                        std::to_wstring(GetTickCount64()));
                download =
                    net::DownloadFile(downloadUrl, localDll, g_progress, 512u * 1024u * 1024u);
                if (!download.ok) {
                    Fail("download failed for " + entry.id, download.error);
                    return;
                }
            }
        }
    } else {
        SetStatus(Stage::Prepare, 0.35f, "Using local build " + entry.Label());
    }

    if (!entry.sha256.empty()) {
        SetStatus(Stage::Verify, 0.55f, "Verifying " + entry.Label());
        std::array<std::uint8_t, 32> digest{};
        std::string hashError;
        if (!HashFile(localDll, digest, hashError)) {
            Fail("cannot hash " + localDll.filename().string(), hashError);
            return;
        }
        if (!crypto::MatchesHex(digest, entry.sha256)) {
            // A corrupted or swapped file must not reach the game. A copy fetched
            // by this run is removed so the next attempt downloads it again.
            if (downloadedNow) std::filesystem::remove(localDll, ec);
            Fail("hash mismatch for " + entry.Label(),
                 "expected " + entry.sha256 + ", got " + crypto::ToHex(digest) +
                     (downloadedNow ? ". The file was deleted; retry to download it again."
                                    : ". The file was left in place."));
            return;
        }
        Log("Verified sha256 for {}", entry.id);
    } else {
        SetStatus(Stage::Verify, 0.55f, "No published hash for " + entry.Label());
    }

    SetStatus(Stage::FindGame, 0.62f, "Locating Counter-Strike: Global Offensive");
    const game::Install install = game::FindCsgo();
    if (!install.Valid()) {
        Fail("CS:GO was not found",
             "checked NL_GAME_DIR, the Steam libraries from the registry and "
             "C:\\Program Files (x86)\\Steam. Install the game under "
             "steamapps\\common\\Counter-Strike Global Offensive or set NL_GAME_DIR.");
        return;
    }

    // Only neverlose keeps its state inside <game>\nl; skeet is injected as-is,
    // so the loader must not create folders inside the game for it.
    if (job.target->gameFolder) {
        const std::filesystem::path cloudDir = game::CloudDir(install);
        const std::string provenance =
            "version: " + entry.id + "\nlabel: " + entry.Label() + "\nref: " + entry.ref +
            "\nsource: " + (job.url.empty() ? "(local build)" : net::Narrow(job.url)) +
            "\ndll: " + localDll.string() + "\ncloud: " + cloudDir.string() +
            "\ninstalled: " + Timestamp() + "\n";
        if (!WriteProvenance(cloudDir, provenance))
            Log("Could not write {} (the DLL will retry storage init)",
                (cloudDir / "loader.txt").string());
    }

    unsigned long pid = game::FindProcessId(L"csgo.exe");
    if (pid == 0) {
        SetStatus(Stage::StartGame, 0.70f, "Starting csgo.exe");
        const game::LaunchResult launched = game::LaunchCsgo(install);
        if (!launched.ok) {
            Fail("could not start csgo.exe", launched.error);
            return;
        }
        pid = launched.pid;

        constexpr int kAttempts = 240; // ~60 s
        for (int attempt = 0; attempt < kAttempts; ++attempt) {
            pid = game::FindProcessId(L"csgo.exe");
            if (pid != 0) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
        }
        if (pid == 0) {
            Fail("csgo.exe did not stay running",
                 "the process disappeared or never appeared after CreateProcessW");
            return;
        }
    } else {
        SetStatus(Stage::StartGame, 0.70f, "Using the running game");
    }

    // gamesense has to be injected into a game that already sits in its main
    // menu; neverlose does not care, so only the target that needs it waits.
    if (job.target->waitForMenu) {
        SetStatus(Stage::WaitMenu, 0.75f, "Waiting for the CS:GO main menu");
        const menu::WaitResult gate = menu::WaitForMainMenu(
            static_cast<std::uint32_t>(pid), menu::kWaitTimeoutMs,
            [](const std::string& reason) { SetStatus(Stage::WaitMenu, 0.75f, reason); });
        if (!gate.ready) {
            Fail("main menu not reached", gate.error);
            return;
        }
        SetStatus(Stage::WaitMenu, 0.82f,
                  gate.connected ? "Already in a game, injecting"
                                 : (gate.relaxed ? "Menu settled, injecting"
                                                 : "Main menu reached, injecting"));
        if (gate.relaxed) {
            Log("Skeet: injected on the settled fallback, the panorama menu state was not readable");
        }
        if (!menu::StillReady(static_cast<std::uint32_t>(pid), gate.accepted)) {
            Fail("the game changed state before the injection",
                 "csgo.exe moved out of the main menu between the countdown and the injection, "
                 "so nothing was injected. Load again once it is back in the menu.");
            return;
        }
    }

    SetStatus(Stage::Inject, 0.85f, "Injecting " + entry.Label());

    const std::filesystem::path staged = StageDll(localDll, job.target->dllName, pid);
    const std::filesystem::path injectFrom = staged.empty() ? localDll : staged;
    const inject::Result injected = inject::IntoProcess(pid, injectFrom);
    game::CleanupLaunchFiles(install);
    if (!injected.ok) {
        std::error_code cleanupEc;
        if (!staged.empty()) std::filesystem::remove(staged, cleanupEc);
        Fail("injection failed", injected.error);
        return;
    }

    // Delete the mapped copy as soon as the game closes.
    game::RemoveWhenProcessExits(pid, staged);

    Succeed("Loaded " + entry.Label(), {}, injectFrom);
}

} // namespace

const char* StageName(Stage stage) {
    switch (stage) {
        case Stage::Idle: return "idle";
        case Stage::Prepare: return "prepare";
        case Stage::Download: return "download";
        case Stage::Verify: return "verify";
        case Stage::FindGame: return "find game";
        case Stage::StartGame: return "start game";
        case Stage::WaitMenu: return "wait menu";
        case Stage::Inject: return "inject";
        case Stage::Done: return "done";
        case Stage::Failed: return "failed";
    }
    return "unknown";
}

bool Begin(const catalog::VersionEntry& entry, const targets::TargetInfo& target) {
    if (g_running.load(std::memory_order_acquire)) {
        Log("Launch::Begin ignored: a launch is already running");
        return false;
    }
    if (g_worker.joinable()) g_worker.join();

    Job job;
    job.entry = entry;
    job.target = &target;
    job.versionsDir = nl::VersionsDir() / target.id;
    job.url = catalog::RawUrlWide(catalog::For(target.id), entry);

    g_progress = std::make_shared<net::Progress>();
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_snapshot = Snapshot{};
        g_snapshot.stage = Stage::Prepare;
        g_snapshot.status = "Preparing " + entry.Label();
        g_snapshot.running = true;
    }
    g_running.store(true, std::memory_order_release);

    g_worker = std::thread([job]() {
        Run(job);
        g_running.store(false, std::memory_order_release);
    });
    return true;
}

Snapshot Poll() {
    Snapshot snapshot;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        snapshot = g_snapshot;
    }
    if (snapshot.running && snapshot.stage == Stage::Download) {
        const auto progress = g_progress;
        if (progress) {
            const std::uint64_t received = progress->received.load(std::memory_order_relaxed);
            const std::uint64_t total = progress->total.load(std::memory_order_relaxed);
            if (total > 0) {
                const double ratio = static_cast<double>(received) / static_cast<double>(total);
                snapshot.progress = 0.10f + static_cast<float>(ratio) * 0.45f;
                snapshot.status = "Downloading " + FormatMegabytes(received) + " / " +
                                  FormatMegabytes(total);
            } else if (received > 0) {
                snapshot.status = "Downloading " + FormatMegabytes(received);
            }

        }
    }
    return snapshot;
}

void FailFast(std::string status, std::string detail) {
    Fail(std::move(status), std::move(detail));
}

void Reset() {
    if (g_running.load(std::memory_order_acquire)) return;
    if (g_worker.joinable()) g_worker.join();
    std::lock_guard<std::mutex> lock(g_mutex);
    g_snapshot = Snapshot{};
    g_progress.reset();
}

void Shutdown() {
    if (g_worker.joinable()) g_worker.join();
}

} // namespace nl::launch
