#include "Launch.h"
#include "Game.h"
#include "Inject.h"
#include "Log.h"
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
    std::wstring url;
    std::filesystem::path versionsDir;
};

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

std::string FormatSpeed(double bytesPerSecond) {
    char buffer[32];
    const double megabytes = bytesPerSecond / (1024.0 * 1024.0);
    if (megabytes >= 1.0)
        std::snprintf(buffer, sizeof(buffer), "%.1f MB/s", megabytes);
    else
        std::snprintf(buffer, sizeof(buffer), "%.0f KB/s", bytesPerSecond / 1024.0);
    return buffer;
}

std::string FormatEta(double seconds) {
    char buffer[32];
    const int total = static_cast<int>(seconds + 0.5);
    if (total >= 60)
        std::snprintf(buffer, sizeof(buffer), "%d:%02d left", total / 60, total % 60);
    else
        std::snprintf(buffer, sizeof(buffer), "%ds left", total < 0 ? 0 : total);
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
    const catalog::VersionEntry& entry = job.entry;

    SetStatus(Stage::Prepare, 0.04f, "Preparing " + entry.Label(),
              "version: " + entry.id + " | ref: " + (entry.ref.empty() ? "-" : entry.ref) +
                  " | file: " + (entry.path.empty() ? "-" : entry.path));

    std::filesystem::path localDll = entry.localDll;
    if (localDll.empty()) localDll = job.versionsDir / entry.id / "neverlose.dll";

    std::error_code ec;
    bool haveLocal = std::filesystem::is_regular_file(localDll, ec) && !ec;
    bool downloadedNow = false;

    // The published layout puts neverlose.dll right next to injector.exe. A
    // copy that hashes to the build the catalog describes is that build, so use
    // it instead of fetching the same 60+ MB again.
    if (!haveLocal) {
        const std::filesystem::path sibling = LoaderRoot() / "neverlose.dll";
        std::error_code siblingEc;
        if (std::filesystem::is_regular_file(sibling, siblingEc) && !siblingEc) {
            if (entry.sha256.empty()) {
                localDll = sibling;
                haveLocal = true;
                Log("Using the unverified dll next to the loader: {}", localDll.string());
            } else {
                std::array<std::uint8_t, 32> siblingDigest{};
                std::string siblingError;
                if (HashFile(sibling, siblingDigest, siblingError) &&
                    crypto::MatchesHex(siblingDigest, entry.sha256)) {
                    localDll = sibling;
                    haveLocal = true;
                    Log("Using the dll next to the loader: {}", localDll.string());
                }
            }
        }
    }

    if (!haveLocal) {
        if (job.url.empty()) {
            Fail("no published build for " + entry.id,
                 "versions.json does not give a ref/path for '" + entry.id +
                     "', and " + localDll.string() +
                     " does not exist. Publish it or drop the DLL there manually.");
            return;
        }

        g_progress->received.store(0, std::memory_order_relaxed);
        g_progress->total.store(0, std::memory_order_relaxed);
        // The source URL lives in the log; the panel shows progress, speed and
        // ETA only, so a slow line does not look like a stuck loader.
        Log("Downloading {} from {}", entry.id, net::Narrow(job.url));
        SetStatus(Stage::Download, 0.10f, "Downloading " + entry.Label(), "connecting...");

        const net::DownloadResult download =
            net::DownloadFile(job.url, localDll, g_progress, 512u * 1024u * 1024u);
        if (!download.ok) {
            Fail("download failed for " + entry.id, download.error + "\nsource: " +
                  net::Narrow(job.url));
            return;
        }
        downloadedNow = true;
    } else {
        SetStatus(Stage::Prepare, 0.35f, "Using local build " + entry.Label(),
                  "using existing " + localDll.string() + " (no download)");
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
            // A corrupted or swapped file must not reach the game. Only the copy
            // this run fetched is deleted: a file the user placed themselves
            // (versions\<id>\ or next to injector.exe) stays where it is.
            const std::string outcome =
                downloadedNow
                    ? " The file was deleted; the next attempt downloads it again."
                    : " The file was left in place; delete it to force a fresh download.";
            if (downloadedNow) std::filesystem::remove(localDll, ec);
            Fail("hash mismatch for " + entry.Label(),
                 "expected " + entry.sha256 + ", got " + crypto::ToHex(digest) + "." + outcome);
            return;
        }
        Log("Verified sha256 for {}", entry.id);
    } else {
        SetStatus(Stage::Verify, 0.55f, "No published hash for " + entry.Label(),
                  "versions.json has no sha256 for this build; skipping verification");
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

    const std::filesystem::path cloudDir = game::CloudDir(install);
    const std::string provenance =
        "version: " + entry.id + "\nlabel: " + entry.Label() + "\nref: " + entry.ref +
        "\nsource: " + (job.url.empty() ? "(local build)" : net::Narrow(job.url)) +
        "\ndll: " + localDll.string() + "\ncloud: " + cloudDir.string() +
        "\ninstalled: " + Timestamp() + "\n";
    if (!WriteProvenance(cloudDir, provenance))
        Log("Could not write {} (the DLL will retry storage init)", (cloudDir / "loader.txt").string());

    unsigned long pid = game::FindProcessId(L"csgo.exe");
    if (pid == 0) {
        SetStatus(Stage::StartGame, 0.70f, "Starting csgo.exe",
                  "game folder: " + install.dir.string());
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
        SetStatus(Stage::StartGame, 0.70f, "Using the running game",
                  "csgo.exe pid " + std::to_string(pid));
    }

    SetStatus(Stage::Inject, 0.85f, "Injecting " + entry.Label(),
              "target: " + install.exe.string() + " (pid " + std::to_string(pid) +
                  ")\ndll: " + localDll.string() + "\ncloud: " + cloudDir.string());

    const inject::Result injected = inject::IntoProcess(pid, localDll);
    game::CleanupLaunchFiles(install);
    if (!injected.ok) {
        Fail("injection failed", injected.error);
        return;
    }

    Succeed("Loaded " + entry.Label(),
            "pid " + std::to_string(pid) + ", dll " + localDll.string() + ", cloud " +
                cloudDir.string(),
            localDll);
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
        case Stage::Inject: return "inject";
        case Stage::Done: return "done";
        case Stage::Failed: return "failed";
    }
    return "unknown";
}

