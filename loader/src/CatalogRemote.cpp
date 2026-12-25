#include <Windows.h>

#include "Catalog.h"
#include "Log.h"
#include "Net.h"

#include <atomic>
#include <mutex>
#include <thread>
#include <utility>

namespace nl::catalog {
namespace {

struct PendingRefresh {
    std::mutex mutex;
    std::thread worker;
    std::atomic<bool> busy{false};
    bool ready = false;
    bool ok = false;
    Catalog catalog;
    std::string message;
};

PendingRefresh& State() {
    static PendingRefresh state;
    return state;
}

} // namespace

void StartRemoteRefresh(std::wstring url, std::filesystem::path versionsDir) {
    if (url.empty()) return;

    PendingRefresh& state = State();
    bool expected = false;
    if (!state.busy.compare_exchange_strong(expected, true)) {
        Log("Remote catalog refresh already in flight");
        return;
    }
    if (state.worker.joinable()) state.worker.join();

    state.worker = std::thread([url = std::move(url), versionsDir = std::move(versionsDir)] {
        Catalog fetched;
        std::string message;
        bool ok = false;

        // Raw URLs are cached per address, so ask for a fresh copy explicitly.
        std::wstring fetchUrl = url;
        fetchUrl += fetchUrl.find(L'?') == std::wstring::npos ? L'?' : L'&';
        fetchUrl += L"t=" + std::to_wstring(GetTickCount64());

        const net::TextResult text = net::GetText(fetchUrl, 4u * 1024u * 1024u);
        if (!text.ok) {
            message = "remote versions.json unavailable (" + text.error + "); using the bundled catalog";
        } else {
            std::string parseError;
            if (!ParseManifest(text.body, fetched, &parseError)) {
                message = "remote versions.json rejected (" + parseError + "); using the bundled catalog";
            } else {
                if (fetched.manifestUrl.empty()) fetched.manifestUrl = net::Narrow(url);
                fetched.source = "remote " + net::Narrow(url);
                ScanLocalVersions(versionsDir, fetched);
                ok = true;
                message = "catalog refreshed from " + net::Narrow(url);
            }
        }

        PendingRefresh& target = State();
        {
            std::lock_guard<std::mutex> lock(target.mutex);
            target.ready = true;
            target.ok = ok;
            if (ok) target.catalog = std::move(fetched);
            target.message = std::move(message);
        }
        target.busy.store(false, std::memory_order_release);
    });
}

bool ApplyRemoteRefresh(Catalog& target, std::string& message) {
    PendingRefresh& state = State();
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
    PendingRefresh& state = State();
    if (state.worker.joinable()) state.worker.join();
}

} // namespace nl::catalog
