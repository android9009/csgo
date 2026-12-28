#pragma once
#include <cstdint>
#include <functional>
#include <string>

namespace nl::menu {

// Port of the gate the gamesense loader uses before it injects: the game has to
// be sitting in its main menu (or already fully connected) and stay there for a
// while, otherwise the injection is refused. The numbers are the upstream ones.
constexpr std::uint64_t kProcessAgeMs = 15'000;
constexpr std::uint64_t kStableMs = 5'000;
constexpr std::uint32_t kSampleIntervalMs = 250;
constexpr std::uint32_t kWaitTimeoutMs = 180'000;

// One reading of the running game. Everything but `signon` and `panel` is a
// precondition; those two describe where the game actually is.
struct Sample {
    bool processAlive = false;
    bool imageVerified = false;  // client.dll / engine.dll match the known build
    bool requiredModules = false;  // panorama.dll + panoramauiclient.dll mapped
    bool visibleWindow = false;    // a visible Valve001 window belongs to the pid
    bool signonRead = false;
    int signon = -1;
    std::uint64_t processAgeMs = 0;
    bool mainMenuState = false;
    std::uint32_t panel = 0;
    std::int32_t uiState = -1;  // only for the log
};

// FULL signon means the client finished a server connection: the menu is gone
// and intermediate connection states must not count as "ready".
inline bool Eligible(const Sample& s) {
    const bool ready = (s.signon == 0 && s.mainMenuState && s.panel != 0) || s.signon == 6;
    return s.processAlive && s.imageVerified && s.requiredModules && s.visibleWindow &&
           s.signonRead && s.processAgeMs >= kProcessAgeMs && ready;
}

// Everything the gate needs to know that the game is up and settled, without the
// panorama panel match. Used only as a late fallback: a client build whose panel
// vtable is unknown still parks in the menu with signon 0, and refusing to inject
// forever is worse than waiting for the game to be fully loaded.
inline bool RelaxedEligible(const Sample& s) {
    return s.processAlive && s.imageVerified && s.requiredModules && s.visibleWindow &&
           s.signonRead && s.processAgeMs >= kProcessAgeMs && (s.signon == 0 || s.signon == 6);
}

// Two samples describe the same place when the signon state matches and, in the
// menu, the same panorama panel is up: a panel swap means the user is moving
// through the menu and the countdown must restart.
inline bool SameTarget(const Sample& a, const Sample& b) {
    return Eligible(a) && Eligible(b) && a.signon == b.signon &&
           (a.signon == 6 || a.panel == b.panel);
}

// Human readable reason the gate is still closed, used for the progress caption.
[[nodiscard]] const char* PendingReason(const Sample& s);

struct Gate {
    std::uint64_t since = 0;
    Sample target{};
    bool pending = false;

    // Returns true once the same eligible state has held for kStableMs.
    [[nodiscard]] bool Update(const Sample& sample, std::uint64_t nowMs) {
        if (!Eligible(sample)) {
            pending = false;
            return false;
        }
        if (!pending || nowMs < since || !SameTarget(sample, target)) {
            since = nowMs;
            target = sample;
            pending = true;
            return false;
        }
        return nowMs - since >= kStableMs;
    }
};

using StatusSink = std::function<void(const std::string&)>;

// How long the strict menu state is awaited before the relaxed one may pass.
constexpr std::uint64_t kStrictOnlyMs = 45'000;

struct WaitResult {
    bool ready = false;
    bool connected = false;  // signon FULL: the game is already in a match
    bool relaxed = false;    // passed on the settled fallback, not on the panel
    std::string error;       // why the gate gave up
    std::uint32_t pid = 0;
    Sample accepted{};       // the state the gate settled on
};

// Watches csgo.exe until it parks in the main menu (or is already fully
// connected) for kStableMs, then returns ready. Returns ready == false with a
// reason on timeout, on a game that is not a known build, or when the process
// disappears. `onStatus` receives the current reason, deduplicated.
WaitResult WaitForMainMenu(std::uint32_t pid, std::uint32_t timeoutMs, const StatusSink& onStatus);

// Re-reads the game right before the injection and reports whether it is still
// in the state the gate accepted: the menu can close between the countdown and
// the LoadLibrary call.
[[nodiscard]] bool StillReady(std::uint32_t pid, const Sample& accepted);

} // namespace nl::menu