bool Begin(const catalog::VersionEntry& entry) {
    if (g_running.load(std::memory_order_acquire)) {
        Log("Launch::Begin ignored: a launch is already running");
        return false;
    }
    if (g_worker.joinable()) g_worker.join();

    Job job;
    job.entry = entry;
    job.versionsDir = nl::VersionsDir();
    job.url = catalog::RawUrlWide(catalog::Active(), entry);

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

            // Smoothed throughput and ETA, sampled from the shared counters.
            static auto lastSample = std::chrono::steady_clock::now();
            static std::uint64_t lastBytes = 0;
            static double smoothed = 0.0;
            const auto sampleTime = std::chrono::steady_clock::now();
            const double seconds = std::chrono::duration<double>(sampleTime - lastSample).count();
            if (received < lastBytes || seconds > 30.0) {
                lastBytes = received;
                lastSample = sampleTime;
                smoothed = 0.0;
            } else if (seconds >= 0.3) {
                const double instant =
                    static_cast<double>(received - lastBytes) / seconds;
                smoothed = smoothed <= 0.0 ? instant : smoothed * 0.6 + instant * 0.4;
                lastBytes = received;
                lastSample = sampleTime;
            }
            if (smoothed > 0.0) {
                std::string detail = FormatSpeed(smoothed);
                if (total > received) {
                    detail += "  ";
                    detail += FormatEta(static_cast<double>(total - received) / smoothed);
                }
                snapshot.detail = std::move(detail);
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
