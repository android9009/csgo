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
constexpr std::uint32_t kWaitTimeoutMs = 120'000;

// Used only when the client build is not the one the deep checks know: the game
// has been running long enough to be past its intro video, so the menu is up.
constexpr std::uint64_t kSettledAgeMs = 10'000;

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

// What is visible from outside, for a client build the offsets do not describe:
// the process is alive, its panorama UI is mapped, a visible game window exists,
// it is past the intro and it is not in the middle of a server connection.
inline bool RelaxedEligible(const Sample& s) {
    const bool signonOk = !s.signonRead || s.signon == 0 || s.signon == 6;
    return s.processAlive && s.requiredModules && s.visibleWindow && signonOk &&
           s.processAgeMs >= kSettledAgeMs;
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

struct WaitResult {
    bool ready = false;
    bool connected = false;  // signon FULL: the game is already in a match
    bool relaxed = false;    // passed on the settled fallback, not on the panel
    bool deepStateReadable = false;  // the client build matched, so the log can say why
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
