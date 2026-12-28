#include <Windows.h>

#include "Catalog.h"
#include "Log.h"
#include "Net.h"
#include "Targets.h"

#include <array>
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

namespace nl::catalog {
namespace {

// One in-flight refresh per injectable cheat: the two products publish their
// manifests from different repositories, so a shared slot would let the skeet
// answer overwrite the neverlose list.
struct PendingRefresh {
    std::mutex mutex;
    std::thread worker;
    std::atomic<bool> busy{false};
    bool ready = false;
    bool ok = false;
    Catalog catalog;
    std::string message;
};

std::array<PendingRefresh, static_cast<std::size_t>(targets::kTargetCount)>& State() {
    static std::array<PendingRefresh, static_cast<std::size_t>(targets::kTargetCount)> state;
    return state;
}

std::size_t IndexOf(std::string_view cheatId) {
    for (int i = 0; i < targets::kTargetCount; ++i) {
        if (cheatId == targets::kTargets[i].id) return static_cast<std::size_t>(i);
    }
    return 0;
}

} // namespace

void StartRemoteRefresh(std::string_view cheatId, std::wstring url,
                        std::filesystem::path versionsDir, std::string dllName) {
    if (url.empty()) return;

    PendingRefresh& state = State()[IndexOf(cheatId)];
    bool expected = false;
    if (!state.busy.compare_exchange_strong(expected, true)) {
        Log("Remote catalog refresh for {} already in flight", std::string(cheatId));
        return;
    }
    if (state.worker.joinable()) state.worker.join();

    state.worker = std::thread([&state, cheatId = std::string(cheatId), url = std::move(url),
                                versionsDir = std::move(versionsDir),
                                dllName = std::move(dllName)] {
        Catalog fetched;
        fetched.cheatId = cheatId;
        fetched.dllName = dllName;
        std::string message;
        bool ok = false;

        // Raw URLs are cached per address, so ask for a fresh copy explicitly.
        std::wstring fetchUrl = url;
        fetchUrl += fetchUrl.find(L'?') == std::wstring::npos ? L'?' : L'&';
        fetchUrl += L"t=" + std::to_wstring(GetTickCount64());

        const net::TextResult text = net::GetText(fetchUrl, 4u * 1024u * 1024u);
        if (!text.ok) {
            message = "remote " + cheatId + " catalog unavailable (" + text.error +
                      "); using the bundled catalog";
        } else {
            std::string parseError;
            if (!ParseManifest(text.body, fetched, &parseError)) {
                message = "remote " + cheatId + " catalog rejected (" + parseError +
                          "); using the bundled catalog";
            } else {
                if (fetched.cheatId.empty()) fetched.cheatId = cheatId;
                if (fetched.dllName.empty()) fetched.dllName = dllName;
                if (fetched.manifestUrl.empty()) fetched.manifestUrl = net::Narrow(url);
                fetched.source = "remote " + net::Narrow(url);
                ScanLocalVersions(versionsDir, fetched);
                ok = true;
                message = cheatId + " catalog refreshed from " + net::Narrow(url);
            }
        }

        {
            std::lock_guard<std::mutex> lock(state.mutex);
            state.ready = true;
            state.ok = ok;
            if (ok) state.catalog = std::move(fetched);
            state.message = std::move(message);
        }
        state.busy.store(false, std::memory_order_release);
    });
}

bool ApplyRemoteRefresh(std::string_view cheatId, Catalog& target, std::string& message) {
    PendingRefresh& state = State()[IndexOf(cheatId)];
    bool ready = false;
    bool applied = false;
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        ready = state.ready;
        applied = state.ok;
        if (ready) {
            state.ready = false;
            message = state.message;
            if (state.ok) {
                // Keep the live selection hints: local install state already
                // travelled with the fetched catalog.
                target = std::move(state.catalog);
                state.catalog = Catalog{};
            }
        }
    }
    return ready && applied;
}

void WaitForRemoteRefresh() {
    for (PendingRefresh& state : State()) {
        if (state.worker.joinable()) state.worker.join();
    }
}

} // namespace nl::catalog
