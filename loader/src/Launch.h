#pragma once
#include <cstdint>
#include <filesystem>
#include <string>

#include "Catalog.h"
#include "Targets.h"

namespace nl::launch {

enum class Stage {
    Idle,
    Prepare,
    Download,
    Verify,
    FindGame,
    StartGame,
    WaitMenu,
    Inject,
    Done,
    Failed,
};

// Immutable view of the worker state for the UI thread.
struct Snapshot {
    Stage stage = Stage::Idle;
    float progress = 0.f;
    bool running = false;
    bool finished = false;
    bool ok = false;
    std::string status; // one line, drawn inside the inject panel
    std::string detail; // multi-line text for the log and error box
    std::filesystem::path dll;
};

// Starts the pipeline on a worker thread: resolve the build (download it from
// the catalog ref when missing), verify it, find/start CS:GO, inject the dll of
// `target` there. Returns false and leaves the previous snapshot untouched when
// a launch is already running.
[[nodiscard]] bool Begin(const catalog::VersionEntry& entry, const targets::TargetInfo& target);

// Copies the current state. Cheap; call once per frame.
[[nodiscard]] Snapshot Poll();

// Records an immediate failure without starting a worker. Used when the UI asks
// for something the catalog cannot provide (e.g. a product with no builds).
void FailFast(std::string status, std::string detail);

// Clears a finished job so the next Begin starts fresh. Does not interrupt a
// running job.
void Reset();

// Joins the worker thread. Call once from the app shutdown path.
void Shutdown();

[[nodiscard]] const char* StageName(Stage stage);

} // namespace nl::launch
