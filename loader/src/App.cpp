#include "App.h"
#include "BuildId.h"
#include "AppWindow.h"
#include "Catalog.h"
#include "Embedded.h"
#include "Launch.h"
#include "Net.h"
#include "Paths.h"
#include "Targets.h"
#include "AppDevice.h"
#include "AppFrame.h"
#include "Log.h"

#include <string_view>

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
    // Printed first so a stale injector.exe on disk is obvious in loader.log.
    Log("NL injector build {}", kBuildId);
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

    // Every injectable cheat owns its catalog: the file next to injector.exe
    // wins, the blob compiled into the binary keeps the branch picker usable when
    // the loader was copied somewhere on its own, and a remote manifest replaces
    // both once the endpoint answers.
    for (int i = 0; i < targets::kTargetCount; ++i) {
        const targets::TargetInfo& target = targets::kTargets[i];
        catalog::Catalog& activeCatalog = catalog::For(target.id);
        activeCatalog.cheatId = target.id;
        activeCatalog.dllName = target.dllName;

        const std::filesystem::path manifestPath = i == 0 ? ManifestPath() : SkeetManifestPath();
        const embed::Blob blob = i == 0 ? embed::Manifest() : embed::SkeetManifest();
        const char* blobName = i == 0 ? "versions.json" : "skeet.json";

        std::string manifestError;
        if (!manifestPath.empty() &&
            catalog::LoadManifestFile(manifestPath, activeCatalog, &manifestError)) {
            activeCatalog.source = manifestPath.string();
            Log("{} catalog loaded from {}", target.id, activeCatalog.source);
        } else {
            if (!manifestPath.empty())
                Log("{} next to the loader is unusable: {}", blobName, manifestError);
            std::string fallbackError = "the built-in catalog is empty";
            bool haveFallback = false;
            if (blob.data && blob.size > 0) {
                const std::string_view text(reinterpret_cast<const char*>(blob.data), blob.size);
                haveFallback = catalog::ParseManifest(text, activeCatalog, &fallbackError);
            }
            if (haveFallback) {
                // A moving branch can publish a new dll while the loader is
                // already built, so the compiled hashes must not veto a download
                // they cannot describe. A pinned commit is immutable: its hash
                // stays valid and keeps verifying the file.
                if (target.movingRef) {
                    for (auto& version : activeCatalog.versions) version.sha256.clear();
                }
                activeCatalog.warning = manifestError;
                activeCatalog.source = "built-in fallback";
                Log("{}: using the built-in catalog ({} version(s))", target.id,
                    activeCatalog.versions.size());
            } else {
                activeCatalog.warning = manifestError;
                Log("No usable {} catalog: {} (built-in: {})", target.id, manifestError,
                    fallbackError);
            }
        }
        activeCatalog.cheatId = target.id;
        activeCatalog.dllName = target.dllName;

        catalog::ScanLocalVersions(VersionsDir() / target.id, activeCatalog);
        catalog::PopulateStore(activeCatalog, a.frame.Store());
        Log("{} catalog: {} version(s) from {}", target.id, activeCatalog.versions.size(),
            activeCatalog.source.empty() ? std::string("no manifest") : activeCatalog.source);

        if (!activeCatalog.manifestUrl.empty())
            catalog::StartRemoteRefresh(target.id, net::Widen(activeCatalog.manifestUrl),
                                        VersionsDir() / target.id, target.dllName);
        else
            Log("{} catalog has no manifest_url; skipping remote refresh", target.id);
    }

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
