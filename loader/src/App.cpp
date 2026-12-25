#include "App.h"
#include "AppWindow.h"
#include "Catalog.h"
#include "Embedded.h"
#include "Game.h"
#include "Launch.h"
#include "Net.h"
#include "Paths.h"
#include "AppDevice.h"
#include "AppFrame.h"
#include "Log.h"

#include <string_view>
#include <thread>

#include "imgui_impl_win32.h"
#include "ui/Anim.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam,
                                                             LPARAM lParam);

namespace nl {

struct App::Impl : AppWindowHost {
    AppWindow window;
    AppDevice device;
    AppFrame frame;
    bool running = true;
    bool shutdownDone = false;

    bool ForwardRawMessage(HWND h, UINT m, WPARAM w, LPARAM l) override {
        if (!frame.IsImGuiReady()) return false;
        return ImGui_ImplWin32_WndProcHandler(h, m, w, l) != 0;
    }
    bool WantsMouseCapture() const override { return frame.WantCaptureMouse(); }
    bool IsDragDisabled() const override { return frame.IsDragDisabled(); }
    void OnBeginDrag() override { window.BeginDrag(); }
    void OnDragMove() override {
        if (window.IsDragging()) window.DragTo();
    }
    void OnEndDrag() override { window.EndDrag(); }
    void OnRequestClose() override { frame.RequestUserClose(window); }
    void OnDpiChanged(UINT dpi, int width, int height) override {
        frame.OnDpiChanged(device, dpi, width, height);
    }
};

App::App() : impl_(std::make_unique<Impl>()) {}
App::~App() {
    Shutdown();
}

bool App::Init(HINSTANCE inst) {
    Impl& a = *impl_;
    a.frame.ConfigureBootAnim(ui::kSplashSize, 500, 400);

    if (!a.window.Create(inst, a.frame.Anim().targetW, a.frame.Anim().targetH, &a)) return false;

    a.window.ApplyRoundRegion(a.frame.Anim().targetW, a.frame.Anim().targetH, a.frame.Anim().winW,
                              a.frame.Anim().winH, ui::kCornerRadius);
    a.frame.Anim().regionDirty = false;

    if (!a.device.Init(a.window.Hwnd(), a.frame.Anim().targetW, a.frame.Anim().targetH)) {
        Shutdown();
        return false;
    }

    if (!a.frame.InitImGui(a.window.Hwnd(), a.device)) {
        Shutdown();
        return false;
    }

    if (!a.frame.InitBlurAndTextures(a.device)) {
        Shutdown();
        return false;
    }

    if (!a.frame.Store().Load()) {
        Log("CheatStore::Load failed");
        MessageBoxW(a.window.Hwnd(), L"Failed to load cheats catalog", L"NL Loader",
                    MB_ICONWARNING);
    }

    // The catalog is what turns the UI into a real loader: local versions.json
    // next to injector.exe gives an instant list, a remote refresh replaces it
    // when the endpoint answers.
    catalog::Catalog& activeCatalog = catalog::Active();
    std::string manifestError;
    if (catalog::LoadManifestFile(ManifestPath(), activeCatalog, &manifestError)) {
        activeCatalog.source = ManifestPath().string();
        Log("Catalog loaded from {}", activeCatalog.source);
    } else {
        // A copied injector.exe usually has no versions.json next to it. The
        // catalog compiled into the binary keeps the branch picker usable
        // until the file or the remote refresh provides the real one.
        Log("versions.json next to the loader is unusable: {}", manifestError);
        const embed::Blob blob = embed::Manifest();
        std::string fallbackError = "the built-in catalog is empty";
        bool haveFallback = false;
        if (blob.data && blob.size > 0) {
            const std::string_view text(reinterpret_cast<const char*>(blob.data), blob.size);
            haveFallback = catalog::ParseManifest(text, activeCatalog, &fallbackError);
        }
        if (haveFallback) {
            // Hashes in the compiled snapshot describe the build that compiled
            // it, so they must not veto a download the catalog cannot vouch for.
            for (auto& version : activeCatalog.versions) version.sha256.clear();
            activeCatalog.warning = manifestError;
            activeCatalog.source = "built-in fallback";
            Log("Using the built-in catalog ({} version(s))", activeCatalog.versions.size());
        } else {
            activeCatalog.warning = manifestError;
            Log("No usable catalog: {} (built-in: {})", manifestError, fallbackError);
        }
    }
    catalog::ScanLocalVersions(VersionsDir(), activeCatalog);
    catalog::PopulateStore(activeCatalog, a.frame.Store());
    Log("Catalog: {} version(s) from {}", activeCatalog.versions.size(),
        activeCatalog.source.empty() ? std::string("no manifest") : activeCatalog.source);

    if (!activeCatalog.manifestUrl.empty())
        catalog::StartRemoteRefresh(net::Widen(activeCatalog.manifestUrl), VersionsDir());
    else
        Log("Catalog has no manifest_url; skipping remote refresh");

    // Sweep the nl folder older builds left inside the game directory. Runs off
    // the UI thread: finding the install walks the Steam libraries.
    std::thread([] {
        const game::Install install = game::FindCsgo();
        if (!install.Valid()) return;
        if (game::FindProcessId(L"csgo.exe") != 0) return;
        game::RemoveGameCloudDir(install);
    }).detach();

    a.frame.InitClock();
    return true;
}

void App::Run() {
    Impl& a = *impl_;
    MSG msg{};
    while (a.running) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                a.running = false;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!a.running) break;
        if (!a.frame.TickFrame(a.window, a.device, a.running)) break;
    }
}

void App::Shutdown() {
    if (!impl_) return;
    Impl& a = *impl_;
    if (a.shutdownDone) return;
    a.shutdownDone = true;

    // Workers own std::thread objects; join them before teardown.
    launch::Shutdown();
    catalog::WaitForRemoteRefresh();

    a.frame.ShutdownGraphics();
    a.device.Cleanup();
    a.window.Destroy(false);
}

} // namespace nl
